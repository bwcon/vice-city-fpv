// The game's own load savings for a drone flight: a content pack its drone
// script loads, by its name an optimization. Script fiber only.
#pragma once

namespace racepack {

// Every flight tick with true; false at the landing gives it back. Not for a
// takeover: the game's script has loaded it there. [View] RacePack=0: without.
void tick(bool flying);
// Switches it in flight, to compare; saved. What is on now, for a message.
const char *toggle();
bool on();

}  // namespace racepack
