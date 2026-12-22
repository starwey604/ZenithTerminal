#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cerrno>
#include <system_error>
#include <iostream>
#include <pthread.h>
#include <thread>
#include <utility>
#include <zenith/controller/service.hpp>

namespace zenith::controller {
using namespace std::chrono;
using damiao::Special;
namespace {
void configure_thread(const Config &cfg, std::vector<std::string> &warnings) {
    if (cfg.cpu_core >= 0) {
        cpu_set_t cpus;
        CPU_ZERO(&cpus);
        int rc = EINVAL;
        if (cfg.cpu_core < CPU_SETSIZE) {
            CPU_SET(cfg.cpu_core, &cpus);
            rc = pthread_setaffinity_np(pthread_self(), sizeof(cpus), &cpus);
        }
        if (rc)
            warnings.push_back(std::string("CPU affinity: ") + std::system_category().message(rc));
    }
    if (cfg.rt_priority) {
        sched_param param{};
        param.sched_priority = cfg.rt_priority;
        int rc = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param);
        if (rc)
            warnings.push_back(std::string("SCHED_FIFO: ") + std::system_category().message(rc));
    }
}
} // namespace
struct ControllerService::Impl {
    // Commands and published snapshots are exchanged only at sweep boundaries.
    mutable std::mutex mutex;
    std::mutex join_mutex;
    std::condition_variable wake;
    Config config;
    ControllerMode requested{};
    bool stopping{}, want_open{true}, want_clear{}, want_save_zero{};
    ControllerSnapshot published;
    std::shared_ptr<CanBus> bus;
    std::thread worker;

