#pragma once
#include <memory>
#include <zenith/controller/can_bus.hpp>
#include <zenith/controller_state.hpp>

namespace zenith::controller {
using core::ControllerMode;
using core::ControllerSnapshot;
class ControllerService {
  public:
    // Starts in disabled mode. Ownership of the transport stays with the worker.
    explicit ControllerService(Config, std::filesystem::path config_path = resolve_default_config_path(),
                               std::shared_ptr<CanBus> bus = {});
    ~ControllerService();
    void set_mode(ControllerMode);
    void toggle_mode();
    void set_gravity_scale(double);
    // Interactive gain steps saturate at 0% and 150%.
    void adjust_gravity_scale(double delta);
    // Request a six-motor hardware-zero sweep on the worker.
    void save_motor_zero();
    void clear_errors();
    void reconnect();
    ControllerSnapshot snapshot() const;
    void stop();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace zenith::controller
