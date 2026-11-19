#pragma once
#include <zenith/video.hpp>

namespace zenith::video {
std::unique_ptr<StreamDecoder> make_mpp_decoder();
}
