#include "peds.h"

#include <windows.h>

#include <cmath>
#include <string>
#include <vector>

#include "log.h"
#include "peds_math.h"
#include "shv.h"
#include "world.h"

namespace peds {
namespace {

// [Peds] in ViceCityFPV.ini: Enabled, Look, Damage, KnockOver (1 or 0).
struct Options {
    bool loaded = false, enabled = true, look = true, damage = true, knock = true;
};
Options g_opt;
Tuning g_t;

void load_options() {
    if (g_opt.loaded) return;
    g_opt.loaded = true;
    const std::string ini = fpvlog::mod_dir() + "\\ViceCityFPV.ini";
    auto get = [&](const char *key) {
        int v = GetPrivateProfileIntA("Peds", key, -1, ini.c_str());
        if (v < 0) WritePrivateProfileStringA("Peds", key, "1", ini.c_str());
        return v != 0;
    };
    g_opt.enabled = get("Enabled");
    g_opt.look = get("Look");
    g_opt.damage = get("Damage");
    g_opt.knock = get("KnockOver");
    fpvlog::write("peds: %s (look %d, damage %d, knock over %d) [Peds]", g_opt.enabled ? "on" : "off", g_opt.look,
                  g_opt.damage, g_opt.knock);
}

// Someone the drone met: when they may look or be hit again, and when a
// whoop's hit stops keeping them from falling.
struct Person {
    Entity e;
    DWORD next_look = 0, next_hit = 0, restore_ragdoll = 0;
};
std::vector<Person> g_people;
DWORD g_next_scan = 0;
float g_last_vel[3] = {0, 0, 0}, g_vel[3] = {0, 0, 0};

Person &person(Entity e) {
    for (Person &p : g_people)
        if (p.e == e) return p;
    if (g_people.size() > 64) g_people.erase(g_people.begin());
    g_people.push_back(Person{e});
    return g_people.back();
}

// Story and mission characters, the player and the dead are left alone.
bool may_react(Entity e) {
    return e.valid() && !PED::IS_PED_A_PLAYER(e) && !ENTITY::IS_ENTITY_A_MISSION_ENTITY(e) &&
           !ENTITY::IS_ENTITY_DEAD(e);
}

float length(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// _REQUEST_RAGDOLL_FOR_PED (ped, params*) -> bool. The params: fall type
// "relax" (the type "script" says yes but nobody falls), then the min and max
// time limp in ms; other types read up to +0x80 (as LarpFPV found).
constexpr uint64_t kRequestRagdoll = 0x54B629567F80CD9Aull;
bool request_ragdoll(Entity e) {
    static int exists = -1;
    if (exists < 0) exists = nativeExists(kRequestRagdoll) ? 1 : 0;
    if (!exists) return false;
    alignas(16) uint32_t params[64] = {0x4349E22Bu, 2500u, 3500u};
    return vh::invoke<BOOL>(kRequestRagdoll, e, reinterpret_cast<Any>(params)) != 0;
}

}  // namespace

void tick(const float pos[3], const float vel[3], float mass_kg) {
    load_options();
    for (int i = 0; i < 3; ++i) g_last_vel[i] = g_vel[i], g_vel[i] = vel[i];
    const DWORD now = GetTickCount();
    for (Person &p : g_people)
        if (p.restore_ragdoll && now >= p.restore_ragdoll) {
            p.restore_ragdoll = 0;
            if (ENTITY::DOES_ENTITY_EXIST(p.e)) PED::SET_PED_CAN_RAGDOLL(p.e, true);
        }
    if (!g_opt.enabled || !g_opt.look || now < g_next_scan) return;
    g_next_scan = now + 400;
    (void)mass_kg;

    // The nearest person; out: the ped handle (16 bytes in Vice City).
    Entity e;
    if (!PED::GET_CLOSEST_PED(shv::vec(pos), g_t.look_range, true, true, reinterpret_cast<Any>(&e), false, false,
                              false, false) ||
        !may_react(e))
        return;
    Person &p = person(e);
    if (now < p.next_look) return;
    const shv::Vec3 at = ENTITY::GET_ENTITY_COORDS(e, false);
    const float head[3] = {at.x, at.y, at.z + 0.75f};
    float d[3] = {pos[0] - head[0], pos[1] - head[1], pos[2] - head[2]};
    const float dist = length(d);
    if (dist > g_t.look_range || dist < 0.1f) return;
    for (float &c : d) c /= dist;
    fpv_raycast_hit hit{};
    // Seen unless the map, a car or an object is in between: try again soon.
    const bool blocked = world::raycast(nullptr, head, d, dist - 0.3f, &hit) &&
                         world::kind_of(hit.object_id) != world::Kind::Ped;
    p.next_look = now + (blocked ? 1000 : 8000);
    if (blocked) return;
    TASK::TASK_TURN_PED_TO_FACE_COORD(e, shv::vec(pos), 2500);
    static int logged = 0;
    if (logged++ < 20) fpvlog::write("peds: a person %.1f m away turns to look at the drone", dist);
}

void on_impact(uint32_t object_id, float mass_kg) {
    load_options();
    if (!g_opt.enabled || !g_opt.damage || world::kind_of(object_id) != world::Kind::Ped) return;
    Entity e = world::entity_of(object_id);
    if (!may_react(e)) return;
    Person &p = person(e);
    const DWORD now = GetTickCount();
    if (now < p.next_hit) return;  // one hit per person per 300 ms
    p.next_hit = now + 300;
    // The tick after a hit may already see the drone bounced off: the
    // faster of the two is the speed it came in with.
    const float speed = std::max(length(g_vel), length(g_last_vel));
    const float energy = impact_energy(mass_kg, speed);
    const int max_hp = ENTITY::GET_ENTITY_MAX_HEALTH(e, false), before = ENTITY::GET_ENTITY_HEALTH(e);
    const int hp = damage_hp(g_t, energy, max_hp);
    const bool knock = g_opt.knock && knocks_over(g_t, mass_kg, energy);
    // A light drone never knocks anyone over: nor may the game's own reaction
    // to the damage. Allowed again in 1.5 s.
    if (!knock && !p.restore_ragdoll) {
        PED::SET_PED_CAN_RAGDOLL(e, false);
        p.restore_ragdoll = now + 1500;
    }
    if (hp > 0) ENTITY::SET_ENTITY_HEALTH(e, std::max(0, before - hp), Entity{}, false, false);
    bool fell = false;
    if (knock) {
        PED::SET_PED_CAN_RAGDOLL(e, true);
        p.restore_ragdoll = 0;
        fell = request_ragdoll(e);
    }
    fpvlog::write("peds: hit at %.1f m/s (%.0f km/h), drone %.0f g, %.1f J: %d HP of %d (health %d -> %d), knocked over %s",
                  speed, speed * 3.6f, mass_kg * 1000, energy, hp, max_hp, before, ENTITY::GET_ENTITY_HEALTH(e),
                  knock ? (fell ? "yes" : "asked, refused") : "no");
}

void stop() {
    for (Person &p : g_people)
        if (p.restore_ragdoll && ENTITY::DOES_ENTITY_EXIST(p.e)) PED::SET_PED_CAN_RAGDOLL(p.e, true);
    g_people.clear();
    g_next_scan = 0;
}

}  // namespace peds
