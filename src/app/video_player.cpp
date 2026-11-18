#include "video_player.hpp"
#include "../decoder/vaapi/vaapi.hpp"
#include <zenith/video_transport.hpp>
#include <iostream>
#include <mutex>
#include <thread>

namespace zenith {
struct VideoPlayer::Impl {
    std::mutex mutex;
    VideoSnapshot state;
    std::exception_ptr error;
    std::jthread worker;
    Impl(std::string bind, unsigned port, std::string va) {
        worker = std::jthread([this, bind = std::move(bind), port,
                               va = std::move(va)](std::stop_token stop) {
            try {
                auto decoder = video::make_vaapi_decoder(va);
                backend::UdpReceiver rx(bind, port);
                std::cout << "VIDEO RX READY " << bind << ':' << port << std::endl;
                while (!stop.stop_requested()) {
                    if (auto au = rx.next()) {
                        for (auto& frame : decoder->push(*au)) {
                            std::lock_guard lock(mutex);
                            state.frame = std::move(frame);
                            state.frame_at = std::chrono::steady_clock::now();
                        }
                    }
                }
            } catch (...) {
                std::lock_guard lock(mutex);
                error = std::current_exception();
            }
        });
    }

};
VideoPlayer::VideoPlayer(std::string bind, unsigned port, std::string va)
    : impl_(std::make_unique<Impl>(std::move(bind), port, std::move(va))) {}
VideoPlayer::~VideoPlayer() = default;
VideoSnapshot VideoPlayer::snapshot() {
    std::lock_guard lock(impl_->mutex);
    if (impl_->error)
        std::rethrow_exception(impl_->error);
    return impl_->state;
}
} // namespace zenith
