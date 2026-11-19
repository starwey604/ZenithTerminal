#pragma once
#include "canvas.hpp"
#include "hud_glyphs.hpp"
#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>

namespace zenith::ui::pixel {
struct Box {
    float x, y, w, h;
    bool contains(float px, float py) const { return x <= px && px < x + w && y <= py && py < y + h; }
};
struct Color { Uint8 r, g, b; };
constexpr Color navy{10,20,29}, panel{11,22,31}, card{20,39,52}, edge{44,68,83};
constexpr Color ink{236,243,247}, muted{159,182,197}, mint{121,245,204};
constexpr Color red{255,146,148}, blue{143,195,255}, amber{255,205,120};
constexpr Color hover{34,66,74};

inline const detail::PixelGlyph& glyph_for(Uint32 code) {
    const auto it = std::ranges::lower_bound(detail::pixel_glyphs, code, {}, &detail::PixelGlyph::code);
    if (it != std::end(detail::pixel_glyphs) && it->code == code) return *it;
    return detail::pixel_glyphs['?' - ' ']; // All printable ASCII is present in order.
}

struct Painter {
    detail::Canvas& canvas;
    float sx, sy;
    enum class Align { left, center, right };
    std::vector<SDL_FRect> runs;

    SDL_FRect pixels(Box b) const {
        const float x = std::round(b.x * sx), y = std::round(b.y * sy);
        return {x, y, std::round((b.x + b.w) * sx) - x, std::round((b.y + b.h) * sy) - y};
    }
    void fill(Box b, Color c, Uint8 alpha = 255) {
        const auto r = pixels(b);
        canvas.rect(r.x, r.y, r.w, r.h, c.r, c.g, c.b, alpha);
    }
    void outline(Box b, Color body, Color stroke = edge, Uint8 alpha = 255) {
        fill(b, body, alpha);
        fill({b.x,b.y,b.w,1}, stroke);
        fill({b.x,b.y+b.h-1,b.w,1}, stroke);
        fill({b.x,b.y+1,1,b.h-2}, stroke);
        fill({b.x+b.w-1,b.y+1,1,b.h-2}, stroke);
    }
    void text(float x, float y, std::string_view s, int zoom = 2, Color c = ink, Align align = Align::left) {
        auto walk = [s](auto visit) {
            auto* cursor = s.data();
            auto len = s.size();
            while (const auto code = SDL_StepUTF8(&cursor, &len))
                visit(glyph_for(code));
        };
        if (align != Align::left) {
            int advance = 0;
            walk([&](const auto& glyph) { advance += glyph.advance; });
            x -= advance * zoom / (align == Align::center ? 2.0f : 1.0f);
        }
        runs.clear();
        walk([&](const auto& glyph) {
            for (int i = 0; i < glyph.run_count; ++i) {
                const auto run = detail::pixel_runs[glyph.first_run + i];
                const auto r = pixels({x + run.x * zoom, y + run.y * zoom,
                                       static_cast<float>(run.width * zoom), static_cast<float>(zoom)});
                if (r.w && r.h) runs.push_back(r);
            }
            x += glyph.advance * zoom;
        });
        canvas.glyph_runs(runs, c.r, c.g, c.b);
    }
    void centered(Box b, float y, std::string_view s, int zoom = 2, Color c = ink) {
        text(b.x + b.w / 2, y, s, zoom, c, Align::center);
    }
};

} // namespace zenith::ui::pixel
