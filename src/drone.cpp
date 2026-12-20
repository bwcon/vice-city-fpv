#include "drone.h"
#include "toast.h"
#include "racestate.h"
#include "hud.h"
#include "keys.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#include "audio.h"
#include "dvr.h"
#include "fpvapi.h"
#include "gates.h"
#include "gamehud.h"
#include "racepack.h"
#include "trackmenu.h"
#include "gear.h"
#include "led_color.h"
#include "lens.h"
#include "peds.h"
#include "peoplelog.h"
#include "log.h"
#include "menu.h"
#include "models.h"
#include "nav.h"
#include "medals.h"
#include "race.h"
#include "racesound.h"
#include "radio.h"
#include "render.h"
#include "shv.h"
#include "standin.h"
#include "trainer.h"
#include "tricks.h"
#include "wind.h"
#include "world.h"

namespace drone {
namespace {

constexpr float kRadToDeg = 57.2957795f;
constexpr float kNearClip = 0.2f;      // with clear space in front of the lens
constexpr float kMinNearClip = 0.02f;  // when the lens almost touches something
constexpr float kWidestAspect = 2.4f;  // frustum probes cover up to 21:9
constexpr float kMaxFov = 130.0f;      // the game clamps camera FOV here
constexpr int kRotationOrder = 2;      // what game scripts pass to SET_CAM_ROT (see basis_to_euler)
// joaat("DEFAULT_SCRIPTED_CAMERA"), the camera metadata game scripts create theirs from
constexpr Hash kDefaultScriptedCamera = 0x019286A9;

using fpvapi::fpv;

enum class View { Fpv, Chase, Los, Count };
constexpr uint32_t kMovePlayerAction = 1;  // F8 > Fly button id

extern bool g_borrowed_session;
void hold_player(bool hold);

std::string g_next_preset;  // chosen on foot: the next drone
std::string g_next_after;   // what libfpv had then
std::string selected_preset() {
    const char *name = fpvapi::loaded() && fpv.fpv_preset_selected ? fpv.fpv_preset_selected() : nullptr;
    return name ? name : "";
}
fpv_drone *g_drone = nullptr;
int g_cam = 0;
bool g_cam_shown = false;  // the game's picture is from g_cam
int g_player = 0;
Entity g_ped;
View g_view = View::Fpv;
float g_spawn_pos[3];
float g_pilot_spot[4];  // where the player launched: place, heading in degrees
float g_spawn_rot[4];
LARGE_INTEGER g_last_tick;
double g_first_sim_time = -1;  // sim clock at the first frame of this flight
bool g_was_armed = false;
struct OptionInfo {
    const char *key;
    bool fallback;
};
const OptionInfo kOptions[OptionCount] = {{"NewPropsOnDisarm", true}, {"RepairOnArm", true}, {"LedLights", true},
                                          {"VideoBreakup", true}, {"CalmPeople", false}};
std::atomic<int> g_people{-1};  // [Drone] Reactions, -1: not read from the ini yet
std::atomic<int> g_options[OptionCount] = {-1, -1, -1, -1, -1};  // -1: not read from the ini yet
std::atomic<int> g_home_every_arm{-1};               // -1: not read from Betaflight yet
fpv_frame g_frame{};
bool g_have_frame = false;  // g_frame is of this flight
float g_near_clip = 0, g_fov = 0;  // last values sent to the game, for the trace

std::mutex g_status_mutex;
Status g_status;

std::mutex g_osd_mutex;  // guards these for the render thread
fpv_frame g_osd_frame{};
float g_home[4];           // the pilot's place, for the overlay
bool g_have_home = false;
char g_race_line[96] = "";  // race_hud
project::View g_cam_view{};
bool g_have_cam_view = false;
int g_race_medal = -1;
bool g_osd_visible = false;
double g_flight_seconds = 0, g_armed_from = -1, g_armed_seconds = 0;
float g_rc_quality = 1;
LensState g_lens;
bool g_race_hinted = false;  // false at each takeover: the race start pop-up shows again
bool g_race_perfect = false;  // [Race] PerfectLink in a takeover: no RXLOSS, no breakup

// The visible quad: a game vehicle or object that follows libfpv's pose. No
// collision, so the world probes never hit it.
Entity g_prop;
// A race's own drone the mod flies (take_over), or none. Never deleted: it is
// the race's, and goes back to it when the flight ends.
Entity g_borrowed;
// A seated flight (PeopleRace), as in the game's own drones.
enum class Seat { No, Wanted, In };
Seat g_seat = Seat::No;
bool g_react = false;  // this flight: the race's setup around the mod's own drone (PeopleRace)
Entity g_react_ready;  // the model that has it
int g_seat_tries = 0;
Entity g_stand_in;             // the copy of the player at the launch spot
float g_exit_pos[3];           // where the player stands again after it (their root, about the hips)
float g_exit_heading = 0;
Entity g_left_prop;            // the drone the player still has to get out of; never deleted before
int g_leave_ticks = 0;         // > 0: leaving (leave_tick)
bool g_leave_placed = false;   // out of the drone and put at the exit, waiting for its ground
float g_prop_yaw[4] = {0, 0, 0, 1};  // model-to-drone yaw correction (ViceCityFPV.ini)

// The drone prop, at real scale: the game cannot scale an entity, so the
// quad's size class (its motor radius) picks the model. For now the game's own
// drones (kPropCandidates); the mod's own models come later.
enum SizeClass { Small, Five };
constexpr float kFiveInchMotorRadius = 0.07f;  // metres from the centre; 5" quads ~0.11
int g_size = -1;                               // the class g_prop was spawned for
Entity g_spin[4];                              // the 5" model's propellers
bool g_spins = false;                          // g_prop has them
// The 5" model's motor hubs, and how
// fast a prop may look to spin: faster aliases into a crawl at 60 fps.
constexpr float kHubX = 0.089f, kHubY = 0.069f, kHubZ = 0.005f;
constexpr float kMaxVisualRpm = 900.0f;

// Candidate drone models, tried in order: the first one in the game wins (the
// log lists which exist). Override with [Drone] Model= in ViceCityFPV.ini.
// Vice City's race drones (vehicles, the Planes archive): dzy200 is the one the
// drone races seat the player in.
const char *const kPropCandidates[] = {"dzy200", "dzy80"};

std::string ini_path() {
    return fpvlog::mod_dir() + "\\ViceCityFPV.ini";
}

// Where a launch spends its time: one line in the log once the first whole tick is over. A spawn waits for the game
// inside ViceHook, and the flight stands still until it is back.
double now_ms() {
    LARGE_INTEGER now, hz;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&hz);
    return double(now.QuadPart) * 1000 / double(hz.QuadPart);
}
struct Launch {
    double began = 0, last = 0;  // began 0: no launch is timed
    std::string steps;
    explicit Launch(double now = 0) : began(now), last(now) {}
};
Launch g_launch;
void launch_step(const char *what) {
    if (!g_launch.began) return;
    const double now = now_ms();
    char buf[64];
    std::snprintf(buf, sizeof buf, ", %s %.0f", what, now - g_launch.last);
    g_launch.steps += buf, g_launch.last = now;
}
void launch_done() {
    if (!g_launch.began) return;
    fpvlog::write("launch: %.0f ms in all%s", g_launch.last - g_launch.began, g_launch.steps.c_str());
    g_launch = Launch{};
}

struct DroneSettings {
    std::string model;        // [Drone] Model: empty = the candidate closest to TargetSize
    float yaw_offset = 0;     // [Drone] YawOffset, degrees
    float target_size = 0.30f;  // [Drone] TargetSize, metres across with props (a 5" quad)
};

std::string ini_get(const std::string &ini, const char *key, const char *fallback) {
    char buf[128];
    GetPrivateProfileStringA("Drone", key, fallback, buf, sizeof buf, ini.c_str());
    return buf;
}

DroneSettings read_settings() {
    const std::string ini = ini_path();
    DroneSettings s;
    // Writes any missing key with its default, so the file documents itself.
    auto value = [&](const char *key, const char *fallback) {
        std::string v = ini_get(ini, key, "\x01");
        if (v == "\x01") {
            WritePrivateProfileStringA("Drone", key, fallback, ini.c_str());
            v = fallback;
        }
        return v;
    };
    s.model = value("Model", "");
    s.yaw_offset = float(std::atof(value("YawOffset", "0").c_str()));
    s.target_size = float(std::atof(value("TargetSize", "0.30").c_str()));
    for (const OptionInfo &o : kOptions) value(o.key, o.fallback ? "1" : "0");
    return s;
}

// [View] BezelRect: the bezel image's opening as window fractions, from
// tools/key_bezel.py. The bezel itself is switched in the ReShade effect.
void read_bezel_rect() {
    const std::string ini = ini_path();
    char buf[96];
    GetPrivateProfileStringA("View", "BezelRect", "", buf, sizeof buf, ini.c_str());
    if (!buf[0]) {
        std::snprintf(buf, sizeof buf, "0.0560,0.0842,0.9440,0.9032");
        WritePrivateProfileStringA("View", "BezelRect", buf, ini.c_str());
    }
    float r[4];
    if (std::sscanf(buf, "%f,%f,%f,%f", &r[0], &r[1], &r[2], &r[3]) == 4) render::set_bezel_rect(r[0], r[1], r[2], r[3]);
}

// Largest horizontal extent of a model, metres.
float model_span(uint64_t key) {
    shv::Vec3 min{}, max{};
    shv::model_dimensions(key, min, max);
    float x = max.x - min.x, y = max.y - min.y;
    return x > y ? x : y;
}

uint64_t pick_prop_model(const DroneSettings &s, SizeClass size) {
    if (!s.model.empty()) {
        uint64_t key = shv::model_key(s.model.c_str());
        if (shv::model_valid(key)) return key;
        fpvlog::write("drone model '%s' from ViceCityFPV.ini is not in the game", s.model.c_str());
    }
    // ponytail: one model for every size until the mod has its own 5" and whoop
    // models. dzy200, the drone races' own drone, looks closest to a 5" quad
    // (dzy80 is a crude whoop); TargetSize waits for those models.
    (void)size;
    for (const char *name : kPropCandidates) {
        uint64_t key = shv::model_key(name);
        if (shv::model_valid(key)) {
            fpvlog::write("drone model %s", name);
            return key;
        }
        fpvlog::write("drone model candidate %s: missing", name);
    }
    return 0;
}

void spawn_prop(const float pos[3], SizeClass size) {
    const DroneSettings s = read_settings();
    const float yaw_offset = s.yaw_offset;
    float half = yaw_offset * 0.5f / kRadToDeg;
    g_prop_yaw[0] = 0, g_prop_yaw[1] = 0, g_prop_yaw[2] = std::sin(half), g_prop_yaw[3] = std::cos(half);

    uint64_t model = pick_prop_model(s, size);
    if (!model) {
        fpvlog::write("no drone model found: the drone flies invisible");
        return;
    }
    if (!shv::load_model(model)) {
        fpvlog::write("drone model %016llX did not load", (unsigned long long)model);
        return;
    }
    // ViceHook spawns vehicles (the race drones) and objects; each waits for the game.
    const bool as_vehicle = shv::model_is_vehicle(model);
    Entity e = shv::spawn_model(model, shv::vec(pos));
    shv::release_model(model);
    if (!e.valid()) return;
    g_prop = e;
    // Our own quad flies or is on its way: the game's drone is never drawn, not even the frame before update_prop
    // decides (it showed at the top of the screen before the goggles view).
    if (models::expected()) ENTITY::SET_ENTITY_VISIBLE(g_prop, false);
    ENTITY::SET_ENTITY_COLLISION(g_prop, false, false, false);
    ENTITY::FREEZE_ENTITY_POSITION(g_prop, true);  // libfpv moves it, not the game's physics
    ENTITY::SET_ENTITY_INVINCIBLE(g_prop, true);
    if (as_vehicle) VEHICLE::SET_VEHICLE_ENGINE_ON(g_prop, false, true, true);
    fpvlog::write("drone model %016llX spawned as %s (yaw offset %.0f)", (unsigned long long)model,
                  as_vehicle ? "vehicle" : "object", yaw_offset);
    g_spins = false;  // the game's drones have their props in the body
}

void delete_entity(Entity &e) { shv::delete_entity(e); }

void delete_prop() {
    for (Entity &e : g_spin) delete_entity(e);
    g_spins = false;
    delete_entity(g_prop);
    g_size = -1;
}

// q * r for {x, y, z, w} quaternions.
void quat_mul(const float q[4], const float r[4], float out[4]) {
    out[0] = q[3] * r[0] + q[0] * r[3] + q[1] * r[2] - q[2] * r[1];
    out[1] = q[3] * r[1] - q[0] * r[2] + q[1] * r[3] + q[2] * r[0];
    out[2] = q[3] * r[2] + q[0] * r[1] - q[1] * r[0] + q[2] * r[3];
    out[3] = q[3] * r[3] - q[0] * r[0] - q[1] * r[1] - q[2] * r[2];
}

// v rotated by the {x, y, z, w} quaternion q.
void quat_rotate(const float q[4], const float v[3], float out[3]) {
    const float t[3] = {2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0])};
    out[0] = v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1];
    out[1] = v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2];
    out[2] = v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0];
}

// Num 1: what costs frames. The flight stands still, so the picture is the
// same, and one thing after the other is left out for a while. The perf line
// in the log (core.cpp) has each step by its name.
enum TestStep { TestOff, TestAll, TestHeadlights, TestOwnBeam, TestLeds, TestPack, TestHud, TestModel, TestFov, TestAllAgain, TestSteps };
const char *const kTestNames[TestSteps] = {"", "test 1: all on", "test 2: no headlights", "test 3: our own beam", "test 4: no LEDs", "test 5: no race pack",
                                           "test 6: the normal HUD", "test 7: no drone model", "test 8: a narrow view", "test 9: all on again"};
