#include "sim_pilot.hpp"
#include "yard_camera.hpp"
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
SimPilot::SimPilot(ui::InfantryHud& hud, const ui::ConnectionSettings& config, int width, int height,
                   bool focused, Mode mode, std::function<void(bool)> relative_mouse)
    : mode_(mode), relative_mouse_(std::move(relative_mouse)), hud_(hud), sx_(ui::canvas_width / width),
      sy_(ui::canvas_height / height), config_(config),
      mqtt_("tcp://" + config.server + ":" + std::to_string(config.mqtt_port), std::to_string(config.robot_id)),
      focused_(focused) {
    mqtt_.start_consuming();
}
void SimPilot::set_video_size(int width, int height) {
    sx_ = ui::canvas_width / width;
    sy_ = ui::canvas_height / height;
    has_video_ = true;
}
void SimPilot::offline() {
    if (online_) std::cerr << "MQTT disconnected; video continues\n";
    online_ = false;
    subscribing_.reset();
    telemetry_.disconnected();
    yard_seen_ = {};
    armed_ = false;
    route();
    dirty_ = false;
    retry_at_ = std::chrono::steady_clock::now() + std::chrono::seconds(1);
}
void SimPilot::update_connection() {
    try {
        if (connecting_) {
            if (!connecting_->try_wait()) return;
            connecting_.reset();
        }
        if (mqtt_.is_connected()) {
            if (!online_) {
                if (!subscribing_) {
                    auto topics = mqtt::string_collection::create(std::vector<std::string>(
                        Telemetry::topics.begin(), Telemetry::topics.end()));
                    if (mode_ == Mode::yard_camera) topics->push_back("CustomByteBlock");
                    subscribing_ = mqtt_.subscribe(topics, std::vector<int>(topics->size(), 1));
                }
                if (!subscribing_->try_wait()) return;
                subscribing_.reset();
                online_ = true;
                std::cout << "TELEMETRY READY " << config_.server << ':' << config_.mqtt_port << " id=" << config_.robot_id << std::endl;
            }
        } else if (online_ || subscribing_) {
            offline();
        } else if (std::chrono::steady_clock::now() >= retry_at_) {
            mqtt::connect_options opts(MQTTVERSION_3_1_1);
            opts.set_clean_session(true);
            opts.set_connect_timeout(3);
            connecting_ = mqtt_.connect(opts);
        }
    } catch (const mqtt::exception&) {
        connecting_.reset();
        offline();
    }
}
SimPilot::~SimPilot() {
    try {
        if (mqtt_.is_connected()) {
            keys_ = 0;
            dx_ = dy_ = wheel_ = 0;
            left_ = right_ = middle_ = false;
            if (driving_) publish(true);
            mqtt_.disconnect(1000)->wait_for(std::chrono::seconds(2));
        }
    } catch (const mqtt::exception& e) {
        std::cerr << "Sim control disconnect: " << e.what() << '\n';
    }
}
void SimPilot::set_external_panel(bool open) {
    if (external_panel_ == open) return;
    external_panel_ = open;
    route();
}
bool SimPilot::panel() const { return external_panel_ || hud_.stats_visible(stage_) || hud_.supply_visible(stage_); }
ui::PilotView SimPilot::view() const {
    if (mode_ == Mode::yard_camera && !camera_enabled()) return ui::PilotView::awaiting_yard;
    if (panel()) return ui::PilotView::panel;
    if (!online_) return ui::PilotView::offline;
    return driving_ ? ui::PilotView::driving : ui::PilotView::pointer;
}
core::InfantrySnapshot SimPilot::session_state(Telemetry::Clock::time_point now) const {
    auto state = telemetry_.snapshot(now);
    state.selected_id = config_.robot_id;
    state.read_only = !controls_enabled();
    return state;
}
bool SimPilot::controls_enabled() const {
    return mode_ == Mode::desktop_training && config_.server == "127.0.0.1" && telemetry_.matches_seat(config_.robot_id);
}
bool SimPilot::camera_enabled() const {
    if (mode_ != Mode::yard_camera) return controls_enabled();
    return online_ && telemetry_.matches_seat(config_.robot_id) &&
           Telemetry::Clock::now() - yard_seen_ < std::chrono::seconds(3);
}
void SimPilot::send(const char* topic, const std::string& payload) {
    if (!online_ || !controls_enabled()) return;
    mqtt_.publish(topic, payload, 1, false);
}
void SimPilot::publish(bool release) {
    rm_client_up::KeyboardMouseControl msg;
    msg.set_keyboard_value(keys_);
    const auto x = std::trunc(dx_), y = std::trunc(dy_);
    msg.set_mouse_x(static_cast<int>(x));
    msg.set_mouse_y(static_cast<int>(y));
    if (mode_ != Mode::yard_camera) {
        msg.set_mouse_z(wheel_);
        msg.set_left_button_down(left_);
        msg.set_right_button_down(right_);
        msg.set_mid_button_down(middle_);
    }
    try {
        if (mode_ == Mode::yard_camera) {
            if (online_ && (release || camera_enabled())) {
                rm_client_up::CustomControl camera;
                camera.set_data(yard::tag + msg.SerializeAsString());
                mqtt_.publish("CustomControl", camera.SerializeAsString(), 1, false);
            }
        } else send("KeyboardMouseControl", msg.SerializeAsString());
    } catch (const mqtt::exception&) {
        offline();
        return;
    }
    dx_ -= x;
    dy_ -= y;
    wheel_ = 0;
    dirty_ = false;
}
core::InfantrySnapshot SimPilot::flush() {
    update_connection();
    const auto now = Telemetry::Clock::now();
    mqtt::const_message_ptr message;
    while (mqtt_.try_consume_message(&message)) {
        if (!message || !online_) continue;
        if (mode_ == Mode::yard_camera && message->get_topic() == "CustomByteBlock") {
            rm_client_down::CustomByteBlock block;
            if (!message->is_retained() && block.ParseFromString(message->get_payload_str()) && block.data() == yard::tag)
                yard_seen_ = now;
        } else telemetry_.receive(message->get_topic(), message->get_payload_str(), now);
    }
    auto state = session_state(now);
    if (!camera_enabled() && armed_) { armed_ = false; route(); }
    hud_.observe(state, now);
    if (state.respawning || state.alive == 2) {
        defeated_ = true;
        armed_ = false;
        route();
    } else if (state.alive == 1 || state.stage != Stage::live) defeated_ = false;
    if (state.stage != stage_) {
        hud_.cancel();
        hud_.escape(stage_);
        stage_ = state.stage;
        if (stage_ != Stage::live) armed_ = false;
        route();
    }
    if (online_ && dirty_) publish();
    return state;
}
void SimPilot::route() {
    const bool next = online_ && focused_ && armed_ && !panel();
    if (driving_ == next)
        return;
    driving_ = next;
    // Discard uncommitted motion and held state at the ownership boundary. A new key-down is required.
    keys_ = 0;
    dx_ = dy_ = wheel_ = 0;
    left_ = right_ = middle_ = false;
    if (relative_mouse_) relative_mouse_(next);
    if (online_) publish(!next);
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
        if (e.key.scancode == SDL_SCANCODE_TAB && stage_ == Stage::live)
            hud_.tab(e.key.down);
        else if (e.key.scancode == SDL_SCANCODE_B && stage_ == Stage::live && e.key.down)
            hud_.toggle_supply();
        else if (e.key.scancode == SDL_SCANCODE_ESCAPE && e.key.down) {
            if (!hud_.escape(stage_)) {
                if (hud_.stats_visible(stage_))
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
        if (driving_ && mode_ == Mode::yard_camera) return true; // Click captures the view, not a camera command.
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
            const auto now = Telemetry::Clock::now();
            const auto state = session_state(now);
            if (camera_enabled() && online_ && has_video_ && !defeated_ && stage_ == Stage::live && !armed_ && !panel() && e.button.down && hud_.over_video())
                armed_ = true;
            else {
                if (stage_ != state.stage) return true;
                const auto cmd = hud_.match_mouse(e.button.down, state, now);
                if (online_) {
                    try {
                        if (cmd.kind == ui::MatchCommand::select) {
                            rm_client_up::RobotPerformanceSelectionCommand msg;
                            msg.set_chassis(cmd.chassis);
                            msg.set_shooter(cmd.shooter);
                            send("RobotPerformanceSelectionCommand", msg.SerializeAsString());
                        } else if (cmd.kind == ui::MatchCommand::exchange) {
                            rm_client_up::CommonCommand msg;
                            msg.set_cmd_type(1); // RMUL supply-zone exchange, not remote replenishment.
                            msg.set_param(cmd.quantity);
                            send("CommonCommand", msg.SerializeAsString());
                        }
                    } catch (const mqtt::exception&) { offline(); }
                }
            }
        }
    } else if (e.type == SDL_EVENT_MOUSE_WHEEL && driving_) {
        wheel_ += e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.integer_y : e.wheel.integer_y;
        dirty_ = true;
    }
    route();
    return true;
}
} // namespace zenith
