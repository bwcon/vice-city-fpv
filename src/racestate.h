// Reads the game's own drone race state from its script memory, read only.
// The changes go to the log, and a retry resets the mod's quad with the race.
// Found by the Mission Replay work (class and offsets from the game's
// `dronerace` script, build 1.0.2.1).
#pragma once

namespace racestate {

enum State { Setup, WaitCamera, Prepare, Countdown, Racing, Reset, Finished, Results, Quit, Over, Unknown = -1 };

// Script fiber, every tick. `seated`: the player sits in a race drone, flown by
// the game or by the mod. Starts and stops the reader's own thread.
void tick(bool seated);
// Stops the reader (the mod unloads).
void stop();
// Any thread. Unknown without a race, or on another game build.
State state();
int target_ms();  // the race's target time from the van's menu, 0 unknown
int time_ms();  // the game's own race time, 0 until the finish
int route();  // 0 free flight, 1 to 3 a race, -1 unknown

}  // namespace racestate
