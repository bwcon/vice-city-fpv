#include "models.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "toast.h"
#include "log.h"
#include "modelpack.h"

// How the game takes loose files with new names is from LarpFPV by Printathan
// (GPL-3.0, mod/src/native_quad.rs) and VISE's vise-vfs (MIT): the raw
// streamer opens the file, the streaming manager registers it under the hash
// of its name, and a type file then defines the models.
namespace models {
namespace {

enum File { Frame5, Prop5Pink, Prop5Cyan, Whoop65, Prop65Pink, Prop65Cyan, Whoop75, Prop75Pink, Prop75Cyan, Goggles, Radio,
            Other5, Other5A, Other5B, Other65, Other65A, Other65B, Other75, Other75A, Other75B, Types, FileCount };
const char *const kNames[FileCount] = {"vcfpv_frame5", "vcfpv_prop5_pink", "vcfpv_prop5_cyan", "vcfpv_whoop65", "vcfpv_prop65_pink", "vcfpv_prop65_cyan",
                                       "vcfpv_whoop75", "vcfpv_prop75_pink", "vcfpv_prop75_cyan", "vcfpv_goggles", "vcfpv_radio",
                                       "vcfpv_l5", "vcfpv_l5_prop_a", "vcfpv_l5_prop_b", "vcfpv_l65", "vcfpv_l65_prop_a", "vcfpv_l65_prop_b",
                                       "vcfpv_l75", "vcfpv_l75_prop_a", "vcfpv_l75_prop_b", "vcfpv_models"};  // the type file last: it names the others
bool is_types(int file) { return file >= Types; }

// The game cannot scale a model, so each size is one of its own. The biggest one that the preset's motors
// reach flies: a 75 mm whoop's are 37.5 mm from the middle, a 5" quad's about 110.
struct Craft {
    float reach;        // metres from the middle to a motor, at least
    File frame, pink;   // the cyan propeller follows the pink one
    float x, y, z;      // the front right motor's hub (tools/models)
};
constexpr Craft kCrafts[2][3] = {{
    {0.07f, Frame5, Prop5Pink, 0.0889f, 0.0700f, -0.0158f},
    {0.035f, Whoop75, Prop75Pink, 0.0265f, 0.0265f, 0.0f},
    {0.0f, Whoop65, Prop65Pink, 0.0230f, 0.0230f, -0.0027f},
}, {  // the other look: LeonidaFPV's quads (tools/models/leonida.py)
    {0.07f, Other5, Other5A, 0.0795f, 0.0795f, -0.0147f},
    {0.035f, Other75, Other75A, 0.0286f, 0.0286f, 0.0119f},
    {0.0f, Other65, Other65A, 0.0230f, 0.0230f, 0.0059f},
}};
std::atomic<int> g_look{-1};  // [Models] Look, -1: not read yet
constexpr uint32_t kDrawable = 2, kTypeFile = 74;  // the game's file type numbers

// Game build 1.0.2.1 only.
constexpr uint32_t kTimestamp = 0x6AF783D4, kImageSize = 0xB06D000;
constexpr uintptr_t kRawStreamer = 0x7BC7FC0, kRawStreamerTable = 0x631CDD0;
constexpr uintptr_t kModuleOfType = 0x55AEC90, kRegisterFile = 0x258E220, kIndexOfSlot = 0x4D9EDB0;
constexpr uintptr_t kRequest = 0x44A6F0, kSetFlags = 0xB86A0, kHasLoaded = 0x4DA2360;
constexpr uint32_t kNoSlot = 0x3FFFFF, kNoIndex = 0xFFFFFFFF;
constexpr uint32_t kScriptFlag = 16;
constexpr uint16_t kScriptPriority = 40;

enum class State { Start, Types, Ready, Off };
State g_state = State::Start;
uint32_t g_types[FileCount - Types];
DWORD g_since = 0;        // when this state began
bool g_trusted = false;   // they are in for 5 s, and the game still runs
Entity g_body, g_props[4], g_goggles, g_radio, g_ghost[5];
bool g_failed = false, g_no_goggles = false, g_no_radio = false, g_no_ghost = false;  // could not be created in this flight
float g_angle[4];         // radians
const Craft *g_craft = nullptr;  // g_body is one

std::string folder() { return fpvlog::mod_dir() + "\\models\\"; }
// There while the game takes the files in. Still there at the next start: the
// game ended in between, so the mod leaves its own models alone.
std::string trying() { return folder() + "trying.txt"; }

bool exists(const std::string &path) { return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// The files are made from the player's own game, on a thread of its own.
enum class Making { Not, Busy, Over, Done };
std::atomic<Making> g_making{Making::Not};
std::atomic<bool> g_quit{false};
std::thread *const g_thread = new std::thread;  // never destroyed: the game can end meanwhile
modelpack::Result g_made;                       // the thread's until g_making says Over
std::string g_made_text;

void enter(State s) { g_state = s, g_since = GetTickCount(); }

void off(const char *why) {
    fpvlog::write("models: off, %s", why);
    enter(State::Off);
}

uint32_t joaat(const char *s) {
    uint32_t h = 0;
    for (; *s; ++s) h += uint8_t(*s), h += h << 10, h ^= h >> 6;
    h += h << 3, h ^= h >> 11;
    return h + (h << 15);
}

template <class Fn>
Fn at(uintptr_t rva) {
    return reinterpret_cast<Fn>(static_cast<uint8_t *>(getGameBase()) + rva);
}
template <class Fn>
Fn method(const void *object, size_t slot) {
    return reinterpret_cast<Fn>(*reinterpret_cast<void *const *>(*static_cast<uint8_t *const *>(object) + slot));
}

bool right_build() {
    const auto *base = static_cast<const uint8_t *>(getGameBase());
    if (!base) return false;
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew > 0xF00) return false;
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + dos->e_lfanew);
    return nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.TimeDateStamp == kTimestamp && nt->OptionalHeader.SizeOfImage == kImageSize;
}

// Gives one file to the game. Its streaming index, or kNoIndex.
uint32_t add_file(File file) {
    const bool types = is_types(file);
    const char *name = kNames[file];
    auto fail = [&](const char *why) {
        fpvlog::write("models: %s: %s", name, why);
        return kNoIndex;
    };
    void *const raw = *at<void **>(kRawStreamer);
    if (!raw || *static_cast<uint8_t **>(raw) != at<uint8_t *>(kRawStreamerTable)) return fail("no raw streamer");
    void *const module = at<void *(*)(uint32_t)>(kModuleOfType)(types ? kTypeFile : kDrawable);
    if (!module) return fail("no streaming module");
    const uint64_t key64 = shv::model_key(name);
    const uint32_t key32 = joaat(name);
    const bool wide = method<uint8_t (*)(void *)>(module, 0xC8)(module) != 0;
    const struct {
        uint32_t kind, zero;
        uint64_t hash;
    } key = {wide ? 4u : 3u, 0, wide ? key64 : key32};
    uint32_t slot = kNoSlot;
    method<void (*)(void *, uint32_t *, const void *)>(module, 0x10)(module, &slot, &key);
    uint32_t index = kNoIndex;
    if ((slot & kNoSlot) != kNoSlot) {  // the mod was reloaded: the game still has it
        at<uint32_t *(*)(uint32_t, uint32_t *, uint32_t)>(kIndexOfSlot)(*reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(module) + 8), &index, slot & kNoSlot);
        fpvlog::write("models: %s is in the game already, index %u", name, index);
        return index;
    }
    const std::string path = folder() + name + (types ? ".ztyp" : ".zdr");
    if (path.size() >= 250) return fail("the path is too long");
    const char *const kept = _strdup(path.c_str());  // the game may keep the pointer: never freed
    const uint32_t handle = method<uint16_t (*)(void *, const char *)>(raw, 0x2A8)(raw, kept);
    if (handle == 0xFFFF) return fail("the game does not open the file");
    const uint32_t type = method<uint32_t (*)(void *, uint32_t)>(raw, 0x2C0)(raw, handle);
    const uint32_t got32 = method<uint32_t (*)(void *, uint32_t)>(raw, 0x2B0)(raw, handle);
    const uint64_t got64 = method<uint64_t (*)(void *, uint32_t)>(raw, 0x2B8)(raw, handle);
    const bool resource = method<uint8_t (*)(void *, uint32_t)>(raw, 0x308)(raw, handle) != 0;
    if (!resource || type != (types ? kTypeFile : kDrawable) || got32 != key32 || got64 != key64) return fail("the game reads the file as something else");
    at<uint32_t *(*)(uint32_t *, uint32_t)>(kRegisterFile)(&index, handle);
    if (index == kNoIndex || (index & 0xFFFFFFF) == 0xFFFFFFF) return fail("the game refuses the file");
    fpvlog::write("models: %s registered, index %u", name, index);
    return index;
}

