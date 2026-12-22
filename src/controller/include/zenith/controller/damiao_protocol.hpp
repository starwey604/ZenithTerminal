#pragma once
#include <array>
#include <cstdint>
#include <string_view>
namespace zenith::controller::damiao {
using Bytes = std::array<std::uint8_t, 8>;
struct Limits {
    double p_max{12.5}, v_max{30}, t_max{10};
};
struct Command {
    double p{}, v{}, kp{}, kd{}, tau{};
};
enum class Special : std::uint8_t {
    enable = 0xfc,
    disable = 0xfd,
    save_zero = 0xfe,
    clear_error = 0xfb
};
struct Feedback {
    int id{}, status{};
    double p{}, v{}, tau{};
    int mos{}, rotor{};
};
Bytes special(Special);
Bytes pack(Command, Limits = {});
Command unpack(const Bytes &, Limits = {});
Bytes pack_feedback(Feedback, Limits = {});
Feedback unpack_feedback(const Bytes &, Limits = {});
std::string_view status_name(int code);
} // namespace zenith::controller::damiao
