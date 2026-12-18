// The FPV drone session: libfpv drone + scripted game camera.
#pragma once

#include "project.h"

#include <libfpv.h>

#include <cstdint>
#include <string>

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
    bool keyboard = true;  // no radio or gamepad flies
    bool lost = false;     // the radio was unplugged or is off
    char device[128] = {};  // fpv_input_status.device_name size
    float sticks[4] = {0, 0, -1, 0};  // roll, pitch, throttle, yaw now, also on foot and while the flight waits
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

// How high the headlights shine: degrees above the frame's nose, -30 to +65, [Drone] HeadlightAngle; and into the ini.
float *headlight_angle();
void save_headlight_angle();
// Old 0..1 slider for the same angle (0 = -30, 1 = +65), until menu.cpp and tab.cpp use headlight_angle().
float *aim_headlights();
void save_headlight_aim();

// True when the mod's own quad flies, not the game's drone; and its see-through copy for the race ghost,
// pos null for none. Script thread.
bool own_model();
void own_ghost(const float *pos, const float *q, int alpha);

// The race status for the goggles view in one of the game's races: time, gate
// and target time. `medal`: medals::Medal for its colour, -1 none. Any thread.
bool race_hud(char *line, size_t size, int *medal);

// The game camera as it is now, for drawing in the world: position, axes and
// field of view. False without a flight. Any thread.
bool camera_view(project::View *view);

// Seconds since this flight's launch, for the goggles' recording timer. Any thread.
double flight_seconds();
// Seconds since the drone armed, 0 when it is not. Any thread.
double armed_seconds();
// The radio link, 0 (lost) to 1. Any thread.
float rc_quality();

// Flight options in ViceCityFPV.ini [Drone], shown as checkboxes in the tab. Any thread.
enum Option {
    NewPropsOnDisarm,  // bent props are swapped when the drone disarms (off: full realism)
    RepairOnArm,       // arming gives a full repair: props, motors and battery
    LedLights,         // Betaflight's LED strip shown on the drone, with its glow
    // Blocks, freezes and snow in the goggles when the video signal is weak
    // (distance, buildings). Off: always a clean picture.
    VideoBreakup,
    CalmPeople,  // people reactions are off: see reactions() below, and set that
    OptionCount
};
bool option(Option o);
void set_option(Option o, bool on);
// Do people react to the drone at all (Num *)? Off: they do not see it, no wanted level, no crimes, no panic. It works at
// once, in each type below. Stored as [Drone] CalmPeople, the other way round. Set shows a badge. Any thread.
bool reactions();
void set_reactions(bool on);
// And how they react, [Drone] Reactions. Set shows a badge, and turns the reactions on. Any thread.
enum People {
    PeopleCalm,    // they look at it, but it hurts nobody and the police stay away
    PeopleNormal,  // they look at it and get hurt by it (peds.cpp)
    PeopleRace,    // the game's own drone race logic: the player sits in the hidden drone, a stand-in stays. From the next launch.
    PeopleCount
};
int people();
void set_people(int mode);
bool race_waits();  // PeopleRace is chosen, but this flight began without it: it needs a new start
// The game's own reactions are at work in this flight (a race, or
// PeopleRace): the mod tells nobody what to do.
bool game_reactions();
// After a seated flight, until the player stands on loaded ground again.
bool leaving();
void leave_now();  // at once, when the mod unloads
// The mod flies a race's own drone.
bool in_race();
// Our own tracks work in this flight: not in one of the game's races. Any thread.
bool own_tracks();
// "on foot", or the view of the flight. Script fiber.
const char *view_name();
// The drone's place in game coords; false without one.
bool position(float out[3]);
// Where the pilot of this flight stands, or on foot the player: x y z and the
// way they look in degrees. Script fiber only.
bool pilot_spot(float out[4]);
// The drone that flies, or flies next, by its libfpv preset name; "" before libfpv is loaded.
std::string preset();
// Changes it, also in flight. Kept by libfpv. Script fiber only.
bool set_preset(const char *name);
// The drones of this mod (drones/quad): each has a model and an OSD of its own, which set_preset() chooses too. The
// player can change both after it. Its [Models] Look, or -1 for any other drone.
int own_look(const std::string &name);
// The same for the overlay. Any thread; false without a flight.
bool home(float out[4]);
// Off, on, bright, auto: the menu. Any thread.
int headlights();
void set_headlights(int mode);
// The beam's shape, [Drone] HeadlightType; H goes through them and off. Choosing one turns the lights on. Any thread.
enum Beam { BeamFlood, BeamSpot, BeamWide, BeamOffRoad, BeamCount };
// What the drone's LEDs show, a number of leds::kColors (led_color.h). 0: as set up in Betaflight.
int led_color();
void set_led_color(int color);
int headlight_beam();
void set_headlight_beam(int beam);
// Betaflight's buzzer sounds: the pilot's switch, or a warning.
bool buzzer();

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