bool loaded(uint32_t index) { return at<uint8_t (*)(const uint32_t *)>(kHasLoaded)(&index) != 0; }

void start() {
    for (int f = 0; f < FileCount; ++f)
        if (!exists(folder() + kNames[f] + (is_types(f) ? ".ztyp" : ".zdr"))) {
            DeleteFileA((folder() + "built.bin").c_str());  // the next start makes them all again
            return off("no files in mods\\ViceCityFPV\\models");
        }
    if (exists(trying())) {
        toast::show("The game ended while it loaded the mod's own drone, so that drone is off. Delete models\\trying.txt to try again.");
        return off("trying.txt is there: the game ended while it took them in");
    }
    if (!right_build()) return off("another game build");
    const HANDLE mark = CreateFileA(trying().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (mark == INVALID_HANDLE_VALUE) return off("the folder cannot be written");
    CloseHandle(mark);
    for (int f = 0; f < FileCount; ++f) {
        const uint32_t index = add_file(File(f));
        if (index == kNoIndex) {
            DeleteFileA(trying().c_str());
            return off("a file was not taken");
        }
        if (is_types(f)) g_types[f - Types] = index;
    }
    for (const uint32_t index : g_types) {
        at<void (*)(uint32_t, uint16_t, uint32_t)>(kRequest)(index, kScriptPriority, kScriptFlag);
        at<void (*)(uint32_t, uint32_t)>(kSetFlags)(index, kScriptFlag);
    }
    enter(State::Types);
}

// One step a tick, so the flight goes on while the game loads.
void load() {
    const DWORD waited = GetTickCount() - g_since;
    if (g_state == State::Start) {
        start();
    } else if (g_state == State::Types) {
        bool all = loaded(g_types[0]);
        for (int f = 0; all && f < Types; ++f) all = shv::model_valid(shv::model_key(kNames[f]));
        if (all) {
            fpvlog::write("models: the types are in after %lu ms", waited);
            for (int f = 0; f < Types; ++f) shv::request_model(shv::model_key(kNames[f]));
            enter(State::Ready);  // the game creates them before it says they are loaded (LarpFPV saw it too)
        } else if (waited > 20000) {
            fpvlog::write("models: type file loaded %d", loaded(g_types[0]));
            DeleteFileA(trying().c_str());
            off("the types did not load in 20 s");
        }

    }
}

Entity create(File file, const float place[3]) {
    Entity e = shv::spawn_object(shv::model_key(kNames[file]), shv::vec(place));
    if (!e.valid()) return e;
    ENTITY::SET_ENTITY_COLLISION(e, false, false, false);
    ENTITY::FREEZE_ENTITY_POSITION(e, true);
    ENTITY::SET_ENTITY_INVINCIBLE(e, true);
    return e;
}

void multiply(const float q[4], const float r[4], float out[4]) {
    out[0] = q[3] * r[0] + q[0] * r[3] + q[1] * r[2] - q[2] * r[1];
    out[1] = q[3] * r[1] - q[0] * r[2] + q[1] * r[3] + q[2] * r[0];
    out[2] = q[3] * r[2] + q[0] * r[1] - q[1] * r[0] + q[2] * r[3];
    out[3] = q[3] * r[3] - q[0] * r[0] - q[1] * r[1] - q[2] * r[2];
}

void rotate(const float q[4], const float v[3], float out[3]) {
    const float t[3] = {2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0])};
    out[0] = v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1];
    out[1] = v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2];
    out[2] = v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0];
}

