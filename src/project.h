// Where a point in the world is on the screen, through the FPV lens effect
// (shaders/ViceCityFPV_Lens.fx). No game calls: tests/gates_check.cpp runs it.
#pragma once
#include <cmath>

namespace project {

struct View {
    float pos[3], forward[3], right[3], up[3];
    float fov;            // vertical, degrees, of the game's camera
    float x0, y0, w, h;   // the picture's rectangle in window pixels
    float k1 = 0, k2 = 0;  // the lens effect's, 0 without it
};

// The way the camera looks on the map, degrees: 0 north (y), 90 east (x). Straight up or down its own up says which way,
// so that a compass holds still in a dive.
inline float heading(const float forward[3], const float up[3]) {
    float x = forward[0], y = forward[1];
    if (std::fabs(forward[2]) > 0.94f) {  // within 20 degrees of it
        const float s = forward[2] < 0 ? 1.0f : -1.0f;
        x = up[0] * s, y = up[1] * s;
    }
    return std::atan2(x, y) * 57.2957795f;
}

// The effect shows at radius r (1 at the corners) what the game drew at
// r * bend(r).
inline float bend(const View &v, float r) {
    const float r2 = r * r, all = 1 + v.k1 + v.k2;
    return (1 + v.k1 * r2 + v.k2 * r2 * r2) / (all > 0.05f ? all : 0.05f);
}

// False for a point behind the camera.
inline bool to_screen(const View &v, const float p[3], float &x, float &y) {
    float d[3], fx = 0, fy = 0, z = 0;
    for (int i = 0; i < 3; ++i) d[i] = p[i] - v.pos[i];
    for (int i = 0; i < 3; ++i) fx += d[i] * v.right[i], fy += d[i] * v.up[i], z += d[i] * v.forward[i];
    if (z < 0.1f) return false;
    const float t = std::tan(v.fov * 0.5f / 57.2957795f), aspect = v.w / v.h;
    // from the middle, in picture heights; the picture is as high as the game's
    // image, and shows its centre when it is narrower
    float cx = fx / (z * t) * 0.5f, cy = -fy / (z * t) * 0.5f;
    const float corner = 0.5f * std::sqrt(aspect * aspect + 1);  // picture heights from the middle to a corner
    const float from = std::sqrt(cx * cx + cy * cy) / corner;
    if ((v.k1 != 0 || v.k2 != 0) && from > 1e-4f) {
        float lo = 0, hi = 4;  // ponytail: bisection; the bend grows with r for a fisheye
        for (int i = 0; i < 24; ++i) {
            const float mid = (lo + hi) / 2;
            (mid * bend(v, mid) < from ? lo : hi) = mid;
        }
        cx *= lo / from, cy *= lo / from;
    }
    x = v.x0 + v.w * 0.5f + cx * v.h;
    y = v.y0 + v.h * 0.5f + cy * v.h;
    return true;
}

}  // namespace project
