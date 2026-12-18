// Freestyle tricks: what the drone just did, and the combo score. Pure functions, also built by tests/tricks_check.cpp.
// The detector and the scoring are from LeonidaFPV's tricks.rs by DeraFPV (GPL-3.0); knife edges, snap rolls and the
// place of each trick are new here.
//
// Each landed trick refills a 3 s timer and, the first time its kind is in the chain, adds 1 to the multiplier (up to
// x10). The same kind again scores 50 %, then 25 %. The same rotation within a second makes a double or a triple. When
// the timer runs out, on a landing or a disarm the combo goes into the score; a crash loses it.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace tricks {

// The numbers are in files and share codes (track.h): new ones go at the end.
enum Trick { None, Roll, FrontFlip, BackFlip, SplitS, InvertedYaw, PowerDive, PowerLoop, MattyFlip, Skim, Gap, KnifeEdge, SnapRoll, LawnMower, NearMiss, RubiksCube, Slide, TrickCount };

inline const char *name(int t) {
    static const char *const names[TrickCount] = {"", "Roll", "Front Flip", "Back Flip", "Split-S", "Inverted Yaw", "Power Dive",
                                                  "Power Loop", "Matty Flip", "Skim", "Gap", "Knife Edge", "Snap Roll", "Lawn Mower", "Near Miss", "Rubik's Cube", "Slide"};
    return t > 0 && t < TrickCount ? names[t] : "";
}
inline float base_points(int t) {
    static const float points[TrickCount] = {0, 100, 100, 100, 250, 250, 250, 500, 500, 0, 400, 200, 150, 0, 300, 500, 250};
    return t > 0 && t < TrickCount ? points[t] : 0;
}
inline bool doubles(int t) { return t == Roll || t == FrontFlip || t == BackFlip || t == SnapRoll; }
inline bool skims(int t) { return t == Skim || t == LawnMower; }  // scored by the second, no place of their own

// A challenge asks for `want`; `did` is as good: a harder form of it, or what the detector cannot tell from it for sure.
inline bool counts_as(int did, int want) {
    if (did == want) return true;
    if (want == Roll) return did == SnapRoll;
    if (want == BackFlip) return did == PowerLoop || did == MattyFlip;  // the same flip, climbing or flying backwards
    if (want == FrontFlip) return did == PowerLoop;
    return want == PowerLoop && did == MattyFlip;
}

constexpr float kWindow = 3, kSkimStart = 0.3f, kSkimDistance = 1.5f, kSkimSpeed = 10, kGapDistance = 1.6f, kGapSpeed = 5;
constexpr float kGapApart = 0.35f, kGapFlat = 0.6f, kGapWait = 2;  // seconds between its two sides; a normal's z: ground, no side
constexpr float kKnifeHold = 0.3f, kKnifeSide = 0.95f, kKnifePitch = 70, kKnifeSpeed = 3;  // kKnifeSide: 72 degrees of bank, so a banked turn is none
constexpr float kMissDistance = 2, kMissSpeed = 8, kMissWait = 2;  // a car this close, this much faster; once in 2 s each
constexpr float kMissParked = 1.2f, kParkedSpeed = 2;              // closer for a car slower than this
// Slide: no thrust, this fast (until kSlideEnd once it counts), a surface this close, level within 35 degrees (a cosine)
constexpr float kSlideHold = 0.4f, kSlideSpeed = 4, kSlideEnd = 2, kSlideNear = 0.5f, kSlideLevel = 0.82f, kSlideThrottle = -0.9f;
constexpr float kLongMove = 5, kSlowSplitS = 4;  // seconds a slow power loop, a slow Split-S may take
// Rubik's cube: its turns within kCubeWindow, at least kCubeRate; less yaw than kCubeYaw degrees; the way it flies within
// 20 degrees (kCubeWay, a cosine) when faster than kCubeSlow
constexpr float kCubeWindow = 2.5f, kCubeRate = 150, kCubeYaw = 60, kCubeWay = 0.94f, kCubeSlow = 3;
constexpr int kMaxMultiplier = 10;