void place(Entity e, const float pos[3], const float q[4], bool visible) {
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, shv::vec(pos), false, false, false, 0.0f);
    shv::set_entity_quaternion(e, q);
    ENTITY::SET_ENTITY_VISIBLE(e, visible);
}

void delete_quad() {
    shv::delete_entity(g_body);
    for (Entity &e : g_props) shv::delete_entity(e);
}

void delete_ghost() {
    for (Entity &e : g_ghost) shv::delete_entity(e);
}

// Where hub k is, and how its propeller is turned: FL, FR, RR, RL.
void hub_pose(const Craft &c, int k, const float pos[3], const float q[4], float hub[3], float turned[4]) {
    const float spin[4] = {0, 0, std::sin(g_angle[k] / 2), std::cos(g_angle[k] / 2)};
    const float at[3] = {k == 0 || k == 3 ? -c.x : c.x, k < 2 ? c.y : -c.y, c.z};
    multiply(q, spin, turned);
    rotate(q, at, hub);
    for (int i = 0; i < 3; ++i) hub[i] += pos[i];
}

struct Vec {
    float x, y, z;
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float length(Vec a) { return std::sqrt(dot(a, a)); }
Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec unit(Vec a) { return a * (1 / std::fmax(length(a), 1e-6f)); }

// Axes right, forward, up as a quaternion.
void to_quaternion(Vec r, Vec f, Vec u, float q[4]) {
    const float t = r.x + f.y + u.z;
    if (t > 0) {
        const float s = 2 * std::sqrt(t + 1);
        q[3] = s / 4, q[0] = (f.z - u.y) / s, q[1] = (u.x - r.z) / s, q[2] = (r.y - f.x) / s;
    } else if (r.x > f.y && r.x > u.z) {
        const float s = 2 * std::sqrt(1 + r.x - f.y - u.z);
        q[3] = (f.z - u.y) / s, q[0] = s / 4, q[1] = (f.x + r.y) / s, q[2] = (u.x + r.z) / s;
    } else if (f.y > u.z) {
        const float s = 2 * std::sqrt(1 + f.y - r.x - u.z);
        q[3] = (u.x - r.z) / s, q[0] = (f.x + r.y) / s, q[1] = s / 4, q[2] = (u.y + f.z) / s;
    } else {
        const float s = 2 * std::sqrt(1 + u.z - r.x - f.y);
        q[3] = (r.y - f.x) / s, q[0] = (u.x + r.z) / s, q[1] = (u.y + f.z) / s, q[2] = s / 4;
    }
}

// How the gear sits, [Goggles] HeadFit and [Radio] HandFit: right, forward, up (metres) and degrees of tilt.
// `old`: a default of an earlier version, replaced.
struct Fit {
    const char *section, *key, *fallback, *old;
    float v[4];
    bool read = false;
};
Fit g_fits[2] = {{"Goggles", "HeadFit", "0,0.076,0.082,0", "0,0.067,0.075,15", {}}, {"Radio", "HandFit", "0.002,-0.014,-0.021,5", "-", {}}};

// How the gear follows the pilot is from LarpFPV by Printathan (GPL-3.0,
// mod/src/boxer): the head's own axes from three points beside its joint, the
// two-handed hold and its clips, and where the hands are in it.
constexpr uint32_t kHead = 0x34C53E77, kLeftHand = 0x3331F5D7, kRightHand = 0x81D2D8BE;
constexpr uint64_t kJason = 0xFBF1DAE41545B75D, kLucia = 0x6B13B6B43F959856;
constexpr uint64_t kPlayScripted = 0xB818030E885E113A;  // (ped, 0x90 bytes that say what)
constexpr uint32_t kClip = 0x44E21C90, kJasonHold = 0xB4F00CAF, kLuciaHold = 0x70DC00F2;
constexpr DWORD kHoldMs = 60000;

Vec joint(Entity ped, uint32_t tag, Vec offset = {}) {
    const shv::Vec3 v = PED::GET_PED_BONE_COORDS(ped, int(tag), shv::vec(offset.x, offset.y, offset.z));
    return {v.x, v.y, v.z};
}

struct Pilot {
    Entity ped;
    Vec at, forward, right;
};

// The head's forward, right and up. Which of the joint's axes they are is seen once, from where the body faces.
struct Axis {
    int i = -1;
    float sign = 1;
};
Axis g_front, g_side;
bool head_axes(const Pilot &p, Vec head, Vec &x, Vec &y, Vec &z) {
    Vec a[3] = {joint(p.ped, kHead, {0.08f, 0, 0}), joint(p.ped, kHead, {0, 0.08f, 0}), joint(p.ped, kHead, {0, 0, 0.08f})};
    for (Vec &v : a) {
        v = v - head;
        if (!(std::fabs(length(v) - 0.08f) < 0.025f)) return false;
        v = unit(v);
    }
    const auto pick = [&](Axis &axis, Vec want) {
        if (axis.i >= 0) return;
        float best = 0;
        for (int i = 0; i < 3; ++i)
            if (const float d = dot(a[i], want); std::fabs(d) > std::fabs(best)) best = d, axis.i = i, axis.sign = d < 0 ? -1.0f : 1.0f;
    };
    pick(g_front, p.forward * 0.94f - Vec{0, 0, 0.342f});  // it looks a little down
    pick(g_side, p.right);
    if (g_front.i == g_side.i) return g_front.i = g_side.i = -1, false;
    x = a[g_side.i] * g_side.sign;
    z = unit(cross(x, a[g_front.i] * g_front.sign));
    y = cross(z, x);
    return z.z > 0.1f;
}

void wear_goggles(const Pilot &p) {
    const float *const fit = models::fit(false);
    if (!g_goggles.valid()) {
        const float where[3] = {p.at.x, p.at.y, p.at.z + 0.7f};
        g_goggles = create(Goggles, where);
        g_front = g_side = Axis{};
        fpvlog::write("models: goggles %s", g_goggles.valid() ? "on" : "not created");
        if (!g_goggles.valid()) return void(g_no_goggles = true);
    }
    const Vec head = joint(p.ped, kHead);
    Vec x = p.right, y = p.forward, z{0, 0, 1};
    const bool seen = length(head - p.at) < 1.2f && head_axes(p, head, x, y, z);
    static int said = -1;
    if (said != seen) fpvlog::write("models: the goggles %s", seen ? "follow the head" : "are hidden: the head's joint is not where a head is");
    said = seen;
    const float c = std::cos(fit[3] / 57.29578f), s = std::sin(fit[3] / 57.29578f);
    const Vec front = y * c - z * s, up = z * c + y * s, at = head + x * fit[0] + y * fit[1] + z * fit[2];
    float q[4];
    to_quaternion(x, front, up, q);
    place(g_goggles, &at.x, q, seen);
}

enum class Hold { Not, Loading, On, Refused };
Hold g_hold = Hold::Not;
Entity g_holder;
uint32_t g_dictionary = 0;
DWORD g_hold_since = 0;

void play_hold() {
    alignas(16) uint32_t block[36] = {};
    const auto bits = [](float f) {
        uint32_t u;
        std::memcpy(&u, &f, sizeof u);
        return u;
    };
    block[2] = g_dictionary, block[3] = kClip;
    block[5] = bits(0.001f), block[6] = bits(2.56f / 6), block[8] = bits(0.6f), block[9] = bits(-6), block[10] = kHoldMs;
    vh::invoke<void>(kPlayScripted, g_holder, static_cast<void *>(block));
    g_hold = Hold::On, g_hold_since = GetTickCount();
}

// The game's pose holds something narrow. Once the hands are still, each wrist is asked to stay a little further out.
// The targets are from that one moment: from the moved wrists they would walk away.
float g_spread = -1;
Vec g_wrists[2];      // where they were, right, forward and up from the pilot
Vec g_wrists_seen[2];
DWORD g_still_since = 0;
bool g_wrists_known = false;

void end_hold() {
    if (g_hold == Hold::On && g_holder.valid() && ENTITY::DOES_ENTITY_EXIST(g_holder)) TASK::STOP_ANIM_TASK(g_holder, int(g_dictionary), int(kClip), -6.0f);
    g_hold = Hold::Not;
    g_holder = Entity{};
    g_wrists_known = false;
    g_still_since = GetTickCount();
}

void spread_hands(const Pilot &p, DWORD now) {
    static const uint32_t tags[2] = {joaat("SKEL_L_Hand"), joaat("SKEL_R_Hand")};
    const float half = *hand_spread() / 2;
    if (!g_wrists_known) {
        for (int i = 0; i < 2; ++i) {
            const Vec v = joint(p.ped, tags[i]) - p.at;
            const Vec own{dot(v, p.right), dot(v, p.forward), v.z};
            if (length(own) > 1.2f || length(own - g_wrists_seen[i]) > 0.003f) g_still_since = now;
            g_wrists_seen[i] = own;
        }
        if (now - g_hold_since < 2500 || now - g_still_since < 300) return;
        g_wrists_known = true;
        for (int i = 0; i < 2; ++i) g_wrists[i] = g_wrists_seen[i];
        fpvlog::write("models: wrists %.0f mm apart, each %.0f mm further out", length(g_wrists[1] - g_wrists[0]) * 1000, half * 1000);
    }
    if (half <= 0) return;
    for (int i = 0; i < 2; ++i) {
        const Vec &w = g_wrists[i];
        const Vec goal = p.at + p.right * (w.x + (i ? half : -half)) + p.forward * w.y + Vec{0, 0, w.z};
        PED::SET_IK_TARGET(p.ped, 3 + i, Entity{}, -1, shv::vec(goal.x, goal.y, goal.z), 1, 150, 150);  // 3 the left arm, 4 the right
    }
}

void hold_radio(const Pilot &p) {
    const float *const fit = models::fit(true);
    const DWORD now = GetTickCount();
    if (g_hold == Hold::Not) {
        const uint64_t who = shv::entity_model(p.ped);
        g_dictionary = who == kJason ? kJasonHold : who == kLucia ? kLuciaHold : 0;
        g_holder = p.ped, g_hold_since = now;
        g_hold = g_dictionary && nativeExists(kPlayScripted) ? Hold::Loading : Hold::Refused;
        if (g_hold == Hold::Refused) fpvlog::write("models: no hold for the pilot %016llX, no radio", (unsigned long long)who);
        else STREAMING::REQUEST_ANIM_DICT(int(g_dictionary));
    }
    if (g_hold == Hold::Refused) return;
    if (g_hold == Hold::Loading) {
        if (!STREAMING::HAS_ANIM_DICT_LOADED(int(g_dictionary))) {
            if (now - g_hold_since > 10000) g_hold = Hold::Refused, fpvlog::write("models: the radio's pose did not load");
            return;
        }
        if (now - g_hold_since < 600) return;  // a new ped stands first
        play_hold();
        fpvlog::write("models: the pilot takes the radio");
        return;
    }
    if (now - g_hold_since > kHoldMs - 350) play_hold();
    if (!g_radio.valid()) {
        const float where[3] = {p.at.x + p.forward.x * 0.85f, p.at.y + p.forward.y * 0.85f, p.at.z + 0.12f};
        g_radio = create(Radio, where);
        if (!g_radio.valid()) return void(g_no_radio = true);
    }
    Vec left = joint(p.ped, kLeftHand), right = joint(p.ped, kRightHand);
    spread_hands(p, now);
    const Vec delta = right - left;
    const Vec mid = left + delta * 0.5f, from = mid - p.at;
    const float span = length(delta), ahead = dot(from, p.forward);
    static bool shown = false;
    // not between open, lowered hands
    const bool good = ahead > 0.15f && ahead < 0.85f && from.z > -0.105f && from.z < 0.76f && span <= (shown ? 0.34f : 0.255f);
    if (good != shown) fpvlog::write("models: radio %s, hands %.0f mm apart, %.0f ahead, %.0f up", good ? "in hand" : "hidden", span * 1000, ahead * 1000, from.z * 1000);
    shown = good;
    static float close = 0;  // from the game's own pose: hands that were moved apart do not move the radio
    if (!g_wrists_known) close = std::fmin(std::fmax((0.155f - span) / 0.13f, 0.0f), 1.0f);
    const float c = std::cos(fit[3] / 57.29578f), s = std::sin(fit[3] / 57.29578f);
    const Vec world{0, 0, 1}, front = p.forward * c - world * s, up = world * c + p.forward * s;
    const Vec at = mid + (p.right * fit[0] + p.forward * fit[1] + world * fit[2]) * close;
    float q[4];
    to_quaternion(p.right, front, up, q);
    place(g_radio, &at.x, q, good);
}

}  // namespace

