#include "drone.h"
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
#include "gear.h"
#include "lens.h"
#include "peds.h"
#include "log.h"
#include "race.h"
#include "radio.h"
#include "render.h"
#include "shv.h"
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

fpv_drone *g_drone = nullptr;
int g_cam = 0;
int g_player = 0;
Entity g_ped;
View g_view = View::Fpv;
float g_spawn_pos[3];
float g_spawn_rot[4];
LARGE_INTEGER g_last_tick;
double g_first_sim_time = -1;  // sim clock at the first frame of this flight
bool g_was_armed = false;
struct OptionInfo {
    const char *key;
    bool fallback;
};
const OptionInfo kOptions[OptionCount] = {{"NewPropsOnDisarm", true}, {"RepairOnArm", true}, {"LedLights", true}};
std::atomic<int> g_options[OptionCount] = {-1, -1, -1};  // -1: not read from the ini yet
std::atomic<int> g_home_every_arm{-1};               // -1: not read from Betaflight yet
fpv_frame g_frame{};
float g_near_clip = 0, g_fov = 0;  // last values sent to the game, for the trace

std::mutex g_status_mutex;
Status g_status;

std::mutex g_osd_mutex;  // guards these for the render thread
fpv_frame g_osd_frame{};
bool g_osd_visible = false;
double g_flight_seconds = 0;
LensState g_lens;
bool g_race_hinted = false;  // false at each takeover: the race start pop-up shows again
bool g_race_perfect = false;  // [Race] PerfectLink in a takeover: no RXLOSS, no breakup

// The visible quad: a game vehicle or object that follows libfpv's pose. No
// collision, so the world probes never hit it.
Entity g_prop;
// A race's own drone the mod flies (take_over), or none. Never deleted: it is
// the race's, and goes back to it when the flight ends.
Entity g_borrowed;
float g_prop_yaw[4] = {0, 0, 0, 1};  // model-to-drone yaw correction (ViceCityFPV.ini)

