#pragma once
#include <SDL3/SDL_events.h>
#include <mqtt/async_client.h>
#include <zenith/infantry_hud.hpp>
#include <zenith/preview.hpp>

namespace zenith {
// Interactive local rig. Both drawing and hit-testing use a live-stage fixture, without the 30s timeout.
inline constexpr auto sim_hud_time = core::InfantryPractice::Time{} + std::chrono::seconds(14);
class SimPilot {
  public:
    SimPilot(Preview& window, ui::InfantryHud& hud, core::InfantryPractice& round, int width, int height);
    ~SimPilot();
    bool handle(const SDL_Event&); // false: close client
    void flush();
    ui::PilotView view() const;

  private:
    Preview& window_;
    ui::InfantryHud& hud_;
    core::InfantryPractice& round_;
    float sx_, sy_;
    mqtt::async_client mqtt_{"tcp://127.0.0.1:3333", "3"};
    mqtt::token_ptr connecting_;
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
