#include "gear.h"

#include <windows.h>

#include <cstdio>
#include <mutex>
#include <string>

#include "log.h"
#include "shv.h"

namespace gear {
namespace {

constexpr int kHat = 0, kGlasses = 1;  // ped prop slots
constexpr int kAnimLoopUpperBody = 1 | 16 | 32;  // loop, upper body only, the player can still be moved

// The radio's holds (names from the game's animation list). The texter keeps
// both hands on the phone, thumbs moving; Arena War's drone station operator
// holds a tablet controller in both hands (a seated clip, played upper body
// only); the tourist holds a map in both hands; the tablet reader holds it in
// the left hand and swipes with the right.
struct Pose {
    const char *key, *label, *dict, *anim;
    int bone;  // ped bone id
    Placement fallback;
};
const Pose kPoses[] = {
    {"texting", "Both hands, thumbs (texting)", "amb@world_human_stand_mobile@male@text@base", "base",
     28422,  // PH_R_Hand
     {true, {0.02f, 0.01f, 0.01f}, {0.0f, 0.0f, 0.0f}}},
    {"arena", "Both hands, drone controller (Arena War)", "anim@arena@amb@seat_drone_tablet@male@", "base",
     28422,  // PH_R_Hand
     {true, {0.06f, 0.02f, 0.0f}, {0.0f, 90.0f, 0.0f}}},
    {"map", "Both hands (reading a map)", "amb@world_human_tourist_map@male@base", "base", 28422,  // PH_R_Hand
     {true, {0.041f, -0.002f, 0.021f}, {20.0f, 0.0f, 0.0f}}},
    {"tablet", "Left hand, right hand swiping (tablet)", "amb@code_human_in_bus_passenger_idles@female@tablet@base",
     "base", 60309,  // PH_L_Hand
     {true, {0.0f, -0.009f, 0.02f}, {0.0f, 90.0f, -40.0f}}},
};
constexpr int kPoseCount = sizeof kPoses / sizeof kPoses[0];

// The goggles' colours ([Goggles] Color): one model each in the dlcpack, the same
// mesh with a tinted texture. Black is vicecityfpv_goggles itself.
struct Colour {
    const char *key, *label, *model;
};
const Colour kColours[] = {
    {"black", "Black", "vicecityfpv_goggles"},          {"grey", "Grey", "vicecityfpv_goggles_grey"},
    {"white", "White", "vicecityfpv_goggles_white"},    {"red", "Red", "vicecityfpv_goggles_red"},
    {"blue", "Blue", "vicecityfpv_goggles_blue"},       {"green", "Green", "vicecityfpv_goggles_green"},
};
constexpr int kColourCount = sizeof kColours / sizeof kColours[0];

struct ItemInfo {
    const char *model, *section, *label;
    int bone;  // ped bone id
    Placement fallback;
};
// Fitted in the game with the tab's sliders. The radio's bone and placement come from its pose.
const ItemInfo kItems[ItemCount] = {
    {"vicecityfpv_goggles", "Goggles", "Pilot goggles on the player's head", 31086,  // SKEL_Head
     {true, {0.09f, 0.07f, 0.0f}, {0.0f, 90.0f, 0.0f}}},
    {"vicecityfpv_radio", "Radio", "Radio in the player's hands", 0, {}},
};

std::mutex g_mutex;  // the tab's sliders write from the render thread
Placement g_placement[ItemCount];
bool g_read = false;
bool g_missing[ItemCount] = {};  // not installed: do not look again every tick
int g_pose = 0;                  // kPoses index
int g_colour = 0;                // kColours index
int g_spawned_colour = 0;        // the colour of the goggles object
int g_holding = -1;              // the pose whose animation runs, -1 none
DWORD g_hold_started = 0;        // when it was last started (GetTickCount)
int g_hold_waits = 0;            // ticks its dictionary has been loading
bool g_hold_reported = false;    // the log already has this pose's trouble
struct Saved {
    int drawable = -1, texture = 0;
} g_saved[2];  // the hat and glasses taken off for the flight

std::string ini_path() {
    return fpvlog::mod_dir() + "\\ViceCityFPV.ini";
}

void write(Item item) {
    const std::string ini = ini_path();
    const Placement &p = g_placement[item];
    const char *s = kItems[item].section;
    char buf[96];
    WritePrivateProfileStringA(s, "Show", p.show ? "1" : "0", ini.c_str());
    std::snprintf(buf, sizeof buf, "%.3f,%.3f,%.3f", p.offset[0], p.offset[1], p.offset[2]);
    WritePrivateProfileStringA(s, "Offset", buf, ini.c_str());
    std::snprintf(buf, sizeof buf, "%.1f,%.1f,%.1f", p.rotation[0], p.rotation[1], p.rotation[2]);
    WritePrivateProfileStringA(s, "Rotation", buf, ini.c_str());
    if (item == Radio) WritePrivateProfileStringA(s, "Pose", kPoses[g_pose].key, ini.c_str());
    if (item == Goggles) WritePrivateProfileStringA(s, "Color", kColours[g_colour].key, ini.c_str());
}

// Under g_mutex.
void read_once() {
    if (g_read) return;
    g_read = true;
    const std::string ini = ini_path();
    for (int i = 0; i < ItemCount; ++i) {
        const char *s = kItems[i].section;
        Placement p = kItems[i].fallback;
        char buf[96];
        if (i == Radio) {
            // No Pose key: an older ini, fitted for another hold; start from the pose's default.
            GetPrivateProfileStringA(s, "Pose", "", buf, sizeof buf, ini.c_str());
            const bool known = buf[0] != 0;
            for (int k = 0; k < kPoseCount; ++k)
                if (lstrcmpiA(buf, kPoses[k].key) == 0) g_pose = k;
            p = kPoses[g_pose].fallback;
            if (!known) {
                p.show = GetPrivateProfileIntA(s, "Show", 1, ini.c_str()) != 0;
                g_placement[i] = p;
                write(Item(i));
                continue;
            }
        }
        if (i == Goggles) {
            GetPrivateProfileStringA(s, "Color", "", buf, sizeof buf, ini.c_str());
            for (int k = 0; k < kColourCount; ++k)
                if (lstrcmpiA(buf, kColours[k].key) == 0) g_colour = k;
        }
        p.show = GetPrivateProfileIntA(s, "Show", 1, ini.c_str()) != 0;
        GetPrivateProfileStringA(s, "Offset", "", buf, sizeof buf, ini.c_str());
        std::sscanf(buf, "%f,%f,%f", &p.offset[0], &p.offset[1], &p.offset[2]);
        GetPrivateProfileStringA(s, "Rotation", "", buf, sizeof buf, ini.c_str());
        std::sscanf(buf, "%f,%f,%f", &p.rotation[0], &p.rotation[1], &p.rotation[2]);
        g_placement[i] = p;
        write(Item(i));  // documents the keys
    }
}

}  // namespace

const char *label(Item item) { return kItems[item].label; }

int colour_count() { return kColourCount; }
const char *colour_label(int colour) { return kColours[colour].label; }

int goggles_colour() {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_once();
    return g_colour;
}

void set_goggles_colour(int colour) {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_once();
    if (colour < 0 || colour >= kColourCount || colour == g_colour) return;
    g_colour = colour;
    write(Goggles);
}

int pose_count() { return kPoseCount; }
const char *pose_label(int pose) { return kPoses[pose].label; }

int radio_pose() {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_once();
    return g_pose;
}

void set_radio_pose(int pose) {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_once();
    if (pose < 0 || pose >= kPoseCount || pose == g_pose) return;
    g_pose = pose;
    const bool show = g_placement[Radio].show;
    g_placement[Radio] = kPoses[pose].fallback;
    g_placement[Radio].show = show;
    write(Radio);
}

Placement placement(Item item) {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_once();
    return g_placement[item];
}

void set_placement(Item item, const Placement &p, bool save) {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_once();
    g_placement[item] = p;
    if (save) write(item);
}

namespace {

// The stand-in radio: the game's own controller prop (prop_am_game_controller_01a),
// in the right hand's prop bone (PH_R_Hand) while the drone flies, as LarpFPV
// does. The [Radio] placement nudges it. ponytail: no goggles yet: LarpFPV puts
// them on through the outfit system, which ViceHook cannot reach.
constexpr uint64_t kController = 0xE563C2F99C47E125ull;
constexpr int kRightHandProp = int(0x81D2D8BEu);  // joaat("PH_R_Hand")
Entity g_controller;
bool g_failed = false;

void attach_controller(Entity ped) {
    const int bone = ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(ped, kRightHandProp);
    if (bone < 0) {
        fpvlog::write("gear: no PH_R_Hand bone on the player; the controller stays loose");
        return;
    }
    const Placement pl = placement(Radio);
    const float k = 3.14159265f / 180.0f;  // the game takes radians
    ENTITY::ATTACH_ENTITY_TO_ENTITY(g_controller, ped, bone, shv::vec(pl.offset[0], pl.offset[1], pl.offset[2]),
                                    shv::vec(pl.rotation[0] * k, pl.rotation[1] * k, pl.rotation[2] * k), false, false,
                                    false, false, 2);
    fpvlog::write("gear: controller in the right hand (bone %d)", bone);
}

}  // namespace

void start(Entity ped) {
    if (g_controller.valid() || g_failed || !placement(Radio).show) return;
    if (!shv::model_valid(kController) || !shv::load_model(kController)) {
        g_failed = true;
        fpvlog::write("gear: the controller prop is not in the game; no gear");
        return;
    }
    shv::Vec3 at = ENTITY::GET_ENTITY_COORDS(ped, false);
    g_controller = shv::spawn_object(kController, shv::vec(at.x, at.y, at.z + 2.0f));
    shv::release_model(kController);
    if (!g_controller.valid()) {
        g_failed = true;
        fpvlog::write("gear: the controller prop could not be created");
        return;
    }
    ENTITY::SET_ENTITY_COLLISION(g_controller, false, false, false);
    attach_controller(ped);
}

void tick(Entity) {}

void stop(Entity) {
    if (!g_controller.valid()) return;
    if (ENTITY::DOES_ENTITY_EXIST(g_controller)) ENTITY::DETACH_ENTITY(g_controller, false, false);
    shv::delete_entity(g_controller);
}

}  // namespace gear
