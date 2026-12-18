// The game's HUD while the mod's own drone flies: as in the game's drone races,
// with the altimeter in place of the map. Script fiber only.
#pragma once

namespace gamehud {

// Every flight tick with true; false at the landing. [View] GameHud: 0 leaves
// the HUD alone, 1 the HUD of the race's countdown, 2 (default) of the race.
void tick(bool flying);
// Num *: the next of the three, saved. Its name, for a message.
const char *next();

}  // namespace gamehud
