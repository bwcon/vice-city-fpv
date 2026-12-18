// The pilot's gear while the drone flies: FPV goggles on the player's head and
// the radio in both hands (a looping two-handed hold). A hat or glasses come
// off for the flight and go back on after.
#pragma once

#include "shv.h"

namespace gear {

enum Item { Goggles, Radio, ItemCount };

// Script thread: at launch, every flight tick, and at landing.
void start(Entity ped);
void tick(Entity ped);
void stop(Entity ped);

// [Goggles] and [Radio] in ViceCityFPV.ini, shown in the tab. Any thread.
struct Placement {
    bool show = true;
    float offset[3] = {0, 0, 0};    // metres, in the bone's axes
    float rotation[3] = {0, 0, 0};  // degrees
};
const char *label(Item item);
Placement placement(Item item);
void set_placement(Item item, const Placement &p, bool save);

// How the player holds the radio ([Radio] Pose): each pose has its own hand
// and default placement; choosing one resets the radio's placement to it.
int pose_count();
const char *pose_label(int pose);
int radio_pose();
void set_radio_pose(int pose);

// The goggles' colour ([Goggles] Color); a new colour swaps the goggles live.
int colour_count();
const char *colour_label(int colour);
int goggles_colour();
void set_goggles_colour(int colour);

}  // namespace gear
