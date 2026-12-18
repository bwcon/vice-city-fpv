// The game's weather wind for the drone: libfpv's fpv_wind_set (bwcon fork,
// DECISIONS D30) fed from GET_WIND_SPEED and the wind's direction, so the
// quad leans into the same wind that moves the trees. libfpv adds the gusts,
// the height profile and the lee of buildings. Script fiber only.
#pragma once

#include <algorithm>
#include <cmath>

namespace wind {

// [Drone] Wind in ViceCityFPV.ini, 1 by default. libfpv's own switch
// (F8 > Fly > Wind, settings.json "windEnabled") still wins: with it off
// libfpv ignores what tick() sends. libfpv has no getter for it, so on()
// shows only the mod's half.
bool on();
void set_on(bool on);
// [Drone] WindShelter, 1 by default: buildings and walls block the wind. It costs libfpv's collision probes, about 8
// more a frame in the city; off: the same wind everywhere, no extra probes.
bool shelter();
void set_shelter(bool on);

// Every flight tick; works once a second. Calm air while off or in the
// game's own races (drone::in_race()).
void tick();

// GTA's wind speed as m/s, east and north, the way the air moves: speed
// along (dx, dy); no usable direction = the `fallback` angle (radians, CCW
// from east). Never below 0.5 m/s, as libfpv's San Andreas case study found:
// real air is never dead still and a dead-calm weather felt wrong up high.
// ponytail: GTA V's SET_WIND_SPEED clamps to 0..12 and reads as m/s, so 1:1;
// retune from the log ("wind:" lines) after an in-game test.
inline void to_velocity(float speed, float dx, float dy, float fallback, float out[2]) {
    if (!(speed >= 0)) speed = 0;  // NaN too
    speed = std::min(std::max(speed, 0.5f), 20.0f);
    const float len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 1e-3f)) {
        dx = std::cos(fallback);
        dy = std::sin(fallback);
    } else {
        dx /= len;
        dy /= len;
    }
    out[0] = dx * speed;
    out[1] = dy * speed;
}

}  // namespace wind