enum class Phase { Idle, Live, Bank, Bail };
struct Entry {
    int trick, count;
    float points, at, born;  // `at`: the last time it grew; `born`: when it first landed (Combo::clock)
};

struct Combo {
    std::vector<Entry> chain;
    float timer = 0, clock = 0, show = 0, flash = 0, score_timer = 0;  // seconds
    int total = 0, best = 0;         // banked in this flight; the best flight ever
    int result = 0, result_mult = 0;  // what was banked or lost, while `show` runs
    Phase phase = Phase::Idle;
    bool skimming = false;
    int skim_kind = Skim;
    unsigned landings = 0;     // every landing ever, doubles and skims too: one ping each
    std::vector<Entry> last;   // the chain that was banked or lost, for its last animation
    float ended = 0;           // the clock when it was

    int multiplier() const {
        unsigned kinds = 0;
        for (const Entry &e : chain) kinds |= 1u << e.trick;
        int n = 0;
        for (; kinds; kinds &= kinds - 1) ++n;
        return std::clamp(n, 1, kMaxMultiplier);
    }
    int score() const {
        float sum = 0;
        for (const Entry &e : chain) sum += e.points;
        return int(sum * multiplier() + 0.5f);
    }
    static float variety(int nth) { return nth <= 0 ? 1 : nth == 1 ? 0.5f : 0.25f; }
    int before(int trick) const { return int(std::count_if(chain.begin(), chain.end(), [&](const Entry &e) { return e.trick == trick; })); }

    // `nearest`: metres to the next surface, negative for none.
    void land(int trick, float nearest, float speed) {
        if (chain.empty()) clock = 0;
        const float bonus = 1 + (nearest >= 0 && nearest < 3 ? 0.25f : 0) + (speed > 20 ? 0.25f : 0);
        if (doubles(trick) && !chain.empty() && chain.back().trick == trick && clock - chain.back().at <= 1) {
            Entry &e = chain.back();
            ++e.count, e.at = clock;
            const float factor = e.count == 2 ? 2.5f : 4 + 1.5f * float(e.count - 3);
            e.points = base_points(trick) * factor * variety(before(trick) - 1) * bonus;
        } else {
            chain.push_back({trick, 1, base_points(trick) * variety(before(trick)) * bonus, clock, clock});
        }
        timer = kWindow, flash = 0.6f, phase = Phase::Live, ++landings;
    }
    // 50 points a second, from 0.3 s on. `kind`: Skim, or LawnMower over grass; a change of kind starts a new entry.
    void skim(float dt, float seconds, int kind = Skim) {
        if (seconds < kSkimStart) return;
        if (!skimming || kind != skim_kind) {
            const bool fresh = !skimming;
            skimming = true, skim_kind = kind;
            land(kind, -1, 0);
            chain.back().points = 50 * (fresh ? seconds : dt) * variety(before(kind) - 1);
            return;
        }
        for (size_t i = chain.size(); i-- > 0;)
            if (chain[i].trick == kind) {
                chain[i].points += 50 * dt * variety(before(kind) - 1), chain[i].at = clock;
                break;
            }
        timer = kWindow;
    }
    void finish(Phase p, float seconds) {
        result = score(), result_mult = multiplier();
        last = chain, ended = clock;
        cancel();
        phase = p, show = seconds, score_timer = seconds + 4;
    }
    void bank() {
        if (chain.empty()) return;
        total += score(), best = std::max(best, total);
        finish(Phase::Bank, 2);
    }
    void bail() {
        if (!chain.empty()) finish(Phase::Bail, 1.2f);
    }
    void cancel() {  // no callout
        chain.clear(), timer = flash = 0, skimming = false;
        if (phase == Phase::Live) phase = Phase::Idle;
    }
    void tick(float dt) {
        clock += dt, flash = std::max(flash - dt, 0.0f);
        if (!chain.empty()) {
            score_timer = 4;
            if (!skimming) timer -= dt;
            if (timer <= 0) bank();
            return;
        }
        score_timer = std::max(score_timer - dt, 0.0f);
        if (phase != Phase::Idle && (show -= dt) <= 0) phase = Phase::Idle, show = 0;
    }
};

