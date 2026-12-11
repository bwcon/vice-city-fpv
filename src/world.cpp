#include "world.h"

#include <algorithm>

#include "log.h"
#include "shv.h"

namespace world {
namespace {

// Shape-test types: 1 map, 2 vehicles, 4 ped capsules, 8 ragdolls, 16 objects.
// Foliage (256) is left out so bushes stay fly-through. A mask of -1 missed
// vehicles in the Phase 0 spike (the ray went through a car to the road).
constexpr int kTypes = 1 | 2 | 4 | 8 | 16;
// Options 0, as Noclip FPV Drone probes Vice City (GTA V's 4, ignore
// no-collision, is untried here).
constexpr int kOptions = 0;

Entity g_ignore;

// The entities probes hit, numbered for libfpv's 32-bit object_id: a ring,
// so a number stays valid for the last 4095 different entities hit.
constexpr uint32_t kSlots = 4096;
Entity g_seen[kSlots];
uint32_t g_next = 1;

uint32_t number_of(const Entity &e) {
    for (uint32_t i = 1; i < kSlots; ++i)
        if (g_seen[i] == e) return i;
    uint32_t n = g_next;
    g_next = g_next + 1 < kSlots ? g_next + 1 : 1;
    g_seen[n] = e;
    return n;
}

bool usable_normal(const shv::Vec3 &n, const float dir[3]) {
    float len2 = n.x * n.x + n.y * n.y + n.z * n.z;
    return len2 > 0.81f && len2 < 1.21f && n.x * dir[0] + n.y * dir[1] + n.z * dir[2] < 0;
}

}  // namespace

int g_traced = 0;  // hits logged since the last launch
void ignore_entity(Entity e) {
    g_ignore = e;
    g_traced = 0;  // a launch or takeover: log its first hits again
}

Entity g_ignore2;
void ignore_also(Entity e) { g_ignore2 = e; }

Entity entity_of(uint32_t object_id) {
    uint32_t n = object_id & 0x0fffffffu;
    return n && n < kSlots ? g_seen[n] : Entity{};
}

int raycast_once(const float origin[3], const float dir[3], float max_distance, fpv_raycast_hit *hit, Entity *hit_entity);

int raycast(void *, const float origin[3], const float dir[3], float max_distance, fpv_raycast_hit *hit) {
    float from[3] = {origin[0], origin[1], origin[2]}, travelled = 0;
    // a ray from inside the second entity (the player seated in the race
    // drone) can hit it again and again: 8 tries, at least 25 cm on each
    for (int tries = 0; tries < 8; ++tries) {
        Entity e;
        if (!raycast_once(from, dir, max_distance - travelled, hit, &e)) return 0;
        if (!g_ignore2.valid() || e != g_ignore2) {
            hit->distance += travelled;
            return 1;
        }
        // through the second ignored entity: on from 5 cm past it
        const float step = std::max(hit->distance + 0.05f, 0.25f);
        travelled += step;
        for (int i = 0; i < 3; ++i) from[i] += dir[i] * step;
        if (travelled >= max_distance) return 0;
    }
    return 0;
}

int raycast_once(const float origin[3], const float dir[3], float max_distance, fpv_raycast_hit *hit, Entity *hit_entity) {
    float to[3];
    for (int i = 0; i < 3; ++i) to[i] = origin[i] + dir[i] * max_distance;
    int test = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(shv::vec(origin), shv::vec(to), kTypes,
                                                                          g_ignore, kOptions);
    if (!test) return 0;  // no free shape test
    uint32_t hit_flag = 0;
    alignas(16) shv::Vec3 end{}, n{};
    Entity entity;
    // (test, bool *hit, Vector3 *end, Vector3 *normal, Entity *entity, bool) -> status, 2 = done
    if (SHAPETEST::GET_SHAPE_TEST_RESULT(test, reinterpret_cast<Any>(&hit_flag), reinterpret_cast<Any>(&end),
                                         reinterpret_cast<Any>(&n), reinterpret_cast<Any>(&entity), false) != 2 ||
        !hit_flag)
        return 0;

    float distance = (end.x - origin[0]) * dir[0] + (end.y - origin[1]) * dir[1] + (end.z - origin[2]) * dir[2];
    if (distance < 0 || distance > max_distance) return 0;

    *hit_entity = entity;
    // Static map hits come back with a handle too, but of type 0.
    int type = entity.valid() ? (int)ENTITY::GET_ENTITY_TYPE(entity) : 0;
    uint32_t object_id = type > 0 ? uint32_t(type) << 28 | number_of(entity) : 0;

    static uint32_t last_id = ~0u;
    if (g_traced < 10 || (object_id != last_id && g_traced < 60)) {
        ++g_traced;
        last_id = object_id;
        fpvlog::write("world: hit d %.2f kind %d n %.2f %.2f %.2f", distance, type, n.x, n.y, n.z);
    }

    if (usable_normal(n, dir)) {
        hit->normal[0] = n.x;
        hit->normal[1] = n.y;
        hit->normal[2] = n.z;
    } else {  // no trustworthy normal: treat it as facing straight back at the ray
        hit->normal[0] = -dir[0];
        hit->normal[1] = -dir[1];
        hit->normal[2] = -dir[2];
    }
    hit->distance = distance;
    hit->material = 0;
    hit->object_id = object_id;
    return 1;
}

}  // namespace world