// The drone prop, at real scale: the game cannot scale an entity, so the
// quad's size class (its motor radius) picks the model. For now the game's own
// drones (kPropCandidates); the mod's own models come later.
enum SizeClass { Small, Five };
constexpr float kFiveInchMotorRadius = 0.07f;  // metres from the centre; 5" quads ~0.11
int g_size = -1;                               // the class g_prop was spawned for
Entity g_spin[4];                              // the 5" model's propellers
bool g_spins = false;                          // g_prop has them
// The 5" model's motor hubs (tools/models/prop.py ... cutprops prints them), and how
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
                                            4.0f * glow_reach, 1.5f * brightness);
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
    for (uint32_t i = 0; i < frame.led_count && i < FPV_MAX_LEDS; ++i) {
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
// 07:00 by the game's clock). [Drone] Headlights keeps the mode; H cycles it.
// The beam is the model's own vehicle headlights when it has them (the race
// drone is a vehicle); otherwise the mod draws a row of lights along the
// camera's view, out to what a probe finds ahead.
bool g_model_beam = false;  // the model's own headlights light the way (update_headlights)
enum HeadlightMode { LightsOff, LightsOn, LightsBright, LightsAuto, LightsModes };
const char *const kHeadlightNames[LightsModes] = {"off", "on", "bright", "auto"};
int g_headlights = -1;  // read from the ini on first use

int headlight_mode() {
    if (g_headlights < 0) {
        g_headlights = GetPrivateProfileIntA("Drone", "Headlights", int(LightsAuto), ini_path().c_str());
        if (g_headlights < 0 || g_headlights >= LightsModes) g_headlights = LightsAuto;
    }
    return g_headlights;
}

void cycle_headlights() {
    g_headlights = (headlight_mode() + 1) % LightsModes;
    char buf[4];
    std::snprintf(buf, sizeof buf, "%d", g_headlights);
    WritePrivateProfileStringA("Drone", "Headlights", buf, ini_path().c_str());
    fpvlog::write("headlights: %s", kHeadlightNames[g_headlights]);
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
    const int want = mode == LightsOff ? 1 : 2;
    const bool vehicle = g_prop.valid() && shv::model_is_vehicle(shv::entity_model(g_prop));
    if (vehicle && (want != model_state || lit_model != g_prop)) {
        VEHICLE::SET_VEHICLE_LIGHTS(g_prop, want);
        VEHICLE::SET_VEHICLE_FULLBEAM(g_prop, mode == LightsBright);
        model_state = want, lit_model = g_prop;
    }
    // The model's own headlights are the beam, like a car's (Ben, 2026-12-12):
    // the game's spot lights, cool white, aimed with the frame. update_prop
    // keeps the model drawn but see-through in the FPV view, so they shine.
    // [Drone] HeadlightBeam=1: the mod's own row of lights instead.
    static const bool own_beam = GetPrivateProfileIntA("Drone", "HeadlightBeam", 0, ini_path().c_str()) == 1;
    g_model_beam = mode != LightsOff && vehicle && !own_beam;
    if (mode == LightsOff || g_model_beam) return;
    // the beam: cool white like a car's LED lights, along where the camera looks
    const bool bright = mode == LightsBright;
    const float *fw = f.camera.forward;
    const float reach = bright ? 60.0f : 35.0f;
    float origin[3] = {f.position[0] + fw[0] * 0.15f, f.position[1] + fw[1] * 0.15f, f.position[2] + fw[2] * 0.15f};
    fpv_raycast_hit hit{};
    const float d = world::raycast(nullptr, origin, fw, reach, &hit) ? hit.distance : reach;
    const float back = std::min(d * 0.15f, 2.0f);  // just short of the surface, so it lights it
    const float at = std::max(d - back, 0.5f);
    // One long pool like a car's beam, not separate dots (three round lights
    // showed as three spots, Ben 2026-12-11): a row of overlapping lights
    // along the view, each wider with distance as a cone widens, the far end
    // strongest. Vice City has only round point lights (no spot light native).
    // [Drone] HeadlightSpread: the cone's widening, range per metre out;
    // HeadlightLights: how many lights make the row (more: smoother, dearer).
    static const float spread = [] {
        char buf[16];
        GetPrivateProfileStringA("Drone", "HeadlightSpread", "", buf, sizeof buf, ini_path().c_str());
        if (!buf[0]) WritePrivateProfileStringA("Drone", "HeadlightSpread", "0.5", ini_path().c_str());
        return buf[0] ? std::clamp(float(std::atof(buf)), 0.1f, 2.0f) : 0.5f;
    }();
    static const int count = [] {
        int n = GetPrivateProfileIntA("Drone", "HeadlightLights", 0, ini_path().c_str());
        if (n <= 0) WritePrivateProfileStringA("Drone", "HeadlightLights", "6", ini_path().c_str()), n = 6;
        return std::clamp(n, 2, 12);
    }();
    const float peak = bright ? 5.0f : 2.5f;
    for (int i = 1; i <= count; ++i) {
        const float t = float(i) / count;  // 0..1 along the beam, 1 at the aim point
        const float s = at * t;
        GRAPHICS::DRAW_LIGHT_WITH_RANGE(shv::vec(origin[0] + fw[0] * s, origin[1] + fw[1] * s, origin[2] + fw[2] * s),
                                        235, 242, 255, std::max(3.0f, s * spread + back + 2.0f),
                                        peak * (0.35f + 0.65f * t));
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
    } else if (size != g_size) {
        delete_prop();
        spawn_prop(frame.position, SizeClass(size));
        g_size = size;
    }
    if (!g_prop.valid()) return;
    float q[4];
    quat_mul(frame.rotation, g_prop_yaw, q);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_prop, shv::vec(frame.position), false, false, false, 0.0f);
    shv::set_entity_quaternion(g_prop, q);
    // In the FPV view the camera sits inside the model. Hidden, its headlights
    // go out too, so with the model's beam on it stays drawn, see-through.
    const bool see_through = fpv_view && g_model_beam;
    ENTITY::SET_ENTITY_VISIBLE(g_prop, !fpv_view || see_through);
    static bool clear = false;
    static Entity cleared;  // a new model (respawn, size change) starts opaque
    if (cleared != g_prop) cleared = g_prop, clear = false;
    if (see_through != clear) {
        if (see_through) ENTITY::SET_ENTITY_ALPHA(g_prop, 0, false);
        else ENTITY::RESET_ENTITY_ALPHA(g_prop);
        clear = see_through;
    }
    if (option(LedLights)) {
        draw_leds(frame, reach, fpv_view);
        tint_model_lights(frame);
    }
}

