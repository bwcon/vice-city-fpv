// The mod's app on the game's phone: one more tile on the home screen. From LeonidaFPV's phone.rs by DeraFPV (GPL-3.0).
// Everything here is by fixed places in one game build: on any other build, or when a check fails, it does nothing.
#pragma once

namespace phone {

// Script fiber, once. [Phone] App in ViceCityFPV.ini: 1 on, 0 off (the default).
void install();
// Script fiber, every tick. True once when the player chose the tile.
bool take_launch();
// Before the core unloads: every hook out again.
void remove();
const char *state();  // for the log and the tab: "on", "off: another game build", ...

}  // namespace phone
