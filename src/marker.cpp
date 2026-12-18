#include "marker.h"

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "image.h"
#include "log.h"

namespace marker {
namespace {

constexpr uint64_t kCreate = 0x3EE3A8EDB00C611Aull;  // _CREATE_MARKER (object) -> id
constexpr uint64_t kModify = 0xF328ABEBE20D5E19ull;  // _MODIFY_MARKER (id, object)
constexpr uint64_t kRemove = 0xAD5DE3C4D6CD6A2Cull;  // _REMOVE_MARKER (id)
constexpr uint64_t kGateClass = 0xC712DB1799A73039ull;   // the drone race's gate; no script we know makes one
constexpr uint64_t kStateClass = 0x6591D42C6A97A58Full;  // a marker's state

// These natives read a script object: the class from its type record (+0x10),
// then fields at fixed places. They copy them and keep no pointer. Read from
// the functions below, so only for the build they are in.
constexpr uint32_t kReader = 0x29EB250;
constexpr uint8_t kReaderBytes[] = {0x56, 0x57, 0x53, 0x48, 0x81, 0xec, 0x90, 0x00, 0x00, 0x00, 0x48, 0x89, 0xd7, 0x66, 0xba, 0x55,
                                    0x00, 0x45, 0x31, 0xc0, 0x48, 0x89, 0xce, 0xe8};
// The race's own sum for a chevron: from a gate, the one before and the one
// after to Euler angles in degrees. Pure arithmetic. The limits are the race's.
constexpr uint32_t kAim = 0x2D11790;
constexpr uint8_t kAimBytes[] = {0x56, 0x57, 0x48, 0x81, 0xec, 0xe8, 0x00, 0x00, 0x00};
struct alignas(16) Vec {
    float x, y, z, w;
};
struct alignas(16) AimInput {
    Vec gate, prev, next;
    float limits[4] = {30, 10, 0, 0};
};
using AimFn = void (*)(Vec *, const AimInput *);

struct Record {
    uint64_t skip[2] = {0, 0};
    uint64_t type;  // +0x10
    uint64_t more[16] = {};
};
struct alignas(16) GateObject {
    uint64_t pad = 0;      // the vectors below are aligned
    const Record *record;  // +0x00
    Vec pos;               // +0x08
    Vec chevron;           // +0x18, degrees
    Vec ring;              // +0x28, degrees
    float scale;           // +0x38
    uint8_t finish;        // +0x3C
    uint8_t skip[19] = {};
};
static_assert(offsetof(GateObject, pos) - offsetof(GateObject, record) == 0x08);
static_assert(offsetof(GateObject, ring) - offsetof(GateObject, record) == 0x28);
static_assert(offsetof(GateObject, scale) - offsetof(GateObject, record) == 0x38);
static_assert(offsetof(GateObject, finish) - offsetof(GateObject, record) == 0x3C);
static_assert(offsetof(GateObject, pos) % 16 == 0);
struct StateObject {
    const Record *record;
    int state;  // +0x08
    int skip[5] = {};
};

AimFn g_aim = nullptr;

bool usable() {
    static const bool ok = [] {
        g_aim = reinterpret_cast<AimFn>(image::at(kAim, kAimBytes));
        const bool same = g_aim && image::at(kReader, kReaderBytes) && nativeExists(kCreate) && nativeExists(kModify) && nativeExists(kRemove);
        fpvlog::write("markers: %s", same ? "the race's own gates" : "not in this game build, the gates are drawn instead");
        return same;
    }();
    return ok;
}

Vec vec(const float p[3]) { return {p[0], p[1], p[2], 0}; }

}  // namespace

int create_gate(const float pos[3], float heading, float pitch, const float prev[3], const float next[3], bool finish, float scale) {
    if (!usable()) return 0;
    static const Record record{{}, kGateClass, {}};
    GateObject o;
    o.record = &record;
    o.pos = vec(pos);
    AimInput in;
    in.gate = o.pos, in.prev = vec(prev), in.next = vec(next);
    // The sum has no answer for a gate straight above or below: lean a little
    // along the heading.
    const float lean = 0.1f, sx = -std::sin(heading / 57.2957795f) * lean, sy = std::cos(heading / 57.2957795f) * lean;
    if (std::hypot(in.next.x - in.gate.x, in.next.y - in.gate.y) < lean) in.next.x = in.gate.x + sx, in.next.y = in.gate.y + sy;
    if (std::hypot(in.prev.x - in.gate.x, in.prev.y - in.gate.y) < lean) in.prev.x = in.gate.x - sx, in.prev.y = in.gate.y - sy;
    g_aim(&o.chevron, &in);
    if (!std::isfinite(o.chevron.x + o.chevron.y + o.chevron.z)) o.chevron = {60, 0, heading + 180, 0};  // straight on
    o.ring = {pitch, 0, heading, 0};  // across the way through
    o.scale = scale;
    o.finish = finish;
    return vh::invoke<int>(kCreate, reinterpret_cast<Any>(&o.record));
}

void set_state(int id, State state) {
    static const Record record{{}, kStateClass, {}};
    StateObject o;
    o.record = &record;
    o.state = int(state);
    if (id > 0) vh::invoke<int>(kModify, id, reinterpret_cast<Any>(&o));
}

void remove(int &id) {
    if (id > 0) vh::invoke<int>(kRemove, id);
    id = 0;
}

}  // namespace marker
