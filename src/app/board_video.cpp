// RK3566 direct HDMI receiver. With --hud, the referee link runs independently of video.
#include "video_player.hpp"
#include "board_input.hpp"
#include "sim_pilot.hpp"
#include <arpa/inet.h>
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

void run(const char* broker) {
    constexpr int w = 1920, h = 1080;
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
    VideoPlayer player("0.0.0.0", 3334, video::make_mpp_decoder());
    std::shared_ptr<const video::Frame> shown;
    std::optional<ui::VideoStatus> previous;
    ui::InfantryHud hud(ui::InfantryHud::Output::board);
    std::optional<SimPilot> pilot;
    std::optional<BoardInput> input;
    if (broker) {
        pilot.emplace(hud, ui::ConnectionSettings{broker,3333,3334,103}, w, h, true);
        input.emplace(w, h);
    }
    std::array<unsigned long,2> overlay_versions{};
    unsigned long version = 0;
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
        if (pilot) {
            auto revision = hud.revision();
            state = pilot->flush();
            changed |= input->poll([&](const SDL_Event& e) { if (!pilot->handle(e)) stopping = 1; });
            view = pilot->view();
            changed |= revision != hud.revision() || view != last_view || state != last_state;
        }
        if (changed) ++version;
        if (!changed && frame == shown) { std::this_thread::sleep_for(3ms); continue; }
        auto [slot, video, ui] = screen.next_frame();
        if (!frame) {
            std::memset(video.pixels, 16, video.uv_offset);
            std::memset(video.pixels + video.uv_offset, 128, size_t(video.pitch)*h/2);
        } else {
            screen.set_video_color(frame->color);
            frame->copy_to(video.pixels, video.pitch, video.pixels+video.uv_offset, video.pitch,w,h);
        }
        if (overlay_versions[slot] != version) {
            if (state) {
                hud.draw(ui.pixels, w, h, ui.pitch, *state, status == ui::VideoStatus::held,
                         view, status == ui::VideoStatus::waiting);
                input->draw_cursor(ui.pixels, ui.pitch);
            } else ui::draw_video_status(ui.pixels, w, h, ui.pitch, status);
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
}
}
int main(int argc, char** argv) {
    in_addr ip{};
    if (argc != 1 && !(argc == 3 && std::string_view(argv[1]) == "--hud" &&
                       inet_pton(AF_INET, argv[2], &ip) == 1)) {
        std::cerr << "Usage: zenith_board_video [--hud BROKER_IPV4]\n";
        return 2;
    }
    std::signal(SIGTERM, stop);
    std::signal(SIGINT, stop);
    try { run(argc == 3 ? argv[2] : nullptr); return 0; }
    catch (const std::exception& e) { std::cerr << "Board video: " << e.what() << '\n'; return 1; }
}
