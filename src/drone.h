// The FPV drone session: libfpv drone + scripted game camera.
#pragma once

#include <libfpv.h>

#include <cstdint>

#include "shv.h"

namespace drone {

// Launches the drone in front of the player, or returns to the player.
// Script fiber only.
void toggle();

// Takes over a drone race's own drone: libfpv flies it from where it sits,
// with the player still seated in it, so the race keeps its gates and timer.
// F3 again, or leaving the drone, hands it back. Script fiber only.
void take_over(Entity race_drone);

// Once per script tick. Script fiber only.
void tick();

bool active();

// Ends the flight with the player standing under the drone (Y key). Script fiber only.
void move_player_here();

// A snapshot for the ReShade tab. Any thread.
struct Status {
    bool loaded = false;
    bool flying = false;
    bool needs_setup = false;
    char device[128] = {};  // fpv_input_status.device_name size
    float position[3] = {};
    float speed_kmh = 0;
    float fov = 0;
    float near_clip = 0;
    char arming[96] = {};  // fpv_frame.arming_disable_text size
};
Status status();

// Copies the latest frame for the OSD; false when no drone is flying, a
// third-person camera is on, or the pilot's OSD switch hides it. Any thread.
bool osd_frame(fpv_frame *out);

// The drone's model and the rotation added to its pose (x, y, z, w), for the
// race ghost; 0 when no model is spawned. Script thread.
uint64_t prop_model(float yaw[4]);

// Seconds since this flight's launch, for the goggles' recording timer. Any thread.
double flight_seconds();

// Flight options in ViceCityFPV.ini [Drone], shown as checkboxes in the tab. Any thread.
enum Option {
    NewPropsOnDisarm,  // bent props are swapped when the drone disarms (off: full realism)
    RepairOnArm,       // arming gives a full repair: props, motors and battery
    LedLights,         // Betaflight's LED strip shown on the drone, with its glow
    OptionCount
};
bool option(Option o);
void set_option(Option o, bool on);

// Betaflight's home point at every arm (gps_set_home_point_once = OFF), or
// only at the first. Not before libfpv is loaded. Any thread.
bool home_on_every_arm();
void set_home_on_every_arm(bool on);

// Values for ViceCityFPV_Lens.fx. Any thread.
struct LensState {
    bool active = false;  // FPV view of a flying drone
    float k1 = 0, k2 = 0;
    float noise = 0, breakup = 0;
    bool digital = false;  // HD OSD mode: a digital link's look
};
LensState lens_state();

}  // namespace drone