void prepare() {
    if (g_making == Making::Not) {
        g_making = Making::Busy;
        wchar_t game[MAX_PATH];
        GetPrivateProfileStringW(L"Models", L"GameFolder", L"", game, MAX_PATH, std::filesystem::path(fpvlog::mod_dir() + "\\ViceCityFPV.ini").c_str());
        *g_thread = std::thread([dir = std::filesystem::path(folder()), game = std::wstring(game)] {
            try {
                g_made = modelpack::build(dir, dir / L"vicerpf.exe", game, g_quit, g_made_text);
            } catch (const std::exception &e) {  // a path or the memory
                g_made = modelpack::Result::Failed;
                g_made_text = e.what();
            }
            g_making = Making::Over;
        });
    } else if (g_making == Making::Over) {
        g_thread->join();
        g_making = Making::Done;
        if (g_made == modelpack::Result::Built) {
            fpvlog::write("models: made from the game in %s", g_made_text.c_str());
        } else if (g_made == modelpack::Result::Failed) {
            fpvlog::write("models: not made: %s", g_made_text.c_str());
            toast::show("The mod could not make its own drone models, so you fly the game's drone. ViceCityFPV.log says why.");
        }
    }
}

void quit() {
    g_quit = true;
    if (g_thread->joinable()) g_thread->join();
}

