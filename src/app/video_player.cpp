#include "video_player.hpp"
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
    Impl(std::string bind, unsigned port, std::unique_ptr<video::StreamDecoder> decoder) {
        worker = std::jthread([this, bind = std::move(bind), port,
                               decoder = std::move(decoder)](std::stop_token stop) {
            try {
                backend::UdpReceiver rx(bind, port);
                std::cout << "VIDEO RX READY " << bind << ':' << port << std::endl;
                while (!stop.stop_requested()) {
                    auto au = rx.next(16);
                    for (auto& frame : au ? decoder->push(*au) : decoder->poll()) {
                        std::lock_guard lock(mutex);
                        state.frame = std::move(frame);
                        state.frame_at = std::chrono::steady_clock::now();
                    }
                }
            } catch (...) {
                std::lock_guard lock(mutex);
                error = std::current_exception();
            }
        });
    }

};
VideoPlayer::VideoPlayer(std::string bind, unsigned port, std::unique_ptr<video::StreamDecoder> decoder)
    : impl_(std::make_unique<Impl>(std::move(bind), port, std::move(decoder))) {}
VideoPlayer::~VideoPlayer() = default;
VideoSnapshot VideoPlayer::snapshot() {
    std::lock_guard lock(impl_->mutex);
    if (impl_->error)
        std::rethrow_exception(impl_->error);
    return impl_->state;
}
} // namespace zenith
