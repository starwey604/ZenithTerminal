#include "video_player.hpp"
#include "board_input.hpp"
#include "sim_pilot.hpp"
#include "controller_input.hpp"
#include "../decoder/mpp/mpp.hpp"
#include <zenith/display/atomic_display.hpp>
#include <zenith/display/probe.hpp>
#include <zenith/ui.hpp>
#include <array>
#include <chrono>
#include <csignal>
#include <cstring>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <thread>

namespace {
using namespace zenith;
using namespace std::chrono_literals;
volatile std::sig_atomic_t stopping{};
void stop(int) { stopping = 1; }

constexpr int w = 1920, h = 1080;
enum class End { settings, quit };
void black(const display::MappedImage& video) {
    std::memset(video.pixels, 16, video.uv_offset);
    std::memset(video.pixels + video.uv_offset, 128, size_t(video.pitch)*video.height/2);
}

End run_session(display::AtomicDisplay& screen, BoardInput& input, const ui::ConnectionSettings& config,
                controller::ControllerService& controller, ui::ControllerOverlay& overlay) {
    VideoPlayer player("0.0.0.0", config.video_port, video::make_mpp_decoder());
    std::shared_ptr<const video::Frame> shown;
    std::optional<ui::VideoStatus> previous;
    const bool training = config.mode == ui::ConnectionMode::training;
    ui::InfantryHud hud(training ? ui::InfantryHud::Output::yard : ui::InfantryHud::Output::board);
    std::optional<SimPilot> pilot;
    if (config.mode != ui::ConnectionMode::video) {
        pilot.emplace(hud, config, w, h, true,
                      training ? SimPilot::Mode::yard_camera : SimPilot::Mode::read_only,
                      [&](bool captured) { input.capture(captured); });
        pilot->set_external_panel(overlay.panel_open());
    }
    std::array<unsigned long,2> overlay_versions{};
    unsigned long version = 0;
    core::ControllerSnapshot drawn_controls;
    std::optional<core::InfantrySnapshot> last_state;
    auto last_view = ui::PilotView::offline;
    auto report_at = std::chrono::steady_clock::now();
    uint64_t presented = 0;
    while (!stopping) {
        auto [frame, at] = player.snapshot();
        auto status = !frame ? ui::VideoStatus::waiting :
            std::chrono::steady_clock::now() - at >= 500ms ? ui::VideoStatus::held : ui::VideoStatus::live;
        std::optional<core::InfantrySnapshot> state;
        auto view = ui::PilotView::offline;
        bool changed = previous != status;
        std::optional<End> end;
        auto revision = hud.revision();
        changed |= input.poll([&](const SDL_Event& e) {
            if (end) return;
            if (handle_controller(controller, overlay, canvas_event(e,w,h), false, pilot ? &*pilot : nullptr)) return;
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F1) end = End::settings;
            else if (pilot ? !pilot->handle(e) : (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_ESCAPE)) end = End::quit;
        });
        if (end) return *end;
        if (pilot) {
            if (frame && !shown) pilot->set_video_size(frame->width, frame->height);
            state = pilot->flush();
            view = pilot->view();
            changed |= revision != hud.revision() || view != last_view || state != last_state;
        }
        auto controls = controller.snapshot();
        changed |= overlay.needs_redraw(controls);
        if (changed) {
            ++version;
            drawn_controls = std::move(controls);
        }
        if (!changed && frame == shown) { std::this_thread::sleep_for(3ms); continue; }
        auto [slot, video, ui] = screen.next_frame();
        if (!frame) {
            black(video);
        } else {
            screen.set_video_color(frame->color);
            frame->copy_to(video.pixels, video.pitch, video.pixels+video.uv_offset, video.pitch,w,h);
        }
        if (overlay_versions[slot] != version) {
            if (state) {
                hud.draw(ui.pixels, w, h, ui.pitch, *state, status == ui::VideoStatus::held,
                         view, status == ui::VideoStatus::waiting);
            } else ui::draw_video_status(ui.pixels, w, h, ui.pitch, status);
            overlay.draw(ui.pixels,w,h,ui.pitch,drawn_controls);
            input.draw_cursor(ui.pixels,ui.pitch);
            overlay_versions[slot] = version;
        }
        if (!previous) { screen.test_only(slot); std::cout << screen.description() << std::endl; }
        screen.present(slot);
        if (frame && frame != shown) ++presented;
        if (previous != status)
            std::cout << (status == ui::VideoStatus::waiting ? "WAIT 未收到图传" :
                status == ui::VideoStatus::held ? "HOLD 图传中断" : "LIVE") << " presented=" << presented << std::endl;
        auto now = std::chrono::steady_clock::now();
        if (state && (!last_state || state->telemetry != last_state->telemetry || previous != status ||
                      state->paused != last_state->paused || now >= report_at)) {
            const char* health[] = {"waiting", "fresh", "stale"};
            std::cout << "HUD telemetry=" << health[static_cast<int>(state->telemetry)]
                      << " id=" << state->robot_id << " round=" << state->current_round
                      << " seconds=" << state->seconds_left << " paused=" << state->paused
                      << " presented=" << presented << std::endl;
            report_at = now + 2s;
        }
        last_state = state;
        last_view = view;
        previous = status;
        shown = std::move(frame);
    }
    return End::quit;
}
} // namespace

namespace zenith {
int run_receiver() {
    std::signal(SIGTERM, stop);
    std::signal(SIGINT, stop);
    std::string card;
    for (auto& path : display::card_paths())
        if (display::driver_name(path) == "rockchip") { card = path; break; }
    if (card.empty()) throw std::runtime_error("Rockchip display card not found");
    display::DisplayOptions options;
    options.writeback = false;
    options.full_state_each_frame = false;
    options.require_color_properties = true;
    options.color = {video::Matrix::bt709, video::Range::limited};
    display::AtomicDisplay screen(card, w, h, true, options);
    BoardInput input(w,h);
    controller::ControllerService controller(controller::load_config({}), controller::resolve_default_config_path());
    ui::ControllerOverlay overlay;
    ui::ConnectionPage page;
    while (!stopping) {
        input.capture(false);
        bool changed = true;
        auto result = ui::ConnectionPage::Result::editing;
        while (!stopping && result == ui::ConnectionPage::Result::editing) {
            const auto controls = controller.snapshot();
            changed |= overlay.needs_redraw(controls);
            if (changed) {
                auto [slot, video, target] = screen.next_frame();
                black(video);
                page.draw(target.pixels,w,h,target.pitch);
                overlay.draw(target.pixels,w,h,target.pitch,controls);
                input.draw_cursor(target.pixels,target.pitch);
                screen.present(slot);
            }
            changed = input.poll([&](SDL_Event e) {
                if (result != ui::ConnectionPage::Result::editing) return;
                e = canvas_event(e,w,h);
                if (!handle_controller(controller,overlay,e,page.editing_text()))
                    result = page.handle(e);
            });
            if (!changed) std::this_thread::sleep_for(8ms);
        }
        if (stopping || result == ui::ConnectionPage::Result::quit) break;
        try {
            if (run_session(screen,input,page.connection(),controller,overlay) == End::quit) break;
            page.reopen();
        } catch (const std::exception& error) {
            std::cerr << "Session ended: " << error.what() << '\n';
            page.reopen(error.what());
        }
    }
    return 0;
}
} // namespace zenith
