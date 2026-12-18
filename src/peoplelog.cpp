#include "peoplelog.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <utility>

#include "toast.h"
#include "drone.h"
#include "log.h"
#include "shv.h"

namespace peoplelog {
namespace {

constexpr float kRadius = 40.0f;
constexpr DWORD kEvery = 100, kLongest = 900000;  // ms
constexpr int kPeds = 1;                          // _GET_ENTITIES_NEAR_POINT: 1 people, 2 vehicles, 3 objects
constexpr int kIds = 0x221;                       // event and task ids the game's scripts ask for

struct Seen {
    int id;
    int flags = -1;
    DWORD next_scan = 0;
};
FILE *g_file = nullptr;
DWORD g_start = 0, g_next = 0, g_last_buzz = 0;
bool g_auto = false;       // started by a flight, ends with it
float g_round_ms = 0;      // the slowest round: what it costs a frame
std::map<std::pair<uint64_t, uint64_t>, Seen> g_seen;

void finish(const char *why) {
    if (!g_file) return;
    std::fclose(g_file);
    g_file = nullptr;
    fpvlog::write("people: recording stopped (%s), %d people seen, slowest round %.1f ms", why, int(g_seen.size()), g_round_ms);
    if (!g_auto) toast::show("People recorder: saved");
    g_seen.clear();
}

void begin(bool by_flight) {
    g_auto = by_flight, g_round_ms = 0;
    const std::string dir = fpvlog::mod_dir() + "\\people";
    CreateDirectoryA(dir.c_str(), nullptr);
    SYSTEMTIME t;
    GetLocalTime(&t);
    char name[64];
    std::snprintf(name, sizeof name, "\\people-%04d%02d%02d-%02d%02d%02d.csv", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    g_file = std::fopen((dir + name).c_str(), "w");
    if (!g_file) return;
    std::fprintf(g_file, "ms,source,sx,sy,sz,ped,px,py,pz,heading,flags\n"
                         "# flags: 1 flees 2 threat 4 dives away 8 fallen 16 runs 32 sprints 64 walks 128 jumps\n");
    g_start = GetTickCount();
    g_next = 0;
    fpvlog::write("people: recording to people%s", name);
    std::fprintf(g_file, "# started %02d:%02d:%02d game reactions %d%s\n", t.wHour, t.wMinute, t.wSecond, drone::game_reactions(),
                 drone::in_race() ? " (race)" : "");
    if (!by_flight) toast::show("People recorder: ON (Num . to stop)");
}

// Which of the game's events and tasks a person is busy with: when first seen
// (calm) and when what they do changes.
void scan(Entity e, const Seen &s, DWORD ms) {
    std::fprintf(g_file, "# %lu ped %d flags %d events", ms, s.id, s.flags);
    for (int i = 1; i < kIds; ++i)
        if (PED::IS_PED_RESPONDING_TO_EVENT(e, Hash(i))) std::fprintf(g_file, " %d", i);
    std::fprintf(g_file, " tasks");
    for (int i = 1; i < kIds; ++i)
        if (TASK::GET_IS_TASK_ACTIVE(e, i)) std::fprintf(g_file, " %d", i);
    std::fprintf(g_file, "\n");
}

int flags_of(Entity e) {
    alignas(16) uint64_t out[4] = {};
    return (PED::IS_PED_FLEEING(e) ? 1 : 0) | (PED::IS_PED_RESPONDING_TO_THREAT(e) ? 2 : 0) |
           (PED::IS_PED_EVASIVE_DIVING(e, reinterpret_cast<Any>(out)) ? 4 : 0) | (PED::IS_PED_RAGDOLL(e) ? 8 : 0) |
           (TASK::IS_PED_RUNNING(e) ? 16 : 0) | (TASK::IS_PED_SPRINTING(e) ? 32 : 0) | (TASK::IS_PED_WALKING(e) ? 64 : 0) |
           (PED::IS_PED_JUMPING(e) ? 128 : 0);
}

}  // namespace

void stop() { finish("the mod unloads"); }

bool recording() { return g_file != nullptr; }

// [Debug] PeopleLog=1 records every flight. Not for play: it asks the game
// about a thousand things ten times a second.
static bool every_flight() {
    static const bool on = GetPrivateProfileIntA("Debug", "PeopleLog", 0, (fpvlog::mod_dir() + "\\ViceCityFPV.ini").c_str()) != 0;
    return on;
}

void note(const char *text) {
    if (g_file) std::fprintf(g_file, "# %lu %s\n", GetTickCount() - g_start, text);
}

void tick(const float *drone, bool game_drone, bool toggle, bool buzzer) {
    static bool was_flying = false;
    const bool takeoff = drone && !was_flying;
    was_flying = drone != nullptr;
    if (toggle) {
        if (g_file) finish("key");
        else begin(false);
    } else if (takeoff && !g_file && every_flight()) {
        begin(true);
    } else if (!drone && g_file && g_auto) {
        finish("the flight ended");
    }
    if (buzzer) {  // it beeps on and off: one mark until it is quiet for 2 s
        const DWORD t = GetTickCount();
        if (t - g_last_buzz > 2000) note("MARK"), fpvlog::write("people: marked by the buzzer");
        g_last_buzz = t;
    }
    if (!g_file) return;
    const DWORD now = GetTickCount(), ms = now - g_start;
    if (ms > kLongest) return finish("15 minutes");
    if (now < g_next) return;
    g_next = now + kEvery;

    const Entity me = PLAYER::PLAYER_PED_ID();
    const bool car = !drone && PED::IS_PED_SITTING_IN_ANY_VEHICLE(me);
    const shv::Vec3 at = drone ? shv::vec(drone) : ENTITY::GET_ENTITY_COORDS(car ? PED::GET_VEHICLE_PED_IS_USING(me, false) : me, false);
    const char *source = drone ? "drone" : game_drone ? "gamedrone" : car ? "car" : "foot";

    LARGE_INTEGER from, to, hz;
    QueryPerformanceCounter(&from);
    const int set = ITEMSET::CREATE_ITEMSET(true);
    if (!ITEMSET::IS_ITEMSET_VALID(set)) return finish("no item set");
    const int count = ENTITY::_GET_ENTITIES_NEAR_POINT(at, kRadius, set, kPeds);
    int scans = 0;
    for (int i = 0; i < count && i < 60; ++i) {
        const Entity e = MISC::_GET_ENTITY_FROM_ITEM(ITEMSET::GET_INDEXED_ITEM_IN_ITEMSET(i, set));
        if (!e.valid() || e == me || !ENTITY::IS_ENTITY_A_PED(e) || ENTITY::IS_ENTITY_DEAD(e) || PED::IS_PED_SITTING_IN_ANY_VEHICLE(e)) continue;
        const auto [it, fresh] = g_seen.emplace(std::make_pair(e.a, e.b), Seen{int(g_seen.size()) + 1});
        Seen &s = it->second;
        if (fresh)  // a race's crowd can be placed by its script, and not react like people in the street
            std::fprintf(g_file, "# %lu ped %d model %llX population %llX mission %d scenario %d human %d\n", ms, s.id,
                         (unsigned long long)ENTITY::GET_ENTITY_MODEL(e), (unsigned long long)ENTITY::GET_ENTITY_POPULATION_TYPE(e),
                         ENTITY::IS_ENTITY_A_MISSION_ENTITY(e) ? 1 : 0, PED::IS_PED_USING_ANY_SCENARIO(e, true) ? 1 : 0,
                         PED::IS_PED_HUMAN(e) ? 1 : 0);
        const int flags = flags_of(e);
        const shv::Vec3 p = ENTITY::GET_ENTITY_COORDS(e, false);
        std::fprintf(g_file, "%lu,%s,%.2f,%.2f,%.2f,%d,%.2f,%.2f,%.2f,%.2f,%d\n", ms, source, at.x, at.y, at.z, s.id, p.x, p.y,
                     p.z, ENTITY::GET_ENTITY_HEADING(e), flags);
        if (flags != s.flags && now >= s.next_scan && scans < 1) {  // one a round: a thousand calls
            s.flags = flags;
            s.next_scan = now + 300;
            scan(e, s, ms);
            ++scans;
        }
    }
    ITEMSET::DESTROY_ITEMSET(set);
    QueryPerformanceCounter(&to);
    QueryPerformanceFrequency(&hz);
    g_round_ms = std::max(g_round_ms, float(double(to.QuadPart - from.QuadPart) * 1000 / double(hz.QuadPart)));
}

}  // namespace peoplelog