// Around the drone: the next surface, the surfaces close beside it across the way it flies, and the next car.
struct Around {
    float nearest = -1;
    std::vector<std::array<float, 3>> sides;  // the way to each surface that can be a side of a gap
    uint32_t car = 0;     // the closest car the probes see within kMissDistance, its object id (world::kind_of)
    float car_speed = 0;  // how much faster than it the drone goes, m/s
    float car_near = 0, car_own = 0;  // metres to it; its own speed, m/s
};
// `points`: x y z of each hit and, if known, its surface normal. Ground, dunes and car hoods are no sides of a gap.
inline Around around(const std::vector<std::vector<float>> &points, const float at[3], const float v[3]) {
    const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    Around out;
    for (const auto &p : points) {
        std::array<float, 3> d = {p[0] - at[0], p[1] - at[1], p[2] - at[2]};
        const float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (!(dist > 0.01f)) continue;
        out.nearest = out.nearest < 0 ? dist : std::min(out.nearest, dist);
        for (float &x : d) x /= dist;
        if (speed >= kGapSpeed && dist < kGapDistance && !(p.size() > 5 && std::fabs(p[5]) > kGapFlat) &&
            std::fabs(d[0] * v[0] + d[1] * v[1] + d[2] * v[2]) < 0.5f * speed)
            out.sides.push_back(d);
    }
    return out;
}

struct Pose {  // one tick of flight, world axes, z up; the drone's own: x right, y forward, z up
    bool armed, on_ground, crashed, hit, grass;  // grass: under the drone, while it is low
    float rotation[4], spin[3], velocity[3], position[3];  // x y z w; rad/s; m/s; m
    float altitude;                                        // above the ground
    float throttle = 0, surface = -1;  // the stick, -1 (idle) to 1; metres to what is straight below or above, negative for none
};
struct Landed {
    int trick;
    float position[3], heading;  // the middle of the trick, and the way it was flown (radians, the game's)
};

class Tracker {
public:
    Combo combo;
    std::vector<Landed> landed;  // since the caller emptied it

    void drop() {  // a reset: the combo goes without a word
        combo.cancel();
        forget();
        m_slide = m_slide_off = 0, m_rest = true;
        clear(0);
    }
    void step(float dt, const Pose &p, const Around &about) {
        dt = std::clamp(dt, 0.0f, 0.15f);
        combo.tick(dt);
        for (float *c : {&m_wait_flip, &m_wait_roll, &m_wait_yaw, &m_wait_dive, &m_wait_gap, &m_wait_knife, &m_wait_slide}) *c = std::max(*c - dt, 0.0f);
        m_near = about;
        m_trail.push_back({p.position[0], p.position[1], p.position[2], m_now += dt});
        while (m_trail.size() > 2 && m_now - m_trail.front()[3] > 1.2) m_trail.erase(m_trail.begin());

        if (p.crashed || p.hit) {
            if (!m_was_crashed || p.hit) combo.bail(), forget(), clear(p.position[2]);
            m_was_crashed = p.crashed, m_flying = false;
            m_slide = m_slide_off = 0, m_wait_slide = 1;  // what is left of it skids on: no slide
            return;
        }
        m_was_crashed = false;
        const float *v = p.velocity, speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), level = std::hypot(v[0], v[1]);
        const auto award = [&](int trick) {
            combo.land(trick, about.nearest, speed);
            // the middle of the trick: where the drone was half a second ago
            const std::vector<double> *mid = &m_trail.front();
            for (const auto &t : m_trail)
                if (m_now - t[3] >= 0.45) mid = &t;
            landed.push_back({trick, {float((*mid)[0]), float((*mid)[1]), float((*mid)[2])}, std::atan2(-v[0], v[1])});
        };
        float right[3], ahead[3], up[3];
        axis(p.rotation, 0, right), axis(p.rotation, 1, ahead), axis(p.rotation, 2, up);