bool tick(const fpv_frame &frame, float reach, bool visible, float dt) {
    if (g_state == State::Off || g_making != Making::Done) return false;
    if (g_state != State::Ready) load();
    else if (!g_trusted && GetTickCount() - g_since > 5000) g_trusted = DeleteFileA(trying().c_str());
    if (g_state != State::Ready || g_failed) return false;
    const Craft *craft = kCrafts[look()];
    while (reach < craft->reach) ++craft;
    if (craft != g_craft) delete_quad(), delete_ghost();  // another preset, also in the air
    g_craft = craft;
    if (!g_body.valid() || !g_props[3].valid()) {  // one part a tick: each waits for the game, and the flight goes on in between
        int k = -1;  // the frame, then the propellers
        if (g_body.valid())
            for (k = 0; g_props[k].valid();) ++k;
        Entity &part = k < 0 ? g_body : g_props[k];
        part = create(k < 0 ? craft->frame : File(craft->pink + k % 2), frame.position);
        if (part.valid()) {
            ENTITY::SET_ENTITY_VISIBLE(part, false);
            if (k < 3) return false;
        } else {
            delete_quad();
            if (GetTickCount() - g_since > 10000) {
                fpvlog::write("models: the game does not create the quad");
                g_failed = true;
            }
            return false;  // again next tick
        }
        fpvlog::write("models: %s is in the world, motors %.1f mm from the middle", kNames[craft->frame], reach * 1000);
    }

    place(g_body, frame.position, frame.rotation, visible);
    for (const fpv_motor_state &m : frame.motors) {
        const int k = m.position[1] >= 0 ? (m.position[0] < 0 ? 0 : 1) : (m.position[0] >= 0 ? 2 : 3);
        // ponytail: at most 40 degrees a frame, a third of a three-blade turn: faster looks like a crawl backwards
        const float step = std::fmin(std::fabs(m.rpm) * 6 * dt, 40.0f) / 57.29578f;
        g_angle[k] = std::fmod(g_angle[k] - m.spin_direction * step, 6.2831853f);
        float q[4], hub[3];
        hub_pose(*craft, k, frame.position, frame.rotation, hub, q);
        const bool gone = (m.flags & FPV_MOTOR_PROP_BROKEN) || m.prop_damage >= 1;
        place(g_props[k], hub, q, visible && !gone);
    }
    return true;
}

