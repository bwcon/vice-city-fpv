// Flies tricks through the detector (src/trick_rules.h) and counts the combo.
#undef NDEBUG
#include "../src/trick_rules.h"

#include <cassert>
#include <cstdio>

using namespace tricks;

static void wait(Combo &c, float s) {
    for (float t = 0; t < s; t += 0.05f) c.tick(0.05f);
}

// A flight: turns about the drone's own axes at a rate, moving as told.
struct Flight {
    Tracker t;
    Pose p{};
    Around about;
    Flight() {
        p.armed = true, p.rotation[3] = 1, p.altitude = 50, p.position[2] = 50, p.velocity[1] = 8;
    }
    void fly(float seconds, float pitch, float roll, float yaw) {  // degrees a second
        constexpr float dt = 1 / 60.0f;
        for (float s = 0; s < seconds; s += dt) {
            float *q = p.rotation;
            const float w[3] = {pitch / 57.29578f, roll / 57.29578f, yaw / 57.29578f};
            // the world's axes: w turned by q
            const float a[3] = {2 * (q[1] * w[2] - q[2] * w[1]), 2 * (q[2] * w[0] - q[0] * w[2]), 2 * (q[0] * w[1] - q[1] * w[0])};
            p.spin[0] = w[0] + q[3] * a[0] + q[1] * a[2] - q[2] * a[1];
            p.spin[1] = w[1] + q[3] * a[1] + q[2] * a[0] - q[0] * a[2];
            p.spin[2] = w[2] + q[3] * a[2] + q[0] * a[1] - q[1] * a[0];
            const float d[4] = {q[3] * w[0] + q[1] * w[2] - q[2] * w[1], q[3] * w[1] - q[0] * w[2] + q[2] * w[0], q[3] * w[2] + q[0] * w[1] - q[1] * w[0],
                                -q[0] * w[0] - q[1] * w[1] - q[2] * w[2]};
            float n = 0;
            for (int i = 0; i < 4; ++i) q[i] += d[i] * dt / 2, n += q[i] * q[i];
            for (int i = 0; i < 4; ++i) q[i] /= std::sqrt(n);
            for (int i = 0; i < 3; ++i) p.position[i] += p.velocity[i] * dt;
            p.altitude += p.velocity[2] * dt;
            t.step(dt, p, about);
        }
    }
    int one() {  // exactly one trick landed
        assert(t.landed.size() == 1);
        const int k = t.landed[0].trick;
        t.landed.clear();
        return k;
    }
};

