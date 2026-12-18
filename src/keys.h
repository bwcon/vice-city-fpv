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
    RaceNext,    // close the track / open it again
    Headlights,  // off, on, bright, auto
    RaceStart,   // the loaded track: to its start, or start again
    Tracks,      // the track menu
    Calm,        // people calm down, on / off
    Freestyle,   // record a freestyle challenge / save it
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

// ViceHook's own key events, a second source next to GetAsyncKeyState (which
// once missed F3 mid-flight with other mods loaded, 2026-12-10).
// listen(): script fiber, once per core load; forget() before it unloads.
void listen();
void forget();
// One press of vk from either source: `seen` is GetAsyncKeyState's edge this
// tick. ViceHook's report of the same press, a tick early or late, counts once.
bool merge_press(int vk, bool seen);
// For the tab's "press a key": the last key that ViceHook saw go down since the last call, 0 for none. Any thread.
int last_press();
// Script fiber, end of every tick: unclaimed presses expire.
void end_tick();

}  // namespace keys