bool expected() {
    if (g_making != Making::Done || g_state == State::Off || g_failed) return false;
    return g_state != State::Start || (exists(folder() + kNames[Goggles] + ".zdr") && !exists(trying()));
}

bool have_goggles() {
    return g_state == State::Start ? g_making == Making::Done && exists(folder() + kNames[Goggles] + ".zdr") && !exists(trying()) : g_state != State::Off;
}

float *fit(bool radio) {
    Fit &f = g_fits[radio];
    if (f.read) return f.v;
    f.read = true;
    char text[96];
    GetPrivateProfileStringA(f.section, f.key, "", text, sizeof text, (fpvlog::mod_dir() + "\\ViceCityFPV.ini").c_str());
    if (std::strcmp(text, f.old) == 0 || std::sscanf(text, "%f,%f,%f,%f", &f.v[0], &f.v[1], &f.v[2], &f.v[3]) != 4)
        std::sscanf(f.fallback, "%f,%f,%f,%f", &f.v[0], &f.v[1], &f.v[2], &f.v[3]), save_fit(radio);
    return f.v;
}

void save_fit(bool radio) {
    const Fit &f = g_fits[radio];
    char text[96];
    std::snprintf(text, sizeof text, "%.3f,%.3f,%.3f,%.0f", f.v[0], f.v[1], f.v[2], f.v[3]);
    WritePrivateProfileStringA(f.section, f.key, text, (fpvlog::mod_dir() + "\\ViceCityFPV.ini").c_str());
}

