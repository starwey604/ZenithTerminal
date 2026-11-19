#include "pixel_painter.hpp"

namespace zenith::ui {
void draw_video_status(void* pixels, int width, int height, int pitch, VideoStatus status) {
    detail::Canvas canvas(pixels, width, height, pitch);
    canvas.pixel_coordinates();
    pixel::Painter p{canvas, width/1920.f, height/1080.f, {}};
    if (status == VideoStatus::waiting)
        p.text(960, 514, "未收到图传", 4, pixel::amber, pixel::Painter::Align::center);
    if (status == VideoStatus::held) {
        p.fill({1652,44,220,56}, pixel::navy, 226);
        p.text(1762,56,"图传中断",3,pixel::amber,pixel::Painter::Align::center);
    }
    canvas.finish();
}
}