constexpr float kTestSeconds = 12;  // two of the launcher's own 5 s reports fit in
int g_test = TestOff;
bool g_waits = false;  // libfpv is paused for the track menu
float g_test_time = 0;

// Betaflight's LED strip on the drone. Each LED is a dot on its cell of the
// 16 x 16 LED grid, spread so the corner cells sit on the motors, just below
// the arms; the brightest few are also lights, so the drone colours the
// ground at night. The dots hide in the FPV view, where the camera sits among
// them; the light still shows there.
// libfpv's default layout (its LEDs page) has two LEDs per corner cell, top
// then bottom: the first LED of a cell sits on top of
// the arm, the second underneath.
void draw_leds(const fpv_frame &frame, float reach, bool fpv_view) {
    constexpr int kMaxLights = 8;
    // libfpv's LEDs page sliders: Glow brightness and Glow reach
    float brightness = 1, glow_reach = 1;
    if (fpv.fpv_led_get_light) fpv.fpv_led_get_light(&brightness, &glow_reach);
    // A corner cell centre lands halfway out along an arm of an X frame.
    const float spread = 0.55f * 0.754f * reach;
    int lights = 0;
    for (uint32_t i = 0; i < frame.led_count && i < FPV_MAX_LEDS; ++i) {
        const uint8_t *c = frame.led_rgb[i];
        if (c[0] + c[1] + c[2] < 24) continue;  // off
        int in_cell = 0;  // LEDs before this one in the same cell
        for (uint32_t j = 0; j < i; ++j)
            in_cell += frame.led_grid[j][0] == frame.led_grid[i][0] && frame.led_grid[j][1] == frame.led_grid[i][1];
        const float z = in_cell == 0 ? 0.01f : in_cell == 1 ? -0.03f : -0.015f;
        const float local[3] = {((frame.led_grid[i][0] + 0.5f) / 8 - 1) * spread,
                                (1 - (frame.led_grid[i][1] + 0.5f) / 8) * spread, z};  // grid y 0 is the front
        float w[3];
        quat_rotate(frame.rotation, local, w);
        const float p[3] = {frame.position[0] + w[0], frame.position[1] + w[1], frame.position[2] + w[2]};
        // ponytail: no LED dots: Vice City has no DRAW_MARKER; the mod can draw them with its own graphics later
        (void)fpv_view;
        // 6 cm below the drone, so the light reaches the ground without
        // burning the frame white.
        if (lights++ < kMaxLights)
            GRAPHICS::DRAW_LIGHT_WITH_RANGE(shv::vec(p[0], p[1], p[2] - 0.06f), int(c[0]), int(c[1]), int(c[2]),
                                            8.0f * glow_reach, 4.0f * brightness);  // the sliders' 1: 8 m, as bright as a street light
    }
}

// The drone model's own lights (the race drone has small emissive ones under
// its frame) take the colour of Betaflight's first lit LED, so the LEDs page
// sets them too; with every LED off they go out. Set only on a change.
void tint_model_lights(const fpv_frame &frame) {
    if (!g_prop.valid()) return;
    static int last = -2;  // packed rgb of the last colour set, -1 = off
    static Entity tinted;  // a new model (respawn, preset change) needs it again
    if (tinted != g_prop) tinted = g_prop, last = -2;
    int rgb = -1;
    for (uint32_t i = 0; i < frame.led_count && i < FPV_MAX_LEDS && g_test != TestLeds; ++i) {
        const uint8_t *c = frame.led_rgb[i];
        if (c[0] + c[1] + c[2] >= 24) {
            rgb = c[0] << 16 | c[1] << 8 | c[2];
            break;
        }
    }
    // the LEDs page's Glow brightness scales the model's lights
    float glow = 1;
    if (fpv.fpv_led_get_light) fpv.fpv_led_get_light(&glow, nullptr);
    static float last_glow = -1;
    if (rgb == last && glow == last_glow) return;
    last = rgb, last_glow = glow;
    ENTITY::_SET_ENTITY_LIGHTS_ENABLED(g_prop, rgb >= 0);
    if (rgb >= 0) {
        GRAPHICS::_SET_LIGHTS_COLOR_FOR_ENTITY(g_prop, rgb >> 16, (rgb >> 8) & 255, rgb & 255);
        // [Drone] LightIntensity: 2 looked dim on the race drone (2026-12-10)
        static const float intensity = [] {
            char buf[32];
            GetPrivateProfileStringA("Drone", "LightIntensity", "", buf, sizeof buf, ini_path().c_str());
            if (!buf[0]) WritePrivateProfileStringA("Drone", "LightIntensity", "8", ini_path().c_str());
            return buf[0] ? float(std::atof(buf)) : 8.0f;
        }();
        // once per model and slider value: set again (a respawn's repair
        // turns the LEDs off and on) the race drone's lights looked brighter
        // each time
        static Entity bright;
        static float set_glow = -1;
        if (bright != g_prop || set_glow != glow) {
            GRAPHICS::_SET_LIGHTS_INTENSITY_FOR_ENTITY(g_prop, intensity * glow);
            bright = g_prop, set_glow = glow;
        }
    }
    fpvlog::write("drone lights: %s %d %d %d", rgb >= 0 ? "colour" : "off", rgb >> 16, (rgb >> 8) & 255, rgb & 255);
}

// Headlights for night flying: off, on, bright, or auto (on from 19:00 to
// 07:00 by the game's clock), chosen in the menu. [Drone] Headlights keeps the mode; H goes through the beams.
// The beam is the model's own vehicle headlights when it has them (the race
// drone is a vehicle); otherwise the mod draws a row of lights along the
// camera's view, out to what a probe finds ahead.
bool g_model_beam = false;  // the model's own headlights light the way (update_headlights)
bool g_own_model = false;   // the mod's own quad flies, the game's drone is hidden (update_prop)
enum HeadlightMode { LightsOff, LightsOn, LightsBright, LightsAuto, LightsModes };
const char *const kHeadlightNames[LightsModes] = {"off", "on", "bright", "auto"};
std::atomic<int> g_headlights{-1};  // read from the ini on first use

int headlight_mode() {
    if (g_test == TestHeadlights) return LightsOff;
    if (g_headlights < 0) {
        g_headlights = GetPrivateProfileIntA("Drone", "Headlights", int(LightsAuto), ini_path().c_str());
        if (g_headlights < 0 || g_headlights >= LightsModes) g_headlights = LightsAuto;
    }
    return g_headlights;
}

// The beam's shape, [Drone] HeadlightType. [Drone] HeadlightBeam=1 is another key: the mod's own lights even
// where the game's drone has its own lamps. Each row is a probe along the beam, turned `side` (tan) per row to the side,
// and lights at `parts` of what it finds, no further than `reach`. Bright: the same lights 1.8 times as strong, and with
// `far_reach` one more light per row, on a probe that reaches that far.
struct BeamShape {
    const char *name;
    int rows;
    float side;
    float parts[3];
    int count;   // of parts
    float reach, far_reach;
    float pad;   // how far a light reaches past what it lights
    float lift;  // how high above the line it hangs, times the flood's
    float power;
    float dip;   // degrees below the headlight angle
};
constexpr BeamShape kBeams[BeamCount] = {
    {"Flood", 3, 0.42f, {0.5f, 0.8f}, 2, 45, 70, 12, 1, 2.8f, 0},         // 6 lights, bright 9
    {"Spot", 1, 0, {0.45f, 0.7f, 0.92f}, 3, 80, 110, 6, 1, 3.2f, 0},      // 3, bright 4
    {"Wide", 5, 0.36f, {0.45f, 0.8f}, 2, 22, 0, 8, 0.8f, 2.2f, 0},        // 10
    {"Off-road", 5, 0.5f, {0.35f, 0.65f}, 2, 30, 0, 10, 0.6f, 2.6f, 10},  // 10
};
constexpr int kMostHeadlights = 12;  // round lights a frame
constexpr bool beams_fit() {
    for (const BeamShape &b : kBeams)
        if (b.rows * (b.count + (b.far_reach > 0)) > kMostHeadlights) return false;
    return true;
}
static_assert(beams_fit());
std::atomic<int> g_beam{-1};  // read from the ini on first use

int beam_type() {
    if (g_beam < 0) g_beam = std::clamp(int(GetPrivateProfileIntA("Drone", "HeadlightType", BeamFlood, ini_path().c_str())), 0, int(BeamCount) - 1);
    return g_beam;
}

void headlight_badge() {
    const int mode = headlight_mode();
    toast::show(mode == LightsOff ? std::string("Headlights: off")
                                  : std::string("Headlights: ") + kBeams[beam_type()].name + "\n" + kHeadlightNames[mode] + (mode == LightsAuto ? ", on from 19:00 to 07:00" : ""),
                toast::BadgeCyan);
}

void write_drone_int(const char *key, int value) { WritePrivateProfileStringA("Drone", key, std::to_string(value).c_str(), ini_path().c_str()); }

void save_headlights(int mode) {
    mode = std::clamp(mode, 0, int(LightsModes) - 1);
    const int was = headlight_mode();
    if (mode == LightsOff && was != LightsOff) write_drone_int("HeadlightsLast", was);  // a beam chosen later turns them on like this
    g_headlights = mode;
    write_drone_int("Headlights", mode);
    fpvlog::write("headlights: %s", kHeadlightNames[mode]);
}

// Choosing a beam turns the lights on, as bright as they last were.
void save_beam(int beam) {
    g_beam = std::clamp(beam, 0, int(BeamCount) - 1);
    write_drone_int("HeadlightType", g_beam);
    fpvlog::write("headlight beam: %s", kBeams[g_beam].name);
    if (headlight_mode() == LightsOff) {
        const int last = GetPrivateProfileIntA("Drone", "HeadlightsLast", LightsOn, ini_path().c_str());
        save_headlights(last > LightsOff && last < LightsModes ? last : int(LightsOn));
    }
}

// H: flood, spot, wide, off-road, off.
void next_headlights() {
    if (headlight_mode() == LightsOff) save_beam(BeamFlood);
    else if (beam_type() + 1 < BeamCount) save_beam(beam_type() + 1);
    else save_headlights(LightsOff);
    headlight_badge();
}

// [Drone] HeadlightAngle: degrees above the frame's nose, -30 to +65, default -5 (the ground ahead in forward flight).
// An old [Drone] HeadlightAim (0 along the frame, 1 where a camera tilted about 30 degrees looks) becomes about the same angle.
constexpr float kHeadlightMin = -30, kHeadlightMax = 65;
float *headlight_angle_value() {
    static float angle = [] {
        const std::string ini = ini_path();
        char buf[16];
        GetPrivateProfileStringA("Drone", "HeadlightAngle", "", buf, sizeof buf, ini.c_str());
        if (buf[0]) return std::clamp(float(std::atof(buf)), kHeadlightMin, kHeadlightMax);
        float a = -5;
        GetPrivateProfileStringA("Drone", "HeadlightAim", "", buf, sizeof buf, ini.c_str());
        if (buf[0]) a = std::clamp(float(std::atof(buf)), 0.0f, 1.0f) * 30;
        std::snprintf(buf, sizeof buf, "%.0f", a);
        WritePrivateProfileStringA("Drone", "HeadlightAngle", buf, ini.c_str());
        WritePrivateProfileStringA("Drone", "HeadlightAim", nullptr, ini.c_str());
        return a;
    }();
    return &angle;
}

// Once a second while the drone is on a vehicle: both speeds and the angles, to see in the log if it rides along.
void log_ride(const fpv_frame &f, const fpv_raycast_hit &hit) {
    static DWORD next = 0;
    const DWORD now = GetTickCount();
    if (int(now - next) < 0) return;
    next = now + 1000;
    const Entity car = world::entity_of(hit.object_id);
    const shv::Vec3 turn = ENTITY::GET_ENTITY_ROTATION(car, 2);
    fpvlog::write("ride: drone %.2f m/s, car %.2f m/s, %.0f mm above it, roof normal %.2f, car angles %.2f %.2f %.2f",
                  std::sqrt(f.velocity[0] * f.velocity[0] + f.velocity[1] * f.velocity[1] + f.velocity[2] * f.velocity[2]),
                  ENTITY::GET_ENTITY_SPEED(car), hit.distance * 1000, hit.normal[2], turn.x, turn.y, turn.z);
}

// The game's drone is solid for the people (react_tick) and moved by us, so on a roof it would push into the car: the
// car rocks, its driver flees, and the quad is thrown off. Above a vehicle, and for a second after, it is not solid.
// libfpv's own probes still feel the roof.
void over_vehicle_tick(const fpv_frame &f) {
    static Entity made_soft;
    static DWORD last = 0;
    const float down[3] = {0, 0, -1};
    fpv_raycast_hit hit{};
    const bool over = world::raycast(nullptr, f.position, down, 1.5f, &hit) && world::kind_of(hit.object_id) == world::Kind::Vehicle;
    if (over && hit.distance < 0.3f) log_ride(f, hit);
    if (!g_prop.valid() || g_react_ready != g_prop || g_borrowed_session) return;  // not solid by us
    const DWORD now = GetTickCount();
    if (over) last = now;
    const bool soft = over || (made_soft == g_prop && now - last < 1000);
    if (soft == (made_soft == g_prop)) return;
    ENTITY::SET_ENTITY_COLLISION(g_prop, !soft, false, false);
    made_soft = soft ? g_prop : Entity{};
}

