#include "kinematics/controller.h"
#include <cmath>
#include <numbers>
#include <zenith/controller/kinematics.hpp>

namespace zenith::controller {
ModelResult KinematicsModel::evaluate(const Axes &q, const Vec3 &gravity) {
    ModelResult r;
    const double *in[]{q.data(), gravity.data()};
    double valid{};
    double *out[]{&valid,       r.platform_m.data(),   r.tool_m.data(), r.rotation_col_major.data(),
                  r.tau.data(), &r.potential_energy_j, r.margins.data()};
    r.ok = controller_eval(in, out, nullptr, nullptr, 0) == 0 && valid == 1;
    return r;
}
Vec3 rpy_deg(const Rotation &r) {
    constexpr double deg = 180 / std::numbers::pi;
    const double c = std::hypot(r[0], r[1]);
    // ZYX at gimbal lock: choose roll zero.
    return {c > 1e-12 ? deg * std::atan2(r[5], r[8]) : 0, deg * std::atan2(-r[2], c),
            deg * (c > 1e-12 ? std::atan2(r[1], r[0]) : std::atan2(-r[3], r[4]))};
}
} // namespace zenith::controller