        // Slide: throttle down or disarmed, flat along a surface or under one on its momentum, touching it or not. It
        // counts once it has lasted; a blip of 0.1 s does not end it. Not from a rest: a drone carried off on a truck.
        // ponytail: the speed over the world, so a landing on a moving truck's bed is one; take off its speed if it matters.
        if (p.on_ground && speed < 1) m_rest = true;
        else if (p.armed && !p.on_ground) m_rest = false;
        if (!m_rest && (!p.armed || p.throttle < kSlideThrottle) && speed >= (m_slide >= kSlideHold ? kSlideEnd : kSlideSpeed) &&
            up[2] > kSlideLevel && (p.on_ground || (p.surface >= 0 && p.surface <= kSlideNear))) {
            const bool counted = m_slide >= kSlideHold;
            m_slide += dt, m_slide_off = 0;
            if (!counted && m_slide >= kSlideHold && m_wait_slide == 0) award(Slide), m_wait_slide = 1;
        } else if (m_slide > 0 && (m_slide_off += dt) < 0.1f) {
        } else {
            m_slide = m_slide_off = 0;
        }
        if (!p.armed || p.on_ground) {
            if (m_slide > 0) m_flying = true;  // not down yet: the combo is banked where the slide ends
            else if (m_flying) combo.bank(), m_flying = false;
            forget();
            combo.skimming = false;
            clear(p.position[2]);
            return;
        }
        m_flying = true;

        // In a skim, grass for 0.3 s before it counts, and not for 0.3 s before it stops: the edge of a lawn flickers.
        if (m_skim < kSkimStart) {
            m_grass = p.grass, m_grass_flip = 0;
        } else if (p.grass != m_grass) {
            if ((m_grass_flip += dt) >= 0.3f) m_grass = p.grass, m_grass_flip = 0;
        } else {
            m_grass_flip = 0;
        }
        if (speed >= kSkimSpeed && about.nearest >= 0 && about.nearest < kSkimDistance)
            combo.skim(dt, m_skim += dt, m_grass && p.altitude < kSkimDistance ? LawnMower : Skim);
        else m_skim = 0, combo.skimming = false;
        // Gap: surfaces on two opposite sides, the second within kGapApart of the first (two trunks are not level, and
        // each is beside the drone for a frame or two), then out: a crash in it is no gap. A bridge's posts make one
        // again and again, so one in 2 s.
        for (const auto &d : about.sides) {
            for (const Side &s : m_sides) m_gap |= m_now - s.at <= kGapApart && d[0] * s.d[0] + d[1] * s.d[1] + d[2] * s.d[2] < -0.7f;
            m_sides.push_back({d, m_now});
        }
        while (!m_sides.empty() && m_now - m_sides.front().at > kGapApart) m_sides.erase(m_sides.begin());
        if (m_gap && about.sides.empty()) {
            if (m_wait_gap == 0) award(Gap), m_wait_gap = kGapWait;
            m_gap = false, m_sides.clear();
        }
        // Near miss: a car within kMissDistance (kMissParked if it stands), passed at least kMissSpeed faster than it goes.
        // It counts on the way out (a crash into it is none), once in kMissWait for each car.
        for (auto &w : m_cars) w.second -= dt;
        m_cars.erase(std::remove_if(m_cars.begin(), m_cars.end(), [](const std::pair<uint32_t, float> &w) { return w.second <= 0; }), m_cars.end());
        if (about.car && about.car == m_car) {
            m_car_speed = std::max(m_car_speed, about.car_speed), m_car_own = std::max(m_car_own, about.car_own);
            m_car_near = std::min(m_car_near, about.car_near);
        } else {
            if (m_car && m_car_speed >= kMissSpeed && m_car_near <= (m_car_own < kParkedSpeed ? kMissParked : kMissDistance) &&
                std::none_of(m_cars.begin(), m_cars.end(), [&](const std::pair<uint32_t, float> &w) { return w.first == m_car; }))
                award(NearMiss), m_cars.push_back({m_car, kMissWait});
            m_car = about.car, m_car_speed = about.car_speed, m_car_own = about.car_own, m_car_near = about.car_near;
        }

