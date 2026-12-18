// People around the drone notice it, and a hit hurts by how hard it is.
// After LarpFPV by Printathan, with schuberty's knock-over (GPL-3.0).
#pragma once
#include <cstdint>

namespace peds {

// Script fiber. Every tick while the drone flies: the nearest person who
// can see it turns to look. `pos` and `vel` in game coords.
void tick(const float pos[3], const float vel[3], float mass_kg);
// A drone impact (fpv_impact.object_id): a person hit takes damage by the
// impact energy and, from a heavy drone, falls.
void on_impact(uint32_t object_id, float mass_kg);
// The flight ended: people kept from falling may fall again.
void stop();

}  // namespace peds
