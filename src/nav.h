// The compass strip and the pilot marker in the goggles view, and the player's saved spots. From LeonidaFPV's nav.rs and
// spots.rs by DeraFPV (GPL-3.0).
#pragma once

#include <string>
#include <vector>

#include "render.h"
#include "spot_code.h"

namespace nav {

// Render thread. Each only while its switch is on (hud.h). `home`: where the pilot stands, null for unknown.
void draw(ImDrawList *dl, render::api_runtime *runtime, const render::Rect &r, const fpv_frame &frame, const float *home);

// Saved spots: fpv-data\spots.txt, one "x y z heading name" line each. Any thread.
// x y z, heading (degrees), name; author and note only on a spot from players.
using Spot = spot_code::Spot;
std::vector<Spot> spots();
bool add_spot(const float at[4], const std::string &name);
bool rename_spot(size_t i, const std::string &name);
bool delete_spot(size_t i);
// Asks for the player to be put there; tick() does it. Only on foot, with no drone in the air.
void go_to(size_t i);
void go_to(const Spot &s);  // a spot from players

// Sharing, as the tracks do it (spot_code.h). The author is race::author().
bool copy_spot(size_t i);  // to the clipboard as one line of text
std::string paste_spots();  // spots from the clipboard into the own ones; says what happened
// Opens the form on GitHub in the browser with as many of these spots as fit,
// those not sent before first. The player reads it there and sends it, or
// not: the mod sends nothing.
std::string submit_spots(const std::vector<size_t> &which);
// The spots from players: spots\spots.txt that comes with the mod, and the newer
// list from the web page (online.h) in fpv-data. Only read. `search`: only
// those with it in the name or the area, any case.
std::vector<Spot> player_spots(const std::string &search = "");
// The newer list from the web page. How many spots are new, or -1: no list.
int take_spot_list(const std::string &text);
// The player is on the way to a spot whose ground is not there yet: no launch. Script fiber.
bool going();
// Script fiber, every tick.
void tick();
// Script fiber, core unload: a player who still waits for the ground is let go.
void let_go();

}  // namespace nav
