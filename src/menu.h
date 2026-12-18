// The main menu: fly, realism, drone, OSD, tracks, freestyle, radio. Its look (the frosted panel, the pink to orange row, the
// teal switches, the sizes) is from LeonidaFPV's MenuPanel.hx by DeraFPV (GPL-3.0).
#pragma once

#include "render.h"

namespace menu {

// Every tick, on foot too: the keys and the pad, and what they change. Script fiber only.
void tick();
// Every frame, after osd::draw(). Render thread only.
void draw(render::api_runtime *runtime);
// ViceHook must not call into a core that unloads.
void forget();

// Opens it without its key: the phone app. Script fiber only.
void open();
// The player chose to start or to land the drone: true once. Script fiber only.
bool take_launch();

// Script fiber, every tick while a menu is open: the game's mouse look, shooting, aiming, weapon wheel and camera
// stop. menu::tick() calls it while this menu is open.
void block_game_controls();

// The keyboard belongs to the menu, and for a moment after it.
bool busy();
// The drone waits: the menu is open, or was just closed in flight.
bool holds();

}  // namespace menu
