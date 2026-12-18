// The mod's own models: a 5" quad and two whoops with spinning propellers,
// and the pilot's goggles. The files are in mods\ViceCityFPV\models. prepare() makes them
// there from drone.pack and the player's own game (modelpack.h). Without them
// nothing here does anything, and the game's drone flies.
// Script fiber only.
#pragma once

#include <libfpv.h>

#include "shv.h"

namespace models {

// Every script tick, also on foot: makes the files in the background, once.
void prepare();
// Before the core is unloaded: ends that work.
void quit();

// Every flight tick. Gives the files to the game the first time, and creates
// the quad when they are in. `reach`: metres from the middle to a motor. True:
// the quad is there, hide the game's drone.
bool tick(const fpv_frame &frame, float reach, bool visible, float dt);
// True while the quad is there or on its way (its files are in, or the game takes them in): the game's drone stays
// unseen from its first frame, not only once tick() says so.
bool expected();
// The goggles on a ped's head and the radio in both hands; a none entity takes both off.
void wear(Entity pilot, bool goggles, bool radio);
// Where each sits: right, forward, up (metres) and degrees of tilt, for the tab's sliders. save: into the ini.
float *fit(bool radio);
void save_fit(bool radio);
// True while the radio's own two-handed pose runs or loads, so no other pose may start.
bool poses();
// The ghost of the best lap: the same quad, see-through. pos null: none. False: no own quad, use the game's.
bool ghost(const float *pos, const float *q, int alpha);
// True when the goggles are in or on their way, so the game's own headset can stay off.
bool have_goggles();
// Which drones fly: 0 ours in pink and cyan, 1 LeonidaFPV's. Any thread; a change in flight shows at once.
int look();
void set_look(int look);
// How far apart the hands hold the radio, metres more than in the game's pose, [Radio] HandSpread.
float *hand_spread();
void save_hand_spread();
// The flight ends: deletes what tick(), wear() and ghost() created.
void stop();

}  // namespace models
