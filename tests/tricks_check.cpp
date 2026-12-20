// Flies tricks through the detector (src/trick_rules.h) and counts the combo.
#undef NDEBUG
#include "flight.h"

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
    float thrust = -1;  // below 0: the velocity stays as it is
    Flight() {
        p.armed = true, p.rotation[3] = 1, p.altitude = 50, p.position[2] = 50, p.velocity[1] = 8;
    }
    void fly(float seconds, float pitch, float roll, float yaw) {  // degrees a second
        constexpr float dt = 1 / 60.0f;
        for (float s = 0; s < seconds; s += dt) {
            if (thrust >= 0) {  // m/s2 along its up, against its weight
                float up[3];
                axis(p.rotation, 2, up);
                for (int i = 0; i < 3; ++i) p.velocity[i] += (up[i] * thrust - (i == 2 ? 9.81f : 0)) * dt;
            }
            turn(p, pitch, roll, yaw, dt);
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
    {  // Immelmann: pulled over, then rolled upright, higher; quick, slow, and with the roll to the other side
        const auto immel = [](float pull, float hold, float roll, float climb, float way) {
            Flight f;
            f.fly(1, 0, 0, 0);
            f.p.velocity[2] = climb / pull, f.fly(pull, 180 / pull, 0, 0);
            f.p.velocity[1] = -8, f.p.velocity[2] = 0, f.fly(hold, 0, 0, 0), f.fly(roll, 0, way * 180 / roll, 0), f.fly(1, 0, 0, 0);
            return f.t.landed;
        };
        for (const float way : {1.0f, -1.0f}) {
            for (const auto &l : {immel(0.6f, 0.05f, 0.35f, 6, way), immel(1.6f, 0.4f, 1, 12, way), immel(0.9f, 0.1f, 0.5f, 8, way)}) assert(l.size() == 1 && l[0].trick == Immelmann);
            assert(immel(0.6f, 0.05f, 0.35f, 1, way).empty());  // hardly higher
        }
        Flight s;  // a Split-S is none, and a loop with a whole roll at its top neither
        s.fly(1, 0, 0, 0), s.fly(0.4f, 0, 450, 0), s.p.velocity[2] = -8, s.fly(0.8f, 225, 0, 0), s.p.velocity[2] = 0, s.fly(1, 0, 0, 0);
        assert(s.one() == SplitS);
        Flight r;
        r.fly(1, 0, 0, 0), r.p.velocity[2] = 8, r.fly(0.8f, 225, 0, 0), r.fly(0.6f, 0, 600, 0), r.p.velocity[2] = -8, r.fly(0.8f, 225, 0, 0), r.p.velocity[2] = 0, r.fly(1, 0, 0, 0);
        for (const Landed &l : r.t.landed) assert(l.trick != Immelmann && l.trick != SplitS);
    }
    {  // Grind: a slide on a rail or on an edge
        const auto slide = [](const std::vector<std::pair<float, bool>> &parts, float lean = 0) {  // seconds, on an edge
            Flight f;
            f.p.velocity[1] = 8, f.fly(1, 0, 0, 0);
            if (lean) f.fly(0.2f, 0, lean / 0.2f, 0);
            f.p.throttle = -1, f.p.on_ground = true, f.p.altitude = 0, f.p.surface = 0.05f;
            for (const auto &s : parts) f.p.edge = s.second, f.fly(s.first, 0, 0, 0);
            f.p.on_ground = false, f.p.surface = -1, f.p.edge = false, f.p.throttle = 0, f.p.altitude = 3, f.fly(1, 0, 0, 0);
            std::vector<int> kinds;
            for (const Landed &l : f.t.landed) kinds.push_back(l.trick);
            return kinds;
        };
        using Kinds = std::vector<int>;
        assert(slide({{1, false}}) == Kinds{Slide} && slide({{1, true}}) == Kinds{Grind} && slide({{0.3f, true}}).empty());
        assert((slide({{0.6f, false}, {0.6f, true}}) == Kinds{Slide, Grind}));
        assert(slide({{0.5f, false}, {0.1f, true}, {0.4f, false}}) == Kinds{Slide});  // over a gap
        assert(slide({{0.5f, false}, {0.1f, true}, {0.2f, false}, {0.1f, true}, {0.2f, false}, {0.1f, true}, {0.2f, false}}) == Kinds{Slide});  // and over more
        assert((slide({{0.5f, true}, {0.3f, false}, {0.5f, true}}) == Kinds{Grind}));  // one for each slide
        assert(slide({{1, true}}, 45) == Kinds{Grind} && slide({{1, false}}, 45).empty());  // it hangs over the edge
    }
    {  // Backwards Dive: it falls tail first with the nose up, and is caught
        Flight f;
        f.p.position[2] = f.p.altitude = 90, f.fly(1, 0, 0, 0);
        f.fly(0.3f, 230, 0, 0);
        f.p.velocity[1] = -2, f.p.velocity[2] = -11, f.fly(1.2f, 0, 0, 0), f.p.velocity[2] = -18, f.fly(1, 0, 0, 0);
        f.fly(0.3f, -200, 0, 0), f.p.velocity[2] = -2, f.fly(1, 0, 0, 0);
        assert(f.one() == BackwardsDive);
        Flight g;  // flat: it only falls
        g.p.position[2] = g.p.altitude = 90, g.fly(1, 0, 0, 0), g.p.velocity[1] = 0, g.p.velocity[2] = -11, g.fly(1.5f, 0, 0, 0), g.p.velocity[2] = 0, g.fly(1, 0, 0, 0);
        assert(g.t.landed.empty());
    }
    {  // Trippy Spin: round a place on its back, the nose on it. An Inverted Yaw Spin stays one.
        const auto circle = [](float radius, float rate, float turned, float over) {
            Flight f;
            f.fly(1, 0, 0, 0), f.fly(0.3f, 0, over / 0.3f, 0);
            float at = -90;  // where it is on the circle; the nose looks north at the middle
            const float w = rate / 57.29578f;
            for (float s = 0; s < turned / rate; s += 1 / 60.0f, at += rate / 60) {
                const float a = at / 57.29578f;
                f.p.velocity[0] = -std::sin(a) * radius * w, f.p.velocity[1] = std::cos(a) * radius * w;
                // the nose turns with it about the world's vertical: in the drone's own axes
                const float tilt = over / 57.29578f;
                f.fly(1 / 60.0f, -rate * std::sin(tilt), 0, rate * std::cos(tilt));
            }
            f.p.velocity[0] = 0, f.fly(0.3f, 0, -over / 0.3f, 0), f.fly(1, 0, 0, 0);
            std::vector<int> kinds;
            for (const Landed &l : f.t.landed) kinds.push_back(l.trick);
            return kinds;
        };
        for (const float over : {150.0f, 180.0f, 120.0f}) {
            const std::vector<int> got = circle(6, 150, 360, over);
            assert(std::count(got.begin(), got.end(), TrippySpin) == 1 && !std::count(got.begin(), got.end(), InvertedYaw) && !std::count(got.begin(), got.end(), Orbit));
        }
        const std::vector<int> upright = circle(6, 150, 360, 30);
        assert(std::count(upright.begin(), upright.end(), Orbit) == 1 && !std::count(upright.begin(), upright.end(), TrippySpin));
        Flight y;
        y.fly(1, 0, 0, 0), y.fly(0.4f, 0, 450, 0), y.fly(0.9f, 0, 0, 400), y.fly(0.4f, 0, 450, 0), y.fly(1, 0, 0, 0);
        for (const Landed &l : y.t.landed) assert(l.trick != TrippySpin);
        assert(std::any_of(y.t.landed.begin(), y.t.landed.end(), [](const Landed &l) { return l.trick == InvertedYaw; }));
    }
    {  // Vanny Roll: half a yaw turn, a roll while it flies backwards, the same half turn again
        const auto vanny = [](float first, float roll, float second, float wait) {
            Flight f;
            f.p.velocity[1] = 12, f.fly(1, 0, 0, 0);
            f.fly(0.4f, 0, 0, first / 0.4f), f.fly(wait, 0, 0, 0), f.fly(0.6f, 0, roll / 0.6f, 0), f.fly(wait, 0, 0, 0), f.fly(0.4f, 0, 0, second / 0.4f), f.fly(1, 0, 0, 0);
            return std::count_if(f.t.landed.begin(), f.t.landed.end(), [](const Landed &l) { return l.trick == VannyRoll; });
        };
        assert(vanny(180, 360, 180, 0.15f) == 1 && vanny(-180, 360, -180, 0.3f) == 1 && vanny(170, -360, 200, 0.2f) == 1);
        assert(!vanny(180, 360, -180, 0.15f) && !vanny(180, 0, 180, 0.15f) && !vanny(60, 360, 180, 0.15f) && !vanny(180, 360, 180, 2));
    }
    {  // two in a row are two of the same, and what follows an Immelmann is no Rewind
        const auto kinds = [](Flight &f) {
            std::vector<int> k;
            for (const Landed &l : f.t.landed) k.push_back(l.trick);
            return k;
        };
        for (const float wait : {0.0f, 0.1f}) {
            Flight f;
            f.p.velocity[1] = 12, f.fly(1, 0, 0, 0), f.fly(0.6f, -600, 0, 0), f.fly(wait, 0, 0, 0), f.fly(0.6f, -600, 0, 0), f.fly(1, 0, 0, 0);
            assert((kinds(f) == std::vector<int>{FrontFlip, FrontFlip}));
            Flight b;
            b.p.position[2] = b.p.altitude = 90, b.fly(1, 0, 0, 0), b.p.velocity[2] = 8, b.thrust = 16, b.p.throttle = 0;
            b.fly(0.8f, 0, 450, 0), b.fly(wait, 0, 0, 0), b.fly(0.8f, 0, 450, 0), b.thrust = -1, b.p.velocity[2] = 0, b.fly(1, 0, 0, 0);
            assert((kinds(b) == std::vector<int>{BarrelRoll, BarrelRoll}));
        }
        Flight i;
        i.fly(1, 0, 0, 0), i.p.velocity[2] = 10, i.fly(0.6f, 300, 0, 0), i.p.velocity[2] = 0, i.fly(0.4f, 0, 450, 0), i.fly(0.1f, 0, 0, 0), i.fly(0.8f, 0, -450, 0), i.fly(1, 0, 0, 0);
        assert(!i.t.landed.empty() && i.t.landed[0].trick == Immelmann);
        for (const Landed &l : i.t.landed) assert(l.trick != Rewind);
    }
    {  // fast, the nose 65 degrees down: each roll counts, and nothing of it stays for what comes later
        Flight f;
        f.p.rotation[0] = -std::sin(32.5f / 57.29578f), f.p.rotation[3] = std::cos(32.5f / 57.29578f), f.p.velocity[1] = 27, f.fly(1, 0, 0, 0);
        for (int i = 0; i < 3; ++i) {
            f.fly(0.64f, 0, -565, 0), f.fly(1, 0, 0, 0);
            assert(f.one() == Roll);
        }
        f.p.velocity[2] = 5, f.fly(0.8f, 120, 0, 0), f.fly(0.5f, 0, 0, 0), f.fly(0.4f, 0, 200, 0), f.fly(0.4f, 0, -200, 0), f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());
    }
    // An uptilted camera: the drone leans as far forward, and rolls and spins about the camera's axes
    for (const float tilt : {20.0f, 35.0f, 50.0f, 65.0f}) {
        const float c = std::cos(tilt / 57.29578f), s = std::sin(tilt / 57.29578f);
        const auto leaned = [&] {
            Flight f;
            f.p.uptilt = tilt, f.p.rotation[0] = -std::sin(tilt / 2 / 57.29578f), f.p.rotation[3] = std::cos(tilt / 2 / 57.29578f), f.p.velocity[1] = 14;
            f.fly(1, 0, 0, 0);
            return f;
        };
        const auto roll = [&](Flight &f, float degrees, float rate) { f.fly(std::fabs(degrees) / rate, 0, std::copysign(rate * c, degrees), std::copysign(rate * s, degrees)); };
        const auto spin = [&](Flight &f, float degrees, float rate) { f.fly(std::fabs(degrees) / rate, 0, -std::copysign(rate * s, degrees), std::copysign(rate * c, degrees)); };
        for (const float way : {1.0f, -1.0f}) {
            Flight f = leaned();
            roll(f, 360 * way, 500), f.fly(1, 0, 0, 0);
            assert(f.one() == Roll);
            spin(f, 360 * way, 400), f.fly(1, 0, 0, 0);
            assert(f.one() == YawSpin);
            f.fly(0.72f, 0, 500 * way, 0), f.fly(1, 0, 0, 0);  // and without the mix, as before
            assert(f.one() == Roll);
            Flight v = leaned();
            spin(v, 180 * way, 450), v.fly(0.15f, 0, 0, 0), roll(v, 360, 600), v.fly(0.15f, 0, 0, 0), spin(v, 180 * way, 450), v.fly(1, 0, 0, 0);
            assert(std::count_if(v.t.landed.begin(), v.t.landed.end(), [](const Landed &l) { return l.trick == VannyRoll; }) == 1);
        }
        Flight r = leaned();
        roll(r, 180, 700), r.fly(0.05f, 0, 0, 0), roll(r, -180, 700), r.fly(1, 0, 0, 0);
        assert(r.one() == Rewind);
    }
    {  // taps: the belly on a wall or a ceiling, and off again
        const float wall[3] = {0, -1, 0}, ceiling[3] = {0, 0, -1}, ground[3] = {0, 0, 1}, upright[3] = {0, 0, 1}, over[3] = {0, 0, -1}, side[3] = {0, -0.9f, 0.43f};
        assert(tap_of(wall, 2, side) == WallTap && tap_of(ceiling, 2, over) == CeilingTap);
        assert(tap_of(ground, 2, upright) == None && tap_of(wall, 2, upright) == None && tap_of(ceiling, 2, upright) == None && tap_of(wall, 6, side) == None);
        const auto touch = [](int kind, float after, bool crash, bool land) {
            Flight f;
            f.fly(1, 0, 0, 0), f.p.tap = kind, f.fly(0.04f, 0, 0, 0), f.p.tap = None, f.fly(after, 0, 0, 0);
            if (crash) f.p.hit = true, f.fly(0.02f, 0, 0, 0), f.p.hit = false;
            if (land) f.p.on_ground = true, f.fly(0.3f, 0, 0, 0), f.p.on_ground = false;
            f.fly(1, 0, 0, 0);
            return f.t.landed.empty() ? int(None) : f.one();
        };
        assert(touch(WallTap, 1, false, false) == WallTap && touch(CeilingTap, 0.1f, false, false) == CeilingTap);
        assert(touch(WallTap, 0.2f, true, false) == None && touch(CeilingTap, 0.2f, false, true) == None);  // it fell off it
        Flight twice;
        twice.fly(1, 0, 0, 0);
        for (int i = 0; i < 3; ++i) twice.p.tap = WallTap, twice.fly(0.04f, 0, 0, 0), twice.p.tap = None, twice.fly(0.2f, 0, 0, 0);
        twice.fly(1, 0, 0, 0);
        assert(twice.one() == WallTap);  // it bounced along
        for (int t = 1; t < TrickCount; ++t) assert(level(t) >= 0 && level(t) <= 2 && base_points(t) >= 0 && name(t)[0]);
        assert(level(Roll) == 0 && level(SplitS) == 1 && level(Perch) == 2 && level(YawSpin) == 0 && level(PowerLoop) == 1 && level(Rewind) == 1 && level(MattyFlip) == 2 && level(CeilingTap) == 2 && level(WallTap) == 1);
    }
    {  // Perch: set down on something narrow and held, armed or not
        struct Part { float seconds, speed; bool ground, perch, armed; };
        const auto land = [](const std::vector<Part> &parts, float air = 2) {
            Flight f;
            f.fly(air, 0, 0, 0);
            for (const Part &s : parts) f.p.on_ground = s.ground, f.p.perch = s.perch, f.p.armed = s.armed, f.p.velocity[1] = s.speed, f.p.altitude = s.ground ? 0 : 1, f.fly(s.seconds, 0, 0, 0);
            std::vector<int> kinds;
            for (const Landed &l : f.t.landed) kinds.push_back(l.trick);
            return kinds;
        };
        using Kinds = std::vector<int>;
        assert(land({{0.1f, 1.5f, true, true, true}, {0.5f, 0, true, true, true}}) == Kinds{Perch});
        assert(land({{0.1f, 1.5f, true, true, true}, {3, 0, true, true, false}}) == Kinds{Perch});         // disarmed on it, once
        assert(land({{0.3f, 1, false, false, false}, {0.6f, 0, true, true, false}}) == Kinds{Perch});       // disarmed just over it
        assert(land({{0.3f, 0, true, true, true}, {1, 5, false, false, true}}).empty());                    // too short
        assert(land({{2, 0, true, false, true}}).empty());                                                  // an ordinary landing
        assert(land({{0.1f, 1, true, true, true}, {0.3f, 1, false, true, true}, {1, 0, true, true, true}}).empty());     // it bounced
        assert(land({{0.1f, 1, true, true, true}, {0.05f, 1, false, true, true}, {1, 0, true, true, true}}) == Kinds{Perch});  // hardly off it
        assert(land({{1, 0, true, true, true}}, 0.5f).empty());                                             // it only hopped
        assert((land({{1, 0, true, true, true}, {2, 5, false, false, true}, {1, 0, true, true, true}}) == Kinds{Perch, Perch}));
        Flight f;  // the combo goes on from a perch, and is banked on the ground
        f.fly(2, 0, 0, 0), f.fly(0.75f, 0, 490, 0), f.fly(0.3f, 0, 0, 0);
        f.p.on_ground = f.p.perch = true, f.p.velocity[1] = 0, f.fly(0.6f, 0, 0, 0);
        assert(f.t.combo.phase == Phase::Live && f.t.combo.chain.size() == 2);
        f.p.on_ground = f.p.perch = false, f.p.velocity[1] = 8, f.fly(0.5f, 0, 0, 0), f.fly(0.75f, 490, 0, 0), f.fly(0.1f, 0, 0, 0);
        assert(f.t.combo.chain.size() == 3);
        f.p.on_ground = true, f.fly(0.1f, 0, 0, 0);
        assert(f.t.combo.phase == Phase::Bank);
    }
    {  // a Blind Loop that comes straight down at its end, and is caught late
        Flight f;
        f.p.position[2] = f.p.altitude = 80, f.p.velocity[1] = -14, f.fly(1, 0, 0, 0);
        f.p.velocity[2] = 9, f.fly(0.8f, -225, 0, 0), f.p.velocity[1] = -3, f.p.velocity[2] = -9, f.fly(0.75f, -225, 0, 0), f.p.velocity[1] = -12, f.p.velocity[2] = 0, f.fly(1, 0, 0, 0);
        assert(f.one() == BlindLoop);
    }
    {  // Pushed over something and back under it: a Matty Flip. Flown backwards from the start: a Blind Loop
        const auto push = [](float from, float to, float rate, float climb) {
            Flight f;
            f.p.position[2] = f.p.altitude = 80, f.p.velocity[1] = from, f.fly(1, 0, 0, 0);
            const float half = 180 / rate;
            f.p.velocity[2] = climb / half, f.fly(half, -rate, 0, 0), f.p.velocity[1] = to, f.p.velocity[2] = -climb / half, f.fly(half, -rate, 0, 0), f.p.velocity[2] = 0, f.fly(1, 0, 0, 0);
            return f.one();
        };
        for (const float rate : {130.0f, 300.0f}) assert(push(8, -8, rate, 6) == MattyFlip && push(-8, -8, rate, 6) == BlindLoop && push(8, 8, rate, 6) == PowerLoop);
        assert(push(8, 8, 480, 1) == FrontFlip && push(-8, -8, 480, 1) == FrontFlip);
    }
    {  // a Rubik's cube of three: half a flip, a whole roll, half a flip; and the other way round
        const auto last = [](const std::vector<std::array<float, 2>> &turns) {
            Flight f;
            f.p.velocity[1] = 2, f.fly(1, 0, 0, 0);
            for (const auto &t : turns) f.fly(std::max(std::fabs(t[0]), std::fabs(t[1])) / 700, t[0] ? std::copysign(700.0f, t[0]) : 0, t[1] ? std::copysign(700.0f, t[1]) : 0, 0);
            f.fly(1, 0, 0, 0);
            std::vector<int> kinds;
            for (const Landed &l : f.t.landed) kinds.push_back(l.trick);
            return kinds;
        };
        for (const auto &turns : std::vector<std::vector<std::array<float, 2>>>{{{-180, 0}, {0, 360}, {-180, 0}}, {{180, 0}, {0, -360}, {180, 0}}, {{0, 180}, {360, 0}, {0, 180}}, {{-195, 0}, {0, 350}, {-170, 0}}}) {
            const std::vector<int> got = last(turns);
            assert(got.size() == 2 && got[1] == RubiksCube);  // the whole turn in the middle counts by itself
        }
        const std::vector<int> two = last({{-180, 0}, {0, 360}});
        assert(!std::count(two.begin(), two.end(), RubiksCube));
    }
    {  // Barrel Roll: the throttle stays on all the way round
        const auto rolls = [](float seconds, float way, const std::vector<std::pair<float, float>> &power) {  // thrust and stick, in equal parts of the roll
            Flight f;
            f.p.position[2] = f.p.altitude = 80;
            f.fly(1, 0, 0, 0);
            f.p.velocity[2] = 6;
            for (const auto &part : power) f.thrust = part.first, f.p.throttle = part.second, f.fly(seconds / float(power.size()), 0, way * 360 / seconds, 0);
            f.thrust = 9.81f, f.p.throttle = -0.4f, f.fly(1, 0, 0, 0);
            return f.one();
        };
        for (const float way : {1.0f, -1.0f}) {
            assert(rolls(0.9f, way, {{15, 0}}) == BarrelRoll && rolls(2, way, {{10, -0.4f}}) == BarrelRoll && rolls(0.4f, way, {{35, 0.5f}}) == BarrelRoll);
            assert(rolls(0.9f, way, {{0, -1}}) == Roll && rolls(0.4f, way, {{0, -1}}) == SnapRoll);
            assert(rolls(0.8f, way, {{25, 0.2f}, {0, -1}, {0, -1}, {25, 0.2f}}) == Roll);   // cut while it is upside down
            assert(rolls(0.8f, way, {{25, 0.2f}, {0, -1}, {0, -1}, {0, -1}}) == Roll);      // a push at the start only
            assert(rolls(0.8f, way, {{25, 0.2f}, {2, -0.5f}, {2, -0.5f}, {2, -0.5f}}) == Roll);  // and hardly any after it
            assert(rolls(0.36f, way, {{10, -0.4f}}) == SnapRoll);                           // too quick for a spiral
        }
        assert(counts_as(BarrelRoll, Roll) && !counts_as(Roll, BarrelRoll) && sees(BarrelRoll));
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
        Flight f;  // yaw spins: a full one, two at once, and turns that are none
        f.fly(1, 0, 0, 0), f.fly(0.9f, 0, 0, 400), f.fly(1.5f, 0, 0, 0);
        assert(f.one() == YawSpin);
        f.fly(1.75f, 0, 0, -400), f.fly(1.5f, 0, 0, 0);
        assert(f.t.landed.size() == 2 && f.t.landed[1].trick == YawSpin), f.t.landed.clear();
        f.fly(0.5f, 0, 0, 400), f.fly(0.5f, 0, 0, -400), f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());  // there and back
        f.fly(4, 0, 0, 120), f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());  // a wide circle
        f.fly(0.4f, 0, 450, 0), f.fly(0.8f, 0, 0, 400), f.fly(0.4f, 0, 450, 0), f.fly(1, 0, 0, 0);
        for (const Landed &l : f.t.landed) assert(l.trick != YawSpin);  // upside down it is the other one
        assert(!f.t.landed.empty() && f.t.landed[0].trick == InvertedYaw);
    }
    {
        Flight f;  // a rewind: half a roll, and back the same way; on pitch too
        f.fly(1, 0, 0, 0), f.fly(0.3f, 0, 600, 0), f.fly(0.2f, 0, 0, 0), f.fly(0.3f, 0, -600, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == Rewind);
        f.fly(0.3f, 600, 0, 0), f.fly(0.3f, -600, 0, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == Rewind);
        f.fly(0.3f, 0, 600, 0), f.fly(1.5f, 0, 0, 0), f.fly(0.3f, 0, -600, 0), f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());  // flown upside down between
        f.fly(0.3f, 0, 400, 0), f.fly(0.3f, 0, -400, 0), f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());  // only on its side: a turn
        f.fly(0.75f, 0, 490, 0), f.fly(0.75f, 0, -490, 0), f.fly(1, 0, 0, 0);
        for (const Landed &l : f.t.landed) assert(l.trick == Roll);  // two whole rolls
        assert(f.t.landed.size() == 2);
    }
    {
        Flight f;  // a stall: up fast, throttle down, hanging at the top, falling
        const auto up_and_over = [&](float throttle) {
            f.p.throttle = 0, f.p.velocity[1] = 1, f.p.velocity[2] = 14, f.fly(0.5f, 0, 0, 0);
            f.p.throttle = throttle;
            for (float v = 14; v > -8; v -= 0.49f) f.p.velocity[2] = v, f.fly(0.049f, 0, 0, 0);
            f.p.throttle = 0, f.p.velocity[1] = 8, f.p.velocity[2] = 0, f.fly(1.5f, 0, 0, 0);
        };
        up_and_over(-0.9f);
        assert(f.one() == Stall);
        up_and_over(-0.2f);
        assert(f.t.landed.empty());  // under power
        f.p.velocity[1] = 15, f.fly(0.5f, 0, 0, 0);
        f.p.throttle = -0.8f;
        for (float v = 15; v > 0; v -= 1) f.p.velocity[1] = v, f.fly(0.06f, 0, 0, 0);
        f.p.velocity[1] = 0, f.fly(0.5f, 0, 0, 0), f.p.velocity[2] = -3, f.fly(0.5f, 0, 0, 0);
        assert(f.t.landed.empty());  // braked to a hover, then down to land
    }
    {
        Flight f;  // a dive down a wall, one past a ledge, and one at a slant to the ground
        const auto dive = [&](float beside, float altitude) {
            f.p.altitude = altitude, f.p.velocity[2] = -20;
            f.about.nearest = f.about.wall = 5, f.fly(beside, 0, 0, 0), f.about = {}, f.fly(1.2f - beside, 0, 0, 0);
            f.p.velocity[2] = 0, f.fly(1.5f, 0, 0, 0);
        };
        dive(0.8f, 90), assert(f.one() == BuildingDive);
        dive(0.1f, 90), assert(f.one() == PowerDive);
        f.p.altitude = 35, f.p.velocity[2] = -20, f.fly(1.35f, 0, 0, 0), f.about.nearest = 4, f.fly(0.5f, 0, 0, 0);
        f.about.nearest = -1, f.p.velocity[2] = 0, f.fly(1.5f, 0, 0, 0);
        assert(f.one() == PowerDive);  // the near thing was the ground
        assert(counts_as(BuildingDive, PowerDive) && !counts_as(PowerDive, BuildingDive));
    }
    {
        Flight f;  // a juicy flick: a quick snap over and back at once
        f.fly(1, 0, 0, 0), f.fly(0.2f, 0, 550, 0), f.fly(0.2f, 0, -550, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == JuicyFlick);
        f.fly(0.18f, -600, 0, 0), f.fly(0.18f, 600, 0, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == JuicyFlick);
        f.fly(0.2f, 0, 500, 0), f.fly(0.4f, 80, 0, 0), f.fly(0.2f, 0, -500, 0), f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());  // a snappy turn
        f.fly(0.05f, 0, 600, 0), f.fly(0.05f, 0, -600, 0), f.fly(1, 0, 0, 0);
        assert(f.t.landed.empty());  // a twitch of the stick
        f.fly(0.12f, 0, 550, 0), f.fly(0.24f, 0, -550, 0), f.fly(0.24f, 0, 550, 0), f.fly(0.12f, 0, -550, 0), f.fly(1, 0, 0, 0);
        assert(f.t.landed.size() <= 1);  // a fast slalom is no row of them
    }
    {
        Flight f;  // a barani: a front flip with half a twist while it is upside down
        f.fly(1, 0, 0, 0), f.fly(0.36f, -500, 0, 0), f.fly(0.36f, 0, 0, 500), f.fly(0.36f, -500, 0, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == Barani);
        f.p.velocity[2] = 5, f.fly(0.3f, -600, 0, 0), f.p.velocity[2] = -5, f.fly(0.35f, -200, 0, 515), f.p.velocity[2] = 0;
        f.fly(0.25f, -600, 0, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == Barani);  // both at once, over something
        f.fly(0.5f, 0, 0, 300), f.fly(1, 0, 0, 0), f.fly(0.75f, -490, 0, 0), f.fly(1, 0, 0, 0);
        assert(f.one() == FrontFlip && counts_as(Barani, FrontFlip));  // turned before it
    }
    {
        Flight f;  // a wall ride: banked, fast, close beside a wall; not over the ground, not level, not for a moment
        const auto ride = [&](float bank, float wall, float seconds) {
            f.fly(0.2f, 0, bank * 5, 0), f.about.nearest = 1.5f, f.about.wall = wall, f.fly(seconds, 0, 0, 0);
            f.about = {}, f.fly(0.2f, 0, -bank * 5, 0), f.fly(2, 0, 0, 0);
        };
        f.p.velocity[1] = 12, f.fly(1, 0, 0, 0);
        ride(60, 1.5f, 0.8f), assert(f.one() == WallRide);
        ride(60, -1, 0.8f), assert(f.t.landed.empty());
        ride(20, 1.5f, 0.8f), assert(f.t.landed.empty());
        ride(60, 1.5f, 0.3f), assert(f.t.landed.empty());
    }
    {
        // an orbit: sideways round a point that stays ahead. `off`: degrees the nose points beside it; `nose`: how fast it turns
        const auto circle = [](float radius, float deg_s, float degrees, float off, float nose) {
            Flight f;
            f.p.velocity[1] = 0, f.fly(0.5f, 0, 0, 0);
            float at = 0;
            for (; at < degrees; at += std::fabs(deg_s) / 60) {
                const float a = (at + 0.5f) * (deg_s > 0 ? 1 : -1) / 57.29578f - off / 57.29578f, v = radius * deg_s / 57.29578f;
                f.p.velocity[0] = v * std::cos(a), f.p.velocity[1] = v * std::sin(a);
                f.fly(0.001f, 0, 0, nose);
            }
            f.p.velocity[0] = f.p.velocity[1] = 0, f.fly(1, 0, 0, 0);
            return f;
        };
        Flight f = circle(8, 60, 375, 0, 60);
        assert(f.t.landed.size() == 1 && f.t.landed[0].trick == Orbit);
        assert(std::fabs(f.t.landed[0].position[0]) < 1.5f && std::fabs(f.t.landed[0].position[1] - 8) < 1.5f);  // its place is the middle
        assert(circle(5, -90, 375, 0, -90).one() == Orbit);  // the other way
        assert(circle(8, 60, 375, 12, 60).one() == Orbit);   // a little beside the middle
        assert(circle(8, 60, 250, 0, 60).t.landed.empty());  // not all the way round
        assert(circle(8, 60, 375, 0, -60).t.landed.empty());  // looking away
        assert(circle(8, 60, 375, 45, 60).t.landed.empty());  // far beside it
        Flight g;  // a racing turn in a circle: the nose goes where the drone flies
        for (float a = 0; a < 400; a += 1) g.p.velocity[0] = -10 * std::sin(a / 57.29578f), g.p.velocity[1] = 10 * std::cos(a / 57.29578f), g.fly(0.001f, 0, 0, 60);
        assert(g.t.landed.empty());
        Flight h;  // a slow turn on the spot, drifting
        h.p.velocity[0] = 2, h.p.velocity[1] = 0, h.fly(6, 0, 0, 65), h.fly(1, 0, 0, 0);
        assert(h.t.landed.empty());
    }
    // the numbers are in the shared format: https://github.com/bwcon/vice-city-fpv/issues/1
    assert(YawSpin == 17 && Rewind == 18 && JuicyFlick == 19 && Barani == 20 && Stall == 21 && WallRide == 22 && BuildingDive == 23 && Orbit == 24 && BarrelRoll == 25 && Immelmann == 26 && Grind == 27 && BackwardsDive == 28 && TrippySpin == 29 && VannyRoll == 30 && BlindLoop == 31 && WallTap == 32 && CeilingTap == 33 && Perch == 34 && TrickCount == 35);
    for (int t = 1; t < TrickCount; ++t) assert(*name(t));
    assert(sees(Roll) && sees(Stall) && sees(KnifeEdge) && !sees(Skim) && !sees(LawnMower) && sees(Orbit) && !sees(40));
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
    const Around walls = around({{2, 0, 0, -1, 0, 0}, {0, 0, -1, 0, 0, 1}}, at, v);
    assert(walls.wall == 2 && walls.nearest == 1);
    const Around beach = around({{-0.7f, 0, -0.7f, 0.1f, 0, 0.99f}, {1, 0, 0, -0.5f, 0, 0.86f}, {1.2f, 0, 0, -1, 0, 0.05f}}, at, v);
    assert(beach.sides.size() == 1 && beach.nearest < 1);
    assert(counts_as(SnapRoll, Roll) && !counts_as(Roll, SnapRoll) && !counts_as(Roll, SplitS));
    std::puts("tricks ok");
}