void update_headlights(const fpv_frame &f) {
    int mode = headlight_mode();
    if (mode == LightsAuto) {
        const int h = CLOCK::GET_CLOCK_HOURS();
        mode = (h >= 19 || h < 7) ? LightsOn : LightsOff;
    }
    // the model's own lights: 0 game default, 2 forced on, 1 forced off
    static int model_state = -1;
    static Entity lit_model;
    static const bool own_beam_set = GetPrivateProfileIntA("Drone", "HeadlightBeam", 0, ini_path().c_str()) == 1;
    const BeamShape &shape = kBeams[beam_type()];  // a vehicle's own lamps are a flood: another shape is ours
    const bool own_beam = own_beam_set || g_test == TestOwnBeam || &shape != &kBeams[BeamFlood];
    // our own quad flies or is on its way: the game's drone is hidden, its lamps stay off (never both beams)
    const bool hidden = g_own_model || models::expected();
    const int want = mode == LightsOff || own_beam || hidden ? 1 : 2;
    const int state = want * 2 + (mode == LightsBright);
    const bool vehicle = g_prop.valid() && shv::model_is_vehicle(shv::entity_model(g_prop));
    if (vehicle && (state != model_state || lit_model != g_prop)) {
        VEHICLE::SET_VEHICLE_LIGHTS(g_prop, want);
        VEHICLE::SET_VEHICLE_FULLBEAM(g_prop, mode == LightsBright);
        model_state = state, lit_model = g_prop;
    }
    // The model's own headlights are the beam, like a car's:
    // the game's spot lights, cool white, aimed with the frame. update_prop
    // keeps the model drawn but see-through in the FPV view, so they shine.
    // [Drone] HeadlightBeam=1, or a beam other than the flood: the mod's own lights instead.
    g_model_beam = mode != LightsOff && vehicle && !own_beam && !hidden;
    if (mode == LightsOff || g_model_beam) return;
    // Our own quad: a beam from the game's round lights, the only kind a mod can draw (2026-12-17: a car lamp as a
    // prop stays dark, and a hidden drone's headlights do too). Rows of lights out along the beam (kBeams). A round
    // light close to the road or a wall shows as a hot ball (the near row at a fifth of the way did): each one hangs at
    // least 5 m short of what it lights and well above it, and reaches past it; the nearer one is the dimmer.
    // Bright keeps the lights where "on" has them: its old 70 m reach moved them all out, and the near road went dark.
    const bool bright = mode == LightsBright;
    const float y[3] = {0, 1, 0}, z[3] = {0, 0, 1};
    float ahead[3], top[3], beam[3];
    quat_rotate(f.rotation, y, ahead);
    quat_rotate(f.rotation, z, top);
    const float tilt = (*headlight_angle_value() - shape.dip) / kRadToDeg;  // up from the frame's nose, about its own right
    for (int i = 0; i < 3; ++i) beam[i] = ahead[i] * std::cos(tilt) + top[i] * std::sin(tilt);
    const float flat = std::hypot(beam[0], beam[1]);
    const float side[3] = {flat > 0.05f ? beam[1] / flat : 1, flat > 0.05f ? -beam[0] / flat : 0, 0};
    const float power = shape.power * (bright ? 1.8f : 1.0f);
    const auto light = [&](const float d[3], float far_end, float part, float dim) {
        const float s = std::max(std::min(far_end * part, far_end - 5.0f), 0.0f), lift = std::min(1.5f + s * 0.06f, 3.5f) * shape.lift;
        GRAPHICS::DRAW_LIGHT_WITH_RANGE(shv::vec(f.position[0] + d[0] * s, f.position[1] + d[1] * s, f.position[2] + d[2] * s + lift), 235, 242, 255,
                                        far_end - s + shape.pad, power * (0.35f + s * 0.03f) * dim);
    };
    for (int row = -(shape.rows / 2); row <= shape.rows / 2; ++row) {
        float d[3], n = 0;
        for (int i = 0; i < 3; ++i) d[i] = beam[i] + side[i] * shape.side * float(row), n += d[i] * d[i];
        for (float &v : d) v /= std::sqrt(n);
        const float dim = row ? (std::abs(row) == 1 ? 0.7f : 0.55f) : 1.0f;
        fpv_raycast_hit hit{};
        const float far_end = world::raycast(nullptr, f.position, d, shape.reach, &hit) ? hit.distance : shape.reach;
        for (int k = 0; k < shape.count; ++k) light(d, far_end, shape.parts[k], dim);
        // bright: one more, further out, where the probe ran on past "on"'s reach
        if (bright && shape.far_reach > 0 && far_end >= shape.reach) {
            const float far_far = world::raycast(nullptr, f.position, d, shape.far_reach, &hit) ? hit.distance : shape.far_reach;
            if (far_far > shape.reach) light(d, far_far, 0.85f, dim);
        }
    }
}

// Hidden in the FPV view, where the camera sits inside it.
void update_prop(const fpv_frame &frame, bool fpv_view, float dt) {
    // The quad's size class: its motors' distance from the centre (a preset
    // change in the overlay swaps the model mid-flight).
    float reach = 0;
    for (const fpv_motor_state &m : frame.motors) reach += std::hypot(m.position[0], m.position[1]) / 4;
    const int size = reach >= kFiveInchMotorRadius ? Five : Small;
    if (g_borrowed.valid()) {
        g_prop = g_borrowed;  // the race's drone is the model
        g_size = size;
    } else if (size != g_size && g_seat == Seat::In) {
        g_size = size;  // the player sits in this model: no swap until the flight ends
    } else if (size != g_size && (g_react || !models::expected())) {
        // Not while our own quad is there or on its way and nobody sits in the game's drone: it would fly along unseen,
        // and its spawn holds the launch up for 0.4 s. If our quad fails, expected() ends and the game's drone comes.
        delete_prop();
        spawn_prop(frame.position, SizeClass(size));
        g_size = size;
        launch_step("the game's drone");
    }
    // The mod's own quad flies in its place: the game's drone stays there unseen, for its seat, its lights and the people.
    const bool own_model = g_own_model = models::tick(frame, reach, !fpv_view && g_test != TestModel, dt);
    launch_step("our quad");
    if (option(LedLights) && g_test != TestLeds) draw_leds(frame, reach, fpv_view);
    if (!g_prop.valid()) return;
    float q[4], turned[4];
    std::copy(frame.rotation, frame.rotation + 4, turned);
    quat_mul(turned, g_prop_yaw, q);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_prop, shv::vec(frame.position), false, false, false, 0.0f);
    shv::set_entity_quaternion(g_prop, q);
    // In the FPV view the camera sits inside the model. Hidden, its headlights
    // go out too, so with the model's beam on it stays drawn, see-through.
    // People may not notice what is not drawn: see-through in the reaction tests too.
    // Our own quad flies: the game's drone is not drawn at all. See-through alone left a ghost of it in reflections.
    // On its way too (models::expected): the game's drone never shows for the moment before our quad is there.
    const bool hidden = own_model || models::expected();
    const bool see_through = !hidden && fpv_view && (g_model_beam || g_react);
    ENTITY::SET_ENTITY_VISIBLE(g_prop, !hidden && (!fpv_view || see_through) && g_test != TestModel);
    static bool clear = false;
    static Entity cleared;  // a new model (respawn, size change) starts opaque
    if (cleared != g_prop) cleared = g_prop, clear = false;
    if (see_through != clear) {
        if (see_through) ENTITY::SET_ENTITY_ALPHA(g_prop, 0, false);
        else ENTITY::RESET_ENTITY_ALPHA(g_prop);
        clear = see_through;
    }
    if (option(LedLights)) tint_model_lights(frame);
}

// Everything the render thread draws from: OSD, goggles HUD and lens effect.
// frame null: no drone, all off.
void publish_osd(const fpv_frame *frame, bool fpv_view) {
    // the radio link, which has nothing to do with the video's
    float quality = 1;
    fpv_rc_link_state link{};
    link.struct_size = sizeof link;
    if (frame && fpv.fpv_rc_link_get_state && fpv.fpv_rc_link_get_state(&link) == FPV_OK && link.enabled)
        quality = link.connected ? std::clamp(link.link_quality / 100, 0.01f, 1.0f) : 0.0f;
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    g_rc_quality = quality;
    g_lens = LensState{};
    g_osd_visible = false;
    if (!frame) {
        g_race_line[0] = 0;
        g_have_cam_view = g_have_home = false;
        g_armed_from = -1, g_armed_seconds = 0;
        return;
    }
    g_osd_frame = *frame;
    g_have_home = !g_borrowed_session;
    std::copy(g_pilot_spot, g_pilot_spot + 4, g_home);
    g_osd_visible = fpv_view && !(frame->flags & FPV_DRONE_OSD_DISABLED);
    g_flight_seconds = frame->sim_time - g_first_sim_time;
    if (!(frame->flags & FPV_DRONE_ARMED)) g_armed_from = -1;
    else if (g_armed_from < 0 || frame->sim_time < g_armed_from) g_armed_from = frame->sim_time;
    g_armed_seconds = g_armed_from < 0 ? 0 : frame->sim_time - g_armed_from;
    const fpv_camera &c = frame->camera;
    g_lens.active = fpv_view;
    g_lens.k1 = c.distortion_k1;
    g_lens.k2 = c.distortion_k2;
    // a race with [Race] PerfectLink: a clean picture too, no blocks or snow
    const bool clean = g_race_perfect || !option(VideoBreakup);
    if (clean) g_osd_frame.video.noise = g_osd_frame.video.breakup = 0, g_osd_frame.video.signal_strength = 1;  // and the OSD says so
    g_lens.noise = clean ? 0.0f : frame->video.noise;
    g_lens.breakup = clean ? 0.0f : frame->video.breakup;
    g_lens.digital = hud::osd() != hud::Analog;  // the HD and the O4 style are a digital link
}

bool game_has_focus() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

// Keyboard fallback for players without a radio (libfpv: W/S throttle, A/D yaw,
// arrows pitch/roll, Enter arms, T turtle, B beeper). The overlay's own keys
// come from the ReShade tab (tab.cpp), so F8 is not forwarded here.
void forward_keys() {
    // letters by scan code (physical position, as libfpv wants)
    struct Key { int vk; int fpv; UINT sc; };
    static const Key keys[] = {
        {0, 'W', 0x11}, {0, 'A', 0x1E}, {0, 'S', 0x1F}, {0, 'D', 0x20}, {0, 'T', 0x14}, {0, 'B', 0x30},
        {VK_RETURN, FPV_KEY_ENTER, 0}, {VK_LEFT, FPV_KEY_LEFT, 0}, {VK_RIGHT, FPV_KEY_RIGHT, 0},
        {VK_UP, FPV_KEY_UP, 0}, {VK_DOWN, FPV_KEY_DOWN, 0},
    };
    static bool was_down[sizeof(keys) / sizeof(keys[0])];
    static bool primed = false;  // a key already held when we start is not a press
    bool focus = game_has_focus() && !(trackmenu::busy() || menu::busy());  // a name typed there must not fly
    // the layout is per thread: take the game window's, not this script fiber's
    HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        int vk = keys[i].sc ? (int)MapVirtualKeyExW(keys[i].sc, MAPVK_VSC_TO_VK, layout) : keys[i].vk;
        bool down = focus && vk && (GetAsyncKeyState(vk) & 0x8000) != 0;
        if (primed && down != was_down[i]) fpv.fpv_input_key(keys[i].fpv, down);
        was_down[i] = down;
    }
    primed = true;
}

