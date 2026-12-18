#include "standin.h"

#include <windows.h>
#include <psapi.h>

#include <cstdint>
#include <cstring>
#include <string>

#include "log.h"
#include "models.h"

namespace standin {
namespace {

// The game's own free drone gives its stand-in this scenario (0xF7356024).
constexpr const char *kScenario = "stand_cellphone_camera";

// The outfit commands, as LarpFPV by Printathan (GPL-3.0) uses them: copy an
// outfit into a collection, add to it, stream it in, dress the ped.
constexpr uint64_t kNewOutfit = 0xF3C87E2F9F2FF6B1ull;      // () -> handle
constexpr uint64_t kFreeOutfit = 0x8D7FC24751107432ull;     // (handle)
constexpr uint64_t kCopyOutfit = 0xB50C7619AE6B8700ull;     // (ped, handle) -> bool
constexpr uint64_t kAddItem = 0x702229C7017811F7ull;        // (handle, kit | state << 32) -> bool
constexpr uint64_t kAppearance = 0xAFA09F8BEEEE7FB7ull;     // (handle) -> 12-byte request id
constexpr uint64_t kAppearanceReady = 0xFCB8DFE9665755DBull;  // (id) -> bool
constexpr uint64_t kDress = 0x33E80177B03DA5B6ull;          // (ped, id, bool) -> bool
// `gogglestech`, a black VR headset, in the plain state joaat("base").
constexpr uint64_t kHeadset = 0xBEA2CBB6ull | 0x44E21C90ull << 32;
constexpr uint64_t kIsWearing = 0xB9548C32BD16DC09ull;      // (ped, item) -> bool
constexpr uint64_t kStripItem = 0xD91AA37E72B91618ull;      // (ped, item): takes it off at once

// bool Outfit_Request(u32 outfit, i32 owner, done[32], failed[32]) streams an
// outfit in. The script command for it needs a script to come back to. Called
// only in the build it was found in, and only if its first bytes are these.
constexpr uint32_t kImageSize = 0xB06D000, kRequest = 0x27993D0;
constexpr uint8_t kRequestBytes[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xec, 0x98, 0x00, 0x00, 0x00,
                                     0x89, 0xce, 0x48, 0x8d, 0x0d, 0xd3, 0xc6, 0x0f, 0x05, 0x4d, 0x89, 0xce};
using RequestFn = bool (*)(uint32_t, int32_t, const uint64_t *, const uint64_t *);

Entity g_ped;
int g_outfit = -1;
// True once the ped has the outfit. The handle is kept until the copy goes:
// the game changes the ped over the next frames, and an outfit given back
// before that leaves a ped with nothing to draw.
bool g_dressed = false;
DWORD g_outfit_until = 0, g_next_pose = 0, g_check = 0;
int g_pose_tries = 0;
Hash g_scenario = 0;

RequestFn request_fn() {
    auto *const base = static_cast<uint8_t *>(getGameBase());
    MODULEINFO m{};
    if (!base || !GetModuleInformation(GetCurrentProcess(), reinterpret_cast<HMODULE>(base), &m, sizeof m) ||
        m.SizeOfImage != kImageSize || std::memcmp(base + kRequest, kRequestBytes, sizeof kRequestBytes) != 0)
        return nullptr;
    return reinterpret_cast<RequestFn>(base + kRequest);
}

void free_outfit() {
    if (g_outfit != -1) vh::invoke<void>(kFreeOutfit, g_outfit);
    g_outfit = -1;
    g_dressed = false;
}

Hash joaat(const char *s) {
    Hash h = 0;
    for (; *s; ++s) {
        h += uint8_t(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
        h += h << 10, h ^= h >> 6;
    }
    h += h << 3, h ^= h >> 11;
    return h + (h << 15);
}

// The player's own clothes, with the headset if it is on ([Goggles] Show), for the copy only: the player's
// outfit is read and never changed.
void request_clothes(Entity player, bool wants_headset) {
    for (uint64_t id : {kNewOutfit, kFreeOutfit, kCopyOutfit, kAddItem, kAppearance, kAppearanceReady, kDress})
        if (!nativeExists(id)) {
            fpvlog::write("stand-in: the game lacks an outfit native, no headset");
            return;
        }
    const RequestFn request = request_fn();
    if (!request) {
        fpvlog::write("stand-in: another game build, no headset");
        return;
    }
    g_outfit = vh::invoke<int>(kNewOutfit);
    if ((g_outfit & 0xFFFF) == 0xFFFF) {
        g_outfit = -1;
        return;
    }
    const bool copied = vh::invoke<bool>(kCopyOutfit, player, g_outfit);
    const bool headset = wants_headset && vh::invoke<bool>(kAddItem, g_outfit, Any(kHeadset));
    const uint64_t nobody[4] = {};  // no callbacks, as in the game's own apply path
    const bool asked = copied && request(uint32_t(g_outfit), 6, nobody, nobody);
    fpvlog::write("stand-in: clothes copied %d, headset %d, requested %d", copied, headset, asked);
    if (!asked) free_outfit();
    g_outfit_until = GetTickCount() + 10000;
}

void dress_when_ready() {
    if (g_outfit == -1 || g_dressed) return;
    const Entity key = vh::invoke<Entity>(kAppearance, g_outfit);  // not an entity: the 12 bytes in two cells
    const Any id = key.a, rest = key.b & 0xFFFFFFFFu;
    if (vh::invoke<bool>(kAppearanceReady, id, rest)) {
        g_dressed = vh::invoke<bool>(kDress, g_ped, id, rest, false);
        fpvlog::write("stand-in: dressed %d", g_dressed);
        if (!g_dressed) free_outfit();
        g_check = GetTickCount() + 3000;
    } else if (GetTickCount() > g_outfit_until) {
        fpvlog::write("stand-in: the clothes did not load in 10 s");
        free_outfit();
    }
}

}  // namespace

void start(Entity ped, Entity player) {
    stop();
    g_ped = ped;
    // [Drone] PilotPose: another of the game's scenarios, such as stand_cellphone
    const std::string ini = fpvlog::mod_dir() + "\\ViceCityFPV.ini";
    char pose[64];
    GetPrivateProfileStringA("Drone", "PilotPose", "", pose, sizeof pose, ini.c_str());
    if (!pose[0]) {
        WritePrivateProfileStringA("Drone", "PilotPose", kScenario, ini.c_str());
        lstrcpynA(pose, kScenario, sizeof pose);
    }
    g_scenario = joaat(pose);
    g_pose_tries = 0;
    g_next_pose = GetTickCount() + 300;
    ENTITY::SET_ENTITY_VISIBLE(ped, true);
    request_clothes(player, GetPrivateProfileIntA("Goggles", "Show", 1, ini.c_str()) != 0 && !models::have_goggles());
}

void tick() {
    if (!g_ped.valid() || !ENTITY::DOES_ENTITY_EXIST(g_ped)) return;
    dress_when_ready();
    const DWORD now = GetTickCount();
    if (g_check && now > g_check) {
        g_check = 0;
        fpvlog::write("stand-in: visible %d, alpha %d, wears the headset %d", ENTITY::IS_ENTITY_VISIBLE(g_ped), ENTITY::GET_ENTITY_ALPHA(g_ped),
                      nativeExists(kIsWearing) ? vh::invoke<bool>(kIsWearing, g_ped, uint32_t(kHeadset)) : -1);
    }
    // The mod's own goggles: the game's VR headset comes off if the copy has it on.
    static DWORD next_look = 0;
    if (g_dressed && models::have_goggles() && now > next_look) {
        next_look = now + 2000;
        if (vh::invoke<bool>(kIsWearing, g_ped, uint32_t(kHeadset))) {
            vh::invoke<void>(kStripItem, g_ped, uint32_t(kHeadset));
            fpvlog::write("stand-in: took the game's headset off");
        }
    }
    if (models::poses()) return;  // both hands hold the mod's own radio
    if (now < g_next_pose || g_pose_tries > 5) return;
    g_next_pose = now + 2000;
    if (PED::IS_PED_USING_SCENARIO_HASH(g_ped, g_scenario)) {
        if (g_pose_tries) fpvlog::write("stand-in: holds the pilot's pose");
        g_pose_tries = 0;
        return;
    }
    if (++g_pose_tries > 5) {
        fpvlog::write("stand-in: did not take the pose %08X", g_scenario);
        return;
    }
    TASK::TASK_START_SCENARIO_IN_PLACE_HASH(g_ped, g_scenario, -1, false, 0, -1.0f, false);
}

void stop() {
    free_outfit();
    g_check = 0;
    g_ped = Entity{};
}

}  // namespace standin