        // Turns this low are tumbles. One frame over the top of a wall is not low.
        m_low_time = p.altitude < 1 ? m_low_time + dt : 0;
        if (m_low_time > 0.2f) return clear(p.position[2]);
        const float height = p.position[2];  // not above the ground: that jumps at the edge of a roof
        const auto turn = [&](const float a[3]) { return (p.spin[0] * a[0] + p.spin[1] * a[1] + p.spin[2] * a[2]) * 57.29578f; };
        const float wx = turn(right), wy = turn(ahead), wz = turn(up), rate = std::sqrt(wx * wx + wy * wy + wz * wz);  // pitch roll yaw
        const bool upright = up[2] > 0.45f, inverted = up[2] < -0.4f;

        // Knife edge: on its side for 0.3 s, flying or coasting on. The pilot may hold it with the rudder (yaw about the
        // drone's own axis) and correct the roll a little; a hard banked turn pulls pitch instead. A blip of 0.12 s does
        // not end it. It counts when it ends.
        if (std::fabs(right[2]) >= kKnifeSide && std::fabs(ahead[2]) < 0.6f && std::fabs(wx) < kKnifePitch && std::fabs(wy) < 90 && speed > kKnifeSpeed) {
            m_knife += dt, m_knife_off = 0;
        } else if (m_knife > 0 && (m_knife_off += dt) < 0.12f) {
        } else {
            if (m_knife >= kKnifeHold && m_wait_knife == 0) award(KnifeEdge), m_wait_knife = 1;
            m_knife = m_knife_off = 0;
        }

        if (upright && rate < 75) {
            if ((m_idle += dt) > 0.35f) {
                m_pitch = m_roll = m_yaw = m_inverted = m_roll_time = 0;
                m_low = m_high = height;
            }
        } else {
            m_idle = 0;
        }
        m_pitch += wx * dt, m_roll += wy * dt, m_yaw += wz * dt;
        if (std::fabs(wy) > 100) m_roll_time += dt;
        m_low = std::min(m_low, height), m_high = std::max(m_high, height);
        if (inverted) {
            if (m_inverted == 0) m_inverted_at = height;
            m_inverted += dt;
        }
        // Slow, wide moves: a power loop over seconds, a Split-S with a long inverted glide. Their own sums, which a slow
        // rate does not clear while the drone climbs, is pitched up or rolls: only calm level flight does, or kLongMove.
        // ponytail: a window that restarts, not a sliding one; a loop flown in a long chain of tricks can be cut in two.
        m_long_calm = upright && rate < 75 && std::fabs(v[2]) < 1.5f && ahead[2] < 0.35f && std::fabs(right[2]) < 0.35f ? m_long_calm + dt : 0;
        if (m_long_calm > 0.35f || (m_long_t += dt) > kLongMove) clear_long(height);
        m_long_pitch += wx * dt, m_long_roll += wy * dt;
        m_long_low = std::min(m_long_low, height), m_long_high = std::max(m_long_high, height);
        if (inverted) {
            if (m_long_inverted == 0) m_long_inverted_at = height;
            m_long_inverted += dt;
        }

