#include "video_player.hpp"
#include "../decoder/vaapi/vaapi.hpp"
#include "sim_pilot.hpp"
#include "controller_input.hpp"
#include <zenith/display/atomic_display.hpp>
#include <zenith/display/probe.hpp>
#include <zenith/preview.hpp>
#include <zenith/ui.hpp>
#include <zenith/connection_page.hpp>
#include <SDL3/SDL.h>
#include <array>
#include <chrono>
#include <csignal>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace zenith {
namespace {
volatile std::sig_atomic_t stopping{};
void stop(int) { stopping = 1; }

std::string virtual_card() {
    for (const auto& path : display::card_paths())
        if (display::driver_name(path) == "vkms") return path;
    throw std::runtime_error("no VKMS card found");
}
constexpr int width = 1280, height = 720;
enum class End { quit, settings };
End run_session(Preview& window, const ui::ConnectionSettings& config,
                controller::ControllerService& controller, ui::ControllerOverlay& overlay) {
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
    if (pilot) pilot->set_external_panel(overlay.panel_open());
    std::array<unsigned long,2> slot_versions{};
    unsigned long version = 0;
    core::ControllerSnapshot drawn_controls;
    std::optional<core::InfantrySnapshot> drawn_state;
    bool first = true, was_frozen = false;
    auto drawn_view = ui::PilotView::offline;
    while (!stopping) {
        const auto revision = hud.revision();
        bool input_changed = false;
        SDL_Event event;
        while (window.poll_event(event)) {
            const auto e = canvas_event(event, shown ? shown->width : width, shown ? shown->height : height);
            if (handle_controller(controller, overlay, e, false, pilot ? &*pilot : nullptr)) {
                input_changed |= overlay.panel_open();
                continue;
            }
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key == SDLK_F1)
                return End::settings;
            if (pilot ? !pilot->handle(event) : (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
                    (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key == SDLK_ESCAPE))) return End::quit;
            input_changed |= pilot.has_value() || overlay.panel_open();
            if (event.type == SDL_EVENT_WINDOW_EXPOSED) window.redraw();
        }
        auto controls = controller.snapshot();
        input_changed |= overlay.needs_redraw(controls);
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
                overlay.draw(waiting.data(), width, height, width*4, controls);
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
        const bool ui_changed = !shown || input_changed || state != drawn_state || frozen != was_frozen || view != drawn_view;
        if (ui_changed) {
            ++version;
            drawn_controls = std::move(controls);
        }
        if (frame == shown && !ui_changed) {
            SDL_Delay(frozen ? 16 : 4);
            continue;
        }
        auto targets = display->next_frame();
        const auto& v = targets.video;
        frame->copy_to(v.pixels, v.pitch, v.pixels + v.uv_offset, v.pitch, v.width, v.height);
        const auto& ui = targets.ui_argb;
        if (slot_versions[targets.slot] != version) {
            if (state) hud.draw(ui.pixels, ui.width, ui.height, ui.pitch, *state, frozen, view);
            else ui::draw_video_status(ui.pixels,ui.width,ui.height,ui.pitch,
                                       frozen ? ui::VideoStatus::held : ui::VideoStatus::live);
            overlay.draw(ui.pixels,ui.width,ui.height,ui.pitch,drawn_controls);
            slot_versions[targets.slot] = version;
        }
        const auto image = display->present(targets.slot);
        window.show(image.pixels, image.pitch);
        if (!shown) std::cout << "VIDEO LIVE " << image.width << 'x' << image.height << std::endl;
        drawn_state = state;
        shown = frame;
        drawn_view = view;
        was_frozen = frozen;
    }
    return End::quit;
}
} // namespace

int run_receiver() {
    Preview window(width, height);
    std::signal(SIGTERM, stop);
    std::signal(SIGINT, stop);
    controller::ControllerService controller(controller::load_config({}), controller::resolve_default_config_path());
    ui::ControllerOverlay overlay;
    ui::ConnectionPage page;
    std::vector<uint32_t> pixels(width * height);
    while (!stopping) {
        window.title("ZenithTerminal");
        window.set_relative(false);
        window.set_source_size(width,height);
        auto result = ui::ConnectionPage::Result::editing;
        bool redraw = true;
        while (!stopping && result == ui::ConnectionPage::Result::editing) {
            window.text_input(page.editing_text() && window.focused());
            const auto controls = controller.snapshot();
            redraw |= overlay.needs_redraw(controls);
            if (redraw) {
                page.draw(pixels.data(),width,height,width*4);
                overlay.draw(pixels.data(),width,height,width*4,controls);
                window.show(pixels.data(),width*4);
                redraw = false;
            }
            SDL_Event event;
            while (result == ui::ConnectionPage::Result::editing && window.poll_event(event)) {
                if (!handle_controller(controller,overlay,event,page.editing_text()))
                    result = page.handle(event);
                redraw = true;
            }
            if (!redraw) SDL_Delay(16);
        }
        window.text_input(false);
        if (stopping || result == ui::ConnectionPage::Result::quit) break;
        const auto& config = page.connection();
        window.title(config.mode == ui::ConnectionMode::video ? "ZenithTerminal | UDP " + std::to_string(config.video_port) : "ZenithTerminal | " + config.server + ":" + std::to_string(config.mqtt_port)
                     + " | ID " + std::to_string(config.robot_id) + (config.mode == ui::ConnectionMode::training ? " | TRAINING" : " | READ ONLY"));
        try {
            if (run_session(window,config,controller,overlay) == End::quit) break;
            page.reopen();
        } catch (const std::exception& error) {
            std::cerr << "Session ended: " << error.what() << '\n';
            page.reopen(error.what());
        }
    }
    return 0;
}
} // namespace zenith