// Edge-detected key press. The first reading of each key is only a baseline,
// so a key that is already held (or stuck) never counts as a press.
bool key_pressed(int vk) {
    static bool was_down[256], seen[256];
    bool down = game_has_focus() && (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool pressed = seen[vk] && down && !was_down[vk];
    was_down[vk] = down;
    seen[vk] = true;
    return keys::merge_press(vk, pressed);  // ViceHook's events: a second source
}

// The FPV camera rides a few cm above the road: a fixed near plane cuts the
// ground away under the lens. Probe the view frustum (centre, edge midpoints
// and corners) and pull the near plane in front of the closest geometry.
float near_clip_for(const fpv_camera &c, float fov_y) {
    const float ty = std::tan(fov_y * 0.5f / kRadToDeg), tx = ty * kWidestAspect;
    float nearest = kNearClip / 0.8f;  // depth along the view axis
    for (int sy = -1; sy <= 1; ++sy)
        for (int sx = -1; sx <= 1; ++sx) {
            float d[3], len = 0;
            for (int i = 0; i < 3; ++i) {
                d[i] = c.forward[i] + c.right[i] * tx * float(sx) + c.up[i] * ty * float(sy);
                len += d[i] * d[i];
            }
            len = std::sqrt(len);
            for (float &v : d) v /= len;
            fpv_raycast_hit hit{};
            // depth = distance * cos(angle to the axis) = distance / len
            if (world::raycast(nullptr, c.position, d, nearest * len, &hit) && hit.distance / len < nearest)
                nearest = hit.distance / len;
        }
    float n = nearest * 0.8f;
    return n < kMinNearClip ? kMinNearClip : n > kNearClip ? kNearClip : n;
}

// libfpv widens the FOV for its fisheye so the top and bottom edges of the
// distorted image show the FOV the player chose, but for the camera's
// aspect_hint (4:3 analog). Redo it for the game window's real aspect.
float lens_edge(const fpv_camera &c, float aspect) {
    float r2 = 1 / (1 + aspect * aspect);  // squared radius of the top edge centre
    float zoom = c.distortion_zoom > 0 ? c.distortion_zoom : 1;
    return (1 + c.distortion_k1 * r2 + c.distortion_k2 * r2 * r2) / zoom;
}
float lens_fov(const fpv_camera &c) {
    if ((c.distortion_k1 == 0 && c.distortion_k2 == 0) || c.aspect_hint <= 0) return c.fov_y_degrees;
    float chosen = std::tan(c.fov_y_degrees * 0.5f / kRadToDeg) * lens_edge(c, c.aspect_hint);
    const bool hd = hud::osd() != hud::Analog;
    return 2 * std::atan(chosen / lens_edge(c, render::picture_aspect(hd))) * kRadToDeg;
}

// The FPV camera kept 7 cm clear of any surface: the game's collision mesh
// sits a little inside what it draws, so a drone resting against a wall
// showed the inside of it. Only the view moves, a few centimetres; the
// drone's collision does not (after LarpFPV's camera clearance).
constexpr float kCameraClearance = 0.07f;
void clear_camera(const float drone[3], float cam[3], const float forward[3]) {
    // from the drone's centre to the camera: a wall in between pulls it back
    float d[3] = {cam[0] - drone[0], cam[1] - drone[1], cam[2] - drone[2]};
    const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    fpv_raycast_hit hit{};
    if (len > 1e-3f) {
        for (float &v : d) v /= len;
        if (world::raycast(nullptr, drone, d, len + kCameraClearance, &hit)) {
            const float keep = std::max(0.0f, hit.distance - kCameraClearance);
            for (int i = 0; i < 3; ++i) cam[i] = drone[i] + d[i] * keep;
        }
    }
    // straight ahead: a surface closer than the clearance pushes it back
    if (world::raycast(nullptr, cam, forward, kCameraClearance, &hit)) {
        const float push = kCameraClearance - hit.distance;
        for (int i = 0; i < 3; ++i) cam[i] -= forward[i] * push;
    }
}

void apply_camera(const fpv_camera &cam_in, bool fpv_view) {
    fpv_camera c = cam_in;
    if (fpv_view) clear_camera(g_frame.position, c.position, c.forward);
    if (g_view == View::Los && g_seat != Seat::No) {  // the copy of the pilot stands there: look over their shoulder
        const float flat = std::max(std::hypot(c.forward[0], c.forward[1]), 0.2f);
        for (int i = 0; i < 2; ++i) c.position[i] -= c.forward[i] / flat * 2.2f;
        c.position[2] -= 0.4f;  // libfpv puts it 2.6 m above the ground
    }
    float pitch, roll, heading;
    shv::basis_to_euler(c.forward, c.up, c.right, &pitch, &roll, &heading);
    CAM::SET_CAM_COORD(g_cam, shv::vec(c.position), false);
    CAM::SET_CAM_ROT(g_cam, shv::vec(pitch, roll, heading), kRotationOrder, false);
    // The lens effect bends a wider image; past the game's cap the picture just
    // shows a little less (the effect keeps its corners on the frame).
    float want = fpv_view ? lens_fov(c) : c.fov_y_degrees;
    float fov = want > kMaxFov ? kMaxFov : want;
    if (g_test == TestFov) fov = 50;
    CAM::SET_CAM_FOV(g_cam, fov);
    // also behind the drone: a chase camera set low showed a black band where the near plane cut the ground
    float near_clip = near_clip_for(c, fov);
    CAM::SET_CAM_NEAR_CLIP(g_cam, near_clip);
    g_near_clip = near_clip;
    g_fov = fov;
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    std::copy(c.position, c.position + 3, g_cam_view.pos);
    std::copy(c.forward, c.forward + 3, g_cam_view.forward);
    std::copy(c.right, c.right + 3, g_cam_view.right);
    std::copy(c.up, c.up + 3, g_cam_view.up);
    g_cam_view.fov = fov;
    g_have_cam_view = true;
}

// The goal contexts a drone race (the game's `dronerace` script) holds while
// the player flies. joaat("droneactive") is in all of the game's player drones,
// the airport job and the free one too. The second has no known name.
constexpr int kRaceContexts[] = {int(0x91F700B7u), int(0x8389DBBDu)};
constexpr uint64_t kActivateGoalContext = 0xA2BD4F18E965537Bull;
constexpr uint64_t kDeactivateGoalContext = 0xEB6E2CA502645108ull;
// _SET_WANTED_ACTION_INHIBITED_BY_SCRIPT (ped, on), as in a race: people shout
// to call 911, but no police comes. A pilot in the air can't answer to them.
constexpr uint64_t kInhibitWanted = 0xB6D3463D3684A7C8ull;
// _ABSOLVE_PED_CRIMES (ped, 0, ped), the race script's own way to forget them.
constexpr uint64_t kAbsolveCrimes = 0x86C2F731EA528E4Dull;
bool g_clean_start = false;  // no wanted level at launch
bool g_mode_on = false;

void set_drone_mode(bool on) {
    if (on == g_mode_on) return;
    if (!nativeExists(kActivateGoalContext) || !nativeExists(kDeactivateGoalContext) || !nativeExists(kInhibitWanted) ||
        !nativeExists(kAbsolveCrimes)) {
        static bool said = false;
        if (!said) fpvlog::write("react: the game lacks a native for the race's setup");
        said = true;
        return;
    }
    for (int context : kRaceContexts) {
        if (on) vh::invoke<int>(kActivateGoalContext, context);
        else vh::invoke<void>(kDeactivateGoalContext, context);
    }
    if (on) {
        g_clean_start = PLAYER::GET_PLAYER_WANTED_LEVEL(g_ped) == 0;
    } else if (g_clean_start) {  // the flight's crimes must not count on landing; older ones stay
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(g_ped);
        vh::invoke<void>(kAbsolveCrimes, g_ped, 0, g_ped);
    }
    vh::invoke<void>(kInhibitWanted, g_ped, BOOL(on));
    g_mode_on = on;
    fpvlog::write("react: the race's setup %s", on ? "on" : "off");
}

bool in_prop() { return g_prop.valid() && PED::IS_PED_IN_VEHICLE(g_ped, g_prop, false, false, true); }

// Every tick after update_prop: the game gets what it has in a race, a running
// solid drone with the player in its seat. People then react by the game's own
// logic. A takeover has all this from the race itself.
void react_tick() {
    if (!g_react) return;
    set_drone_mode(true);
    standin::tick();
    static int stars = 0;
    if (const int now = PLAYER::GET_PLAYER_WANTED_LEVEL(g_ped); now != stars) {
        fpvlog::write("react: wanted level %d, was %d", now, stars);
        peoplelog::note(now > stars ? "WANTED up" : "WANTED down");
        stars = now;
    }
    if (!g_prop.valid()) return;

    if (g_react_ready != g_prop) {
        g_react_ready = g_prop;
        // libfpv's probes pass through the drone and the player first: they start inside it
        world::ignore_entity(g_prop);
        world::ignore_also(g_ped);
        ENTITY::SET_ENTITY_COLLISION(g_prop, true, false, false);
        if (shv::model_is_vehicle(shv::entity_model(g_prop))) VEHICLE::SET_VEHICLE_ENGINE_ON(g_prop, true, false, false);
        fpvlog::write("react: the drone is solid, its engine runs");
    }

    if (g_seat != Seat::Wanted) return;
    if (in_prop()) {
        g_seat = Seat::In;
        fpvlog::write("react: the player sits in the drone");
        return;
    }
    if (!shv::model_is_vehicle(shv::entity_model(g_prop)) || ++g_seat_tries > 60) {
        fpvlog::write("react: the game did not seat the player, who stays on the ground");
        g_seat = Seat::No;
        standin::stop();
        shv::delete_entity(g_stand_in);
        hold_player(true);
        return;
    }
    if (g_seat_tries % 10 == 1) PED::SET_PED_INTO_VEHICLE(g_ped, g_prop, -1);
}

// Before the drone is created: where the player stood, and a copy of them there.
void seat_begin(const shv::Vec3 &p, float heading) {
    g_exit_pos[0] = p.x, g_exit_pos[1] = p.y, g_exit_pos[2] = p.z;
    g_exit_heading = heading;
    g_seat = Seat::Wanted;
    g_seat_tries = 0;
    // The player's model in its default clothes; standin dresses it.
    if (spawnPed(shv::entity_model(g_ped), shv::vec(p.x, p.y, p.z), heading, &g_stand_in) && g_stand_in.valid()) {
        ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_stand_in, g_ped, false);
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(g_stand_in, true);
        ENTITY::SET_ENTITY_INVINCIBLE(g_stand_in, true);
        standin::start(g_stand_in, g_ped);
    } else {
        g_stand_in = Entity{};
        fpvlog::write("react: no stand-in (see ViceHook.log)");
    }
}

// The flight ended with the player in the drone. The drone is kept until they
// are out of it, and they are held until the ground there is loaded.
void seat_end() {
    if (g_seat == Seat::No) return;
    g_seat = Seat::No;
    g_left_prop = g_prop;
    g_prop = Entity{};
    g_size = -1;
    g_leave_ticks = 1;
    g_leave_placed = false;
}

void say_player(const char *when) {
    const shv::Vec3 cam = CAM::GET_GAMEPLAY_CAM_COORD(), at = ENTITY::GET_ENTITY_COORDS(g_ped, true);
    fpvlog::write("player %s: visible %d, to scripts %d, alpha %d, first person %d, the game's camera %.1f m away", when, ENTITY::IS_ENTITY_VISIBLE(g_ped),
                  ENTITY::IS_ENTITY_VISIBLE_TO_SCRIPT(g_ped), ENTITY::GET_ENTITY_ALPHA(g_ped), CAM::IS_FIRST_PERSON_CAMERA_ACTIVE(true, true, true),
                  std::sqrt((cam.x - at.x) * (cam.x - at.x) + (cam.y - at.y) * (cam.y - at.y) + (cam.z - at.z) * (cam.z - at.z)));
}

void leave_tick() {
    const bool inside = g_left_prop.valid() && ENTITY::DOES_ENTITY_EXIST(g_left_prop) &&
                        PED::IS_PED_IN_VEHICLE(g_ped, g_left_prop, false, false, true);
    if (ENTITY::IS_ENTITY_DEAD(g_ped)) {  // the game moves a dead player itself
        if (!inside) shv::delete_entity(g_left_prop);
        shv::delete_entity(g_stand_in);
        hold_player(false);
        g_leave_ticks = 0;
        return;
    }
    if (inside) {
        // Who sits in a hidden vehicle is hidden with it, and stays so when they are taken out of it. So the drone is
        // shown again first, see-through, for the game to show the player, and only then do they get out.
        if (g_leave_ticks == 1) {
            ENTITY::SET_ENTITY_ALPHA(g_left_prop, 0, false);
            ENTITY::SET_ENTITY_VISIBLE(g_left_prop, true);
            say_player("in the drone");
        }
        // ask again now and then; never delete the drone around the player
        if (g_leave_ticks % 15 == 10) {
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(g_ped, false, true);
            ENTITY::SET_ENTITY_COORDS(g_ped, shv::vec(g_exit_pos), false, false, false, false, 0.0f);
        }
        if (++g_leave_ticks > 300) {  // give the controls back: the game's own exit key works then
            fpvlog::write("react: the player did not get out of the drone in 300 ticks, left in it");
            hold_player(false);
            ENTITY::FREEZE_ENTITY_POSITION(g_left_prop, false);
            shv::delete_entity(g_stand_in);
            g_left_prop = Entity{};
            g_leave_ticks = 0;
        }
        return;
    }
    if (!g_leave_placed) {
        g_leave_placed = true;
        shv::delete_entity(g_left_prop);
        shv::delete_entity(g_stand_in);
        hold_player(true);
        ENTITY::SET_ENTITY_COORDS(g_ped, shv::vec(g_exit_pos), false, false, false, false, 0.0f);
        ENTITY::SET_ENTITY_HEADING(g_ped, g_exit_heading);
        world::ignore_entity(g_ped);
        g_leave_ticks = 1;
    }
    STREAMING::REQUEST_COLLISION_AT_COORD(shv::vec(g_exit_pos));
    const float from[3] = {g_exit_pos[0], g_exit_pos[1], g_exit_pos[2] + 0.5f}, down[3] = {0, 0, -1};
    fpv_raycast_hit hit{};
    const bool ground = world::raycast(nullptr, from, down, 4.0f, &hit) != 0;
    if (!ground && ++g_leave_ticks < 600) return;
    hold_player(false);
    world::ignore_entity(Entity{});
    g_leave_ticks = 0;
    fpvlog::write("react: the player is back at %.1f %.1f %.1f (ground %s)", g_exit_pos[0], g_exit_pos[1], g_exit_pos[2],
                  ground ? "loaded" : "not seen");
}

// After a flight the player must be seen again (leave_tick). If they are not,
// this tries once a second, and the log says what the game thinks.
DWORD g_show_until = 0;
void show_player_tick() {
    static DWORD next = 0;
    const DWORD now = GetTickCount();
    if (!g_show_until || now < next) return;
    next = now + 1000;
    if (now > g_show_until) return void(g_show_until = 0);
    if (!ENTITY::DOES_ENTITY_EXIST(g_ped) || PED::IS_PED_IN_ANY_VEHICLE(g_ped, false, false, true)) return;
    say_player("after the flight");
    if (ENTITY::IS_ENTITY_VISIBLE(g_ped)) return;
    ENTITY::RESET_ENTITY_ALPHA(g_ped);
    ENTITY::SET_ENTITY_VISIBLE(g_ped, false);  // from hidden to shown, in case the game only sees a change
    ENTITY::SET_ENTITY_VISIBLE(g_ped, true);
}

shv::Vec3 ped_position() { return ENTITY::GET_ENTITY_COORDS(g_ped, true); }

// While flying the player stands still and unhurt; the game's input is held
// back every frame in tick() (Vice City has no SET_PLAYER_CONTROL).
bool g_borrowed_session = false;  // this flight is a takeover: the player sits in the race drone

