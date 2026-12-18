// The O4 style OSD: the layout of a digital goggles system, drawn from libfpv's frame. Ported from LeonidaFPV's DjiOsd.hx
// and dji.rs by DeraFPV (GPL-3.0). Render thread only.
#pragma once

#include "render.h"

namespace o4osd {

struct Extra {
    double flight_seconds = 0;  // since the launch
    double armed_seconds = 0;   // since the drone armed
    float rc_quality = 1;       // the radio link: the part of its packets that arrive, 0 to 1
    bool recording = false;     // the DVR runs
    float home[3] = {};  // where the pilot stands
    bool have_home = false;
    bool radio_ok = true;
    bool racing = false;  // the race clock or the trick wheel is at the right: no camera ladder
};
// Over the picture `r` of the goggles view.
void draw(ImDrawList *dl, render::api_runtime *runtime, const render::Rect &r, const fpv_frame &frame, const Extra &extra);

}  // namespace o4osd