        // Rubik's cube: quick turns of 90 degrees or more, pitch and roll by turns, hardly any yaw, and the drone flies on
        // the way it went (with momentum, or hovering): rotation only, no thrust that turns its way.
        m_yaw_sum += wz * dt;
        {
            const float w[2] = {wx, wy};
            const int a = std::fabs(wy) > std::fabs(wx);
            const int now_turn = std::fabs(w[a]) >= kCubeRate ? 1 + a * 2 + (w[a] > 0) : 0;  // an axis and a way, 0 none
            if (now_turn && now_turn == m_turn) {
                m_turn_deg += std::fabs(w[a]) * dt, m_turn_off = 0;
            } else if (!now_turn && m_turn && (m_turn_off += dt) < 0.1f) {  // a blip between two halves of one turn
            } else {
                if (m_turn && m_turn_deg >= 90) {
                    const int was = (m_turn - 1) / 2;
                    if (!m_cube.empty() && m_cube.back().axis == was) m_cube.clear();
                    m_cube.push_back({was, m_turn_at, m_turn_yaw, {m_turn_v[0], m_turn_v[1], m_turn_v[2]}});
                    while (m_cube.size() > 1 && m_now - m_cube.front().at > kCubeWindow) m_cube.erase(m_cube.begin());  // a long roll alone is older than the window
                    const Turn &first = m_cube.front();
                    const auto same_way = [&](const float *b) {  // slower than 3 m/s: any way, a cube in a hover
                        const float sa = std::sqrt(first.v[0] * first.v[0] + first.v[1] * first.v[1] + first.v[2] * first.v[2]);
                        const float sb = std::sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
                        return sa < kCubeSlow || sb < kCubeSlow || (first.v[0] * b[0] + first.v[1] * b[1] + first.v[2] * b[2]) >= kCubeWay * sa * sb;
                    };
                    bool steady = same_way(v) && std::fabs(m_yaw_sum - first.yaw) < kCubeYaw;
                    for (const Turn &t : m_cube) steady = steady && same_way(t.v);
                    if (m_cube.size() >= 4 && steady) {
                        award(RubiksCube);
                        m_wait_flip = m_wait_roll = 0.6f, m_pitch = m_roll = m_inverted = m_roll_time = 0, m_cube.clear();
                        clear_long(height);
                    }
                }
                m_turn = now_turn, m_turn_deg = std::fabs(w[a]) * dt, m_turn_off = 0, m_turn_at = m_now;
                m_turn_yaw = m_yaw_sum, std::copy(v, v + 3, m_turn_v);
            }
        }

        // Split-S: rolled over, held, pulled through, and lower at the end; slowly, with a long glide, within kSlowSplitS
        const bool split = m_inverted >= 0.08f && std::fabs(m_roll) >= 120 && std::fabs(m_pitch) >= 110 && m_inverted_at - height >= 3.5f;
        const bool slow_split = m_long_t <= kSlowSplitS && m_long_inverted >= 0.08f && std::fabs(m_long_roll) >= 120 &&
                                std::fabs(m_long_pitch) >= 110 && m_long_inverted_at - height >= 3.5f;
        if (m_wait_flip == 0 && m_wait_roll == 0 && upright && (split || slow_split) && v[2] < 4) {
            award(SplitS);
            m_wait_flip = m_wait_roll = 0.7f;
            m_roll = m_pitch = m_inverted = m_roll_time = 0;
            clear_long(height);
            return;
        }
        if (v[2] < -15 && p.altitude > 3) {
            if ((m_dive += dt) >= 0.9f) m_diving = true;
        } else if (m_diving && v[2] > -4 && upright && m_wait_dive == 0) {
            award(PowerDive);
            m_wait_dive = 1.2f, m_diving = false, m_dive = 0;
        } else if (v[2] > -8 && !m_diving) {
            m_dive = 0;
        }
        if (inverted && m_wait_yaw == 0 && std::fabs(m_yaw) >= 270) award(InvertedYaw), m_wait_yaw = 0.65f, m_yaw = 0;
        const float forward = v[0] * ahead[0] + v[1] * ahead[1] + v[2] * ahead[2];
        // A slow, wide power loop: over the top, back to upright, higher on the way. A climb and a dive without the
        // turn have no pitch to sum.
        if (m_wait_flip == 0 && upright && m_long_inverted >= 0.08f && std::fabs(m_long_pitch) >= 300 && m_long_high - m_long_low >= 4.5f &&
            level >= 5.5f && !(m_long_pitch > 0 && forward < -2)) {
            award(PowerLoop);
            m_wait_flip = 0.6f, m_pitch = m_inverted = 0;
            m_low = m_high = height;
            clear_long(height);
        }
        if (m_wait_flip == 0 && m_inverted >= 0.08f && std::fabs(m_pitch) >= 300) {  // a hard flat turn pulls pitch too
            award(m_pitch > 0 && forward < -2 ? MattyFlip : m_high - m_low >= 4.5f && level >= 5.5f ? PowerLoop : m_pitch > 0 ? BackFlip : FrontFlip);
            m_wait_flip = 0.6f, m_pitch = m_inverted = 0;
            m_low = m_high = height;
            clear_long(height);
        }
        if (m_wait_roll == 0 && m_inverted >= 0.03f && std::fabs(m_roll) >= 305) {
            award(m_roll_time < 0.45f ? SnapRoll : Roll);  // faster than about 700 degrees a second
            m_wait_roll = 0.55f, m_roll = m_inverted = m_roll_time = 0;
            m_long_roll = 0;
        }
    }

