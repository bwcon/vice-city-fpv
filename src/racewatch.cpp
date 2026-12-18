#include "racewatch.h"

#include <windows.h>

#include <cmath>

#include "toast.h"
#include "log.h"
#include "shv.h"

namespace racewatch {
namespace {

Entity g_drone;  // the race drone the player sits in, or none
DWORD g_next_check = 0, g_next_trace = 0, g_entered = 0;
shv::Vec3 g_last{};
float g_path = 0;  // metres flown while seated

}  // namespace

bool g_just_entered = false;

Entity current() { return g_drone; }

bool placed() {
    if (!g_drone.valid() || !ENTITY::DOES_ENTITY_EXIST(g_drone)) return false;
    // ponytail: a fixed height, not a ground probe; the parked drone sat at
    // z -108, the start line at z 1.5. Probe the ground if a race starts
    // below -50 m.
    return ENTITY::GET_ENTITY_COORDS(g_drone, false).z > -50.0f;
}

bool just_entered() {
    const bool e = g_just_entered;
    g_just_entered = false;
    return e;
}

bool tick() {
    const DWORD now = GetTickCount();
    if (now < g_next_check) return g_drone.valid();
    g_next_check = now + 250;

    static const uint64_t kRaceDrone = shv::model_key("dzy200");
    const Entity ped = PLAYER::PLAYER_PED_ID();
    Entity v = PED::IS_PED_SITTING_IN_ANY_VEHICLE(ped) ? PED::GET_VEHICLE_PED_IS_USING(ped, false) : Entity{};
    const bool in_drone = v.valid() && shv::entity_model(v) == kRaceDrone;

    if (in_drone && !g_drone.valid()) {
        g_drone = v;
        g_just_entered = true;
        g_entered = now;
        g_path = 0;
        g_last = ENTITY::GET_ENTITY_COORDS(v, false);
        fpvlog::write("race drone: the player sits in a dzy200 at %.1f %.1f %.1f (mission entity %d)", g_last.x,
                      g_last.y, g_last.z, (int)ENTITY::IS_ENTITY_A_MISSION_ENTITY(v));
        toast::show("Vice City FPV: the game's drone found. F3 flies it with your radio (or it starts by itself: [Race] AutoTakeover).");
    } else if (!in_drone && g_drone.valid()) {
        fpvlog::write("race drone: the player left it after %.0f s, %.0f m flown", (now - g_entered) / 1000.0f, g_path);
        g_drone = Entity{};
    }
    if (!g_drone.valid()) return false;

    // The path, for working out the race: where the drone goes and how fast.
    const shv::Vec3 at = ENTITY::GET_ENTITY_COORDS(g_drone, false);
    const float dx = at.x - g_last.x, dy = at.y - g_last.y, dz = at.z - g_last.z;
    g_path += std::sqrt(dx * dx + dy * dy + dz * dz);
    if (now >= g_next_trace && fpvlog::trace()) {
        fpvlog::write("race drone: at %.1f %.1f %.1f heading %.0f, %.0f m flown", at.x, at.y, at.z,
                      ENTITY::GET_ENTITY_HEADING(g_drone) * 57.29578f, g_path);
        g_next_trace = now + 1000;
    }
    g_last = at;
    return true;
}

}  // namespace racewatch
