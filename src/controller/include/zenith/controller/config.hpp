#pragma once
#include <filesystem>
#include <string>
#include <zenith/controller/damiao_protocol.hpp>
#include <zenith/controller/kinematics.hpp>

namespace zenith::controller {
struct MotorConfig {
    int id{}, joint_index{}, tx_id{}, rx_id{}, sign{1};
};
struct Config {
    std::string interface_name;
    int rate_hz{200}, cpu_core{-1}, rt_priority{60}, inter_motor_wait_us{650};
    int watchdog_ms{80};
    double gravity_scale{0.2};
    Vec3 gravity{level_gravity};
    damiao::Limits limits;
    std::array<MotorConfig, 6> motors{};
};
Config default_config();
std::filesystem::path resolve_default_config_path();
// Explicit paths must exist. An empty path discovers the config or uses defaults.
Config load_config(std::filesystem::path path = {});
void save_config(const std::filesystem::path &path, const Config &);
void validate(const Config &);
} // namespace zenith::controller
