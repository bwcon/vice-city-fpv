// Vice City's rotation order 2 angles as a quaternion {x, y, z, w}: the way back from shv::basis_to_euler. Heading
// about Z, then pitch about X, then roll about Y, in radians.
#pragma once
#include <cmath>

inline void euler_to_quaternion(float pitch, float roll, float heading, float q[4]) {
    const float sp = std::sin(pitch / 2), cp = std::cos(pitch / 2), sr = std::sin(roll / 2), cr = std::cos(roll / 2);
    const float sh = std::sin(heading / 2), ch = std::cos(heading / 2);
    q[0] = ch * sp * cr - sh * cp * sr;
    q[1] = ch * cp * sr + sh * sp * cr;
    q[2] = ch * sp * sr + sh * cp * cr;
    q[3] = ch * cp * cr - sh * sp * sr;
}