void hold_player(bool hold) {
    ENTITY::FREEZE_ENTITY_POSITION(g_ped, hold);
    ENTITY::SET_ENTITY_INVINCIBLE(g_ped, hold);
}

void publish_status(bool flying) {
    fpv_input_status st{};
    st.struct_size = sizeof st;
    st.sticks[2] = -1;  // an older libfpv does not fill them
    fpv.fpv_input_get_status(&st);
    std::lock_guard<std::mutex> lock(g_status_mutex);
    g_status.loaded = true;
    g_status.flying = flying;
    g_status.needs_setup = st.needs_setup != 0;
    g_status.keyboard = st.source == FPV_INPUT_SOURCE_KEYBOARD || st.source == FPV_INPUT_SOURCE_NONE;
    g_status.lost = std::strstr(st.device_name, "disconnected") != nullptr;
    std::snprintf(g_status.device, sizeof g_status.device, "%s", st.device_name);
    std::copy(st.sticks, st.sticks + 4, g_status.sticks);
    if (!flying) return;
    for (int i = 0; i < 3; ++i) g_status.position[i] = g_frame.position[i];
    g_status.speed_kmh = g_frame.speed_kmh;
    g_status.fov = g_fov;
    g_status.near_clip = g_near_clip;
    std::snprintf(g_status.arming, sizeof g_status.arming, "%s", g_frame.arming_disable_text);
}

void race_link(bool racing);  // below, with respawn

// A takeover's launch pad. The game holds its race drone where a race starts,
// often metres up in the air; libfpv's quad would drop from there before the
// pilot arms, and through the ground while the game stutters. An invisible
// 1 m square under it holds it until it lifts off.
uint32_t g_pad = 0;
float g_pad_pos[3];
bool g_pad_used = false;  // the quad was on it since it was placed

void pad_remove() {
    if (g_pad) fpv.fpv_surface_object_delete(g_pad);
    g_pad = 0;
}

void pad_place(const float pos[3]) {
    pad_remove();
    std::copy(pos, pos + 3, g_pad_pos);
    g_pad_used = false;
    static const float corners[] = {-0.5f, -0.5f, 0, 0.5f, -0.5f, 0, 0.5f, 0.5f, 0, -0.5f, 0.5f, 0};
    static const uint32_t triangles[] = {0, 1, 2, 0, 2, 3};
    fpv_mesh mesh{};
    mesh.positions = corners;
    mesh.vertex_count = 4;
    mesh.indices = triangles;
    mesh.triangle_count = 2;
    fpv_transform at{};
    for (int i = 0; i < 3; ++i) at.position[i] = g_pad_pos[i];
    at.rotation[3] = 1;
    if (fpv.fpv_surface_object_create(&mesh, &at, &g_pad) != FPV_OK) {
        g_pad = 0;
        fpvlog::write("race: no launch pad: %s", fpv.fpv_last_error());
    }
}

void pad_tick(const fpv_frame &f) {
    if (!g_pad) return;
    const float side = std::hypot(f.position[0] - g_pad_pos[0], f.position[1] - g_pad_pos[1]);
    if (std::fabs(f.position[2] - g_pad_pos[2]) < 0.3f && side < 0.7f) {
        g_pad_used = true;
        return;
    }
    if (!g_pad_used) return;  // a reset: the frame still shows where the quad was before
    pad_remove();
    fpvlog::write("race: off the launch pad");
}

// Betaflight's own lap timer in a race takeover. Gate 0 is the start line,
// where the race placed the drone: it is not the race's first gate. On a
// loop course every pass through it is a lap. On a point-to-point course
// (the race ends far from the start) the gate moves to the finish once the
// drone is away from gate 0, so the "lap" is the start-to-finish time. The
// finish comes from races.txt, or else is learned: where the drone was when
// the race ended, kept per start in [RaceFinish].
float g_gate0[3];
bool g_gate_moved = false;
float g_finish[3];
bool g_have_finish = false;

std::string start_key() {
    char k[48];
    std::snprintf(k, sizeof k, "%.0f,%.0f", g_gate0[0], g_gate0[1]);
    return k;
}

// The course's gates, from races.txt in the mod folder. tools/race_gates.py
// writes it from the player's own game files; the mod ships no course data.
gates::Tracker g_gates;

// [Race] CourseGateRadius: how near a gate's centre counts as passed in the game's races, in metres
// for each 1.0 of ring size. The game's finish zones are 6 m at size 1.5.
float gate_radius() {
    char buf[16];
    GetPrivateProfileStringA("Race", "CourseGateRadius", "", buf, sizeof buf, ini_path().c_str());
    if (!buf[0]) WritePrivateProfileStringA("Race", "CourseGateRadius", "4", ini_path().c_str());
    const float r = buf[0] ? float(std::atof(buf)) : 4.0f;
    return r > 0 ? r : 4.0f;
}

// Home follows the race: the last gate passed, so after a crash the arrow
// points at where to rejoin, and the start line again after the finish.
void gate_tick(const fpv_frame &f) {
    if (!g_gates.update(f.position)) return;
    const int n = int(g_gates.passed()), all = int(g_gates.count());
    if (g_gates.missed() >= 0)
        fpvlog::write("race: gate %d not seen, %.1f m from its centre at best (raise [Race] CourseGateRadius if the game counted it)",
                      g_gates.missed() + 1, g_gates.missed_by());
    fpvlog::write("race: gate %d of %d passed, %.1f m from its centre (size %.2f), home moved %s", n, all,
                  g_gates.closest(), g_gates.gate(n - 1).scale, n == all ? "to the start line" : "there");
    fpv.fpv_gps_set_home(n == all ? g_gate0 : g_gates.gate(n - 1).pos);
}

// The van's free flight, open once its three races are done: the same script
// and drone as a race, on route 0, without gates, clock or finish.
bool g_free_flight = false;

// Our own tracks work in the mod's own flights and in a van's free flight, not
// in one of the game's races.
bool tracks_here() { return !g_borrowed_session || g_free_flight; }

void free_flight_tick() {
    if (g_free_flight || racestate::route() != 0) return;
    g_free_flight = true;
    g_gates.start({}, gate_radius());
    g_have_finish = false;
    if (fpv.fpv_lap_timer_set_gate) fpv.fpv_lap_timer_set_gate(nullptr, 1);
    fpvlog::write("race: the van's free flight, our own tracks work here");
}

void lap_gate_start() {
    g_free_flight = false;
    for (int i = 0; i < 3; ++i) g_gate0[i] = g_spawn_pos[i];
    g_gate_moved = false;
    char buf[64];
    GetPrivateProfileStringA("RaceFinish", start_key().c_str(), "", buf, sizeof buf, ini_path().c_str());
    gates::Course course;
    const bool known = gates::load(fpvlog::mod_dir() + "\\races.txt", g_gate0, course);
    if (known) std::copy(course.finish, course.finish + 3, g_finish);
    g_gates.start(course.gates, gate_radius());
    fpvlog::write("race: %d gates known on this course", int(g_gates.count()));
    g_have_finish = known ||
                    (std::sscanf(buf, "%f,%f,%f", &g_finish[0], &g_finish[1], &g_finish[2]) == 3 &&
                     std::hypot(g_finish[0] - g_gate0[0], g_finish[1] - g_gate0[1]) > 50.0f);
    // home is the start line: the home arrow and distance point back to it
    // (start() set it back to the arming point; the next launch does again)
    fpv.fpv_gps_set_home(g_gate0);
    if (!fpv.fpv_lap_timer_set_gate) return;  // an upstream libfpv.dll
    fpv.fpv_lap_timer_set_gate(g_gate0, 1);
    fpvlog::write("race: lap timer gate 0 (start) at %.1f %.1f %.1f, %s", g_gate0[0], g_gate0[1], g_gate0[2],
                  g_have_finish ? "finish known: point to point" : "a loop (or the finish not known yet)");
}

void lap_gate_tick(const fpv_frame &f) {
    if (!g_have_finish || g_gate_moved || !fpv.fpv_lap_timer_set_gate) return;
    if (std::hypot(f.position[0] - g_gate0[0], f.position[1] - g_gate0[1]) < 30.0f) return;
    fpv.fpv_lap_timer_set_gate(g_finish, 0);  // the timer runs: the finish ends the "lap"
    g_gate_moved = true;
    fpvlog::write("race: lap timer gate moved to the finish at %.1f %.1f %.1f", g_finish[0], g_finish[1], g_finish[2]);
}

// ponytail: any race end counts, a race given up halfway too; the next
// finished race writes the right spot again
void lap_gate_finish_learned(const float pos[3]) {
    if (g_free_flight) return;
    if (std::hypot(pos[0] - g_gate0[0], pos[1] - g_gate0[1]) < 50.0f) return;  // a loop: gate 0 is the finish
    char v[64];
    std::snprintf(v, sizeof v, "%.1f,%.1f,%.1f", pos[0], pos[1], pos[2]);
    WritePrivateProfileStringA("RaceFinish", start_key().c_str(), v, ini_path().c_str());
    fpvlog::write("race: finish for the start at %s kept: %s", start_key().c_str(), v);
}

void start() {
    if (!g_borrowed_session && nav::going()) {  // the drone would fall through the ground
        fpvlog::write("launch refused: the place is still loading");
        return toast::show("Wait: the place is still loading", toast::Warn);
    }
    g_launch = Launch{now_ms()};
    tricks::start_run();  // each flight has its own score
    if (!fpvapi::load()) {
        fpvlog::write("libfpv failed to load, no flight");
        return;
    }
    launch_step("libfpv loaded");
    g_player = PLAYER::GET_PLAYER_INDEX();
    g_ped = PLAYER::PLAYER_PED_ID();
    shv::Vec3 p = ped_position();
    float heading = ENTITY::GET_ENTITY_HEADING(g_ped);  // radians in Vice City

    if (g_borrowed_session) {
        // A takeover: the race drone, where and as it sits; probes pass
        // through it and the player seated in it.
        const shv::Vec3 d = ENTITY::GET_ENTITY_COORDS(g_borrowed, false);
        heading = ENTITY::GET_ENTITY_HEADING(g_borrowed);
        g_spawn_pos[0] = d.x, g_spawn_pos[1] = d.y, g_spawn_pos[2] = d.z;
        world::ignore_entity(g_borrowed);
        world::ignore_also(g_ped);
        race_link(true);
    } else {
        g_pilot_spot[0] = p.x, g_pilot_spot[1] = p.y, g_pilot_spot[2] = p.z, g_pilot_spot[3] = heading * 57.2957795f;
        // Two metres in front of the player, resting on whatever is there.
        world::ignore_entity(g_ped);
        g_spawn_pos[0] = p.x - std::sin(heading) * 2.0f;
        g_spawn_pos[1] = p.y + std::cos(heading) * 2.0f;
        float origin[3] = {g_spawn_pos[0], g_spawn_pos[1], p.z + 1.0f}, down[3] = {0, 0, -1};
        fpv_raycast_hit hit{};
        g_spawn_pos[2] = world::raycast(nullptr, origin, down, 5.0f, &hit) ? origin[2] - hit.distance : p.z - 1.0f;
    }
    const float h = heading;
    g_spawn_rot[0] = 0;
    g_spawn_rot[1] = 0;
    g_spawn_rot[2] = std::sin(h / 2);
    g_spawn_rot[3] = std::cos(h / 2);

    fpv_drone_desc desc;
    fpv.fpv_drone_desc_defaults(&desc);
    if (!g_next_preset.empty() && g_next_after == selected_preset()) desc.preset = g_next_preset.c_str();  // unless another one was chosen in the tab since
    fpvlog::write("preset at launch: %s", desc.preset ? desc.preset : selected_preset().c_str());
    for (int i = 0; i < 3; ++i) desc.position[i] = g_spawn_pos[i];
    for (int i = 0; i < 4; ++i) desc.rotation[i] = g_spawn_rot[i];
    desc.pilot_position[0] = p.x;
    desc.pilot_position[1] = p.y;
    desc.pilot_position[2] = p.z;
    if (g_borrowed_session) pad_place(g_spawn_pos);  // before the drone: it must never fall
    world::new_frame();
    fpv_result r = fpv.fpv_drone_create(&desc, &g_drone);
    if (r != FPV_OK) {
        fpvlog::write("fpv_drone_create: %s (%s)", fpv.fpv_result_string(r), fpv.fpv_last_error());
        g_drone = nullptr;
        world::ignore_entity(Entity{});
        world::ignore_also(Entity{});
        g_borrowed = Entity{};
        g_borrowed_session = false;
        race_link(false);
        pad_remove();
        return;
    }
    launch_step("the quad in libfpv");
    if (desc.preset) hud::keep_osd();
    g_next_preset.clear();  // libfpv keeps it now
    g_home_every_arm = -1;  // each quad has its own Betaflight settings
    fpv.fpv_world_set_raycast_callback_ex(&world::raycast_moving, nullptr);
    fpv.fpv_gps_set_home(nullptr);  // home is where the drone arms, as on a real quad
    if (fpv.fpv_lap_timer_set_gate) fpv.fpv_lap_timer_set_gate(nullptr, 1);  // parked: the OSD hides the lap elements
    if (g_borrowed_session) lap_gate_start();  // a race: home and gate 0 on the start line
    g_size = -1;  // the first frame spawns the model for the quad's size
    g_react = !g_borrowed_session && people() == PeopleRace;
    g_react_ready = Entity{};
    if (g_react) seat_begin(p, heading), launch_step("the stand-in");
    // seated, in a race too: no radio in the player's hand
    if (!g_borrowed_session && g_seat == Seat::No && !models::have_goggles()) gear::start(g_ped);
    g_was_armed = false;
    g_have_frame = false;

    if (g_borrowed_session) {
        ENTITY::FREEZE_ENTITY_POSITION(g_borrowed, true);  // libfpv moves it now, not the game
        g_size = -1;
    } else if (g_seat != Seat::No) {
        ENTITY::SET_ENTITY_INVINCIBLE(g_ped, true);  // not frozen: react_tick seats them
    } else {
        hold_player(true);
    }
    read_bezel_rect();
    g_cam = CAM::CREATE_CAMERA(kDefaultScriptedCamera, false);
    g_cam_shown = false;  // it has no place yet: the first frame of the flight shows it
    QueryPerformanceCounter(&g_last_tick);
    g_first_sim_time = -1;
    g_view = View::Fpv;
    audio::start();
    radio::start();
    if (!g_borrowed_session) fpv.fpv_overlay_set_action(kMovePlayerAction, "Move player here (Y)");

    fpv_input_status st{};
    st.struct_size = sizeof st;
    fpv.fpv_input_get_status(&st);
    fpvlog::write("%s at %.2f %.2f %.2f heading %.1f, cam %d, input %d '%s'%s",
                  g_borrowed_session ? "race drone taken over" : "drone launched", g_spawn_pos[0],
                  g_spawn_pos[1], g_spawn_pos[2], heading * kRadToDeg, g_cam, int(st.source), st.device_name,
                  st.needs_setup ? " (needs setup)" : "");
    launch_step("the rest of the start");
}

