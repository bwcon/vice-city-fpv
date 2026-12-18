// The sounds of the game's drone races, for our own tracks. Script fiber only,
// and never under a lock.
#pragma once

#include <cstdint>

namespace racesound {

enum Sound : uint32_t {
    Three = 0xA400C7F3,     // joaat("3"), checked in racesound.cpp with the others
    Two = 0x91AA2346,       // joaat("2")
    One = 0x806B80C9,       // joaat("1")
    Go = 0xDB40C277,        // joaat("go")
    Gate = 0x1207F876,      // the engine plays it at every gate passed
    Finish = 0xFD230E8F,    // with the result
    FinishBest = 0x76B23506,  // with a better one
};

// Every flight tick: loads the race's sounds once, they stay in memory.
void tick();
void play(Sound s);

}  // namespace racesound
