// A drone for the tests: it turns about its own axes as told, and moves with its velocity.
#pragma once

#include "../src/trick_rules.h"

constexpr float kTick = 1 / 60.0f;

// One tick of turning: pitch, roll, yaw in degrees a second.
inline void turn(tricks::Pose &p, float pitch, float roll, float yaw, float dt = kTick) {
    float *q = p.rotation;
    const float w[3] = {pitch / 57.29578f, roll / 57.29578f, yaw / 57.29578f};
    // the world's axes: w turned by q
    const float a[3] = {2 * (q[1] * w[2] - q[2] * w[1]), 2 * (q[2] * w[0] - q[0] * w[2]), 2 * (q[0] * w[1] - q[1] * w[0])};
    p.spin[0] = w[0] + q[3] * a[0] + q[1] * a[2] - q[2] * a[1];
    p.spin[1] = w[1] + q[3] * a[1] + q[2] * a[0] - q[0] * a[2];
    p.spin[2] = w[2] + q[3] * a[2] + q[0] * a[1] - q[1] * a[0];
    const float d[4] = {q[3] * w[0] + q[1] * w[2] - q[2] * w[1], q[3] * w[1] - q[0] * w[2] + q[2] * w[0], q[3] * w[2] + q[0] * w[1] - q[1] * w[0],
                        -q[0] * w[0] - q[1] * w[1] - q[2] * w[2]};
    float n = 0;
    for (int i = 0; i < 4; ++i) q[i] += d[i] * dt / 2, n += q[i] * q[i];
    for (int i = 0; i < 4; ++i) q[i] /= std::sqrt(n);
    for (int i = 0; i < 3; ++i) p.position[i] += p.velocity[i] * dt;
    p.altitude += p.velocity[2] * dt;
}
