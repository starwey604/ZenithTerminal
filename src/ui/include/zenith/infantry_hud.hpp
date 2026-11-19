#pragma once

#include <zenith/infantry.hpp>

namespace zenith::ui {
enum class PilotView { practice, offline, pointer, driving, panel, awaiting_yard };
struct MatchCommand {
    enum Kind { none, select, exchange } kind{none};
    int chassis{}, shooter{}, quantity{};
};
class InfantryHud {
public:
    enum class Output { desktop, board, yard };
    explicit InfantryHud(Output output = Output::desktop) : output_(output) {}
    // Pointer positions are in the shared 1280 × 720 input canvas coordinates.
    void move(float x, float y);
    void leave();
    bool over_video() const;
    void mouse(bool down, core::InfantryPractice& round, core::InfantryPractice::Time now);
    void mouse_panel(bool down, core::Stage stage);
    using Time = std::chrono::steady_clock::time_point;
    MatchCommand match_mouse(bool down, const core::InfantrySnapshot& state, Time now);
    void observe(const core::InfantrySnapshot& state, Time now);
    unsigned revision() const { return revision_; }
    void toggle_supply() { supply_ = !supply_; pressed_ = Target::none; }
    void tab(bool down) { tab_ = down; }
    void cancel();
    bool escape(core::Stage stage); // True when a visible menu was closed.
    bool stats_visible(core::Stage stage) const;
    bool supply_visible(core::Stage stage) const;

    void draw(void* pixels, int width, int height, int pitch, const core::InfantrySnapshot& state,
              bool video_frozen, PilotView pilot = PilotView::practice, bool waiting_video = false) const;

private:
    Output output_;
    enum class Target { none, health, power, cooling, burst, start, supply, close_supply, lot10, lot30, lot50, buy };
    enum class Feedback { idle, pending, applied, different, updated, unconfirmed, interrupted };
    Feedback feedback_{};
    int draft_chassis_{}, draft_shooter_{}, quantity_{10}, previous_gold_{}, previous_ammo_{};
    core::Stage stage_{core::Stage::unknown};
    int round_{-1};
    Time requested_{};
    unsigned revision_{};
    bool can_submit(const core::InfantrySnapshot&) const;
    Target hit(core::Stage stage) const;
    float x_ = -1, y_ = -1;
    Target pressed_{Target::none};
    bool tab_ = false, supply_ = false;
};
} // namespace zenith::ui
