// Watches for the game's drone races: the player seated in the race drone
// (dzy200). Logs it, and the drone's path while seated, to learn how the races
// work before libfpv takes the drone over.
#pragma once

namespace racewatch {

// Script fiber, every tick while the mod's own drone is not out. True while
// the player sits in a race drone.
bool tick();

}  // namespace racewatch
