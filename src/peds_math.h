// How hard a drone hits a person, after LarpFPV by Printathan (GPL-3.0),
// ported from its peds.rs: the damage follows the impact energy, and only a
// heavy drone hitting hard knocks someone over. No game calls here.
#pragma once
#include <algorithm>
#include <cmath>

namespace peds {

struct Tuning {
    float look_range = 12.0f;          // m: people this close turn to look at the drone
    float damage_scale = 0.06f;        // percent of health per joule^exponent
    float damage_exponent = 1.3f;
    float min_energy = 0.5f;           // J: softer touches do nothing
    float max_damage_pct = 100.0f;
    float ragdoll_min_mass_kg = 0.25f; // lighter drones never knock anyone over
    float ragdoll_min_energy = 40.0f;  // J
};

// 0.5 * m * v^2, joules
inline float impact_energy(float mass_kg, float speed) { return 0.5f * mass_kg * speed * speed; }

// Percent of a person's health one hit takes.
inline float damage_pct(const Tuning &t, float energy) {
    if (!(energy >= t.min_energy)) return 0.0f;
    return std::clamp(t.damage_scale * std::pow(energy, t.damage_exponent), 0.0f, t.max_damage_pct);
}

// Health points to take: at least 1 for any hit that does damage.
inline int damage_hp(const Tuning &t, float energy, int max_health) {
    const float pct = damage_pct(t, energy);
    if (pct <= 0.0f) return 0;
    return std::max(1, (int)std::ceil(pct / 100.0f * (float)std::max(max_health, 1)));
}

inline bool knocks_over(const Tuning &t, float mass_kg, float energy) {
    return mass_kg >= t.ragdoll_min_mass_kg && energy >= t.ragdoll_min_energy;
}

}  // namespace peds
