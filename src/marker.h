// The gates of the game's own drone races (a ring with a chevron in it), placed
// for our own tracks. Script fiber only.
#pragma once

#include "shv.h"

namespace marker {

// What a gate looks like, as the race sets it: the one after the next gate,
// the next gate, flown through, missed.
enum class State { Grey = 1, Pink = 2, Passed = 3, Missed = 4 };

// `heading` and `pitch` (up from level): degrees, the way through. `prev` and `next`: the gates before and
// after, for the chevron. `finish`: the race's finish gate, no chevron.
// `scale`: the game's gates mostly have 1.1. The marker's id, or 0 when the
// game has none to give (another build, or it refused).
int create_gate(const float pos[3], float heading, float pitch, const float prev[3], const float next[3], bool finish, float scale);
void set_state(int id, State state);
// Removes it and sets the id to 0.
void remove(int &id);

}  // namespace marker
