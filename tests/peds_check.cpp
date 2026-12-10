// The hit maths against LarpFPV's published table (README, "Pedestrians").
#include <cassert>
#include <cmath>
#include <cstdio>

#include "../src/peds_math.h"

int main() {
    peds::Tuning t;
    auto near = [](float a, float b, float tol) { return std::fabs(a - b) <= tol; };
    // Air65 26 g at 5 m/s: 0.3 J, nothing; at 30 m/s: 11.7 J, 1.5%
    assert(peds::damage_pct(t, peds::impact_energy(0.026f, 5)) == 0.0f);
    assert(near(peds::damage_pct(t, peds::impact_energy(0.026f, 30)), 1.5f, 0.1f));
    // PropEater 489 g: 15 m/s is 55 J, 11%, knock-over; 5 m/s is 6 J, 0.6%, no knock-over
    float e15 = peds::impact_energy(0.489f, 15);
    assert(near(e15, 55.0f, 0.1f) && near(peds::damage_pct(t, e15), 11.0f, 0.5f) && peds::knocks_over(t, 0.489f, e15));
    assert(!peds::knocks_over(t, 0.489f, peds::impact_energy(0.489f, 5)));
    // Freestyler 552 g at 30 m/s: 249 J, 78%
    assert(near(peds::damage_pct(t, peds::impact_energy(0.552f, 30)), 78.0f, 1.0f));
    // A whoop never knocks anyone over, however hard
    assert(!peds::knocks_over(t, 0.049f, 1000.0f));
    // any damaging hit takes at least 1 HP
    assert(peds::damage_hp(t, 0.6f, 100) == 1);
    std::puts("peds_check: ok");
    return 0;
}