    // Worker-owned data
    Config active;
    ControllerSnapshot state;
    std::vector<std::string> thread_warnings;
    std::string link_error;
    std::array<Clock::time_point, 6> seen{};
    bool enabled{};
    Clock::time_point retry_at{};
    Impl(Config c, std::filesystem::path p, std::shared_ptr<CanBus> b)
        : config(std::move(c)), bus(std::move(b)), active(config) {
        validate(config);
        bool mock = config.interface_name == "mock";
        if (!bus) {
            if (mock)
                bus = std::make_shared<MockMotorBus>(config);
            else
                bus = std::make_shared<SocketCanBus>();
        }
        state.backend = mock ? core::ControllerBackend::mock : core::ControllerBackend::socketcan;
        state.available = true;
        state.interface_name = config.interface_name;
        state.config_path = p.string();
        state.cpu_core = config.cpu_core;
        state.rate_hz = config.rate_hz;
        state.gravity_scale = config.gravity_scale;
        for (int i = 0; i < 6; ++i) {
            auto m = config.motors[i];
            state.motors[i] = {m.id, m.joint_index, m.tx_id, m.rx_id};
        }
        published = state;
        worker = std::thread([this] { run(); });
    }
    void publish() {
        // Log transitions, not six repeated timeout lines every 5 ms.
        for (auto &w : state.warnings)
            if (std::find(published.warnings.begin(), published.warnings.end(), w) ==
                published.warnings.end())
                std::clog << "controller: " << w << '\n';
        ++state.revision;
        std::lock_guard lock(mutex);
        published = state;
    }
    void open() {
        enabled = false;
        bus->close();
        state.connected = false;
        try {
            bus->open(active.interface_name);
            state.connected = true;
            link_error.clear();
        } catch (const std::exception &e) {
            link_error = e.what();
        }
    }
    ModelResult evaluate() {
        Axes q{};
        for (int i = 0; i < 6; ++i) {
            auto &m = state.motors[i];
            auto &c = active.motors[i];
            m.joint_rad = c.sign * m.raw_position_rad;
            q[c.joint_index] = m.joint_rad;
        }
        return KinematicsModel::evaluate(q, active.gravity);
    }
    void ingest(int i, const damiao::Feedback &f) {
        auto &m = state.motors[i];
        m.raw_position_rad = f.p;
        m.velocity_rad_s = f.v;
        m.measured_tau_nm = f.tau;
        m.error_code = f.status;
        m.mos_temp_c = f.mos;
        m.rotor_temp_c = f.rotor;
        seen[i] = Clock::now();
        ++state.rx_frames;
    }
    void exchange(int i, const damiao::Bytes &bytes) {
        auto &m = state.motors[i];
        bus->send({m.tx_id, bytes});
        ++state.tx_frames;
        auto end = Clock::now() + microseconds(active.inter_motor_wait_us);
        while (Clock::now() < end) {
            auto f = bus->receive(end);
            if (!f)
                break;
            for (int j = 0; j < 6; ++j)
                if (f->id == state.motors[j].rx_id) {
                    auto reply = damiao::unpack_feedback(f->data, active.limits);
                    if (reply.id != state.motors[j].id)
                        break;
                    ingest(j, reply);
                    if (j == i)
                        return;
                    break;
                }
        }
        ++state.rx_timeouts;
        state.warnings.push_back("motor " + std::to_string(m.id) + ": feedback timeout");
    }
    void sweep(std::optional<Special> special) {
        auto model = evaluate();
        for (int i = 0; i < 6; ++i) {
            auto &m = state.motors[i];
            m.command_tau_nm = 0;
            if (!state.connected)
                continue;
            damiao::Bytes data;
            if (special)
                data = damiao::special(*special);
            else {
                double tau = active.gravity_scale * active.motors[i].sign * model.tau[m.joint_index];
                if (!std::isfinite(tau)) {
                    tau = 0;
                    state.warnings.push_back("motor " + std::to_string(m.id) +
                                             ": non-finite torque; sending zero");
                }
                if (std::abs(tau) > active.limits.t_max)
                    state.warnings.push_back(
                        "motor " + std::to_string(m.id) +
                        ": requested torque exceeds MIT wire range; encoding endpoint");
                m.command_tau_nm = tau;
                data = damiao::pack({0, 0, 0, 0, tau}, active.limits);
            }
            try {
                exchange(i, data);
            } catch (const std::exception &e) {
                link_error = e.what();
                state.connected = false;
                bus->close();
            }
        }
        model = evaluate(); // publish pose from this sweep's feedback
        state.kinematics_ok = model.ok;
        state.platform_m = model.platform_m;
        state.tool_m = model.tool_m;
        state.rotation_col_major = model.rotation_col_major;
        state.tool_rpy_deg = rpy_deg(model.rotation_col_major);
        state.potential_energy_j = model.potential_energy_j;
        state.margins = model.margins;
        if (!model.ok)
            state.warnings.emplace_back("kinematics: invalid geometry");
        // Advisory only: height squared (m²), Jacobian determinant, transmission.
        if (model.margins[0] < 1e-6 || model.margins[1] < 0.01 || model.margins[2] < 0.01)
            state.warnings.emplace_back("kinematics: low singularity margin");
        if (!state.connected)
            state.warnings.push_back("CAN disconnected: " + link_error);
        for (int i = 0; i < 6; ++i) {
            auto &m = state.motors[i];
            if (seen[i] != Clock::time_point{})
                m.age_ms = duration<double, std::milli>(Clock::now() - seen[i]).count();
            const bool fresh = seen[i] != Clock::time_point{} && m.age_ms <= active.watchdog_ms;
            m.online = state.connected && fresh;
            if (!fresh)
                state.warnings.push_back("motor " + std::to_string(m.id) + ": offline");
            if (m.error_code >= 8)
                state.warnings.push_back("motor " + std::to_string(m.id) + ": " +
                                         std::string(damiao::status_name(m.error_code)));
        }
    }
    void run() {
        configure_thread(active, thread_warnings);
        auto period = nanoseconds(1000000000LL / active.rate_hz);
        auto next = Clock::now(), last = next;
        bool save_zero = false;
        for (;;) {
            bool reopen, clear, stop;
            {
                std::lock_guard lock(mutex);
                active = config;
                state.mode = state.revision ? requested : ControllerMode::disabled;
                state.gravity_scale = config.gravity_scale;
                reopen = std::exchange(want_open, false);
                clear = state.revision && std::exchange(want_clear, false);
                save_zero |= std::exchange(want_save_zero, false);
                stop = stopping;
            }
            auto now = Clock::now();
            if (state.revision)
                state.actual_hz = 1 / duration<double>(now - last).count();
            last = now;
            state.warnings = thread_warnings;
            const bool opening = reopen || (!state.connected && (stop || now >= retry_at));
            if (opening) {
                open();
                retry_at = now + seconds(1);
            }
            std::optional<Special> op;
            if (stop)
                op = Special::disable;
            else if (clear)
                op = Special::clear_error;
            else if (save_zero) {
                // On a fresh link the drive state is unknown. Disable first there too.
                op = enabled || opening ? Special::disable : Special::save_zero;
            } else if (state.mode == ControllerMode::disabled)
                op = Special::disable;
            else if (!enabled)
                op = Special::enable;
            const auto tx_before = state.tx_frames;
            sweep(op);
            if (op == Special::save_zero) {
                save_zero = false;
                if (state.tx_frames - tx_before == state.motors.size())
                    ++state.zero_sweeps;
            }
            if (op == Special::enable)
                enabled = state.connected;
            else if (op == Special::disable || op == Special::clear_error)
                enabled = false;
            if (stop) {
                bus->close();
                state.connected = false;
                state.available = false;
                state.mode = ControllerMode::disabled;
                for (auto &m : state.motors)
                    m.online = false;
                publish();
                break;
            }
            publish();
            next += period;
            auto finished = Clock::now();
            if (next < finished)
                next += period * ((finished - next) / period + 1);
            std::unique_lock lock(mutex);
            wake.wait_until(lock, next, [this] { return stopping; });
        }
    }
};
ControllerService::ControllerService(Config c, std::filesystem::path p, std::shared_ptr<CanBus> b)
    : impl_(std::make_unique<Impl>(std::move(c), std::move(p), std::move(b))) {}
ControllerService::~ControllerService() { stop(); }
void ControllerService::stop() {
    auto &x = *impl_;
    std::lock_guard join(x.join_mutex);
    {
        std::lock_guard lock(x.mutex);
        x.stopping = true;
    }
    x.wake.notify_one();
    if (x.worker.joinable())
        x.worker.join();
}
ControllerSnapshot ControllerService::snapshot() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->published;
}
void ControllerService::set_mode(ControllerMode m) {
    std::lock_guard lock(impl_->mutex);
    impl_->requested = m;
}
void ControllerService::toggle_mode() {
    std::lock_guard lock(impl_->mutex);
    auto &m = impl_->requested;
    m = m == ControllerMode::disabled ? ControllerMode::gravity_comp : ControllerMode::disabled;
}
void ControllerService::set_gravity_scale(double v) {
    std::lock_guard lock(impl_->mutex);
    impl_->config.gravity_scale = v;
}
void ControllerService::adjust_gravity_scale(double v) {
    std::lock_guard lock(impl_->mutex);
    impl_->config.gravity_scale = std::clamp(impl_->config.gravity_scale + v, 0.0, 1.5);
}
void ControllerService::clear_errors() {
    std::lock_guard lock(impl_->mutex);
    impl_->want_clear = true;
}
void ControllerService::reconnect() {
    std::lock_guard lock(impl_->mutex);
    impl_->want_open = true;
}
void ControllerService::save_motor_zero() {
    std::lock_guard lock(impl_->mutex);
    impl_->want_save_zero = true;
}
} // namespace zenith::controller