// Everything the render thread draws from: OSD, goggles HUD and lens effect.
// frame null: no drone, all off.
void publish_osd(const fpv_frame *frame, bool fpv_view) {
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    g_lens = LensState{};
    g_osd_visible = false;
    if (!frame) return;
    g_osd_frame = *frame;
    g_osd_visible = fpv_view && !(frame->flags & FPV_DRONE_OSD_DISABLED);
    g_flight_seconds = frame->sim_time - g_first_sim_time;
    const fpv_camera &c = frame->camera;
    g_lens.active = fpv_view;
    g_lens.k1 = c.distortion_k1;
    g_lens.k2 = c.distortion_k2;
    // a race with [Race] PerfectLink: a clean picture too, no blocks or snow
    g_lens.noise = g_race_perfect ? 0.0f : frame->video.noise;
    g_lens.breakup = g_race_perfect ? 0.0f : frame->video.breakup;
    g_lens.digital = fpvapi::osd_style() == FPV_OSD_STYLE_HD;  // the HD OSD mode is the digital link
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
    bool focus = game_has_focus();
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
    bool hd = fpvapi::osd_style() == FPV_OSD_STYLE_HD;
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
    float pitch, roll, heading;
    shv::basis_to_euler(c.forward, c.up, c.right, &pitch, &roll, &heading);
    CAM::SET_CAM_COORD(g_cam, shv::vec(c.position), false);
    CAM::SET_CAM_ROT(g_cam, shv::vec(pitch, roll, heading), kRotationOrder, false);
    // The lens effect bends a wider image; past GTA's cap the picture just
    // shows a little less (the effect keeps its corners on the frame).
    float want = fpv_view ? lens_fov(c) : c.fov_y_degrees;
    float fov = want > kMaxFov ? kMaxFov : want;
    CAM::SET_CAM_FOV(g_cam, fov);
    float near_clip = fpv_view ? near_clip_for(c, fov) : kNearClip;
    CAM::SET_CAM_NEAR_CLIP(g_cam, near_clip);
    g_near_clip = near_clip;
    g_fov = fov;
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
    fpv.fpv_input_get_status(&st);
    std::lock_guard<std::mutex> lock(g_status_mutex);
    g_status.loaded = true;
    g_status.flying = flying;
    g_status.needs_setup = st.needs_setup != 0;
    std::snprintf(g_status.device, sizeof g_status.device, "%s", st.device_name);
    if (!flying) return;
    for (int i = 0; i < 3; ++i) g_status.position[i] = g_frame.position[i];
    g_status.speed_kmh = g_frame.speed_kmh;
    g_status.fov = g_fov;
    g_status.near_clip = g_near_clip;
    std::snprintf(g_status.arming, sizeof g_status.arming, "%s", g_frame.arming_disable_text);
}

void race_link(bool racing);  // below, with respawn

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

// [Race] GateRadius: how near a gate's centre counts as passed, in metres
// for each 1.0 of ring size. The game's finish zones are 6 m at size 1.5.
float gate_radius() {
    char buf[16];
    GetPrivateProfileStringA("Race", "GateRadius", "", buf, sizeof buf, ini_path().c_str());
    if (!buf[0]) WritePrivateProfileStringA("Race", "GateRadius", "4", ini_path().c_str());
    const float r = buf[0] ? float(std::atof(buf)) : 4.0f;
    return r > 0 ? r : 4.0f;
}

// Home follows the race: the last gate passed, so after a crash the arrow
// points at where to rejoin, and the start line again after the finish.
void gate_tick(const fpv_frame &f) {
    if (!g_gates.update(f.position)) return;
    const int n = int(g_gates.passed()), all = int(g_gates.count());
    if (g_gates.missed() >= 0)
        fpvlog::write("race: gate %d not seen, %.1f m from its centre at best (raise [Race] GateRadius if the game counted it)",
                      g_gates.missed() + 1, g_gates.missed_by());
    fpvlog::write("race: gate %d of %d passed, %.1f m from its centre (size %.2f), home moved %s", n, all,
                  g_gates.closest(), g_gates.gate(n - 1).scale, n == all ? "to the start line" : "there");
    fpv.fpv_gps_set_home(n == all ? g_gate0 : g_gates.gate(n - 1).pos);
}

void lap_gate_start() {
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
    if (std::hypot(pos[0] - g_gate0[0], pos[1] - g_gate0[1]) < 50.0f) return;  // a loop: gate 0 is the finish
    char v[64];
    std::snprintf(v, sizeof v, "%.1f,%.1f,%.1f", pos[0], pos[1], pos[2]);
    WritePrivateProfileStringA("RaceFinish", start_key().c_str(), v, ini_path().c_str());
    fpvlog::write("race: finish for the start at %s kept: %s", start_key().c_str(), v);
}

