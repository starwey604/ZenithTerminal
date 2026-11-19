#pragma once
#include <SDL3/SDL_events.h>
#include "telemetry.hpp"
#include <mqtt/async_client.h>
#include <zenith/infantry_hud.hpp>
#include <zenith/preview.hpp>

namespace zenith {
class SimPilot {
  public:
    SimPilot(Preview& window, ui::InfantryHud& hud, int width, int height);
    ~SimPilot();
    bool handle(const SDL_Event&); // false: close client
    core::InfantrySnapshot flush();
    void set_video_size(int width, int height);
    ui::PilotView view() const;

  private:
    Preview& window_;
    ui::InfantryHud& hud_;
    Telemetry telemetry_;
    core::Stage stage_{core::Stage::unknown};
    bool has_video_{}, defeated_{};
    float sx_, sy_;
    mqtt::async_client mqtt_{"tcp://127.0.0.1:3333", "103"};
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
    void publish();
};
} // namespace zenith
