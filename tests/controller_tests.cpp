#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <thread>
#include <zenith/controller/service.hpp>

using namespace zenith::controller;
using namespace std::chrono_literals;
namespace {
void check(bool b, const char *why) {
    if (!b)
        throw std::runtime_error(why);
}
bool near(double x, double y, double eps) { return std::abs(x - y) < eps; }
void model_test() {
    check(near(KinematicsModel::evaluate({}).platform_m[2], 0.30947, 1e-5), "home branch");
    for (Axes q : {Axes{}, Axes{.1, -.05, .12, -.4, .6, .3}, Axes{-.2, .15, .04, .9, -.5, .7}}) {
        auto m = KinematicsModel::evaluate(q);
        check(m.ok, "valid model pose");
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) {
                double dot = 0;
                for (int k = 0; k < 3; k++)
                    dot += m.rotation_col_major[3 * i + k] * m.rotation_col_major[3 * j + k];
                check(near(dot, i == j, 1e-9), "rotation orthonormal");
            }
        for (int i = 0; i < 6; i++) {
            auto plus = q, minus = q;
            plus[i] += 1e-6;
            minus[i] -= 1e-6;
            double grad = (KinematicsModel::evaluate(plus).potential_energy_j -
                           KinematicsModel::evaluate(minus).potential_energy_j) /
                          2e-6;
            check(near(grad, m.tau[i], 1e-5), "potential gradient");
        }
    }
    auto e = rpy_deg({0, 1, 0, -1, 0, 0, 0, 0, 1});
    check(near(e[0], 0, 1e-10) && near(e[1], 0, 1e-10) && near(e[2], 90, 1e-10), "ZYX degrees");
}
void protocol_test() {
    using namespace damiao;
    for (auto [cmd, op] : {std::pair{Special::enable, 0xfc},
                           {Special::disable, 0xfd},
                           {Special::save_zero, 0xfe},
                           {Special::clear_error, 0xfb}}) {
        auto b = special(cmd);
        check(std::all_of(b.begin(), b.end() - 1, [](auto v) { return v == 255; }) && b[7] == op,
              "special bytes");
    }
    auto v = unpack(pack({2., -10., 200., 2., 3.}));
    check(near(v.p, 2, .0002) && near(v.v, -10, .008) && near(v.kp, 200, .062) && near(v.kd, 2, .0007) &&
              near(v.tau, 3, .0025),
          "MIT roundtrip");
    auto f = unpack_feedback({0xb2, 0xff, 0xff, 0, 0x0f, 0xff, 41, 53});
    check(f.id == 2 && f.status == 11 && f.p == 12.5 && f.v == -30 && f.tau == 10 && f.mos == 41 &&
              f.rotor == 53,
          "feedback layout");
}
template <class F> ControllerSnapshot until(ControllerService &svc, F predicate) {
    auto deadline = Clock::now() + 2s;
    do {
        auto s = svc.snapshot();
        if (predicate(s))
            return s;
        std::this_thread::sleep_for(1ms);
    } while (Clock::now() < deadline);
    throw std::runtime_error("timed out waiting for controller state");
}
bool warning(const ControllerSnapshot &s, std::string_view text) {
    return std::any_of(s.warnings.begin(), s.warnings.end(),
                       [&](auto &w) { return w.find(text) != std::string::npos; });
}
// Motor 1 misses its slot but replies just before motor 2. A second write
// before receive() drains the expected slot is an observable protocol error.
class LateReplyBus final : public CanBus {
  public:
    std::atomic_bool cable{}, burst{};
    void open(const std::string &) override {
        if (!cable)
            throw std::runtime_error("test cable unplugged");
    }
    void close() noexcept override {
        replies.clear();
        pending = false;
    }
    void send(const Frame &frame) override {
        if (pending)
            burst = true;
        pending = true;
        auto reply = [&](int id) {
            replies.push_back({0x10 + id, damiao::pack_feedback({id, 0, 0.1 * id, 0, 0, 25, 26})});
        };
        if (frame.id == 2)
            reply(1);
        if (frame.id != 1)
            reply(frame.id);
    }
    std::optional<Frame> receive(Clock::time_point deadline) override {
        if (replies.empty()) {
            std::this_thread::sleep_until(deadline);
            pending = false;
            return {};
        }
        auto f = replies.front();
        replies.pop_front();
        pending = !replies.empty();
        return f;
    }

