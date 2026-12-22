#include "controller_input.hpp"
#include "sim_pilot.hpp"
#include <zenith/ui.hpp>

namespace zenith {
SDL_Event canvas_event(SDL_Event e, int width, int height) {
    const float sx = ui::canvas_width / width, sy = ui::canvas_height / height;
    if (e.type == SDL_EVENT_MOUSE_MOTION) {
        e.motion.x *= sx;
        e.motion.y *= sy;
    } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
        e.button.x *= sx;
        e.button.y *= sy;
    }
    return e;
}

bool handle_controller(controller::ControllerService& service, ui::ControllerOverlay& overlay,
                       const SDL_Event& event, bool editing_text, SimPilot* pilot) {
    const auto action = overlay.handle(event,editing_text,pilot && pilot->driving());
    if (!action.consumed) return false;
    if (pilot) pilot->set_external_panel(overlay.panel_open());
    using Kind = ui::ControllerAction::Kind;
    if (action.kind != Kind::none) overlay.set_notice({});
    switch (action.kind) {
    case Kind::none: break;
    case Kind::toggle_mode: service.toggle_mode(); break;
    case Kind::adjust_scale: service.adjust_gravity_scale(action.delta); break;
    case Kind::clear_errors: service.clear_errors(); break;
    case Kind::reconnect: service.reconnect(); break;
    case Kind::save_motor_zero: service.save_motor_zero(); break;
    }
    return true;
}
}