void start() {
    if (!fpvapi::load()) {
        fpvlog::write("libfpv failed to load, no flight");
        return;
    }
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
    for (int i = 0; i < 3; ++i) desc.position[i] = g_spawn_pos[i];
    for (int i = 0; i < 4; ++i) desc.rotation[i] = g_spawn_rot[i];
    desc.pilot_position[0] = p.x;
    desc.pilot_position[1] = p.y;
    desc.pilot_position[2] = p.z;
    fpv_result r = fpv.fpv_drone_create(&desc, &g_drone);
    if (r != FPV_OK) {
        fpvlog::write("fpv_drone_create: %s (%s)", fpv.fpv_result_string(r), fpv.fpv_last_error());
        g_drone = nullptr;
        world::ignore_entity(Entity{});
        world::ignore_also(Entity{});
        g_borrowed = Entity{};
        g_borrowed_session = false;
        race_link(false);
        return;
    }
    fpv.fpv_world_set_raycast_callback(&world::raycast, nullptr);
    fpv.fpv_gps_set_home(nullptr);  // home is where the drone arms, as on a real quad
    if (fpv.fpv_lap_timer_set_gate) fpv.fpv_lap_timer_set_gate(nullptr, 1);  // parked: the OSD hides the lap elements
    if (g_borrowed_session) lap_gate_start();  // a race: home and gate 0 on the start line
    g_size = -1;  // the first frame spawns the model for the quad's size
    if (!g_borrowed_session) gear::start(g_ped);  // in a race the player sits in the drone
    g_was_armed = false;

    if (g_borrowed_session) {
        ENTITY::FREEZE_ENTITY_POSITION(g_borrowed, true);  // libfpv moves it now, not the game
        g_size = -1;
    } else {
        hold_player(true);
    }
    read_bezel_rect();
    g_cam = CAM::CREATE_CAMERA(kDefaultScriptedCamera, false);
    CAM::SET_CAM_ACTIVE(g_cam, true);
    CAM::RENDER_SCRIPT_CAMS(true, false, 0, true, false, 0);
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
    delete_prop();
    gear::stop(g_ped);
    race::stop();
    peds::stop();
    publish_osd(nullptr, false);
    if (!g_borrowed_session) hold_player(false);
    g_borrowed_session = false;
    if (g_drone) {
        fpv.fpv_world_set_raycast_callback(nullptr, nullptr);
        world::ignore_entity(Entity{});
        fpv.fpv_drone_delete(g_drone);
        g_drone = nullptr;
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
        showNotification("Vice City FPV: race drone is yours. Throttle down during the countdown, then arm on your switch.");
    }
    const bool blocked = std::strstr(f.arming_disable_text, "THROTTLE") != nullptr;
    if (blocked && !throttle)
        showNotification("Vice City FPV: lower the throttle to arm.");
    throttle = blocked;
}

void note_waypoint(const fpv_frame &f, float dt) {
    g_waypoint_timer += dt;
    if (g_waypoint_timer < 0.5f) return;
    g_waypoint_timer = 0;
    const float speed = std::sqrt(f.velocity[0] * f.velocity[0] + f.velocity[1] * f.velocity[1] + f.velocity[2] * f.velocity[2]);
    const bool flying = (f.flags & FPV_DRONE_ARMED) && !(f.flags & (FPV_DRONE_CRASHED | FPV_DRONE_ON_GROUND)) && speed > 2.0f;
    if (!flying) return;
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

void respawn() {
    if (g_respawn_wait == 0) fpvlog::write("respawn requested");
    g_respawn_wait = 120;
    for (int i = 0; i < 3; ++i) g_reset_pos[i] = g_spawn_pos[i];
    for (int i = 0; i < 4; ++i) g_reset_rot[i] = g_spawn_rot[i];
    g_reset_midair = false;
    if (g_borrowed_session && g_waypoint_count > 0) {
        const int back = std::min(g_waypoint_count, 6);  // about 3 s before now
        const Waypoint &w = g_waypoints[(g_waypoint_next - back + kWaypoints) % kWaypoints];
        for (int i = 0; i < 3; ++i) g_reset_pos[i] = w.pos[i];
        g_reset_rot[0] = 0, g_reset_rot[1] = 0, g_reset_rot[2] = std::sin(w.heading / 2), g_reset_rot[3] = std::cos(w.heading / 2);
        g_reset_midair = true;
        g_waypoint_count = 0;  // not back into the same crash
        fpvlog::write("respawn: back along the line to %.1f %.1f %.1f", w.pos[0], w.pos[1], w.pos[2]);
    }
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
    fpv_result r = fpv.fpv_drone_reset(g_drone, g_reset_pos, g_reset_rot);
    fpvlog::write("respawn: %s", r == FPV_OK ? "done" : fpv.fpv_last_error());
    g_first_sim_time = -1;
    if (!g_borrowed_session) race::restart();  // the game runs its own race
}

}  // namespace

