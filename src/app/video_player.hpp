#pragma once
#include <chrono>
#include <string>
#include <zenith/video.hpp>

namespace zenith {
struct VideoSnapshot {
    std::shared_ptr<const video::Frame> frame;
    std::chrono::steady_clock::time_point frame_at{};
};
// Decode/pacing never owns DRM or SDL. Latest *decoded* frame may be replaced;
// compressed reference frames are processed in order (or reset on transport gaps).
class VideoPlayer {
  public:
    VideoPlayer(std::string bind_address, unsigned port, std::unique_ptr<video::StreamDecoder> decoder);
    ~VideoPlayer();
    VideoSnapshot snapshot();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace zenith
