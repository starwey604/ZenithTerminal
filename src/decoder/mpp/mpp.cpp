#include "mpp.hpp"
#include <rockchip/rk_mpi.h>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <string>
#include <thread>

namespace zenith::video {
namespace {
using Frames = std::vector<std::shared_ptr<const Frame>>;
using namespace std::chrono_literals;
void check(MPP_RET ret, const char* action) {
    if (ret != MPP_OK)
        throw std::runtime_error(std::string(action) + ": MPP " + std::to_string(ret));
}
struct Context {
    MppCtx value{};
    ~Context() { if (value) mpp_destroy(value); }
};
struct Packet {
    MppPacket value{};
    ~Packet() { if (value) mpp_packet_deinit(&value); }
};
struct Output {
    MppFrame value{};
    ~Output() { if (value) mpp_frame_deinit(&value); }
};

std::shared_ptr<Frame> copy_frame(MppFrame src) {
    unsigned w = mpp_frame_get_width(src), h = mpp_frame_get_height(src);
    unsigned stride = mpp_frame_get_hor_stride(src), rows = mpp_frame_get_ver_stride(src);
    auto buf = mpp_frame_get_buffer(src);
    if (mpp_frame_get_fmt(src) != MPP_FMT_YUV420SP || !buf || !w || !h || (w|h)%2 ||
        w > 4096 || h > 2160 || mpp_frame_get_offset_x(src) || mpp_frame_get_offset_y(src) ||
        stride < w || rows < h || (uint64_t(rows) + h/2) * stride > mpp_buffer_get_size(buf))
        throw std::runtime_error("unsupported MPP image layout (expected linear 8-bit NV12)");
    auto out = std::make_shared<Frame>();
    out->width = out->y_pitch = out->uv_pitch = w;
    out->height = h;
    switch (mpp_frame_get_colorspace(src)) {
    case MPP_FRAME_SPC_BT709: out->color.matrix = Matrix::bt709; break;
    case MPP_FRAME_SPC_SMPTE170M: case MPP_FRAME_SPC_BT470BG: out->color.matrix = Matrix::bt601; break;
    case MPP_FRAME_SPC_BT2020_NCL: out->color.matrix = Matrix::bt2020; break;
    default: throw std::runtime_error("unsupported MPP color matrix");
    }
    switch (mpp_frame_get_color_range(src)) {
    case MPP_FRAME_RANGE_MPEG: out->color.range = Range::limited; break;
    case MPP_FRAME_RANGE_JPEG: out->color.range = Range::full; break;
    default: throw std::runtime_error("unsupported MPP color range");
    }
    out->pts_us = mpp_frame_get_pts(src);
    out->y.resize(w*h); out->uv.resize(w*h/2);
    auto y = static_cast<const uint8_t*>(mpp_buffer_get_ptr(buf));
    if (!y) throw std::runtime_error("cannot map MPP output");
    // The SDK's decode_get_frame starts CPU read access to this buffer.
    auto uv = y + size_t(stride)*rows;
    for (unsigned i=0; i<h; ++i) std::memcpy(out->y.data()+i*w, y+size_t(i)*stride, w);
    for (unsigned i=0; i<h/2; ++i) std::memcpy(out->uv.data()+i*w, uv+size_t(i)*stride, w);
    return out;
}
class MppDecoder final : public StreamDecoder {
    Context ctx;
    MppApi* api{};
    bool need_key{true};
    void collect(Frames& out) {
        for (;;) {
            Output f;
            check(api->decode_get_frame(ctx.value, &f.value), "decode_get_frame");
            if (!f.value) break;
            if (mpp_frame_get_info_change(f.value)) {
                // Internal allocation: MPP owns the decode surfaces; only CPU copies escape.
                check(api->control(ctx.value, MPP_DEC_SET_INFO_CHANGE_READY, nullptr), "info change");
            } else if (!mpp_frame_get_discard(f.value) && !mpp_frame_get_errinfo(f.value)) {
                out.push_back(copy_frame(f.value));
            }
        }
    }
  public:
    MppDecoder() {
        check(mpp_create(&ctx.value, &api), "create");
        check(mpp_init(ctx.value, MPP_CTX_DEC, MPP_VIDEO_CodingHEVC), "initialize HEVC");
    }
    Frames poll() override { Frames out; collect(out); return out; }
    Frames push(const AccessUnit& au) override {
        if (au.discontinuity && !need_key) {
            check(api->reset(ctx.value), "reset after transport gap");
            need_key = true;
        }
        if (need_key && !is_random_access(au.bytes)) return {};
        need_key = false;
        Packet pkt;
        check(mpp_packet_init(&pkt.value, const_cast<uint8_t*>(au.bytes.data()), au.bytes.size()), "packet");
        mpp_packet_set_pts(pkt.value, au.pts_us);
        Frames out;
        auto deadline = std::chrono::steady_clock::now() + 1s;
        for (;;) {
            auto ret = api->decode_put_packet(ctx.value, pkt.value);
            if (ret != MPP_ERR_BUFFER_FULL) { check(ret, "decode_put_packet"); break; }
            collect(out);
            if (std::chrono::steady_clock::now() >= deadline)
                throw std::runtime_error("MPP input queue stalled");
            std::this_thread::sleep_for(1ms);
        }
        collect(out);
        return out;
    }
};
}
std::unique_ptr<StreamDecoder> make_mpp_decoder() { return std::make_unique<MppDecoder>(); }
}
