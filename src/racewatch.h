// Watches for the game's drone races: the player seated in the race drone
// (dzy200). Logs it, and the drone's path while seated, to learn how the races
// work before libfpv takes the drone over.
#pragma once

#include "shv.h"

namespace racewatch {

// Script fiber, every tick while the mod's own drone is not out. True while
// the player sits in a race drone.
bool tick();

// The race drone the player sits in, or none.
Entity current();

// True once, on the check after the player sat down in a race drone.
bool just_entered();

}  // namespace racewatch