int main() {
    Combo c;  // LeonidaFPV's own example: 250 + 100 + 100 + 625, times 4
    c.land(SplitS, -1, 12), wait(c, 1.2f);
    c.land(Roll, -1, 12), wait(c, 0.5f);
    for (float s = 0.05f; s < 2.01f; s += 0.05f) c.tick(0.05f), c.skim(0.05f, s);
    c.skimming = false, wait(c, 0.5f);
    c.land(PowerLoop, 2, 12);
    assert(c.multiplier() == 4 && c.score() > 4280 && c.score() < 4320);
    const int live = c.score();
    wait(c, 3.2f);
    assert(c.phase == Phase::Bank && c.total == live && c.best == live);
    c.land(Roll, -1, 5), wait(c, 1.5f), c.land(Roll, -1, 5), wait(c, 1.5f), c.land(Roll, -1, 5);
    assert(c.multiplier() == 1 && c.score() == 175);
    c.bail();
    assert(c.total == live && c.phase == Phase::Bail);
    c.land(Roll, -1, 5), wait(c, 0.5f), c.land(Roll, -1, 5);
    assert(c.score() == 250 && c.chain.size() == 1);

    {
        Flight f;
        f.fly(1, 0, 0, 0), f.fly(0.75f, 0, 490, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == Roll);
        f.fly(0.4f, 0, 900, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == SnapRoll);
        f.fly(0.75f, 490, 0, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == BackFlip);
        f.fly(0.75f, -490, 0, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == FrontFlip);
    }
    {
        Flight f;  // on its side through something narrow
        f.fly(1, 0, 0, 0), f.fly(0.25f, 0, 360, 0), f.fly(1, 0, 0, 0), f.fly(0.25f, 0, -360, 0), f.fly(1, 0, 0, 0);
        assert(f.t.landed.size() == 1 && f.t.landed[0].trick == KnifeEdge);
        assert(std::fabs(f.t.landed[0].heading) < 0.01f);                                   // north
        assert(f.t.landed[0].position[1] > 10 && f.t.landed[0].position[1] < f.p.position[1]);  // in the middle of it
        f.t.landed.clear();
        f.fly(0.25f, 0, 360, 0), f.fly(0.15f, 0, 0, 0), f.fly(0.25f, 0, -360, 0), f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());  // too short
        // held up with the rudder, nose wandering, small roll corrections: still a knife edge
        f.fly(0.25f, 0, 360, 0);
        for (int i = 0; i < 3; ++i) f.fly(0.2f, 10, 30, 35), f.fly(0.2f, -8, -30, -35);
        f.fly(0.25f, 0, -360, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == KnifeEdge);
        // 78 degrees of bank for 0.4 s, coasting at 4 m/s, falling a little, the nose drifting 50 degrees a second
        f.p.velocity[1] = 4, f.p.velocity[2] = -2;
        f.fly(0.2f, 0, 390, 0), f.fly(0.2f, 50, 0, 0), f.fly(0.2f, -50, 0, 0), f.fly(0.2f, 0, -390, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == KnifeEdge);
        f.fly(0.2f, 0, 300, 0), f.fly(1, 0, 0, 0), f.fly(0.2f, 0, -300, 0), f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());  // 60 degrees is a banked turn
    }
    {
        Flight f;  // a gap: opposite sides, seen at once or one after the other, once in 2 s
        const auto see = [&](float s, std::vector<std::array<float, 3>> sides) { f.about.sides = std::move(sides), f.fly(s, 0, 0, 0), f.about.sides.clear(); };
        const std::array<float, 3> left = {-1, 0, 0}, right = {1, 0, 0}, up = {0, 0, 1};
        f.fly(1, 0, 0, 0);
        see(0.2f, {left, right}), assert(f.t.landed.empty());  // still in it
        f.fly(0.2f, 0, 0, 0), assert(f.one() == Gap);
        see(0.2f, {left, right}), f.fly(0.2f, 0, 0, 0);
        assert(f.t.landed.empty());  // the next beam of the same bridge
        f.fly(2, 0, 0, 0);
        see(0.01f, {left}), f.fly(0.25f, 0, 0, 0), see(0.01f, {right}), f.fly(0.1f, 0, 0, 0);
        assert(f.one() == Gap);  // two trunks, each for one frame
        f.fly(2.5f, 0, 0, 0);
        see(0.01f, {left}), f.fly(0.45f, 0, 0, 0), see(0.01f, {right}), f.fly(0.5f, 0, 0, 0);
        assert(f.t.landed.empty());  // too far apart
        see(0.5f, {left, up}), f.fly(0.5f, 0, 0, 0);
        assert(f.t.landed.empty());  // along a wall, under its roof
        see(0.1f, {left, right}), f.p.hit = true, f.fly(0.05f, 0, 0, 0), f.p.hit = false, f.fly(0.5f, 0, 0, 0);
        assert(f.t.landed.empty());  // into it
    }
    {
        Flight f;  // a slide: throttle down, along the ground at 6 m/s
        f.p.velocity[1] = 6, f.fly(0.5f, 0, 0, 0);
        f.t.combo.land(Roll, -1, 5);
        f.p.throttle = -1, f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());  // a throttle chop in free air
        f.p.altitude = f.p.surface = 0.05f, f.p.on_ground = true, f.fly(0.3f, 0, 0, 0);
        assert(f.t.landed.empty() && f.t.combo.phase == Phase::Live);  // not yet, and the combo is not banked yet
        f.fly(0.2f, 0, 0, 0);
        assert(f.one() == Slide && f.t.combo.multiplier() == 2);
        f.p.velocity[1] = 3, f.fly(0.5f, 0, 0, 0);
        assert(f.t.landed.empty() && f.t.combo.phase == Phase::Live);  // once, slowing down
        f.p.velocity[1] = 0, f.fly(0.2f, 0, 0, 0);
        assert(f.t.combo.phase == Phase::Bank && f.t.combo.result == 700);  // (100 + 250) x 2
        f.p.velocity[1] = 8, f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());  // carried off from a rest

        Flight g;  // disarmed, under a truck: nothing close below, its floor above
        g.p.velocity[1] = 8, g.fly(0.5f, 0, 0, 0);
        g.p.armed = false, g.p.surface = 0.4f, g.fly(0.5f, 0, 0, 0);
        assert(g.one() == Slide);

        Flight h;  // a landing: the ground stops it
        h.p.velocity[1] = 6, h.fly(0.5f, 0, 0, 0);
        h.p.throttle = -1, h.p.surface = 0.05f, h.p.on_ground = true;
        for (float v = 6; v > 0; v -= 1) h.p.velocity[1] = v, h.fly(0.06f, 0, 0, 0);
        h.p.velocity[1] = 0, h.fly(0.5f, 0, 0, 0);
        assert(h.t.landed.empty());
        Flight k;  // low with the motors on, then on its side, then after a crash: none of them
        k.p.velocity[1] = 8, k.p.surface = 0.3f, k.p.throttle = -0.5f, k.fly(1, 0, 0, 0);
        k.p.throttle = -1, k.p.rotation[1] = 0.5f, k.p.rotation[3] = 0.866f, k.fly(0.25f, 0, 0, 0);
        assert(k.t.landed.empty());
        k.p.rotation[1] = 0, k.p.rotation[3] = 1, k.p.hit = true, k.fly(0.05f, 0, 0, 0), k.p.hit = false, k.fly(0.8f, 0, 0, 0);
        assert(k.t.landed.empty());
    }
    {
        Flight f;  // low and fast over a lawn: a lawn mower, scored like a skim, no zone of its own
        f.p.velocity[1] = 15, f.fly(0.5f, 0, 0, 0);
        f.p.altitude = 1, f.p.grass = true, f.about.nearest = 1;
        const unsigned pings = f.t.combo.landings;
        f.fly(1.5f, 0, 0, 0);
        assert(f.t.combo.chain.size() == 1 && f.t.combo.chain[0].trick == LawnMower && f.t.landed.empty());
        assert(f.t.combo.landings == pings + 1 && f.t.combo.score() >= 72 && f.t.combo.score() <= 78);
        f.p.grass = false, f.fly(1, 0, 0, 0);  // on to the road
        assert(f.t.combo.chain.size() == 2 && f.t.combo.chain[1].trick == Skim && f.t.combo.multiplier() == 2);
    }
    {
        Flight f;  // rolled over, pulled through, lower
        f.fly(1, 0, 0, 0), f.fly(0.4f, 0, 450, 0);
        f.p.velocity[2] = -8;
        f.fly(0.7f, 257, 0, 0);
        f.p.velocity[2] = 0;
        f.fly(1, 0, 0, 0);
        assert(f.one() == SplitS);
        f.p.velocity[2] = -20, f.fly(1.2f, 0, 0, 0), f.p.velocity[2] = 0, f.fly(1, 0, 0, 0);
        assert(f.one() == PowerDive);
        f.p.hit = true, f.t.combo.land(Roll, -1, 5), f.t.step(0.016f, f.p, {});
        assert(f.t.combo.phase == Phase::Bail);
    }
    {
        Flight f;  // a hard turn: 70 degrees of bank, pulling round
        f.fly(1, 0, 0, 0), f.fly(0.2f, 0, 350, 0), f.fly(4, 85, 0, -31), f.fly(0.2f, 0, -350, 0), f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());
        Flight g;  // a Split-S off a roof: the ground below drops away
        g.fly(1, 0, 0, 0), g.p.altitude = 4, g.fly(0.4f, 0, 450, 0);
        g.p.velocity[2] = -8, g.fly(0.2f, 257, 0, 0), g.p.altitude = 40, g.fly(0.5f, 257, 0, 0), g.p.velocity[2] = 0, g.fly(1, 0, 0, 0);
        assert(g.one() == SplitS);
    }
    {
        Flight f;  // past a car 1.5 m off, 12 m/s faster than it: a near miss on the way out, once in 2 s for each car
        f.p.velocity[1] = 15, f.fly(0.5f, 0, 0, 0);
        const auto beside = [&](uint32_t car, float speed, float own, float off) {
            f.about.nearest = f.about.car_near = off, f.about.car = car, f.about.car_speed = speed, f.about.car_own = own;
            f.fly(0.3f, 0, 0, 0);
        };
        beside(0x20000007, 12, 10, 1.5f);
        assert(f.t.landed.empty());  // still beside it
        f.about = {}, f.fly(0.2f, 0, 0, 0);
        assert(f.one() == NearMiss);
        beside(0x20000007, 12, 10, 1.5f), f.about = {}, f.fly(0.2f, 0, 0, 0);
        assert(f.t.landed.empty());  // the same car again at once
        beside(0x20000009, 12, 10, 1.5f), f.about = {}, f.fly(0.2f, 0, 0, 0);
        assert(f.one() == NearMiss);  // another one
        f.fly(2.5f, 0, 0, 0);
        f.about.nearest = 1.2f, f.fly(0.5f, 0, 0, 0), f.about = {}, f.fly(0.3f, 0, 0, 0);
        assert(f.t.landed.empty());  // a fast pass beside a wall
        beside(0x2000000B, 5, 10, 1.5f), f.about = {}, f.fly(0.2f, 0, 0, 0);
        assert(f.t.landed.empty());  // a car going nearly as fast
        beside(0x2000000F, 15, 0, 1.5f), f.about = {}, f.fly(0.2f, 0, 0, 0);
        assert(f.t.landed.empty());  // a parked car 1.5 m off
        beside(0x2000000F, 15, 0, 1.1f), f.about = {}, f.fly(0.2f, 0, 0, 0);
        assert(f.one() == NearMiss);  // and close by
        beside(0x2000000D, 12, 10, 1), f.p.hit = true, f.fly(0.05f, 0, 0, 0);
        f.p.hit = false, f.about = {}, f.fly(0.3f, 0, 0, 0);
        assert(f.t.landed.empty());  // into it
    }
    {
        Flight f;  // a slow Split-S: a slow roll over, a long inverted glide, pulled through, most of the drop in the pull-out
        f.fly(1, 0, 0, 0), f.fly(0.9f, 0, 200, 0);
        f.p.velocity[2] = -0.5f, f.fly(1.2f, 0, 0, 0);
        f.p.velocity[2] = -1, f.fly(0.9f, 200, 0, 0);
        f.p.velocity[2] = -2, f.fly(0.4f, 0, 0, 0);
        f.p.velocity[2] = -6, f.fly(0.5f, 0, 0, 0);
        f.p.velocity[2] = 0, f.fly(1, 0, 0, 0);
        assert(f.one() == SplitS);
        Flight g;  // rolled over and flown upside down for long, then turned back the same way: no drop, no Split-S
        g.fly(1, 0, 0, 0), g.fly(0.9f, 0, 200, 0), g.fly(2, 0, 0, 0), g.fly(0.9f, 0, -200, 0), g.fly(1, 0, 0, 0);
        assert(g.t.landed.empty());
    }
    {
        Flight f;  // a wide power loop over four seconds: slow at the bottom, where a short sum forgets
        f.fly(1, 0, 0, 0);
        f.p.velocity[2] = 3, f.fly(1.5f, 40, 0, 0);
        f.p.velocity[2] = 6, f.fly(0.8f, 150, 0, 0);
        f.p.velocity[2] = -6, f.fly(0.8f, 150, 0, 0);
        f.p.velocity[2] = -3, f.fly(1, 40, 0, 0);
        f.p.velocity[2] = 0, f.fly(1, 0, 0, 0);
        assert(f.one() == PowerLoop);
        Flight g;  // a long climb and a dive, nose up then down, no turn over the top
        g.fly(1, 0, 0, 0);
        g.p.velocity[1] = 2, g.p.velocity[2] = 10, g.fly(1, 90, 0, 0), g.fly(1.5f, 0, 0, 0);
        g.p.velocity[2] = -12, g.fly(2, -90, 0, 0), g.fly(1, 0, 0, 0);
        g.p.velocity[1] = 8, g.p.velocity[2] = -3, g.fly(1, 90, 0, 0), g.p.velocity[2] = 0, g.fly(1, 0, 0, 0);
        assert(g.t.landed.empty());
        Flight h;  // straight up and down, level all the way
        h.fly(1, 0, 0, 0), h.p.velocity[2] = 10, h.fly(2, 0, 0, 0), h.p.velocity[2] = -10, h.fly(2, 0, 0, 0), h.p.velocity[2] = 0, h.fly(1, 0, 0, 0);
        assert(h.t.landed.empty());
    }
    {
        Flight f;  // a Rubik's cube: half turns on roll and pitch, one after the other, hardly moving
        f.p.velocity[1] = 1, f.fly(1, 0, 0, 0);
        f.fly(0.3f, 0, 600, 0), f.fly(0.3f, 600, 0, 0), f.fly(0.3f, 0, -600, 0), f.fly(0.3f, -600, 0, 0), f.fly(0.5f, 0, 0, 0);
        assert(f.one() == RubiksCube);
        f.fly(0.3f, 0, 600, 0), f.fly(0.3f, 600, 0, 0), f.fly(0.5f, 0, 0, 0);
        assert(f.t.landed.empty());  // two turns are not one
        Flight m;  // the same at 12 m/s, flying on the way it went
        m.p.velocity[1] = 12, m.fly(1, 0, 0, 0);
        m.fly(0.3f, 0, 600, 0), m.fly(0.3f, 600, 0, 0), m.fly(0.3f, 0, -600, 0), m.fly(0.3f, -600, 0, 0), m.fly(0.5f, 0, 0, 0);
        assert(m.one() == RubiksCube);
        Flight y;  // turns with a lot of yaw between them: a spin, no cube
        y.p.velocity[1] = 1, y.fly(1, 0, 0, 0);
        y.fly(0.3f, 0, 600, 0), y.fly(0.3f, 600, 0, 0), y.fly(0.3f, 0, 0, 400), y.fly(0.3f, 0, -600, 0), y.fly(0.3f, -600, 0, 0), y.fly(0.5f, 0, 0, 0);
        for (const Landed &l : y.t.landed) assert(l.trick != RubiksCube);
        Flight g;  // racing S-turns: rolls left and right, pulling round, fast
        g.p.velocity[1] = 15, g.fly(1, 0, 0, 0), g.fly(0.175f, 0, 400, 0);
        for (int i = 0; i < 3; ++i) g.fly(0.6f, 85, 0, 0), g.fly(0.35f, 0, -400, 0), g.fly(0.6f, 85, 0, 0), g.fly(0.35f, 0, 400, 0);
        g.fly(0.175f, 0, -400, 0), g.fly(1, 0, 0, 0);
        assert(g.t.landed.empty());
        Flight h;  // the same with snappy pulls: roll and pitch turn by turn, but each pull turns the way it flies
        const auto way = [&](float deg) { h.p.velocity[0] = 15 * std::sin(deg / 57.29578f), h.p.velocity[1] = 15 * std::cos(deg / 57.29578f); };
        h.p.velocity[1] = 15, h.fly(1, 0, 0, 0), h.fly(0.175f, 0, 400, 0);
        for (int i = 0; i < 3; ++i)
            way(40), h.fly(0.45f, 200, 0, 0), h.fly(0.35f, 0, -400, 0), way(-40), h.fly(0.45f, 200, 0, 0), h.fly(0.35f, 0, 400, 0);
        h.fly(0.175f, 0, -400, 0), h.fly(1, 0, 0, 0);
        for (const Landed &l : h.t.landed) assert(l.trick != RubiksCube);
    }
    {
        Flight f;  // five rolls in a row: one turn, longer than a Rubik's cube may take. This once froze the game
        f.fly(1, 0, 0, 0), f.fly(3.7f, 0, 600, 0), f.fly(1, 0, 0, 0);
        assert(!f.t.landed.empty());
        for (const Landed &l : f.t.landed) assert(l.trick == Roll || l.trick == SnapRoll);
        // two hours of wild flying: whatever the sticks do, the detector comes back
        unsigned seed = 1;
        const auto pick = [&](int n) { return int((seed = seed * 1664525 + 1013904223) >> 8) % n; };
        static const float rates[] = {0, 0, 0, 90, 200, 400, 600, 900, 1200};
        Flight w;
        for (float flown = 0; flown < 7200;) {
            const auto rate = [&] { return rates[pick(9)] * (pick(2) ? 1 : -1); };
            const float s = pick(4) ? 0.05f + pick(80) / 100.0f : 1 + pick(60) / 10.0f, pitch = pick(2) ? rate() : 0, roll = pick(2) ? rate() : 0;
            for (float &v : w.p.velocity) v = float(pick(61) - 30);
            w.p.altitude = float(pick(40)), w.p.position[2] = w.p.altitude, w.p.armed = pick(50) != 0, w.p.hit = pick(40) == 0, w.p.crashed = pick(80) == 0;
            w.fly(s, pitch, roll, pick(3) ? 0 : rate()), flown += s, w.t.landed.clear();
        }
    }
    assert(std::string(name(NearMiss)) == "Near Miss" && base_points(NearMiss) == 300 && base_points(RubiksCube) == 500);
    assert(Slide == 16 && std::string(name(Slide)) == "Slide" && base_points(Slide) == 250);
    c.land(Roll, -1, 5), wait(c, 3.2f);
    assert(c.chain.empty() && c.last.size() == 1 && c.last[0].born >= 0 && c.phase == Phase::Bank);  // kept for its animation
    const float at[3] = {}, v[3] = {0, 10, 0};
    assert(around({{1, 0, 0}, {-1.2f, 0, 0}}, at, v).sides.size() == 2 && around({{3, 0, 0}, {-1, 0, 0}}, at, v).sides.size() == 1);
    // the beach: sand at the left, a dune at the right (normals up), and a trunk
    const Around beach = around({{-0.7f, 0, -0.7f, 0.1f, 0, 0.99f}, {1, 0, 0, -0.5f, 0, 0.86f}, {1.2f, 0, 0, -1, 0, 0.05f}}, at, v);
    assert(beach.sides.size() == 1 && beach.nearest < 1);
    assert(counts_as(SnapRoll, Roll) && !counts_as(Roll, SnapRoll) && !counts_as(Roll, SplitS));
    std::puts("tricks ok");
}