private:
    static void axis(const float q[4], int i, float out[3]) {  // the drone's axis i in the world
        const float x = q[0], y = q[1], z = q[2], w = q[3];
        const float m[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)},
                               {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)},
                               {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)}};
        std::copy(m[i], m[i] + 3, out);
    }
    void forget() {  // what is beside the drone
        m_skim = 0, m_gap = false, m_sides.clear(), m_car = 0;
    }
    void clear(float height) {
        m_pitch = m_roll = m_yaw = m_idle = m_inverted = m_dive = m_knife = m_knife_off = m_roll_time = 0;
        m_low = m_high = m_inverted_at = height;
        m_diving = false;
        clear_long(height);
        m_cube.clear(), m_turn = 0;
    }
    void clear_long(float height) {
        m_long_t = m_long_calm = m_long_pitch = m_long_roll = m_long_inverted = 0;
        m_long_low = m_long_high = m_long_inverted_at = height;
    }
    struct Side {
        std::array<float, 3> d;  // the way to it
        double at;               // when it was seen
    };
    struct Turn {
        int axis;   // 0 pitch, 1 roll
        double at;  // when it began
        float yaw;  // m_yaw_sum then
        float v[3];  // the velocity then
    };
    Around m_near;
    std::vector<std::vector<double>> m_trail;  // x y z time, the last 1.2 s
    double m_now = 0;
    float m_skim = 0, m_pitch = 0, m_roll = 0, m_yaw = 0, m_idle = 0, m_inverted = 0, m_inverted_at = 0, m_low = 0, m_high = 0;
    float m_dive = 0, m_knife = 0, m_knife_off = 0, m_roll_time = 0, m_low_time = 0, m_grass_flip = 0, m_slide = 0, m_slide_off = 0;
    float m_wait_flip = 0, m_wait_roll = 0, m_wait_yaw = 0, m_wait_dive = 0, m_wait_gap = 0, m_wait_knife = 0, m_wait_slide = 0;
    bool m_diving = false, m_was_crashed = false, m_flying = false, m_grass = false, m_gap = false, m_rest = true;
    std::vector<Side> m_sides;  // seen in the last kGapApart seconds
    float m_long_t = 0, m_long_calm = 0, m_long_pitch = 0, m_long_roll = 0, m_long_inverted = 0, m_long_inverted_at = 0, m_long_low = 0, m_long_high = 0;
    uint32_t m_car = 0;                              // the car being passed
    float m_car_speed = 0;                           // the most the drone was faster than it
    float m_car_own = 0, m_car_near = 0;             // its own speed at most, the closest the drone came
    std::vector<std::pair<uint32_t, float>> m_cars;  // cars passed, and how long until they count again
    std::vector<Turn> m_cube;                        // the turns of a Rubik's cube so far
    int m_turn = 0;                                  // the turn now: 1 + axis * 2 + way, 0 none
    float m_turn_deg = 0, m_turn_off = 0, m_turn_yaw = 0, m_turn_v[3] = {}, m_yaw_sum = 0;
    double m_turn_at = 0;
};

}  // namespace tricks
