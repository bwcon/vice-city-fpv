// The mod's hotkeys, each one rebindable in the ReShade tab and saved in
// ViceCityFPV.ini [Keys] (Launch=F3 and so on). Keys that LarpCity or
// ViceHook own cannot be chosen.
#pragma once

namespace keys {

enum Action {
    Launch,      // launch / land
    Camera,      // FPV, chase, line of sight
    Respawn,
    MovePlayer,  // move the player to the drone
    OsdStyle,    // analog / HD OSD
    Goggles,     // the goggles bezel
    NewProps,
    RaceRecord,  // record a race / save it
    RaceGate,    // mark a gate while recording
    RaceUndo,    // remove the last gate
    RaceFinish,  // finish here (a point to point race)
    RaceNext,    // next race / off
    ActionCount
};

// The key (a Windows virtual-key code) of an action. Any thread.
int vk(Action a);
// Rebinds an action and saves it. False (nothing changes) for a key that
// LarpCity or ViceHook own; `why` names the owner.
bool set(Action a, int vk, const char **why);
// Puts every action back on its default key and saves them.
void reset();

const char *label(Action a);
// "F3", "C", "Num 5"...
const char *name(int vk);
// Who else uses this key, or null: LarpCity and ViceHook (not allowed) or
// Kerosene's defaults under LarpCity (allowed, but they clash).
const char *owner(int vk, bool *blocked);

}  // namespace keys
