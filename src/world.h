// World collision for libfpv through Vice City's synchronous shape-test probe.
#pragma once
#include <cstdint>

#include <libfpv.h>

#include "shv.h"

namespace world {

enum class Kind : uint32_t { None = 0, Ped = 1, Vehicle = 2, Object = 3 };

// What a probe hit, as libfpv's fpv_impact.object_id: GET_ENTITY_TYPE in the
// top 4 bits, below it a number for the entity (Vice City's handles are 16
// bytes: entity_of gives it back). 0 for the static map.
inline Kind kind_of(uint32_t object_id) { return Kind(object_id >> 28); }
Entity entity_of(uint32_t object_id);

// Makes probes pass through this entity (the frozen player). A none entity
// clears it.
void ignore_entity(Entity e);
// A second entity probes pass through (the player seated in a race drone the
// mod flies): a hit on it is cast again from just past it. None clears it.
void ignore_also(Entity e);

// fpv_raycast_fn. Script fiber only (it is called inside fpv_drone_tick).
int raycast(void *user, const float origin[3], const float dir[3], float max_distance, fpv_raycast_hit *hit);

// fpv_raycast_ex_fn: the same, and where the car, person or object it hit is. Without that a car that moves slides away
// under a drone on its roof.
int raycast_moving(void *user, const float origin[3], const float dir[3], float max_distance, fpv_raycast_hit_ex *hit);
// Call before each libfpv call that casts (tick, create, reset): places are read once per thing between two calls,
// because all rays of one tick must see the same place.
void new_frame();

}  // namespace world