void stop() {
    fpv.fpv_overlay_set_action(kMovePlayerAction, nullptr);
    audio::stop();  // before the drone: the audio thread reads libfpv's synth
    radio::stop();
    dvr::stop();
    if (g_cam) {
        CAM::RENDER_SCRIPT_CAMS(false, false, 0, true, false, 0);
        CAM::SET_CAM_ACTIVE(g_cam, false);
        CAM::DESTROY_CAM(g_cam, false);
        g_cam = 0;
    }
    STREAMING::CLEAR_FOCUS();
    if (g_borrowed.valid()) {  // the race's drone goes back to the race, where it is
        if (ENTITY::DOES_ENTITY_EXIST(g_borrowed)) {
            ENTITY::FREEZE_ENTITY_POSITION(g_borrowed, false);
            ENTITY::SET_ENTITY_VISIBLE(g_borrowed, true);
            ENTITY::RESET_ENTITY_ALPHA(g_borrowed);  // see-through in the FPV view (update_prop)
        }
        g_prop = Entity{};
        g_borrowed = Entity{};
        world::ignore_also(Entity{});
        race_link(false);
        fpvlog::write("race drone handed back to the race");
    }
    race_link(false);
    g_show_until = (GetTickCount() + 4000) | 1;
    g_test = TestOff;
    if (g_waits) fpv.fpv_set_paused(g_waits = false);
    gamehud::tick(false);
    racepack::tick(false);
    set_drone_mode(false);
    g_react = false;
    standin::stop();
    const bool seated = g_seat != Seat::No;
    seat_end();  // keeps the drone while the player is in it
    delete_prop();
    models::stop();
    gear::stop(g_ped);
    race::stop();
    peds::stop();
    publish_osd(nullptr, false);
    if (!g_borrowed_session && !seated) hold_player(false);  // seated: leave_tick lets go
    g_borrowed_session = false;
    if (g_drone) {
        fpv.fpv_world_set_raycast_callback_ex(nullptr, nullptr);
        world::ignore_entity(Entity{});
        world::ignore_also(Entity{});
        fpv.fpv_drone_delete(g_drone);
        g_drone = nullptr;
        pad_remove();
    }
    publish_status(false);
    fpvlog::write("drone stopped");
}

// A new drone at the launch spot (R).
// R. The launch spot's collision unloads once the drone has flown away, and a
// drone reset onto missing ground falls through it: stream the spot back in
// first, then reset (respawn_when_loaded, every tick).
int g_respawn_wait = 0;  // ticks left to wait for the launch spot's ground
// In a race (a takeover), R goes back along the line flown, not to the
// start: the drone's position every half second while it flew armed and
// clear of the ground, kept for 10 s. R takes the one from about 3 s before,
// level, facing the way it flew then.
// ponytail: a rewind, not the race's own checkpoints; use those once the
// race trace shows where the game keeps them.
struct Waypoint { float pos[3]; float heading; };
constexpr int kWaypoints = 20;
Waypoint g_waypoints[kWaypoints];
int g_waypoint_count = 0, g_waypoint_next = 0;
float g_waypoint_timer = 0;
float g_reset_pos[3], g_reset_rot[4];  // where the pending respawn goes
bool g_reset_midair = false;           // a rewind point: no ground to wait for

// A pop-up at the race start: the takeover leaves the quad disarmed, and
// Betaflight refuses to arm with the throttle up. Once at the takeover, and
// again whenever the throttle is what blocks the arming.
void race_start_hint(const fpv_frame &f) {
    static bool shown = false, throttle = false;
    if (!g_race_hinted) {
        g_race_hinted = true;
        shown = throttle = false;
    }
    if (f.flags & FPV_DRONE_ARMED) return;
    if (!shown) {
        shown = true;
        toast::show("Vice City FPV: the drone is yours. Throttle down, then arm on your switch.");
    }
    const bool blocked = std::strstr(f.arming_disable_text, "THROTTLE") != nullptr;
    if (blocked && !throttle)
        toast::show("Vice City FPV: lower the throttle to arm.");
    throttle = blocked;
}

void note_waypoint(const fpv_frame &f, float dt) {
    g_waypoint_timer += dt;
    if (g_waypoint_timer < 0.5f) return;
    g_waypoint_timer = 0;
    const float speed = std::sqrt(f.velocity[0] * f.velocity[0] + f.velocity[1] * f.velocity[1] + f.velocity[2] * f.velocity[2]);
    const bool flying = (f.flags & FPV_DRONE_ARMED) && !(f.flags & (FPV_DRONE_CRASHED | FPV_DRONE_ON_GROUND)) && speed > 2.0f;
    if (!flying) return;
    // Under the map there is no ground below: not a place to come back to.
    const float down[3] = {0, 0, -1};
    fpv_raycast_hit hit{};
    if (!world::raycast(nullptr, f.position, down, 300.0f, &hit)) return;
    Waypoint &w = g_waypoints[g_waypoint_next];
    for (int i = 0; i < 3; ++i) w.pos[i] = f.position[i];
    w.heading = std::atan2(-f.camera.forward[0], f.camera.forward[1]);
    g_waypoint_next = (g_waypoint_next + 1) % kWaypoints;
    if (g_waypoint_count < kWaypoints) ++g_waypoint_count;
}

// [Race] PerfectLink (default on): in a race the radio link never drops, so
// trees between the pilot and a far gate do not cause RXLOSS. The player's
// own link setting comes back at the hand-back.
void race_link(bool racing) {
    static fpv_rc_link_config saved{};
    static bool held = false;
    if (!racing) g_race_perfect = false;
    if (racing && !held) {
        const int on = GetPrivateProfileIntA("Race", "PerfectLink", -1, ini_path().c_str());
        if (on < 0) WritePrivateProfileStringA("Race", "PerfectLink", "1", ini_path().c_str());
        if (on == 0) return;
        g_race_perfect = true;  // the picture too (publish)
        saved.struct_size = sizeof saved;
        if (fpv.fpv_rc_link_get_config(&saved) != FPV_OK || !saved.enabled) return;
        fpv_rc_link_config perfect = saved;
        perfect.enabled = 0;
        held = fpv.fpv_rc_link_set_config(&perfect) == FPV_OK;
        if (held) fpvlog::write("race: perfect radio link ([Race] PerfectLink)");
    } else if (!racing && held) {
        fpv.fpv_rc_link_set_config(&saved);
        held = false;
    }
}

// Puts the quad at a place of one of our own races, on a pad.
void go_to(const race::Place &p) {
    g_respawn_wait = 120;
    for (int i = 0; i < 3; ++i) g_reset_pos[i] = p.pos[i];
    g_reset_rot[0] = 0, g_reset_rot[1] = 0, g_reset_rot[2] = std::sin(p.heading / 2), g_reset_rot[3] = std::cos(p.heading / 2);
    g_reset_midair = true;
    pad_place(p.pos);
}

// One of our own races: to the pad, 3-2-1 once the ground there is loaded, and
// the quad stays on the pad until GO.
void own_race_tick(const fpv_frame &f) {
    static bool counting = false;
    static int waited = 0;
    race::Place p;
    if (race::take_start(&p)) {
        race_link(true);  // the track may be far from the pilot; until the landing, or the quad drops out of the sky after the finish
        go_to(p);
        counting = false, waited = 0;
        return;
    }
    if (g_respawn_wait > 0) return;
    if (!race::holding()) {
        pad_tick(f);
        return;
    }
    bool start;
    if (!race::reset_place(&p, &start)) return;
    if (std::hypot(f.position[0] - p.pos[0], f.position[1] - p.pos[1]) > 0.6f || std::fabs(f.position[2] - p.pos[2]) > 0.5f) {
        fpvlog::write("race: off before GO, back on the pad");
        go_to(p);
        return;
    }
    if (counting) return;
    const float down[3] = {0, 0, -1};
    fpv_raycast_hit hit{};
    if (!world::raycast(nullptr, p.pos, down, 300.0f, &hit) && ++waited < 600) return;  // far away: still loading
    counting = true;
    race::at_start();
}

void respawn() {
    g_test = TestOff;
    race::Place place;
    bool at_start = false;
    if (tracks_here() && race::reset_place(&place, &at_start)) {
        fpvlog::write("respawn: %s", at_start ? "the race's start" : "the last gate passed");
        go_to(place);
        return;
    }
    if (g_respawn_wait == 0) fpvlog::write("respawn requested");
    g_respawn_wait = 120;
    for (int i = 0; i < 3; ++i) g_reset_pos[i] = g_spawn_pos[i];
    for (int i = 0; i < 4; ++i) g_reset_rot[i] = g_spawn_rot[i];
    g_reset_midair = false;
    const size_t gate = g_borrowed_session ? g_gates.passed() : 0;
    if (gate > 0 && gate < g_gates.count()) {  // the last gate passed, facing the next one
        const float *at = g_gates.gate(gate - 1).pos, *next = g_gates.gate(gate).pos;
        for (int i = 0; i < 3; ++i) g_reset_pos[i] = at[i];
        const float h = std::atan2(-(next[0] - at[0]), next[1] - at[1]);
        g_reset_rot[0] = 0, g_reset_rot[1] = 0, g_reset_rot[2] = std::sin(h / 2), g_reset_rot[3] = std::cos(h / 2);
        g_reset_midair = true;
        fpvlog::write("respawn: at gate %d of %d", int(gate), int(g_gates.count()));
    } else if (g_borrowed_session && !g_free_flight && g_gates.count() == 0 && g_waypoint_count > 0) {  // gates not known
        const int back = std::min(g_waypoint_count, 6);  // about 3 s before now
        const Waypoint &w = g_waypoints[(g_waypoint_next - back + kWaypoints) % kWaypoints];
        for (int i = 0; i < 3; ++i) g_reset_pos[i] = w.pos[i];
        g_reset_rot[0] = 0, g_reset_rot[1] = 0, g_reset_rot[2] = std::sin(w.heading / 2), g_reset_rot[3] = std::cos(w.heading / 2);
        g_reset_midair = true;
        g_waypoint_count = 0;  // not back into the same crash
        fpvlog::write("respawn: back along the line to %.1f %.1f %.1f", w.pos[0], w.pos[1], w.pos[2]);
    }
    if (g_borrowed_session) {  // a pad there too: time to arm and find the next gate
        pad_place(g_reset_pos);
        g_reset_midair |= g_pad != 0;  // the pad is the ground
    }
}

// The game's own Retry puts its drone back on the start line. The mod flies
// that drone, so it goes back too, with the gates and the lap timer.
bool g_retry = false;
void race_retry_tick() {
    const racestate::State s = racestate::state();
    if (s == racestate::Reset) g_retry = true;
    if (!g_retry || (s != racestate::Prepare && s != racestate::Countdown && s != racestate::Racing)) return;
    g_retry = false;
    fpvlog::write("race: retried in the game, back to the start line");
    g_waypoint_count = 0;
    lap_gate_start();    // first: no gate is passed any more, so the reset goes to the start
    free_flight_tick();
    respawn();
}

// The clock and the target times of one of the game's races.
medals::Targets g_targets;
int g_race_from = 0;  // the game's timer at the start, 0: not racing. It stops in the pause menu

// The game's own target time for this race, or one from the course's length.
// [RaceTargets]: your own times in seconds, "x,y=gold,silver,bronze" with the
// start from the log.
medals::Targets course_targets() {
    double metres = 0;
    for (size_t i = 0; i < g_gates.count(); ++i) {
        const float *a = i ? g_gates.gate(i - 1).pos : g_gate0, *b = g_gates.gate(i).pos;
        metres += std::sqrt((b[0] - a[0]) * (b[0] - a[0]) + (b[1] - a[1]) * (b[1] - a[1]) + (b[2] - a[2]) * (b[2] - a[2]));
    }
    const int game = racestate::target_ms();
    medals::Targets t = game > 0 ? medals::from_target(game / 1000.0) : medals::from_length(metres);
    char buf[64];
    GetPrivateProfileStringA("RaceTargets", start_key().c_str(), "", buf, sizeof buf, ini_path().c_str());
    double own[3];
    const bool mine = std::sscanf(buf, "%lf,%lf,%lf", &own[0], &own[1], &own[2]) == 3;
    if (mine) std::copy(own, own + 3, t.seconds);
    if (t)
        fpvlog::write("race: %.0f m from start %s, gold %s, silver %s, bronze %s (%s)", metres, start_key().c_str(),
                      medals::clock(t.seconds[0]).c_str(), medals::clock(t.seconds[1]).c_str(), medals::clock(t.seconds[2]).c_str(),
                      mine ? "[RaceTargets]" : game > 0 ? "the game's target time" : "from the length");
    return t;
}