bool poses() { return g_hold == Hold::Loading || g_hold == Hold::On; }

void wear(Entity pilot, bool goggles, bool radio) {
    const bool there = g_state == State::Ready && pilot.valid() && ENTITY::DOES_ENTITY_EXIST(pilot);
    if (!there || !goggles) shv::delete_entity(g_goggles);
    if (!there || !radio || (g_holder.valid() && g_holder != pilot)) end_hold(), shv::delete_entity(g_radio);
    if (!there) return;
    const shv::Vec3 at = ENTITY::GET_ENTITY_COORDS(pilot, false);
    const float h = ENTITY::GET_ENTITY_ROTATION(pilot, 2).z;  // radians
    const Pilot p{pilot, {at.x, at.y, at.z}, {-std::sin(h), std::cos(h), 0}, {std::cos(h), std::sin(h), 0}};
    if (goggles && !g_no_goggles) wear_goggles(p);
    if (radio && !g_no_radio) hold_radio(p);
}

int look() {
    if (g_look < 0) g_look = GetPrivateProfileIntA("Models", "Look", 0, (fpvlog::mod_dir() + "\\ViceCityFPV.ini").c_str()) != 0;
    return g_look;
}

void set_look(int look) {
    g_look = look != 0;
    WritePrivateProfileStringA("Models", "Look", look ? "1" : "0", (fpvlog::mod_dir() + "\\ViceCityFPV.ini").c_str());
}

