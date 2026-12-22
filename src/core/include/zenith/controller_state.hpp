#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace zenith::core {
enum class ControllerMode { disabled, gravity_comp };
enum class ControllerBackend { mock, socketcan };

struct MotorSnapshot {
    int id{}, joint_index{}, tx_id{}, rx_id{};
    bool online{};
    int error_code{};
    double raw_position_rad{}, joint_rad{}, velocity_rad_s{}, measured_tau_nm{}, command_tau_nm{};
    int mos_temp_c{}, rotor_temp_c{};
    double age_ms{-1}; // -1 until first feedback
};

struct ControllerSnapshot {
    bool available{}, connected{};
    ControllerBackend backend{};
    std::string interface_name, config_path;
    ControllerMode mode{};
    double gravity_scale{};
    int rate_hz{};
    double actual_hz{};
    int cpu_core{-1};
    std::uint64_t tx_frames{}, rx_frames{}, rx_timeouts{};
    std::uint64_t zero_sweeps{}; // Complete six-frame 0xFE transmissions, not flash acknowledgements.
    bool kinematics_ok{};
    std::array<double, 3> platform_m{}, tool_m{}, tool_rpy_deg{}, margins{};
    std::array<double, 9> rotation_col_major{};
    double potential_energy_j{};
    std::array<MotorSnapshot, 6> motors{};
    std::vector<std::string> warnings;
    std::uint64_t revision{};
};
} // namespace zenith::core