void race_clock_tick() {
    static int last = racestate::Unknown, last_medal = -1;
    const racestate::State s = racestate::state();
    const int now = MISC::GET_GAME_TIMER();
    if (s == racestate::Racing && last != s && racestate::route() > 0) {
        g_race_from = now;
        g_targets = course_targets();
        last_medal = -1;
    }
    char line[96] = "";
    int medal = -1;
    if (s == racestate::Racing && g_race_from) {
        const double t = (now - g_race_from) / 1000.0;
        char gate[32] = "";
        if (g_gates.count() && g_gates.passed() < g_gates.count())
            std::snprintf(gate, sizeof gate, "   GATE %d/%d", int(g_gates.passed()) + 1, int(g_gates.count()));
        if (g_targets) medal = medals::at(g_targets, t);
        std::snprintf(line, sizeof line, "%s%s%s%s", medals::clock(t).c_str(), gate, g_targets ? "   " : "",
                      g_targets ? medals::target_text(g_targets, t).c_str() : "");
        if (medal != last_medal) fpvlog::write("race: target now %s at %.1f s", medal < 0 ? "none" : medals::name(medals::Medal(medal)), t);
        last_medal = medal;
    } else if ((s == racestate::Finished || s == racestate::Results) && g_race_from && racestate::time_ms() > 0) {
        const double t = racestate::time_ms() / 1000.0;  // the game's own time decides
        if (g_targets) medal = medals::at(g_targets, t);
        std::snprintf(line, sizeof line, "FINISHED  %s   %s", medals::clock(t).c_str(),
                      medal < 0 ? "" : medal == medals::Dsq ? "OUT OF TIME" : medals::name(medals::Medal(medal)));
        if (last != s) fpvlog::write("race: %s", line);
    }
    last = s;
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    std::copy(line, line + sizeof line, g_race_line);
    g_race_medal = medal;
}

void respawn_when_loaded() {
    STREAMING::SET_FOCUS_POS_AND_VEL(shv::vec(g_reset_pos), shv::vec(0, 0, 0));
    STREAMING::REQUEST_COLLISION_AT_COORD(shv::vec(g_reset_pos));
    float origin[3] = {g_reset_pos[0], g_reset_pos[1], g_reset_pos[2] + 1.0f}, down[3] = {0, 0, -1};
    fpv_raycast_hit hit{};
    const bool ground = g_reset_midair || world::raycast(nullptr, origin, down, 3.0f, &hit) != 0;
    if (!ground && --g_respawn_wait > 0) return;
    if (!ground) fpvlog::write("respawn: no ground at the launch spot after 120 ticks, resetting anyway");
    g_respawn_wait = 0;
    fpv.fpv_drone_repair(g_drone);
    world::new_frame();
    fpv_result r = fpv.fpv_drone_reset(g_drone, g_reset_pos, g_reset_rot);
    fpvlog::write("respawn: %s", r == FPV_OK ? "done" : fpv.fpv_last_error());
    g_first_sim_time = -1;
    if (tracks_here()) race::restart();  // the game runs its own race
}

}  // namespace

// SET_CAM_ROT with order 2 builds the camera as Rz(yaw) Rx(pitch) Ry(roll) in
// the game's frame (X right, Y forward, Z up): roll about the view axis first, then
// pitch, then heading. Its bottom row is (-cos p sin r, sin p, cos p cos r)
// across right, forward, up, and forward is (-sin yaw cos p, cos yaw cos p, sin p).
bool active() { return g_drone != nullptr; }
bool leaving() { return g_leave_ticks > 0; }
bool in_race() { return g_drone && g_borrowed_session; }
const char *view_name() {
    if (g_drone && g_test) return kTestNames[g_test];
    return !g_drone ? "on foot" : g_view == View::Fpv ? (g_borrowed_session ? "FPV view, the game's drone" : racepack::on() ? "FPV view, race pack" : "FPV view, no race pack") : g_view == View::Chase ? "chase view" : "line of sight";
}
bool own_tracks() { return g_drone && tracks_here(); }
bool buzzer() { return g_drone && (g_frame.flags & FPV_DRONE_BEEPER); }
bool position(float out[3]) {
    if (!g_drone || !g_have_frame) return false;
    std::copy(g_frame.position, g_frame.position + 3, out);
    return true;
}
bool pilot_spot(float out[4]) {
    if (g_drone && g_borrowed_session) return false;  // the pilot of one of the game's races
    if (g_drone) return std::copy(g_pilot_spot, g_pilot_spot + 4, out), true;
    const Ped ped = PLAYER::PLAYER_PED_ID();
    const shv::Vec3 p = ENTITY::GET_ENTITY_COORDS(ped, false);
    out[0] = p.x, out[1] = p.y, out[2] = p.z, out[3] = ENTITY::GET_ENTITY_HEADING(ped) * 57.2957795f;
    return true;
}

// The mod is unloaded (a hot reload): no later tick finishes leave_tick. The
// drone stays in the world rather than go while the player may be in it.
void leave_now() {
    if (!leaving()) return;
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(g_ped, false, true);
    ENTITY::SET_ENTITY_COORDS(g_ped, shv::vec(g_exit_pos), false, false, false, false, 0.0f);
    shv::delete_entity(g_stand_in);
    hold_player(false);
    g_leave_ticks = 0;
    fpvlog::write("react: unloaded while leaving the drone");
}
bool race_hud(char *line, size_t size, int *medal) {
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    if (!g_race_line[0]) return false;
    std::snprintf(line, size, "%s", g_race_line);
    *medal = g_race_medal;
    return true;
}

bool game_reactions() { return g_drone && (g_borrowed_session || g_react); }

Status status() {
    std::lock_guard<std::mutex> lock(g_status_mutex);
    return g_status;
}

bool camera_view(project::View *view) {
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    if (g_have_cam_view) *view = g_cam_view;
    return g_have_cam_view;
}

bool home(float out[4]) {
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    std::copy(g_home, g_home + 4, out);
    return g_have_home;
}

std::string preset() {
    if (!g_next_preset.empty()) return g_next_preset;
    return selected_preset();
}
static const struct {
    const char *name;
    int look;
    hud::Osd osd;
} kOwnDrones[] = {{"Leonida Lightning", 0, hud::Hd}, {"Bayside Buzz", 0, hud::Analog}, {"LeonidaFPV", 1, hud::O4}};
int own_look(const std::string &name) {
    for (const auto &d : kOwnDrones)
        if (name == d.name) return d.look;
    return -1;
}
static void own_style(const std::string &name) {
    for (const auto &d : kOwnDrones)
        if (name == d.name) models::set_look(d.look), hud::set_osd(d.osd);
}
bool set_preset(const char *name) {
    if (!g_drone) {
        own_style(name);
        fpvlog::write("preset %s: flies next", name);
        return g_next_preset = name, g_next_after = selected_preset(), true;
    }
    fpvlog::write("preset %s: switching in flight", name);  // a freeze shows here: this line without the next one
    const bool ok = fpv.fpv_drone_set_preset && fpv.fpv_drone_set_preset(g_drone, name) == FPV_OK;
    if (ok) hud::keep_osd(), own_style(name), g_home_every_arm = -1;
    fpvlog::write("preset %s: %s", name, ok ? "flies" : "refused");
    return ok;
}

int headlights() { return headlight_mode(); }
void set_headlights(int mode) { save_headlights(mode), headlight_badge(); }
std::atomic<int> g_led_color{-1};  // [Drone] LedColor, -1: not read from the ini yet
int led_color() {
    if (g_led_color < 0) g_led_color = std::clamp(int(GetPrivateProfileIntA("Drone", "LedColor", 0, ini_path().c_str())), 0, leds::kColorCount - 1);
    return g_led_color;
}
void set_led_color(int color) {
    g_led_color = std::clamp(color, 0, leds::kColorCount - 1);
    write_drone_int("LedColor", g_led_color);
    fpvlog::write("LED color: %s", leds::kColors[g_led_color].name);
}
int headlight_beam() { return beam_type(); }
void set_headlight_beam(int beam) { save_beam(beam), headlight_badge(); }

bool osd_frame(fpv_frame *out) {
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    if (!g_osd_visible) return false;
    *out = g_osd_frame;
    return true;
}

uint64_t prop_model(float yaw[4]) {
    std::copy(g_prop_yaw, g_prop_yaw + 4, yaw);
    return g_prop.valid() ? shv::entity_model(g_prop) : 0;
}

bool own_model() { return g_own_model; }
float *headlight_angle() { return headlight_angle_value(); }
void save_headlight_angle() {
    float &a = *headlight_angle_value();
    a = std::clamp(a, kHeadlightMin, kHeadlightMax);
    char buf[16];
    std::snprintf(buf, sizeof buf, "%.0f", a);
    WritePrivateProfileStringA("Drone", "HeadlightAngle", buf, ini_path().c_str());
}
// Until the menu and the tab take degrees: their 0..1 slider spans -30..+65, live.
float *aim_headlights() {
    static float fraction = -1, given = -1;
    float &a = *headlight_angle_value();
    if (fraction != given) a = kHeadlightMin + std::clamp(fraction, 0.0f, 1.0f) * (kHeadlightMax - kHeadlightMin);
    fraction = given = (a - kHeadlightMin) / (kHeadlightMax - kHeadlightMin);
    return &fraction;
}
void save_headlight_aim() { aim_headlights(), save_headlight_angle(); }
void own_ghost(const float *pos, const float *q, int alpha) {
    if (g_own_model) models::ghost(pos, q, alpha);
}

double flight_seconds() {
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    return g_flight_seconds;
}
double armed_seconds() {
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    return g_armed_seconds;
}
float rc_quality() {
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    return g_rc_quality;
}

bool option(Option o) {
    if (g_options[o] < 0) {
        read_settings();  // writes the missing keys
        g_options[o] = GetPrivateProfileIntA("Drone", kOptions[o].key, kOptions[o].fallback, ini_path().c_str()) != 0;
    }
    return g_options[o] == 1;
}

void set_option(Option o, bool on) {
    g_options[o] = on ? 1 : 0;
    WritePrivateProfileStringA("Drone", kOptions[o].key, on ? "1" : "0", ini_path().c_str());
}

bool reactions() { return !option(CalmPeople); }

void set_reactions(bool on) {
    set_option(CalmPeople, !on);
    static const char *const kOn[PeopleCount] = {"They look, and stay calm", "They look, and the drone can hurt them", "As in the game's drone races"};
    toast::show(on ? std::string("People react\n") + kOn[people()] + (race_waits() ? ", from the next flight" : "") : "People ignore the drone\nNo reactions, no police", on ? toast::BadgeOrange : toast::BadgeTeal);
    fpvlog::write("people reactions: %s, type %d", on ? "on" : "off", people());
}

int people() {
    if (g_people < 0) {
        const int v = GetPrivateProfileIntA("Drone", "Reactions", -1, ini_path().c_str());
        // before this key there was [Drone] GameReactions=1 for the race type
        g_people = v >= 0 && v < PeopleCount ? v : GetPrivateProfileIntA("Drone", "GameReactions", 0, ini_path().c_str()) == 1 ? PeopleRace : PeopleNormal;
        WritePrivateProfileStringA("Drone", "Reactions", std::to_string(int(g_people)).c_str(), ini_path().c_str());
        WritePrivateProfileStringA("Drone", "GameReactions", nullptr, ini_path().c_str());
    }
    return g_people;
}

// The race type needs the player in the drone's seat, which only a launch does.
bool race_waits() { return active() && !g_borrowed_session && people() == PeopleRace && !g_react; }

void set_people(int mode) {
    const int was = people();
    g_people = std::clamp(mode, 0, int(PeopleCount) - 1);
    WritePrivateProfileStringA("Drone", "Reactions", std::to_string(int(g_people)).c_str(), ini_path().c_str());
    fpvlog::write("people: type %d, was %d%s", int(g_people), was, race_waits() ? " (race setup from the next flight)" : "");
    set_reactions(true);
}

bool home_on_every_arm() {
    if (g_home_every_arm < 0 && fpvapi::loaded() && fpv.fpv_cli_exec) {
        char *out = nullptr;
        if (fpv.fpv_cli_exec("get gps_set_home_point_once\n", &out) == FPV_OK && out)
            g_home_every_arm = std::strstr(out, "gps_set_home_point_once = OFF") != nullptr;
        fpv.fpv_free(out);
    }
    return g_home_every_arm != 0;  // Betaflight's default until read
}

void set_home_on_every_arm(bool on) {
    if (!fpvapi::loaded() || !fpv.fpv_cli_exec) return;
    char *out = nullptr;
    if (fpv.fpv_cli_exec(on ? "set gps_set_home_point_once = OFF\nsave noreboot\n"
                            : "set gps_set_home_point_once = ON\nsave noreboot\n",
                         &out) == FPV_OK)
        g_home_every_arm = on;
    fpv.fpv_free(out);
}

LensState lens_state() {
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    return g_lens;
}

