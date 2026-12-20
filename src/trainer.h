// The trick trainer in the game: the lessons (trick files, lesson.h), the one that runs, its panel in the goggles view.
#pragma once

#include <string>
#include <vector>

#include "lesson.h"
#include "render.h"

namespace trainer {

struct Info {
    lesson::Lesson lesson;
    bool done;  // three clean tries in a row
};
// The files in tricks\ that come with the mod, then the player's own in fpv-data\tricks, by level. Script fiber; `again`
// reads them from the disk.
std::vector<Info> lessons(bool again = false);

// A lesson goes on over landings and resets, until stop(). It closes the loaded track. "": it began, else why not.
std::string start(const std::string &name);
void stop();
std::string current();  // the name of the lesson, "" for none. Any thread.

// Script fiber, every flight tick. `here` false: one of the game's own races, or a reset that still waits.
void tick(const fpv_frame &frame, float dt, bool here);
// True once for each clean try: the caller plays a sound.
bool take_ping();

// Render thread, over the picture.
void draw(ImDrawList *dl, render::api_runtime *runtime, const render::Rect &r);

}  // namespace trainer
