#include "sim_pilot.hpp"
#include "rm2027_client_up.pb.h"
#include <cmath>
#include <iostream>
#include <zenith/ui.hpp>

namespace zenith {
namespace {
using core::Stage;
unsigned movement(SDL_Scancode code) {
    switch (code) {
    case SDL_SCANCODE_W:
        return 1;
    case SDL_SCANCODE_S:
        return 2;
    case SDL_SCANCODE_A:
        return 4;
    case SDL_SCANCODE_D:
        return 8;
    default:
        return 0;
    }
}
} // namespace
SimPilot::SimPilot(Preview& window, ui::InfantryHud& hud, core::InfantryPractice& round, int width,
                   int height)
    : window_(window), hud_(hud), round_(round), sx_(ui::canvas_width / width),
      sy_(ui::canvas_height / height), focused_(window.focused()) {
    mqtt::connect_options opts(MQTTVERSION_3_1_1);
    opts.set_clean_session(true);
    opts.set_connect_timeout(3);
    mqtt_.connect(opts)->wait();
    std::cout << "SIM CONTROL READY tcp://127.0.0.1:3333 / KeyboardMouseControl\n" << std::flush;
}
SimPilot::~SimPilot() {
    try {
        if (mqtt_.is_connected()) {
            keys_ = 0;
            dx_ = dy_ = wheel_ = 0;
            left_ = right_ = middle_ = false;
            publish();
            mqtt_.disconnect(1000)->wait();
        }
    } catch (const mqtt::exception& e) {
        std::cerr << "Sim control disconnect: " << e.what() << '\n';
    }
}
bool SimPilot::panel() const { return hud_.stats_visible(Stage::live) || hud_.supply_visible(Stage::live); }
ui::PilotView SimPilot::view() const {
    return driving_ ? ui::PilotView::driving : panel() ? ui::PilotView::panel : ui::PilotView::pointer;
}
void SimPilot::publish() {
    rm_client_up::KeyboardMouseControl msg;
    msg.set_keyboard_value(keys_);
    const auto x = std::trunc(dx_), y = std::trunc(dy_);
    msg.set_mouse_x(static_cast<int>(x));
    msg.set_mouse_y(static_cast<int>(y));
    msg.set_mouse_z(wheel_);
    msg.set_left_button_down(left_);
    msg.set_right_button_down(right_);
    msg.set_mid_button_down(middle_);
    mqtt_.publish("KeyboardMouseControl", msg.SerializeAsString(), 1, false);
    dx_ -= x;
    dy_ -= y;
    wheel_ = 0;
    dirty_ = false;
}
void SimPilot::flush() {
    if (!mqtt_.is_connected())
        throw std::runtime_error("simulator MQTT disconnected");
    if (dirty_)
        publish();
}
void SimPilot::route() {
    const bool next = focused_ && armed_ && !panel();
    if (driving_ == next)
        return;
    driving_ = next;
    // Discard uncommitted motion and held state at the ownership boundary. A new key-down is required.
    keys_ = 0;
    dx_ = dy_ = wheel_ = 0;
    left_ = right_ = middle_ = false;
    publish();
    window_.set_relative(next);
    hud_.leave();
}
bool SimPilot::handle(const SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
    case SDL_EVENT_QUIT:
        return false;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        focused_ = armed_ = false;
        hud_.cancel();
        route();
        return true;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        focused_ = true;
        return true;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        hud_.leave();
        return true;
    }
    if (!focused_)
        return true;
    if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) {
        if (e.key.repeat)
            return true;
        if (e.key.scancode == SDL_SCANCODE_TAB)
            hud_.tab(e.key.down);
        else if (e.key.scancode == SDL_SCANCODE_B && e.key.down)
            hud_.toggle_supply();
        else if (e.key.scancode == SDL_SCANCODE_ESCAPE && e.key.down) {
            if (!hud_.escape(Stage::live)) {
                if (hud_.stats_visible(Stage::live))
                    hud_.tab(false);
                else if (armed_)
                    armed_ = false;
                else
                    return false;
            }
        } else if (driving_) {
            auto bit = movement(e.key.scancode);
            auto next = e.key.down ? keys_ | bit : keys_ & ~bit;
            if (next != keys_) {
                keys_ = next;
                dirty_ = true;
            }
        }
    } else if (e.type == SDL_EVENT_MOUSE_MOTION) {
        if (driving_) {
            dx_ += e.motion.xrel;
            dy_ += e.motion.yrel;
            dirty_ = true;
        } else
            hud_.move(e.motion.x * sx_, e.motion.y * sy_);
    } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
        if (driving_) {
            bool* button = e.button.button == SDL_BUTTON_LEFT     ? &left_
                           : e.button.button == SDL_BUTTON_RIGHT  ? &right_
                           : e.button.button == SDL_BUTTON_MIDDLE ? &middle_
                                                                  : nullptr;
            if (button && *button != e.button.down) {
                *button = e.button.down;
                dirty_ = true;
            }
        } else if (e.button.button == SDL_BUTTON_LEFT) {
            const float x = e.button.x * sx_, y = e.button.y * sy_;
            hud_.move(x, y);
            if (!armed_ && !panel() && e.button.down && x >= 0 && x < ui::canvas_width && y > 98 && y < 632)
                armed_ = true;
            else
                hud_.mouse(e.button.down, round_, sim_hud_time);
        }
    } else if (e.type == SDL_EVENT_MOUSE_WHEEL && driving_) {
        wheel_ += e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.integer_y : e.wheel.integer_y;
        dirty_ = true;
    }
    route();
    return true;
}
} // namespace zenith
