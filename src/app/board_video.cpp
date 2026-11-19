// Standalone RK3566 fixture receiver. No MQTT, input capture or desktop compositor.
#include "video_player.hpp"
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

void run() {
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
    std::array<std::optional<ui::VideoStatus>,2> overlays;
    uint64_t presented = 0;
    while (!stopping) {
        auto [frame, at] = player.snapshot();
        auto status = !frame ? ui::VideoStatus::waiting :
            std::chrono::steady_clock::now() - at >= 500ms ? ui::VideoStatus::held : ui::VideoStatus::live;
        if (previous == status && frame == shown) { std::this_thread::sleep_for(3ms); continue; }
        auto [slot, video, ui] = screen.next_frame();
        if (!frame) {
            std::memset(video.pixels, 16, video.uv_offset);
            std::memset(video.pixels + video.uv_offset, 128, size_t(video.pitch)*h/2);
        } else {
            if (frame->color != options.color)
                throw std::runtime_error("this 1080p replay target requires BT.709 limited range");
            frame->copy_to(video.pixels, video.pitch, video.pixels+video.uv_offset, video.pitch,w,h);
        }
        if (overlays[slot] != status) {
            ui::draw_video_status(ui.pixels, w, h, ui.pitch, status);
            overlays[slot] = status;
        }
        if (!previous) { screen.test_only(slot); std::cout << screen.description() << std::endl; }
        screen.present(slot);
        if (frame && frame != shown) ++presented;
        if (previous != status)
            std::cout << (status == ui::VideoStatus::waiting ? "WAIT 未收到图传" :
                status == ui::VideoStatus::held ? "HOLD 图传中断" : "LIVE") << " presented=" << presented << std::endl;
        previous = status;
        shown = std::move(frame);
    }
}
}
int main() {
    std::signal(SIGTERM, stop);
    std::signal(SIGINT, stop);
    try { run(); return 0; }
    catch (const std::exception& e) { std::cerr << "Board video: " << e.what() << '\n'; return 1; }
}
