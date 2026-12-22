#include <algorithm>
#include <cmath>
#include <zenith/controller/damiao_protocol.hpp>
namespace zenith::controller::damiao {
namespace {
int encode(double value, double lo, double hi, int max) {
    return std::lround((std::clamp(value, lo, hi) - lo) / (hi - lo) * max);
}
double decode(int raw, double lo, double hi, int max) { return lo + raw * (hi - lo) / max; }
using B = std::uint8_t;
} // namespace
Bytes special(Special s) { return {255, 255, 255, 255, 255, 255, 255, B(s)}; }
Bytes pack(Command c, Limits l) {
    int p = encode(c.p, -l.p_max, l.p_max, 65535), v = encode(c.v, -l.v_max, l.v_max, 4095),
        k = encode(c.kp, 0, 500, 4095), d = encode(c.kd, 0, 5, 4095),
        t = encode(c.tau, -l.t_max, l.t_max, 4095);
    return {B(p >> 8), B(p), B(v >> 4), B(v << 4 | k >> 8), B(k), B(d >> 4), B(d << 4 | t >> 8), B(t)};
}
Command unpack(const Bytes &b, Limits l) {
    return {decode(b[0] << 8 | b[1], -l.p_max, l.p_max, 65535),
            decode(b[2] << 4 | b[3] >> 4, -l.v_max, l.v_max, 4095),
            decode((b[3] & 15) << 8 | b[4], 0, 500, 4095), decode(b[5] << 4 | b[6] >> 4, 0, 5, 4095),
            decode((b[6] & 15) << 8 | b[7], -l.t_max, l.t_max, 4095)};
}
Bytes pack_feedback(Feedback f, Limits l) {
    auto c = pack({f.p, f.v, 0, 0, f.tau}, l);
    return {B(f.status << 4 | f.id), c[0], c[1],     c[2],
            B(c[3] | (c[6] & 15)),   c[7], B(f.mos), B(f.rotor)};
}
Feedback unpack_feedback(const Bytes &b, Limits l) {
    auto c = unpack({b[1], b[2], b[3], B(b[4] & 240), 0, 0, B(b[4] & 15), b[5]}, l);
    return {b[0] & 15, b[0] >> 4, c.p, c.v, c.tau, b[6], b[7]};
}
std::string_view status_name(int c) {
    switch (c) {
    case 0:
        return "disabled";
    case 1:
        return "enabled";
    case 8:
        return "overvoltage";
    case 9:
        return "undervoltage";
    case 10:
        return "overcurrent";
    case 11:
        return "MOS overtemperature";
    case 12:
        return "rotor overtemperature";
    case 13:
        return "communication loss";
    case 14:
        return "overload";
    default:
        return "unknown status";
    }
}
} // namespace zenith::controller::damiao