float *hand_spread() {
    if (g_spread < 0) {
        char text[32];
        const std::string ini = fpvlog::mod_dir() + "\\ViceCityFPV.ini";
        GetPrivateProfileStringA("Radio", "HandSpread", "", text, sizeof text, ini.c_str());
        g_spread = text[0] ? std::fmin(std::fmax(float(std::atof(text)), 0.0f), 0.2f) : 0.065f;
        if (!text[0]) save_hand_spread();
    }
    return &g_spread;
}

void save_hand_spread() {
    char text[32];
    std::snprintf(text, sizeof text, "%.3f", g_spread);
    WritePrivateProfileStringA("Radio", "HandSpread", text, (fpvlog::mod_dir() + "\\ViceCityFPV.ini").c_str());
}

bool ghost(const float *pos, const float *q, int alpha) {
    if (g_state != State::Ready || !g_body.valid() || !g_craft || g_no_ghost) return delete_ghost(), false;
    if (!pos) {
        for (const Entity &e : g_ghost)
            if (e.valid()) ENTITY::SET_ENTITY_VISIBLE(e, false);
        return true;
    }
    for (int k = 0; k < 5; ++k) {
        if (g_ghost[k].valid()) continue;
        g_ghost[k] = create(k ? File(g_craft->pink + (k - 1) % 2) : g_craft->frame, pos);
        if (!g_ghost[k].valid()) return g_no_ghost = true, delete_ghost(), false;
    }
    place(g_ghost[0], pos, q, true);
    for (int k = 0; k < 4; ++k) {
        float hub[3], turned[4];
        hub_pose(*g_craft, k, pos, q, hub, turned);
        place(g_ghost[k + 1], hub, turned, true);
    }
    for (const Entity &e : g_ghost) ENTITY::SET_ENTITY_ALPHA(e, alpha, false);
    return true;
}

void stop() {
    delete_quad();
    delete_ghost();
    end_hold();
    shv::delete_entity(g_goggles);
    shv::delete_entity(g_radio);
    g_failed = g_no_goggles = g_no_radio = g_no_ghost = false;
    if (g_state != State::Start && g_state != State::Off) DeleteFileA(trying().c_str());  // the flight ended, not the game
}

}  // namespace models
