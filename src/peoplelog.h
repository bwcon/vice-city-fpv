// A test tool: records how people near the player's car (or drone, or the
// player on foot) move, to learn how the game makes them react. Num . starts
// and stops it, [Debug] PeopleLog=1 records every flight. The buzzer switch
// marks a moment. Files: mods\ViceCityFPV\people\people-<date>-<time>.csv
#pragma once

namespace peoplelog {

// Script fiber, every tick. `drone`: the mod's drone in game coords, or null.
// `game_drone`: the player flies the game's own race drone.
void tick(const float *drone, bool game_drone, bool toggle, bool buzzer);
// A line in a running recording: what the mod did.
void note(const char *text);
// While it records, the mod doesn't take over a race drone by itself, so the
// game's own drone can be recorded too.
bool recording();
// Saves a running recording (the mod unloads).
void stop();

}  // namespace peoplelog
