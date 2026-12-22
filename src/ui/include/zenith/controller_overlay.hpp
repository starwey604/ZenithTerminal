#pragma once
#include <zenith/controller_state.hpp>
#include <chrono>
#include <optional>

union SDL_Event;

namespace zenith::ui {
struct ControllerAction {
    enum class Kind { none, toggle_mode, adjust_scale, clear_errors, reconnect, save_motor_zero };
    Kind kind{};
    double delta{};
    bool consumed{};
};

class ControllerOverlay {
public:
    using Clock = std::chrono::steady_clock;
    // Pointer coordinates are on the shared 1280 x 720 canvas.
    ControllerAction handle(const SDL_Event&, bool editing_text, bool driving,
                            Clock::time_point now = Clock::now());
    bool panel_open() const { return open_; }
    void set_notice(std::string message);
    // Poll once per event loop; unrelated video frames do not invalidate the UI.
    bool needs_redraw(const core::ControllerSnapshot&, Clock::time_point now = Clock::now());
    void draw(void* argb, int width, int height, int pitch, const core::ControllerSnapshot&) const;

private:
    enum class Hit { none, badge, body, close, mode, minus, plus, clear, reconnect, zero };
    Hit hit(float x, float y) const;
    void toggle_panel();
    void cancel_zero_confirmation();
    void expire_zero_confirmation(Clock::time_point);
    bool open_{}, dirty_{true};
    Hit hovered_{}, pressed_{};
    std::string notice_;
    struct Badge {
        bool connected;
        core::ControllerMode mode;
        double scale_milli;
        unsigned motor_bits;
        std::size_t warning_count;
        std::string first_warning;
        bool operator==(const Badge&) const = default;
    };
    std::optional<Badge> badge_;
    std::optional<Clock::time_point> zero_confirm_until_;
    std::uint64_t last_zero_sweeps_{};
    Clock::time_point last_refresh_{};
    std::uint64_t last_revision_{};
};
} // namespace zenith::ui
