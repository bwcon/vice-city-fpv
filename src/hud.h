// What the goggles view shows on top of the OSD: the player's choices, saved in ViceCityFPV.ini [View]. Any thread.
#pragma once

namespace hud {

enum Osd { Analog, Hd, O4, OsdCount };  // the O key goes through them
Osd osd();                // what the player chose, [View] OsdStyle; the look changes at once, also in the air
void set_osd(Osd style);  // the key, the menu
// Script fiber, every tick: libfpv's own style (its video system, for which Betaflight restarts) follows the choice. It
// refuses that while the drone is armed, so then it follows after the disarm.
void tick(bool armed);
void keep_osd();  // script fiber, after a quad was selected: the style libfpv took from it is not the player's choice
const char *osd_name(Osd style);  // "ANALOG", "HD", "O4 STYLE"

enum Switch {
    Tricks,   // freestyle tricks are counted and shown (not in races)
    Compass,  // the direction strip at the top
    Pilot,    // a marker where the pilot stands
    Crosshair,  // a cross in the middle of the O4 style's picture; Betaflight's OSDs have an element for it
    SwitchCount
};
bool on(Switch s);
void set(Switch s, bool on);

// [View] StickOverlayAt = bottom (the default) or top: where osd.cpp draws the stick overlay.
bool sticks_at_top();
void set_sticks_at_top(bool top);

}  // namespace hud
