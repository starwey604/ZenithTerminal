#include "desktop_receiver.hpp"
#include "video_player.hpp"
#include "sim_pilot.hpp"
#include <zenith/display/atomic_display.hpp>
#include <zenith/display/probe.hpp>
#include <zenith/preview.hpp>
#include <zenith/ui.hpp>
#include <SDL3/SDL.h>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace zenith {
namespace {
std::string virtual_card() {
    for (const auto& path : display::card_paths())
        if (display::driver_name(path) == "vkms") return path;
    throw std::runtime_error("no VKMS card found");
}
} // namespace

int run_desktop_receiver() {
    using namespace std::chrono_literals;
    constexpr int width = 1280, height = 720;
    Preview window(width, height);
    std::vector<uint32_t> waiting(width * height);
    VideoPlayer player("0.0.0.0", 3334, "/dev/dri/renderD128");
    std::unique_ptr<display::AtomicDisplay> display;
    std::shared_ptr<const video::Frame> shown;
    ui::InfantryHud hud;
    SimPilot pilot(window, hud, width, height);
    std::optional<core::InfantrySnapshot> drawn_state;
    bool was_frozen = false;
    auto drawn_view = ui::PilotView::offline;
    for (;;) {
        const auto revision = hud.revision();
        bool input_changed = false;
        SDL_Event event;
        while (window.poll_event(event)) {
            if (!pilot.handle(event)) return 0;
            input_changed = true;
            if (event.type == SDL_EVENT_WINDOW_EXPOSED) window.redraw();
        }
        auto snapshot = player.snapshot();
        const auto& frame = snapshot.frame;
        const auto state = pilot.flush();
        input_changed |= hud.revision() != revision;
        const auto view = pilot.view();
        if (!frame) {
            if (input_changed || state != drawn_state || view != drawn_view) {
                hud.draw(waiting.data(), width, height, width * 4, state, false, view, true);
                window.show(waiting.data(), width * 4);
                drawn_state = state;
                drawn_view = view;
            }
            SDL_Delay(16);
            continue;
        }
        if (!display) {
            display::DisplayOptions options;
            options.color = frame->color;
            options.require_color_properties = true;
            // Only reuse inherited mode state on the dedicated virtual card; master is still required.
            display = std::make_unique<display::AtomicDisplay>(virtual_card(), frame->width, frame->height, true, options);
            window.set_source_size(frame->width, frame->height);
            pilot.set_video_size(frame->width, frame->height);
        } else if (frame->color != shown->color) {
            throw std::runtime_error("video color metadata changed; restart the receiver for the new stream");
        }
        const bool frozen = std::chrono::steady_clock::now() - snapshot.frame_at >= 500ms;
        if (frame == shown && state == drawn_state && !input_changed && frozen == was_frozen && view == drawn_view) {
            SDL_Delay(frozen ? 16 : 4);
            continue;
        }
        auto targets = display->next_frame();
        const auto& v = targets.video;
        frame->copy_to(v.pixels, v.pitch, v.pixels + v.uv_offset, v.pitch, v.width, v.height);
        const auto& overlay = targets.ui_argb;
        hud.draw(overlay.pixels, overlay.width, overlay.height, overlay.pitch, state, frozen, view);
        const auto image = display->present(targets.slot);
        window.show(image.pixels, image.pitch);
        if (!shown) std::cout << "VIDEO LIVE " << image.width << 'x' << image.height << std::endl;
        drawn_state = state;
        shown = frame;
        drawn_view = view;
        was_frozen = frozen;
    }
}
} // namespace zenith
