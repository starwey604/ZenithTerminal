#include <charconv>
#include <cmath>
#include <csignal>
#include <iomanip>
#include <iostream>
#include <thread>
#include <zenith/controller/service.hpp>

namespace {
volatile std::sig_atomic_t interrupted{};
void interrupt(int) { interrupted = 1; }
template <class T> T number(std::string_view s) {
    T n{};
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (ec != std::errc{} || p != s.data() + s.size() || !std::isfinite(n))
        throw std::runtime_error("invalid number: " + std::string(s));
    return n;
}
} // namespace
int main(int argc, char **argv) try {
    using namespace zenith::controller;
    using namespace std::chrono_literals;
    std::filesystem::path path;
    std::optional<std::string> iface;
    std::optional<int> rate, cpu;
    std::optional<double> scale, duration;
    bool clear = false, zero = false;
    ControllerMode mode{};
    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        auto value = [&]() -> std::string_view {
            if (++i == argc)
                throw std::runtime_error("missing value for " + std::string(arg));
            return argv[i];
        };
        if (arg == "--help") {
            std::cout
                << "Usage: zenith_ctrl_cli [--iface mock|can0|NAME] [--config PATH] [--rate HZ]\n"
                << "       [--cpu CORE] [--scale VALUE] [--mode disabled|gravity] [--duration SEC]\n"
                << "       [--clear-errors] [--save-zero] [--help]\n"
                << "--save-zero sends Damiao hardware save-zero (0xFE) to all 6 motors.\n"
                << "Motor flash is the only zero reference; no software offsets.\n"
                << "SocketCAN: configure the interface for 1000000 bit/s before use.\n";
            return 0;
        }
        if (arg == "--iface")
            iface = value();
        else if (arg == "--config")
            path = value();
        else if (arg == "--rate")
            rate = number<int>(value());
        else if (arg == "--cpu")
            cpu = number<int>(value());
        else if (arg == "--scale")
            scale = number<double>(value());
        else if (arg == "--duration") {
            duration = number<double>(value());
            if (*duration < 0)
                throw std::runtime_error("negative duration");
        } else if (arg == "--mode") {
            auto v = value();
            if (v == "gravity")
                mode = ControllerMode::gravity_comp;
            else if (v != "disabled")
                throw std::runtime_error("mode must be disabled or gravity");
        } else if (arg == "--clear-errors")
            clear = true;
        else if (arg == "--save-zero")
            zero = true;
        else
            throw std::runtime_error("unknown option " + std::string(arg));
    }
    auto cfg = load_config(path);
    if (path.empty())
        path = resolve_default_config_path();
    if (iface)
        cfg.interface_name = *iface;
    if (rate)
        cfg.rate_hz = *rate;
    if (cpu)
        cfg.cpu_core = *cpu;
    if (scale)
        cfg.gravity_scale = *scale;
    std::signal(SIGINT, interrupt);
    std::signal(SIGTERM, interrupt);
    ControllerService s(cfg, path);
    if (clear)
        s.clear_errors();
    s.set_mode(mode);
    auto start = Clock::now(), report = start;
    const auto zero_deadline = start + 5s;
    std::optional<std::uint64_t> zero_before;
    do {
        auto state = s.snapshot();
        if (zero && state.revision && state.mode == mode && !zero_before) {
            zero_before = state.zero_sweeps;
            s.save_motor_zero();
        }
        if (zero && zero_before && state.zero_sweeps > *zero_before) {
            zero = false;
            std::cout << "Motor hardware zero (0xFE) sent\n";
        }
        if (zero && Clock::now() >= zero_deadline)
            throw std::runtime_error("timed out waiting for the six-motor 0xFE sweep");
        if (state.revision && Clock::now() >= report) {
            std::cout << state.interface_name << " "
                      << (state.mode == ControllerMode::disabled ? "disabled" : "gravity")
                      << " scale=" << state.gravity_scale << " tx=" << state.tx_frames
                      << " rx=" << state.rx_frames << " timeouts=" << state.rx_timeouts
                      << " hz=" << std::fixed << std::setprecision(1) << state.actual_hz
                      << " tool(mm)=(" << state.tool_m[0] * 1000 << ", " << state.tool_m[1] * 1000
                      << ", " << state.tool_m[2] * 1000 << ")" << std::defaultfloat << std::setprecision(6)
                      << " warnings=" << state.warnings.size();
            if (!state.warnings.empty())
                std::cout << " first=" << std::quoted(state.warnings.front());
            std::cout << '\n';
            report = Clock::now() + 1s;
        }
        std::this_thread::sleep_for(5ms);
    } while (!interrupted &&
             (zero || !duration || std::chrono::duration<double>(Clock::now() - start).count() < *duration));
    s.stop();
    auto final = s.snapshot();
    std::cout << "Stopped: tx=" << final.tx_frames << " rx=" << final.rx_frames
              << " timeouts=" << final.rx_timeouts << '\n';
    if (zero)
        throw std::runtime_error("interrupted before the six-motor 0xFE sweep completed");
    return 0;
} catch (const std::exception &e) {
    std::cerr << "zenith_ctrl_cli: " << e.what() << '\n';
    return 1;
}
