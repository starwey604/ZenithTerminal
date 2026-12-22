#pragma once
#include <SDL3/SDL_events.h>
#include <zenith/controller/service.hpp>
#include <zenith/controller_overlay.hpp>

namespace zenith {
class SimPilot;
SDL_Event canvas_event(SDL_Event, int source_width, int source_height);
// Takes a canvas-coordinate event; true means it must not be dispatched again.
bool handle_controller(controller::ControllerService&, ui::ControllerOverlay&, const SDL_Event&,
                       bool editing_text, SimPilot* pilot = nullptr);
}