  private:
    bool pending{};
    std::deque<Frame> replies;
};
void late_reply_test() {
    Config c = default_config();
    c.rt_priority = 0;
    auto b = std::make_shared<LateReplyBus>();
    ControllerService svc(c, {}, b);
    until(svc, [](auto &s) { return !s.connected && warning(s, "CAN disconnected"); });
    svc.toggle_mode();
    until(svc, [](auto &s) { return !s.connected && s.mode == ControllerMode::gravity_comp; });
    b->cable = true;
    svc.reconnect();
    auto s = until(svc, [](auto &s) { return s.connected && s.rx_timeouts > 0 && s.rx_frames >= 6; });
    check(s.motors[0].online && near(s.motors[0].raw_position_rad, .1, .0002),
          "late reply ingested in next slot");
    svc.stop();
    check(!b->burst, "staggered send/receive including shutdown");
}
void remapping_test(const std::filesystem::path &path) {
    auto cfg = default_config();
    cfg.watchdog_ms = 125;
    for (int i = 0; i < 6; ++i)
        cfg.motors[i] = {15 - i, 5 - i, 0x7ff - i, i, -1};
    validate(cfg);
    check(!std::filesystem::exists(path.parent_path()), "new config directory");
    save_config(path, cfg);
    auto loaded = load_config(path);
    check(loaded.watchdog_ms == cfg.watchdog_ms, "watchdog roundtrip");
    MockMotorBus bus(loaded);
    bus.open("mock");
    for (int i = 0; i < 6; ++i) {
        const auto &m = cfg.motors[i], &r = loaded.motors[i];
        check(m.id == r.id && m.tx_id == r.tx_id && m.rx_id == r.rx_id &&
              m.joint_index == r.joint_index && m.sign == r.sign,
              "remapped config roundtrip");
        bus.set_position(m.id, i + .25);
        bus.send({m.tx_id, damiao::special(damiao::Special::disable)});
        auto reply = bus.receive(Clock::now() + 1ms);
        check(reply && reply->id == m.rx_id, "remapped feedback address");
        auto feedback = damiao::unpack_feedback(reply->data);
        check(feedback.id == m.id && near(feedback.p, i + .25, .0002), "remapped feedback identity");
    }
    for (auto field : {&MotorConfig::id, &MotorConfig::joint_index, &MotorConfig::tx_id, &MotorConfig::rx_id}) {
        auto duplicate = cfg;
        duplicate.motors[1].*field = duplicate.motors[0].*field;
        try { validate(duplicate); }
        catch (const std::runtime_error &) { continue; }
        throw std::runtime_error("duplicate motor mapping accepted");
    }
}
void hardware_zero_test(ControllerMode mode) {
    using namespace damiao;
    Config c = default_config();
    c.rt_priority = 0;
    c.motors[1].sign = -1;
    auto bus = std::make_shared<MockMotorBus>(c);
    for (const auto &m : c.motors)
        bus->set_position(m.id, .1 * m.id);
    ControllerService svc(c, {}, bus);
    svc.set_mode(mode);
    const bool gravity = mode == ControllerMode::gravity_comp;
    auto before = until(svc, [&](auto &s) {
        return s.rx_frames >= 6 && s.mode == mode && (!gravity || s.motors[0].command_tau_nm != 0);
    });
    for (const auto &m : before.motors)
        check(near(m.raw_position_rad, .1 * m.id, .0002), "nonzero starting position");

    svc.save_motor_zero();
    auto saved = until(svc, [&](auto &s) {
        check(s.mode == mode, "zero request changed the selected mode");
        return s.zero_sweeps > before.zero_sweeps;
    });
    // Include the subsequent disabled sweep, or enable and first MIT sweep.
    auto resumed = until(svc, [&](auto &s) {
        check(s.mode == mode, "zero recovery changed the selected mode");
        return s.revision >= saved.revision + (gravity ? 2 : 1);
    });
    check(resumed.zero_sweeps == before.zero_sweeps + 1, "one completed zero sweep");
    Axes q{};
    for (int i = 0; i < 6; ++i) {
        const auto &m = resumed.motors[i];
        // The 16-bit signed position range encodes zero within half a wire step.
        check(m.online && near(m.raw_position_rad, 0, .0002) &&
              m.joint_rad == c.motors[i].sign * m.raw_position_rad, "hardware-zero feedback");
        q[m.joint_index] = m.joint_rad;
    }
    const auto tau = KinematicsModel::evaluate(q, c.gravity).tau;
    const auto frames = bus->recent_commands();
    const auto fe = std::find_if(frames.begin(), frames.end(), [](auto &f) {
        return f.data == special(Special::save_zero);
    });
    check(fe - frames.begin() >= 6 && frames.end() - fe >= (gravity ? 18 : 12), "missing zero sequence");
    for (int i = 0; i < 6; ++i) {
        auto frame_is = [&](int offset, const Bytes &data) {
            const auto &f = fe[offset + i];
            return f.id == c.motors[i].tx_id && f.data == data;
        };
        check(frame_is(-6, special(Special::disable)), "disable sweep before saving");
        check(frame_is(0, special(Special::save_zero)), "all six receive 0xFE");
        check(frame_is(6, special(gravity ? Special::enable : Special::disable)), "restore mode after save");
        if (gravity) {
            const auto &m = c.motors[i];
            check(frame_is(12, pack({0, 0, 0, 0, c.gravity_scale * m.sign * tau[m.joint_index]}, c.limits)),
                  "first MIT sweep uses zeroed pose and zero kp/kd");
        }
    }
}
void service_test(const std::filesystem::path &path) {
    using namespace damiao;
    Config c = default_config();
    check(c.rate_hz == 200 && c.rt_priority == 60 && c.gravity_scale == .2 &&
              c.inter_motor_wait_us == 650 && c.watchdog_ms == 80,
          "bringup defaults");
    constexpr std::array order{0, 2, 1, 3, 4, 5};
    for (int i = 0; i < 6; i++) {
        auto m = c.motors[i];
        check(m.id == 1 + i && m.joint_index == order[i] && m.rx_id == 0x11 + i && m.tx_id == 1 + i,
              "motor wiring");
    }
    c.rt_priority = 0;
    c.interface_name = "mock";
    c.motors[1].sign = -1;
    save_config(path, c);
    c = load_config(path);
    check(c.rt_priority == 0 && c.motors[1].sign == -1, "config roundtrip");
    auto b = std::make_shared<MockMotorBus>(c);
    for (int i = 0; i < 6; i++)
        b->set_position(i + 1, .05 * (i + 1));
    ControllerService svc(c, path, b);
    auto s = until(svc, [](auto &s) { return s.rx_frames >= 6; });
    check(s.mode == ControllerMode::disabled, "boots disabled");
    for (auto &f : b->recent_commands())
        check(f.data == special(Special::disable), "boot wire disable");
    Axes q{};
    for (int i = 0; i < 6; ++i) {
        double expect = c.motors[i].sign * s.motors[i].raw_position_rad;
        check(s.motors[i].joint_rad == expect, "joint angle is signed motor feedback");
        q[order[i]] = expect;
    }
    auto tau = KinematicsModel::evaluate(q, c.gravity).tau;
    svc.toggle_mode();
    s = until(svc, [](auto &s) { return s.motors[0].command_tau_nm != 0; });
    std::array<bool, 6> enabled{}, driven{};
    for (auto &f : b->recent_commands()) {
        auto i = f.id - 1;
        if (f.data == special(Special::disable))
            continue;
        if (f.data == special(Special::enable)) {
            enabled[i] = true;
            continue;
        }
        auto cmd = unpack(f.data);
        double expected = c.gravity_scale * c.motors[i].sign * tau[order[i]];
        check(enabled[i] && near(cmd.v, 0, .008) && near(cmd.p, 0, .0002) && cmd.kp == 0 &&
                  cmd.kd == 0 && near(cmd.tau, expected, .0025),
              "feedforward wire law");
        check(near(s.motors[i].command_tau_nm, expected, 1e-12), "unquantized command");
        driven[i] = true;
    }
    check(std::all_of(driven.begin(), driven.end(), [](bool v) { return v; }), "all six driven");
    b->set_error(1, 11);
    b->set_online(3, false);
    s = until(svc, [](auto &s) {
        return warning(s, "MOS overtemperature") && warning(s, "motor 3: feedback timeout");
    });
    check(s.motors[2].online && s.rx_timeouts > 0 && !warning(s, "motor 3: offline"),
          "missed slot warns without flickering offline");
    s = until(svc, [](auto &s) { return warning(s, "motor 3: offline"); });
    check(s.motors[2].age_ms > c.watchdog_ms, "feedback watchdog expired");
    check(!s.motors[2].online && s.mode == ControllerMode::gravity_comp, "warnings preserve mode");
    svc.save_motor_zero();
    until(svc, [](auto &s) {
        return s.zero_sweeps == 1 && warning(s, "motor 3: offline") && s.mode == ControllerMode::gravity_comp;
    });
    svc.toggle_mode();
    until(svc, [](auto &s) { return s.mode == ControllerMode::disabled; });
    svc.toggle_mode();
    until(svc, [](auto &s) {
        return s.mode == ControllerMode::gravity_comp && s.motors[0].command_tau_nm != 0;
    });
    b->set_online(3, true);
    svc.clear_errors();
    s = until(svc, [](auto &s) {
        return s.motors[0].error_code == 1 && s.motors[2].online && s.motors[0].command_tau_nm != 0;
    });
    check(s.mode == ControllerMode::gravity_comp, "clear preserves gravity mode");
    auto history = b->recent_commands();
    for (int id = 1; id <= 6; id++) {
        auto it = std::find_if(history.begin(), history.end(), [&](auto &f) {
            return f.id == id && f.data == special(Special::clear_error);
        });
        check(it != history.end(), "clear all six");
        auto next_for_motor = [&] {
            it = std::find_if(std::next(it), history.end(), [&](auto &f) { return f.id == id; });
            check(it != history.end(), "missing command after clear");
            return it->data;
        };
        check(next_for_motor() == special(Special::enable), "enable immediately after clear");
        check(next_for_motor() == pack({0, 0, 0, 0, s.motors[id - 1].command_tau_nm}),
              "feedforward resumes after re-enable");
    }
    svc.set_gravity_scale(std::numeric_limits<double>::infinity());
    until(svc, [](auto &s) {
        return warning(s, "non-finite torque") && s.mode == ControllerMode::gravity_comp &&
               s.motors[0].command_tau_nm == 0;
    });
    svc.stop();
    history = b->recent_commands();
    auto it = history.end() - 6;
    for (int id = 1; id <= 6; id++, it++)
        check(it->id == id && it->data == special(Special::disable), "shutdown sweep");
}
} // namespace
int main() try {
    char dir[] = "/tmp/zenith-controller-XXXXXX";
    check(mkdtemp(dir), "temporary directory");
    unsetenv("ZT_CONTROLLER_IFACE");
    model_test();
    protocol_test();
    late_reply_test();
    hardware_zero_test(ControllerMode::disabled);
    hardware_zero_test(ControllerMode::gravity_comp);
    remapping_test(std::filesystem::path(dir) / "new" / "bench" / "controller.json");
    service_test(std::filesystem::path(dir) / "controller.json");
    std::filesystem::remove_all(dir);
    std::cout << "controller-unit PASS\n";
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
