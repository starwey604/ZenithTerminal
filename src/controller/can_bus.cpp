#include <algorithm>
#include <cerrno>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <poll.h>
#include <sys/socket.h>
#include <system_error>
#include <thread>
#include <unistd.h>
#include <zenith/controller/can_bus.hpp>
namespace zenith::controller {
namespace {
[[noreturn]] void fail(const char *op) { throw std::system_error(errno, std::generic_category(), op); }
} // namespace
void SocketCanBus::open(const std::string &name) {
    close();
    auto index = if_nametoindex(name.c_str());
    if (!index)
        fail("CAN interface");
    fd_ = socket(AF_CAN, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, CAN_RAW);
    if (fd_ < 0)
        fail("CAN socket");
    sockaddr_can addr{};
    addr.can_family = AF_CAN;
    addr.can_ifindex = index;
    if (bind(fd_, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0) {
        int e = errno;
        close();
        throw std::system_error(e, std::generic_category(), "CAN bind");
    }
}
void SocketCanBus::close() noexcept {
    if (fd_ >= 0)
        ::close(fd_);
    fd_ = -1;
}
void SocketCanBus::send(const Frame &f) {
    can_frame wire{};
    wire.can_id = f.id;
    wire.can_dlc = 8;
    std::copy(f.data.begin(), f.data.end(), wire.data);
    if (write(fd_, &wire, sizeof(wire)) != sizeof(wire))
        fail("CAN send");
}
std::optional<Frame> SocketCanBus::receive(Clock::time_point deadline) {
    for (;;) {
        auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - Clock::now()).count();
        if (ns <= 0)
            return {};
        timespec wait{static_cast<time_t>(ns / 1000000000), static_cast<long>(ns % 1000000000)};
        pollfd p{fd_, POLLIN, 0};
        int n = ppoll(&p, 1, &wait, nullptr);
        if (n == 0)
            return {};
        if (n < 0) {
            if (errno == EINTR)
                continue;
            fail("CAN poll");
        }
        if (!(p.revents & POLLIN))
            throw std::runtime_error("CAN poll: link unavailable");
        can_frame w{};
        auto bytes = read(fd_, &w, sizeof(w));
        if (bytes < 0) {
            if (errno == EAGAIN || errno == EINTR)
                continue;
            fail("CAN read");
        }
        if (bytes != sizeof(w) || w.can_dlc != 8 || (w.can_id & ~CAN_SFF_MASK))
            continue;
        Frame f{static_cast<int>(w.can_id), {}};
        std::copy_n(w.data, 8, f.data.begin());
        return f;
    }
}
MockMotorBus::MockMotorBus(const Config &c) : config_(c) {}
void MockMotorBus::open(const std::string &) {
    std::lock_guard lock(mutex_);
    open_ = true;
    replies_.clear();
}
void MockMotorBus::close() noexcept {
    std::lock_guard lock(mutex_);
    open_ = false;
}
MockMotorBus::Motor &MockMotorBus::motor_by_id(int id) {
    auto it = std::ranges::find(config_.motors, id, &MotorConfig::id);
    if (it == config_.motors.end())
        throw std::out_of_range("unknown mock motor id");
    return motors_[it - config_.motors.begin()];
}
void MockMotorBus::set_online(int id, bool v) {
    std::lock_guard lock(mutex_);
    motor_by_id(id).online = v;
}
void MockMotorBus::set_error(int id, int v) {
    std::lock_guard lock(mutex_);
    motor_by_id(id).error = v;
}
void MockMotorBus::set_position(int id, double v) {
    std::lock_guard lock(mutex_);
    motor_by_id(id).raw = v;
}
std::deque<Frame> MockMotorBus::recent_commands() const {
    std::lock_guard lock(mutex_);
    return history_;
}
void MockMotorBus::send(const Frame &f) {
    using namespace damiao;
    std::lock_guard lock(mutex_);
    if (!open_)
        throw std::runtime_error("mock CAN closed");
    if (history_.size() == 512)
        history_.pop_front();
    history_.push_back(f);
    auto it = std::ranges::find(config_.motors, f.id, &MotorConfig::tx_id);
    if (it == config_.motors.end())
        return; // No motor on the bus listens to this address.
    auto &m = motors_[it - config_.motors.begin()];
    if (!m.online)
        return;
    if (f.data == special(Special::enable))
        m.enabled = true;
    else if (f.data == special(Special::disable) || f.data == special(Special::clear_error)) {
        m.enabled = false;
        m.tau = 0;
        if (f.data == special(Special::clear_error))
            m.error = 0;
    } else if (f.data == special(Special::save_zero)) {
        if (!m.enabled)
            m.raw = 0;
    } else if (m.enabled)
        m.tau = unpack(f.data, config_.limits).tau;
    replies_.push_back(
        {it->rx_id,
         pack_feedback({it->id, m.error ? m.error : int(m.enabled), m.raw, 0, m.tau, 25, 26},
                       config_.limits)});
}
std::optional<Frame> MockMotorBus::receive(Clock::time_point deadline) {
    {
        std::lock_guard lock(mutex_);
        if (!replies_.empty()) {
            auto f = replies_.front();
            replies_.pop_front();
            return f;
        }
    }
    std::this_thread::sleep_until(deadline);
    return {};
}
} // namespace zenith::controller
