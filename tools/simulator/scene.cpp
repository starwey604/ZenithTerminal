#include "scene.hpp"
#include <algorithm>
#include <cmath>

void CameraRig::advance(std::uint32_t keys, double dx, double dy, float seconds) {
    yaw = std::remainder(yaw + dx * .0025, 2.0 * PI);
    pitch = std::clamp(pitch - static_cast<float>(dy * .0025), -1.35f, 1.35f);
    const float forward = int(bool(keys & 1)) - int(bool(keys & 2)); // W, S
    const float right = int(bool(keys & 8)) - int(bool(keys & 4));   // D, A
    const float distance = 4.f * seconds / std::max(1.f, std::hypot(forward, right));
    x = std::clamp(x + distance * (std::sin(yaw) * forward + std::cos(yaw) * right), -13.4f, 13.4f);
    z = std::clamp(z + distance * (-std::cos(yaw) * forward + std::sin(yaw) * right), -18.4f, 18.4f);
}
Camera3D CameraRig::camera() const {
    constexpr float h = 1.25f;
    return {{x, h, z},
            {x + std::sin(yaw) * std::cos(pitch), h + std::sin(pitch), z - std::cos(yaw) * std::cos(pitch)},
            {0, 1, 0},
            62,
            CAMERA_PERSPECTIVE};
}

namespace {
constexpr Color sky{191, 217, 220, 255}, concrete{179, 181, 164, 255}, wall{64, 84, 89, 255},
    ink{36, 54, 60, 255}, chalk{234, 232, 207, 255}, orange{231, 115, 63, 255}, teal{64, 159, 153, 255};
void box(float x, float y, float z, float w, float h, float d, Color c) { DrawCube({x, y, z}, w, h, d, c); }
void post(float x, float z, float h, Color c) {
    box(x, .007f, z, .97f, .014f, 1.05f, wall);
    box(x, h / 2, z, .55f, h, .55f, c);
    box(x, h * .73f, z, .56f, .16f, .56f, chalk);
    box(x, h + .055f, z, .62f, .11f, .62f, ink);
}
// Seven-segment bay numbers sit on the wall, not on the camera or HUD.
void digit(float x, float y, int mask) {
    constexpr float z = -18.79f;
    for (int i = 0; i < 7; ++i)
        if (mask & (1 << i)) {
            constexpr float ox[]{0, .33f, .33f, 0, -.33f, -.33f, 0};
            constexpr float oy[]{.78f, .39f, -.39f, -.78f, -.39f, .39f, 0};
            bool horizontal = i == 0 || i == 3 || i == 6;
            box(x + ox[i], y + oy[i], z, horizontal ? .66f : .14f, horizontal ? .14f : .78f, .05f, chalk);
        }
}
} // namespace
void draw_yard(Camera3D camera) {
    ClearBackground(sky);
    BeginMode3D(camera);
    DrawPlane({0, 0, 0}, {29, 39}, concrete);
    for (int j = -18; j <= 18; j += 2)
        DrawLine3D({-14, .009f, float(j)}, {14, .009f, float(j)}, {130, 146, 143, 255});
    for (int i = -14; i <= 14; i += 2)
        DrawLine3D({float(i), .009f, -19}, {float(i), .009f, 19}, {130, 146, 143, 255});
    for (float x : {-3.f, 3.f})
        box(x, .012f, 0, .09f, .018f, 38, chalk);
    for (int z = -17; z < 19; z += 3)
        box(0, .012f, float(z), .13f, .018f, 1.15f, chalk);
    for (float x : {-14.f, 14.f}) {
        box(x, .68f, 0, .35f, 1.36f, 38, wall);
        box(x, 1.32f, 0, .38f, .1f, 38, chalk);
    }
    box(0, 1, -19, 28, 2, .35f, wall);
    box(0, .7f, 19, 28, 1.4f, .35f, wall);
    for (int i = 0; i < 3; ++i) {
        float x = (i - 1) * 11.5f;
        box(x, 1.9f, -19, 6, 3.8f, .35f, ink);
        box(x, 3.78f, -19, 6, .15f, .38f, i == 0 ? orange : i == 2 ? teal : chalk);
        digit(x - .52f, 2, 63);
        digit(x + .52f, 2, i == 0 ? 6 : i == 1 ? 91 : 79);
    }
    post(-2.4f, .7f, 2.25f, orange);
    post(4, -3.3f, 2.9f, teal);
    post(-6.4f, -8, 2.9f, teal);
    post(2.2f, -12, 1.8f, orange);
    post(8, 6, 1.9f, orange);
    post(-4.7f, 13, 2.3f, teal);
    EndMode3D();
}
