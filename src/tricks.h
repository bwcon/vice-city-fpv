// Freestyle tricks in flight: feeds the detector (trick_rules.h) and draws the combo in the goggles view.
#pragma once

#include <vector>

#include "render.h"
#include "trick_rules.h"

namespace tricks {

// Script fiber, every flight tick. `counting` false (one of the game's races, a lap of our own): the combo waits at zero.
void tick(const fpv_frame &frame, float dt, bool counting);
// The frame as the detector takes it, without what is around the drone.
Pose pose_of(const fpv_frame &frame);
// What landed since the last call. Script fiber.
std::vector<Landed> take();
// The drone was put elsewhere: the running combo is dropped.
void reset();
// True once for each trick that landed (a double, a skim's start too): the caller plays a sound. Any thread.
bool take_ping();
// A challenge starts: the score goes to zero. score(): with the combo that still runs.
void start_run();
int score();

// True while the wheel is at the right edge of the picture. Any thread.
bool wheel();
// Render thread, over the picture.
void draw(ImDrawList *dl, render::api_runtime *runtime, const render::Rect &r);
// One trick's tag, `h` pixels high, its left edge at x, its middle at y. Returns its width.
float tag(ImDrawList *dl, render::api_runtime *runtime, int trick, int count, float x, float y, float h, float alpha = 1);

}  // namespace tricks
