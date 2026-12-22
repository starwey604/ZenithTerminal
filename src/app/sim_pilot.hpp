#pragma once
#include <SDL3/SDL_events.h>
#include "telemetry.hpp"
#include <zenith/connection_page.hpp>
#include <mqtt/async_client.h>
#include <zenith/infantry_hud.hpp>
#include <functional>

namespace zenith {
class SimPilot {
  public:
    enum class Mode { read_only, desktop_training, yard_camera };
    SimPilot(ui::InfantryHud& hud, const ui::ConnectionSettings& config, int width, int height,
             bool focused, Mode mode, std::function<void(bool)> relative_mouse = {});
    ~SimPilot();
    bool handle(const SDL_Event&); // false: close client
    core::InfantrySnapshot flush();
    void set_video_size(int width, int height);
    ui::PilotView view() const;
    void set_external_panel(bool open);
    bool driving() const { return driving_; }

  private:
    Mode mode_;
    Telemetry::Clock::time_point yard_seen_{};
    bool camera_enabled() const;
    std::function<void(bool)> relative_mouse_;
    ui::InfantryHud& hud_;
    Telemetry telemetry_;
    core::Stage stage_{core::Stage::unknown};
    bool has_video_{}, defeated_{}, external_panel_{};
    float sx_, sy_;
    const ui::ConnectionSettings config_;
    mqtt::async_client mqtt_;
    core::InfantrySnapshot session_state(Telemetry::Clock::time_point now) const;
    bool controls_enabled() const;
    void send(const char* topic, const std::string& payload);
    mqtt::token_ptr connecting_, subscribing_;
    std::chrono::steady_clock::time_point retry_at_{};
    bool online_ = false;
    void update_connection();
    void offline();
    bool focused_, armed_ = false, driving_ = false, dirty_ = false;
    unsigned keys_ = 0;
    double dx_ = 0, dy_ = 0;
    bool left_ = false, right_ = false, middle_ = false;
    int wheel_ = 0;
    bool panel() const;
    void route();
    void publish(bool release = false);
};
} // namespace zenith
