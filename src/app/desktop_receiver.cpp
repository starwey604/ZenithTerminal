#include "video_player.hpp"
#include "../decoder/vaapi/vaapi.hpp"
#include "sim_pilot.hpp"
#include <zenith/display/atomic_display.hpp>
#include <zenith/display/probe.hpp>
#include <zenith/preview.hpp>
#include <zenith/ui.hpp>
#include <zenith/connection_page.hpp>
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
constexpr int width = 1280, height = 720;
enum class End { quit, settings };
End run_session(Preview& window, const ui::ConnectionSettings& config) {
    using namespace std::chrono_literals;
    std::vector<uint32_t> waiting(width * height);
    VideoPlayer player("0.0.0.0", config.video_port, video::make_vaapi_decoder("/dev/dri/renderD128"));
    std::unique_ptr<display::AtomicDisplay> display;
    std::shared_ptr<const video::Frame> shown;
    const bool training = config.mode == ui::ConnectionMode::training;
    const bool yard = training && config.server != "127.0.0.1";
    ui::InfantryHud hud(yard ? ui::InfantryHud::Output::yard : ui::InfantryHud::Output::desktop);
    std::optional<SimPilot> pilot;
    if (config.mode != ui::ConnectionMode::video) pilot.emplace(hud, config, width, height, window.focused(),
                   yard ? SimPilot::Mode::yard_camera : training ? SimPilot::Mode::desktop_training : SimPilot::Mode::read_only,
                   [&](bool relative) { window.set_relative(relative); });
    std::optional<core::InfantrySnapshot> drawn_state;
    bool first = true, was_frozen = false;
    auto drawn_view = ui::PilotView::offline;
    for (;;) {
        const auto revision = hud.revision();
        bool input_changed = false;
        SDL_Event event;
        while (window.poll_event(event)) {
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key == SDLK_F1)
                return End::settings;
            if (pilot ? !pilot->handle(event) : (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
                    (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE))) return End::quit;
            input_changed = true;
            if (event.type == SDL_EVENT_WINDOW_EXPOSED) window.redraw();
        }
        auto snapshot = player.snapshot();
        const auto& frame = snapshot.frame;
        const auto state = pilot ? std::optional{pilot->flush()} : std::nullopt;
        input_changed |= hud.revision() != revision;
        const auto view = pilot ? pilot->view() : ui::PilotView::offline;
        if (!frame) {
            if (first || input_changed || state != drawn_state || view != drawn_view) {
                first = false;
                if (state) hud.draw(waiting.data(), width, height, width * 4, *state, false, view, true);
                else ui::draw_video_status(waiting.data(),width,height,width*4,ui::VideoStatus::waiting);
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
            if (pilot) pilot->set_video_size(frame->width, frame->height);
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
        if (state) hud.draw(overlay.pixels, overlay.width, overlay.height, overlay.pitch, *state, frozen, view);
        else ui::draw_video_status(overlay.pixels,overlay.width,overlay.height,overlay.pitch,
                                   frozen ? ui::VideoStatus::held : ui::VideoStatus::live);
        const auto image = display->present(targets.slot);
        window.show(image.pixels, image.pitch);
        if (!shown) std::cout << "VIDEO LIVE " << image.width << 'x' << image.height << std::endl;
        drawn_state = state;
        shown = frame;
        drawn_view = view;
        was_frozen = frozen;
    }
}
} // namespace

int run_receiver() {
    Preview window(width, height);
    ui::ConnectionPage page;
    std::vector<uint32_t> pixels(width * height);
    for (;;) {
        window.title("ZenithTerminal");
        window.set_relative(false);
        window.set_source_size(width,height);
        auto result = ui::ConnectionPage::Result::editing;
        bool redraw = true;
        while (result == ui::ConnectionPage::Result::editing) {
            window.text_input(page.editing_text() && window.focused());
            if (redraw) {
                page.draw(pixels.data(),width,height,width*4);
                window.show(pixels.data(),width*4);
                redraw = false;
            }
            SDL_Event event;
            while (result == ui::ConnectionPage::Result::editing && window.poll_event(event)) {
                result = page.handle(event);
                redraw = true;
            }
            if (!redraw) SDL_Delay(16);
        }
        window.text_input(false);
        if (result == ui::ConnectionPage::Result::quit) return 0;
        const auto& config = page.connection();
        window.title(config.mode == ui::ConnectionMode::video ? "ZenithTerminal | UDP " + std::to_string(config.video_port) : "ZenithTerminal | " + config.server + ":" + std::to_string(config.mqtt_port)
                     + " | ID " + std::to_string(config.robot_id) + (config.mode == ui::ConnectionMode::training ? " | TRAINING" : " | READ ONLY"));
        try {
            if (run_session(window,config) == End::quit) return 0;
            page.reopen();
        } catch (const std::exception& error) {
            std::cerr << "Session ended: " << error.what() << '\n';
            page.reopen(error.what());
        }
    }
}
} // namespace zenith