// The player faces the drone's heading.
void move_player_here() {
    if (g_borrowed_session) return;  // the player sits in the race drone
    float pos[3] = {g_frame.position[0], g_frame.position[1], g_frame.position[2]};
    const float *f = g_frame.camera.forward;
    float heading = (f[0] * f[0] + f[1] * f[1] > 1e-6f) ? std::atan2(-f[0], f[1]) : 0;  // radians
    // Stand on whatever is under the drone (roof, road, floor); the probe
    // already ignores the player. Fall back to the drone's own height.
    float origin[3] = {pos[0], pos[1], pos[2] + 0.5f}, down[3] = {0, 0, -1};
    fpv_raycast_hit hit{};
    bool ground = world::raycast(nullptr, origin, down, 300.0f, &hit) != 0;
    float z = ground ? origin[2] - hit.distance : pos[2];
    if (g_seat != Seat::No) {  // leave_tick puts them there once they are out of the drone
        g_exit_pos[0] = pos[0], g_exit_pos[1] = pos[1], g_exit_pos[2] = z + 1.0f;
        g_exit_heading = heading;
        stop();
        return;
    }
    stop();
    ENTITY::SET_ENTITY_COORDS(g_ped, shv::vec(pos[0], pos[1], z + 1.0f), false, false, false, false, 0.0f);
    ENTITY::SET_ENTITY_HEADING(g_ped, heading);
    fpvlog::write("moved the player to the drone: %.2f %.2f %.2f (ground %s) heading %.1f", pos[0], pos[1], z,
                  ground ? "hit" : "missed", heading * kRadToDeg);
}

void toggle() {
    if (active())
        stop();
    else if (!leaving())
        start();
}

void take_over(Entity race_drone) {
    if (g_drone || leaving() || !race_drone.valid()) return;
    g_borrowed = race_drone;
    g_borrowed_session = true;
    g_race_hinted = false;
    start();
}

// Num / (a test key) switches race reactions on and off, flying or not.
void react_keys() {
    if (!key_pressed(VK_DIVIDE) || menu::busy() || trackmenu::busy()) return;
    set_people(people() == PeopleRace ? PeopleNormal : PeopleRace);
}

// [Drone] CalmPeople (Num *, people reactions off): people stop seeing the drone, as before the
// game's reactions were on. Everyone and the police ignore the player (who
// sits in the drone), and the drone's "shocking events" are suppressed, so no
// new anger starts. Turning it on also clears what is already there: the
// wanted level, the crimes on record and the open shocking events.
// The calm type (Police) is the same, but people still look.
enum class Calm { No, Police, All };
Calm g_calm_applied = Calm::No;

void calm_apply(Calm to) {
    if (to == g_calm_applied) return;
    g_calm_applied = to;
    PLAYER::SET_EVERYONE_IGNORE_PLAYER(g_ped, to == Calm::All);
    PLAYER::SET_POLICE_IGNORE_PLAYER(g_ped, to != Calm::No);
    if (to != Calm::No) {
        if (PLAYER::GET_PLAYER_WANTED_LEVEL(g_ped)) PLAYER::CLEAR_PLAYER_WANTED_LEVEL(g_ped);
        if (nativeExists(kAbsolveCrimes)) vh::invoke<void>(kAbsolveCrimes, g_ped, 0, g_ped);
        EVENT::REMOVE_ALL_SHOCKING_EVENTS(false);
    }
    fpvlog::write("calm: people %s the drone%s", to == Calm::All ? "ignore" : "see", to == Calm::Police ? ", the police do not" : "");
}

void calm_tick() {
    if (key_pressed(keys::vk(keys::Calm)) && !menu::busy() && !trackmenu::busy()) set_reactions(!reactions());
    calm_apply(!g_drone ? Calm::No : !reactions() ? Calm::All : people() == PeopleCalm ? Calm::Police : Calm::No);
    if (g_calm_applied != Calm::No) EVENT::SUPPRESS_SHOCKING_EVENTS_NEXT_FRAME();
}

void tick() {
    react_keys();
    calm_tick();  // before the first launch too, which loads libfpv
    if (!g_drone && !leaving()) show_player_tick();
    if (!fpvapi::loaded()) return;
    hud::tick(g_drone && g_have_frame && (g_frame.flags & FPV_DRONE_ARMED));
    if (leaving()) {
        blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
        leave_tick();
        return;
    }
    if (!fpv.fpv_overlay_is_open()) forward_keys();  // otherwise the keys are typing in the ReShade tab
    for (uint32_t id; (id = fpv.fpv_overlay_poll_action()) != 0;) {
        if (id == kMovePlayerAction && g_drone) {
            move_player_here();
            return;
        }
    }
    if (!g_drone) {
        publish_status(false);
        if (race::start_wanted()) {  // Start in the tab
            start();
            if (!g_drone) race::stop();
        }
        return;
    }

    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    float dt = float(now.QuadPart - g_last_tick.QuadPart) / float(freq.QuadPart);
    g_last_tick = now;
    if (dt > 0.1f) dt = 0.1f;

    // The game must not read the flight keys (or a pad's d-pad, A and B) as
    // walking, the phone or weapons: ViceHook holds them back this frame.
    // ponytail: Esc is held back too, and the HUD stays (Vice City has no
    // HIDE_HUD_AND_RADAR_THIS_FRAME); the mod's F3 stops the flight.
    blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);

    if (ENTITY::IS_ENTITY_DEAD(g_ped)) {
        fpvlog::write("player died, drone stopped");
        stop();
        return;
    }
    // The race ended or the player got out: the race's drone goes back.
    if (g_borrowed_session && (!ENTITY::DOES_ENTITY_EXIST(g_borrowed) || !PED::IS_PED_SITTING_IN_ANY_VEHICLE(g_ped))) {
        fpvlog::write("race drone: the player is out of it, takeover ends");
        lap_gate_finish_learned(g_frame.position);
        stop();
        return;
    }
    if (g_seat == Seat::In && !in_prop()) {
        fpvlog::write("react: the player got out of the drone, flight ends");
        stop();
        return;
    }
    // the track menu is open: everything stands still, the race clock too
    if (const bool wait = (trackmenu::holds() || menu::holds()); wait != g_waits) fpv.fpv_set_paused(g_waits = wait);
    radio::tick(!fpv.fpv_overlay_wants_input());
    if (!fpv.fpv_overlay_wants_input() && !(trackmenu::busy() || menu::busy())) {  // otherwise the keys belong to the overlay
        if (key_pressed(VK_ADD)) toast::show(gamehud::next());  // Num * is people reactions, Num - opens ViceMenu on some PCs
        if (key_pressed(VK_NUMPAD1) && g_have_frame) {
            g_test = g_test ? TestOff : TestAll;
            g_test_time = 0;
            toast::show(g_test ? "Speed test: hands off for 2 minutes" : "Speed test stopped");
        }
        if (key_pressed(VK_NUMPAD0) && !g_borrowed_session) toast::show(racepack::toggle());
        if (key_pressed(keys::vk(keys::Camera))) g_view = View((int(g_view) + 1) % int(View::Count));
        if (key_pressed(keys::vk(keys::Respawn))) respawn();
        if (key_pressed(keys::vk(keys::OsdStyle))) hud::set_osd(hud::Osd((hud::osd() + 1) % hud::OsdCount));  // at once, armed too
        if (key_pressed(keys::vk(keys::Goggles))) lens::toggle_goggles();
        if (key_pressed(keys::vk(keys::NewProps)) && fpv.fpv_drone_replace_props) fpv.fpv_drone_replace_props(g_drone);
        if (key_pressed(keys::vk(keys::Headlights))) next_headlights();
        if (key_pressed(keys::vk(keys::MovePlayer))) {
            move_player_here();
            return;
        }
    }

    fpv_frame frame{};
    frame.struct_size = sizeof frame;
    fpv_result r = FPV_OK;
    if (g_test) {  // held where it was
        frame = g_frame;
        frame.impact_count = 0;
        frame.flags &= ~FPV_DRONE_RESPAWN_REQUEST;
        std::fill(frame.velocity, frame.velocity + 3, 0.0f);
        if ((g_test_time += dt) >= kTestSeconds) {
            g_test_time = 0;
            if (++g_test == TestSteps) {
                g_test = TestOff;
                toast::show("Speed test done: back at the start");
                respawn();
                return;
            }
        }
    } else {
        world::new_frame();
        r = fpv.fpv_drone_tick(g_drone, dt, &frame);
    }
    if (r != FPV_OK) {
        static int reported = 0;
        if (reported++ < 5) fpvlog::write("fpv_drone_tick: %s", fpv.fpv_result_string(r));
        return;
    }
    // Until libfpv's sim thread has stepped the new drone, the frame shows a
    // stale snapshot and interpolates from it: the camera would jump there.
    // libfpv's clock is not reset per drone, so wait 50 ms past its first reading.
    if (g_first_sim_time < 0) {
        g_first_sim_time = frame.sim_time;
        g_waypoint_count = 0;  // a new flight or reset: no line flown yet
    }
    if (frame.sim_time < g_first_sim_time + 0.05) return;
    leds::paint(frame, led_color());
    g_frame = frame;
    g_have_frame = true;
    if (g_borrowed_session) {
        note_waypoint(frame, dt);
        if (g_free_flight) own_race_tick(frame);
        else pad_tick(frame);
        race_retry_tick();
        free_flight_tick();
        race_clock_tick();
        race_start_hint(frame);
        lap_gate_tick(frame);
        gate_tick(frame);
    } else {
        own_race_tick(frame);
    }

    // Stream map detail, collision and traffic around the drone, not the
    // player standing at the launch spot (around the launch spot while R waits).
    if (g_respawn_wait > 0)
        respawn_when_loaded();
    else
        STREAMING::SET_FOCUS_POS_AND_VEL(shv::vec(frame.position), shv::vec(frame.velocity));

    const bool fpv_view = g_view == View::Fpv;
    launch_step("the first frame");
    apply_camera(fpv_view ? frame.camera : g_view == View::Chase ? frame.chase_camera : frame.los_camera, fpv_view);
    if (!g_cam_shown) {
        CAM::SET_CAM_ACTIVE(g_cam, true);
        CAM::RENDER_SCRIPT_CAMS(true, false, 0, true, false, 0);
        g_cam_shown = true;
    }
    // Before the models: each of them waits some frames for the game, and the goggles picture must not wait too.
    publish_osd(&frame, fpv_view);
    launch_step("the camera");
    update_prop(frame, fpv_view, dt);
    react_tick();
    over_vehicle_tick(frame);
    gamehud::tick(!g_borrowed_session && g_test != TestHud);  // the game's own race sets its HUD itself
    racepack::tick(!g_borrowed_session && g_test != TestPack);  // nor its content pack
    wind::tick();
    update_headlights(frame);  // with or without a model
    launch_step("HUD, wind, lights");
    gear::tick(g_ped);
    models::wear(g_borrowed_session ? Entity{} : g_seat == Seat::No ? g_ped : g_stand_in, gear::placement(gear::Goggles).show,
                 gear::placement(gear::Radio).show);
    launch_step("the goggles");
    launch_done();
    if (race::take_new_run()) tricks::start_run();
    trainer::tick(frame, dt, tracks_here() && g_respawn_wait <= 0);
    tricks::tick(frame, dt, tracks_here() && !race::racing() && trainer::current().empty() && g_respawn_wait <= 0);
    if (tricks::take_ping() | trainer::take_ping()) racesound::play(racesound::Gate);  // the notch of the trick wheel
    race::note_tricks(tricks::take(), tricks::score());
    if (tracks_here()) race::tick(frame, !fpv.fpv_overlay_wants_input() && !(trackmenu::busy() || menu::busy()));  // not in the game's own races
    if (frame.flags & FPV_DRONE_RESPAWN_REQUEST) respawn();  // the radio's respawn switch, as R
    const bool armed = (frame.flags & FPV_DRONE_ARMED) != 0;
    dvr::tick(armed);
    // Like walking out after a crash: new props, the same battery.
    if (g_was_armed && !armed && option(NewPropsOnDisarm) && fpv.fpv_drone_replace_props)
        fpv.fpv_drone_replace_props(g_drone);
    if (!g_was_armed && armed && option(RepairOnArm)) fpv.fpv_drone_repair(g_drone);
    g_was_armed = armed;
    publish_status(true);

    // the drone's weight, for how hard it hits people (500 g without the call)
    const float mass = fpv.fpv_drone_mass ? fpv.fpv_drone_mass(g_drone) : 0.5f;
    peds::tick(frame.position, frame.velocity, mass);
    for (uint32_t i = 0; i < frame.impact_count && i < FPV_MAX_IMPACTS; ++i) {
        const fpv_impact &im = frame.impacts[i];
        if (im.speed < 1.0f) continue;  // resting contact
        peds::on_impact(im.object_id, mass);
        if (fpvlog::trace()) fpvlog::write("impact at %.2f %.2f %.2f n %.2f %.2f %.2f speed %.1f impulse %.2f motor %d object %08x",
                      im.position[0], im.position[1], im.position[2], im.normal[0], im.normal[1], im.normal[2], im.speed,
                      im.impulse, int(im.motor_index), im.object_id);
    }

    // Sparse trace for debugging the axes and the camera mapping.
    static float log_timer = 0;
    log_timer += dt;
    if (log_timer > 1.0f && fpvlog::trace()) {
        log_timer = 0;
        float pitch, roll, heading;
        shv::basis_to_euler(frame.camera.forward, frame.camera.up, frame.camera.right, &pitch, &roll, &heading);
        pitch *= kRadToDeg, roll *= kRadToDeg, heading *= kRadToDeg;  // the log in degrees
        fpvlog::write("drone pos %.2f %.2f %.2f rot p %.1f r %.1f h %.1f flags 0x%x alt %.2f thr %.2f fov %.1f near %.3f "
                      "arm '%s'",
                      frame.position[0], frame.position[1], frame.position[2], pitch, roll, heading, frame.flags,
                      frame.altitude, frame.channels[2], g_fov, g_near_clip, frame.arming_disable_text);
    }
}

}  // namespace drone
