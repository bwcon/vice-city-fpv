// GTA's wind speed and direction to libfpv's weather wind (src/wind.h).
#include <cassert>
#include <cmath>
#include <cstdio>

#include "../src/wind.h"

int main() {
    auto near = [](float a, float b) { return std::fabs(a - b) < 1e-3f; };
    float v[2];
    // 8 along an unnormalised north-east direction: 8 m/s, split evenly
    wind::to_velocity(8, 2, 2, 0, v);
    assert(near(v[0], 5.657f) && near(v[1], 5.657f));
    // dead calm: the 0.5 m/s floor, still along the game's direction
    wind::to_velocity(0, 0, -1, 0, v);
    assert(near(v[0], 0) && near(v[1], -0.5f));
    // no direction: the fallback angle (pi/2 = towards north)
    wind::to_velocity(4, 0, 0, 1.5707963f, v);
    assert(near(v[0], 0) && near(v[1], 4));
    // garbage from the game: NaN is calm, a huge value is capped at 20
    wind::to_velocity(NAN, 1, 0, 0, v);
    assert(near(v[0], 0.5f));
    wind::to_velocity(1e6f, 1, 0, 0, v);
    assert(near(v[0], 20));
    std::puts("wind_check ok");
}
