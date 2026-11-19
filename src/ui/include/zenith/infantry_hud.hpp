#pragma once

#include <zenith/infantry.hpp>

namespace zenith::ui {
enum class PilotView { practice, offline, pointer, driving, panel };
class InfantryHud {
public:
    // Pointer positions are in the shared 1280 × 720 input canvas coordinates.
    void move(float x, float y);
    void leave();
    bool over_video() const;
    void mouse(bool down, core::InfantryPractice& round, core::InfantryPractice::Time now);
    void mouse_panel(bool down, core::Stage stage);
    void toggle_supply() { supply_ = !supply_; pressed_ = Target::none; }
    void tab(bool down) { tab_ = down; }
    void cancel();
    bool escape(core::Stage stage); // True when a visible menu was closed.
    bool stats_visible(core::Stage stage) const;
    bool supply_visible(core::Stage stage) const;

    void draw(void* pixels, int width, int height, int pitch, const core::InfantrySnapshot& state,
              bool video_frozen, PilotView pilot = PilotView::practice, bool waiting_video = false) const;

private:
    enum class Target { none, health, power, cooling, burst, start, supply, close_supply };
    Target hit(core::Stage stage) const;
    float x_ = -1, y_ = -1;
    Target pressed_{Target::none};
    bool tab_ = false, supply_ = false;
};
} // namespace zenith::ui
