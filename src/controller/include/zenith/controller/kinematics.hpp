#pragma once
#include <array>

namespace zenith::controller {
using Vec3 = std::array<double, 3>;
using Axes = std::array<double, 6>;
using Rotation = std::array<double, 9>;
inline constexpr Vec3 level_gravity{-8.49280802602, 4.903325, 0.0};
struct ModelResult {
    bool ok{};
    Vec3 platform_m{}, tool_m{}, margins{};
    Rotation rotation_col_major{};
    Axes tau{};
    double potential_energy_j{};
};
struct KinematicsModel {
    static ModelResult evaluate(const Axes &q, const Vec3 &gravity = level_gravity);
};
Vec3 rpy_deg(const Rotation &rotation_col_major);
} // namespace zenith::controller
