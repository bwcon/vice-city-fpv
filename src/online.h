// The lists of tracks and of spots from players on the mod's web page. Each is
// fetched when the player opens its list in a menu, and at no other time.
// Nothing about the player is sent. Script fiber only.
#pragma once

#include <string>

namespace online {

// Fetches the list in the background, unless it is new already or
// [Race] OnlineTracks=0.
void refresh();
// Every tick of the menu. True: a list of tracks came, race::tracks() has it
// now. A list of spots that came goes to take_spots here too.
bool tick();
// What the menu says about it.
std::string status();
// Before the mod unloads: waits for the downloads to end.
void stop();

// The same for the spots from players, under the same switch.
void refresh_spots();
std::string spots_status();
// nav.cpp puts its nav::take_spot_list here: a newer list in, how many spots
// are new out, -1: no list. Null (a test without nav): no spots are fetched.
extern int (*take_spots)(const std::string &text);

// The text at an address, false without one. A test puts its own here.
extern bool (*fetch)(const std::string &url, std::string &text);

}  // namespace online