// SET_CAM_ROT with order 2 builds the camera as Rz(yaw) Rx(pitch) Ry(roll) in
// GTA's frame (X right, Y forward, Z up): roll about the view axis first, then
// pitch, then heading. Its bottom row is (-cos p sin r, sin p, cos p cos r)
// across right, forward, up, and forward is (-sin yaw cos p, cos yaw cos p, sin p).
bool active() { return g_drone != nullptr; }

Status status() {
    std::lock_guard<std::mutex> lock(g_status_mutex);
    return g_status;
}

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

double flight_seconds() {
    std::lock_guard<std::mutex> lock(g_osd_mutex);
    return g_flight_seconds;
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
    stop();
    ENTITY::SET_ENTITY_COORDS(g_ped, shv::vec(pos[0], pos[1], z + 1.0f), false, false, false, false, 0.0f);
    ENTITY::SET_ENTITY_HEADING(g_ped, heading);
    fpvlog::write("moved the player to the drone: %.2f %.2f %.2f (ground %s) heading %.1f", pos[0], pos[1], z,
                  ground ? "hit" : "missed", heading * kRadToDeg);
}

void toggle() {
    if (active())
        stop();
    else
        start();
}

void take_over(Entity race_drone) {
    if (g_drone || !race_drone.valid()) return;
    g_borrowed = race_drone;
    g_borrowed_session = true;
    g_race_hinted = false;
    start();
}

void tick() {
    if (!fpvapi::loaded()) return;
    if (!fpv.fpv_overlay_is_open()) forward_keys();  // otherwise the keys are typing in the ReShade tab
    for (uint32_t id; (id = fpv.fpv_overlay_poll_action()) != 0;) {
        if (id == kMovePlayerAction && g_drone) {
            move_player_here();
            return;
        }
    }
    if (!g_drone) {
        publish_status(false);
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
    radio::tick(!fpv.fpv_overlay_wants_input());
    if (!fpv.fpv_overlay_wants_input()) {  // otherwise the keys belong to the overlay
        if (key_pressed(keys::vk(keys::Camera))) g_view = View((int(g_view) + 1) % int(View::Count));
        if (key_pressed(keys::vk(keys::Respawn))) respawn();
        if (key_pressed(keys::vk(keys::OsdStyle))) fpvapi::toggle_osd_style();
        if (key_pressed(keys::vk(keys::Goggles))) lens::toggle_goggles();
        if (key_pressed(keys::vk(keys::NewProps)) && fpv.fpv_drone_replace_props) fpv.fpv_drone_replace_props(g_drone);
        if (key_pressed(keys::vk(keys::Headlights))) cycle_headlights();
        if (key_pressed(keys::vk(keys::MovePlayer))) {
            move_player_here();
            return;
        }
    }

    fpv_frame frame{};
    frame.struct_size = sizeof frame;
    fpv_result r = fpv.fpv_drone_tick(g_drone, dt, &frame);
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
    g_frame = frame;
    if (g_borrowed_session) {
        note_waypoint(frame, dt);
        race_start_hint(frame);
        lap_gate_tick(frame);
        gate_tick(frame);
    }

    // Stream map detail, collision and traffic around the drone, not the
    // player standing at the launch spot (around the launch spot while R waits).
    if (g_respawn_wait > 0)
        respawn_when_loaded();
    else
        STREAMING::SET_FOCUS_POS_AND_VEL(shv::vec(frame.position), shv::vec(frame.velocity));

    const bool fpv_view = g_view == View::Fpv;
    apply_camera(fpv_view ? frame.camera : g_view == View::Chase ? frame.chase_camera : frame.los_camera, fpv_view);
    update_prop(frame, fpv_view, dt);
    update_headlights(frame);  // with or without a model
    gear::tick(g_ped);
    race::tick(frame, !fpv.fpv_overlay_wants_input());
    publish_osd(&frame, fpv_view);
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
        fpvlog::write("impact at %.2f %.2f %.2f n %.2f %.2f %.2f speed %.1f impulse %.2f motor %d object %08x",
                      im.position[0], im.position[1], im.position[2], im.normal[0], im.normal[1], im.normal[2], im.speed,
                      im.impulse, int(im.motor_index), im.object_id);
    }

    // Sparse trace for debugging the axes and the camera mapping.
    static float log_timer = 0;
    log_timer += dt;
    if (log_timer > 1.0f) {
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
