#pragma once
#include <cstdint>
#include <raylib.h>

struct CameraRig {
    float x = 0, z = 9, yaw = 0, pitch = -0.07f;
    void advance(std::uint32_t keys, double dx, double dy, float seconds);
    Camera3D camera() const;
};
void draw_yard(Camera3D camera);
