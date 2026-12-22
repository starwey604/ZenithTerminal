#pragma once
#include <chrono>
#include <deque>
#include <mutex>
#include <optional>
#include <zenith/controller/config.hpp>

namespace zenith::controller {
using Clock = std::chrono::steady_clock;
struct Frame {
    int id;
    damiao::Bytes data;
};
class CanBus {
  public:
    virtual ~CanBus() = default;
    virtual void open(const std::string &name) = 0;
    virtual void close() noexcept = 0;
    virtual void send(const Frame &) = 0;
    // Absolute deadline; nullopt means timeout. Transport failures throw.
    virtual std::optional<Frame> receive(Clock::time_point deadline) = 0;
};
class SocketCanBus final : public CanBus {
  public:
    ~SocketCanBus() override { close(); }
    SocketCanBus() = default;
    SocketCanBus(const SocketCanBus &) = delete;
    SocketCanBus &operator=(const SocketCanBus &) = delete;
    void open(const std::string &) override;
    void close() noexcept override;
    void send(const Frame &) override;
    std::optional<Frame> receive(Clock::time_point) override;

  private:
    int fd_{-1};
};
class MockMotorBus final : public CanBus {
  public:
    explicit MockMotorBus(const Config &);
    void open(const std::string &) override;
    void close() noexcept override;
    void send(const Frame &) override;
    std::optional<Frame> receive(Clock::time_point) override;
    void set_online(int motor_id, bool);
    void set_error(int motor_id, int code);
    void set_position(int motor_id, double raw_rad);
    std::deque<Frame> recent_commands() const;

  private:
    struct Motor {
        bool online{true}, enabled{};
        int error{};
        double raw{}, tau{};
    };
    Motor &motor_by_id(int id);
    Config config_;
    mutable std::mutex mutex_;
    bool open_{};
    std::array<Motor, 6> motors_;
    std::deque<Frame> replies_, history_;
};
} // namespace zenith::controller
