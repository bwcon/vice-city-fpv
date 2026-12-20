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
enum Trick { None, Roll, FrontFlip, BackFlip, SplitS, InvertedYaw, PowerDive, PowerLoop, MattyFlip, Skim, Gap, KnifeEdge, SnapRoll, LawnMower, NearMiss, RubiksCube, Slide,
             YawSpin, Rewind, JuicyFlick, Barani, Stall, WallRide, BuildingDive, Orbit, BarrelRoll,
             Immelmann, Grind, BackwardsDive, TrippySpin, VannyRoll, BlindLoop, WallTap, CeilingTap, Perch, TrickCount };

inline const char *name(int t) {
    static const char *const names[TrickCount] = {"", "Roll", "Front Flip", "Back Flip", "Split-S", "Inverted Yaw", "Power Dive",
                                                  "Power Loop", "Matty Flip", "Skim", "Gap", "Knife Edge", "Snap Roll", "Lawn Mower", "Near Miss", "Rubik's Cube", "Slide",
                                                  "Yaw Spin", "Rewind", "Juicy Flick", "Barani", "Stall", "Wall Ride", "Building Dive", "Orbit", "Barrel Roll",
                                                  "Immelmann", "Grind", "Backwards Dive", "Trippy Spin", "Vanny Roll", "Blind Loop", "Wall Tap", "Ceiling Tap", "Perch"};
    return t > 0 && t < TrickCount ? names[t] : "";
}
inline float base_points(int t) {
    static const float points[TrickCount] = {0, 100, 100, 100, 250, 250, 250, 500, 500, 0, 400, 200, 150, 0, 300, 500, 250, 150, 300, 350, 450, 200, 350, 400, 400, 200, 250, 350, 300, 450, 400, 550, 300, 350, 400};
    return t > 0 && t < TrickCount ? points[t] : 0;
}
// 0 beginner, 1 intermediate, 2 advanced: the colour of its badge, green, yellow or pink. tools/make_badges.py reads the names
// and these numbers here.
inline int level(int t) {
    static const int levels[TrickCount] = {0, 0, 0, 0, 1, 1, 0, 1, 2, 0, 1, 1, 0, 1, 1, 2, 0,
                                           0, 1, 2, 2, 1, 2, 1, 0, 0,
                                           1, 2, 2, 2, 1, 2, 1, 2, 2};
    return t > 0 && t < TrickCount ? levels[t] : 0;
}
inline bool doubles(int t) { return t == Roll || t == FrontFlip || t == BackFlip || t == SnapRoll || t == YawSpin || t == BarrelRoll; }
inline bool skims(int t) { return t == Skim || t == LawnMower; }  // scored by the second, no place of their own
// A trick that this detector can tell and that has a place. Any other one counts in a challenge when the pilot flies into its zone.
inline bool sees(int t) { return t > 0 && t < TrickCount && !skims(t); }

// A challenge asks for `want`; `did` is as good: a harder form of it, or what the detector cannot tell from it for sure.
inline bool counts_as(int did, int want) {
    if (did == want) return true;
    if (want == Roll) return did == SnapRoll || did == BarrelRoll;
    if (want == PowerDive) return did == BuildingDive;
    if (want == Slide) return did == Grind;
    if (want == BackFlip) return did == PowerLoop || did == MattyFlip;  // the same flip, climbing or flying backwards
    if (want == FrontFlip) return did == PowerLoop || did == Barani || did == BlindLoop || did == MattyFlip;
    return want == PowerLoop && (did == MattyFlip || did == BlindLoop);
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
constexpr float kSpinRate = 180, kSpinLevel = 0.7f;  // Yaw Spin: degrees a second, so a wide circle is none; within 45 degrees of level (a cosine)
// Rewind: so far over, back within kRewindTime, less of the other turns than kRewindOther (degrees)
constexpr float kRewindOver = 150, kRewindBack = 140, kRewindTime = 1.2f, kRewindOther = 60;
// Stall: from kStallFast m/s up by kStallClimb metres within kStallTime, then slower than kStallSlow without thrust for kStallHang
constexpr float kStallFast = 10, kStallClimb = 2, kStallTime = 2.5f, kStallSlow = 3, kStallHang = 0.2f, kStallThrottle = -0.5f;
constexpr float kWallDistance = 6, kWallTime = 0.4f;  // Building Dive: a wall this close for so long in the dive
// Juicy Flick: from level over by kFlickLeast to kRewindOver degrees and back within kFlickTime, quicker than kFlickOut and
// kFlickBack at the most, no longer than kFlickHold between; level again for kFlickHold after it: a slalom goes on
constexpr float kFlickLeast = 45, kFlickTime = 0.65f, kFlickOut = 420, kFlickBack = 320, kFlickHold = 0.15f, kFlickLevel = 0.8f;
constexpr float kTwist = 130;  // Barani: degrees of yaw in a front flip
constexpr float kRideDistance = 2.2f, kRideSpeed = 8, kRideHold = 0.55f, kRideBank = 0.65f;  // Wall Ride; kRideBank: 50 degrees (a cosine)
// Orbit: sideways (the nose at least 40 degrees off the way, kOrbitSide, a cosine) through kOrbitTurn degrees. The lines of
// sight must meet: the middle of them no further from each than kOrbitMiss of the distance (about 17 degrees)
constexpr float kOrbitTurn = 330, kOrbitSide = 0.77f, kOrbitSpeed = 1.5f, kOrbitMiss = 0.3f, kOrbitNear = 1.5f, kOrbitFar = 40;
constexpr size_t kOrbitLooks = 300;  // one in 0.1 s: an orbit takes 30 s at most
// Barrel Roll: a roll with the throttle on, so the drone flies a spiral. The thrust goes round with it: the speed to the side
// goes out by kSpiral m/s or more and comes back to kSpiralBack of that. Thrust in a part of the roll only pushes it to one side.
// The stick not under kRollThrottle (20 %) for longer than kRollCut seconds.
constexpr float kSpiral = 2.5f, kSpiralBack = 0.5f, kRollThrottle = -0.6f, kRollCut = 0.1f;
// Immelmann: the opposite of a Split-S. Pulled up and over first (the roll less than kOverFirst degrees when it gets upside
// down), then rolled upright, kImmelClimb metres higher; not while it still rolls on (kImmelRate, degrees a second)
constexpr float kOverFirst = 70, kImmelClimb = 2, kImmelRate = 150;
// Grind: a slide on something narrow, or on an edge, for kGrindHold seconds. It may hang over to a side: 50 degrees (a cosine)
constexpr float kGrindHold = 0.25f, kGrindLevel = 0.64f;
// Backwards Dive: falling tail first (kTailFirst, the cosine between the nose and the way it goes) at kBackDive m/s or more
constexpr float kTailFirst = -0.6f, kBackDive = 8, kBackDiveHold = 0.5f;
constexpr float kTrippyTurn = 260, kTrippyOver = 0.1f;  // Trippy Spin: an orbit on its back; up's z at most
// Vanny Roll: a half turn on the yaw (kHalfLeast to kHalfMost degrees, kHalfRate or quicker), a roll while it flies backwards,
// and the same half turn again, each within kVannyTime seconds
constexpr float kHalfLeast = 120, kHalfMost = 260, kHalfRate = 150, kVannyTime = 1.5f;
// Wall Tap, Ceiling Tap: the belly touches it (kTapFlat, a cosine) no harder than kTapMost m/s, and the drone flies on for kTapAfter
constexpr float kTapFlat = 0.6f, kTapMost = 5, kTapAfter = 0.4f;
// Perch: set down on something that ends beside the drone (Pose::perch), still (kPerchSlow m/s) for kPerchHold seconds, armed or
// not, upright. After kPerchAir seconds in the air, at rest within kPerchSettle, and without a bounce in the second before it.
constexpr float kPerchHold = 0.4f, kPerchSlow = 0.5f, kPerchAir = 1, kPerchSettle = 1, kPerchLevel = 0.5f;
constexpr float kMixRoom = 10;  // degrees beside the span between the frame's axis and the camera's
constexpr float kCubeHalf = 130, kCubeWhole = 300;  // a Rubik's cube of three: half a turn, a whole one the other way, half a turn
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
        static_assert(TrickCount <= 64);
        uint64_t kinds = 0;
        for (const Entry &e : chain) kinds |= uint64_t(1) << e.trick;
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
    float nearest = -1, wall = -1;  // metres to any surface, to an upright one; negative for none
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
        if (p.size() > 5 && std::fabs(p[5]) < 0.5f) out.wall = out.wall < 0 ? dist : std::min(out.wall, dist);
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
    int tap = None;     // the belly touched a wall or a ceiling now: WallTap, CeilingTap
    float uptilt = 0;   // the camera's, degrees
    bool perch = false;  // it stands on something high that ends close beside it: a billboard, a sign, the edge of a roof
    bool edge = false;  // what is below ends close beside the drone: a rail, a wall's top, the edge of a roof
};
inline void axis(const float q[4], int i, float out[3]) {  // the drone's axis i in the world
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const float m[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)},
                           {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)},
                           {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)}};
    std::copy(m[i], m[i] + 3, out);
}
// What a touch with this surface normal, towards the drone, is for a drone with this up axis: a tap, or None. The ground is none.
inline int tap_of(const float normal[3], float speed, const float up[3]) {
    if (speed > kTapMost || normal[0] * up[0] + normal[1] * up[1] + normal[2] * up[2] < kTapFlat) return None;
    return normal[2] < -0.5f ? CeilingTap : std::fabs(normal[2]) <= 0.5f ? WallTap : None;
}
struct Landed {
    int trick;
    float position[3], heading;  // the middle of the trick, and the way it was flown (radians, the game's)
};

class Tracker {
public:
    Combo combo;
    struct Spiral {  // the roll that runs or just landed
        float v[2] = {}, right[2] = {};  // at its start: the velocity, and its right, level
        float most = 0, side = 0, cut = 0;  // the speed to the side at most and now, m/s; seconds with the throttle cut
        bool is() const { return most >= kSpiral && std::fabs(side) <= kSpiralBack * most && cut <= kRollCut; }
    } spiral;
    std::vector<Landed> landed;  // since the caller emptied it

    void drop() {  // a reset: the combo goes without a word
        combo.cancel();
        forget();
        m_slide = m_slide_off = m_edge = 0, m_rest = true;
        clear(0);
    }
    void step(float dt, const Pose &p, const Around &about) {
        dt = std::clamp(dt, 0.0f, 0.15f);
        combo.tick(dt);
        for (float *c : {&m_wait_flip, &m_wait_roll, &m_wait_yaw, &m_wait_dive, &m_wait_gap, &m_wait_knife, &m_wait_slide, &m_wait_back, &m_wait_stall, &m_wait_flick, &m_wait_ride, &m_wait_tail, &m_wait_tap}) *c = std::max(*c - dt, 0.0f);
        m_near = about;
        m_trail.push_back({p.position[0], p.position[1], p.position[2], m_now += dt});
        while (m_trail.size() > 2 && m_now - m_trail.front()[3] > 1.2) m_trail.erase(m_trail.begin());

        if (p.crashed || p.hit) {
            if (!m_was_crashed || p.hit) combo.bail(), forget(), clear(p.position[2]);
            m_tap = None, m_aloft = m_perch = 0;
            m_was_crashed = p.crashed, m_flying = false;
            m_slide = m_slide_off = m_edge = 0, m_wait_slide = 1;  // what is left of it skids on: no slide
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
            up[2] > (p.edge ? kGrindLevel : kSlideLevel) && (p.on_ground || (p.surface >= 0 && p.surface <= kSlideNear))) {
            const bool counted = m_slide >= kSlideHold;
            m_slide += dt, m_slide_off = 0;
            if (p.edge) m_edge += dt, m_edge_off = 0;
            else if ((m_edge_off += dt) >= 0.1f) m_edge = 0;  // hole after hole makes no edge
            const bool grind = m_edge >= kGrindHold && !m_ground;
            if (!counted && m_slide >= kSlideHold && m_wait_slide == 0) award(grind ? Grind : Slide), m_wait_slide = 1, m_ground = grind;
            else if (counted && grind) award(Grind), m_ground = true;  // the slide went on to an edge
        } else if (m_slide > 0 && (m_slide_off += dt) < 0.1f) {
        } else {
            m_slide = m_slide_off = m_edge = 0, m_ground = false;
        }
        // Perch. Contact that is gone for less than 0.1 s is no bounce.
        if (p.on_ground) {
            m_down += dt, m_off = 0;
            if (p.perch && up[2] > kPerchLevel && speed < kPerchSlow) {
                if (m_perch == 0) m_perch_good = m_aloft >= kPerchAir && m_down <= kPerchSettle && m_now - m_bounced > 1;
                if ((m_perch += dt) >= kPerchHold && m_perch_good) award(Perch), m_perch_good = false;
            } else {
                m_perch = 0;
            }
            if (m_down > kPerchSettle) m_aloft = 0;
        } else if ((m_off += dt) >= 0.1f) {
            if (m_down > 0 && m_down <= kPerchSettle && m_perch < kPerchHold) m_bounced = m_now;
            m_down = m_perch = 0, m_aloft += dt;
        }
        // Wall Tap, Ceiling Tap: a touch that the drone flies on from.
        if (!p.armed || p.on_ground) m_tap = None;
        else if (p.tap) m_tap = p.tap, m_tapped = 0;
        else if (m_tap && (m_tapped += dt) >= kTapAfter) {
            if (m_wait_tap == 0) award(m_tap), m_wait_tap = 1;
            m_tap = None;
        }
        if (!p.armed || p.on_ground) {
            if (m_slide > 0 || (p.on_ground && p.perch)) m_flying = true;  // not down yet: the combo is banked where the slide ends, and runs on at a perch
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
        float wx = turn(right), wy = turn(ahead), wz = turn(up);  // pitch roll yaw
        const float rate = std::sqrt(wx * wx + wy * wy + wz * wz);
        // With an uptilted camera a pilot rolls and spins about the camera's axes, by hand or with Betaflight's FPV angle mix, so
        // that the picture turns about its middle. The frame then rolls and yaws at once. Any axis from the frame's to the
        // camera's is one whole roll, or one whole yaw.
        if (const float both = std::hypot(wy, wz); p.uptilt > 0 && both > 60) {
            const float axis = std::atan(wz / (std::fabs(wy) > 1e-3f ? wy : 1e-3f)) * 57.29578f;  // 0: the frame's roll, the uptilt: the camera's
            if (axis >= -kMixRoom && axis <= p.uptilt + kMixRoom) wy = std::copysign(both, wy), wz = 0;
            else if (axis >= 90 - kMixRoom || axis <= p.uptilt + kMixRoom - 90) wz = std::copysign(both, wz), wy = 0;
        }
        const float lean = p.uptilt / 57.29578f, seen_level = std::max(up[2], up[2] * std::cos(lean) - ahead[2] * std::sin(lean));  // of the frame or of the picture
        const bool upright = up[2] > 0.45f, inverted = up[2] < -0.4f;
        // Fast flight leans far forward, the nose up to 75 degrees down: that is calm too, and a roll there is over by its bank.
        const float bank = up[2] / std::max(std::hypot(up[2], right[2]), 0.15f);
        const bool lies = upright || (ahead[2] < 0 && up[2] > 0.26f && bank > 0.7f);
        const float forward = v[0] * ahead[0] + v[1] * ahead[1] + v[2] * ahead[2];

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

        if (lies && rate < 75) {
            if ((m_idle += dt) > 0.35f) {
                m_pitch = m_roll = m_yaw = m_inverted = m_rolled = m_roll_time = 0;
                m_low = m_high = height;
                m_back[0] = m_back[1] = {};
            }
        } else {
            m_idle = 0;
        }
        m_pitch += wx * dt, m_roll += wy * dt, m_yaw += wz * dt;
        if (std::fabs(wy) > 100) m_roll_time += dt;
        if (bank < -0.4f) m_rolled += dt;
        if (const float flat = std::hypot(right[0], right[1]); std::fabs(m_roll) < 25) {
            spiral = {};
            for (int i = 0; i < 2; ++i) spiral.v[i] = v[i], spiral.right[i] = flat > 0.1f ? right[i] / flat : 0;
        } else {
            spiral.side = (v[0] - spiral.v[0]) * spiral.right[0] + (v[1] - spiral.v[1]) * spiral.right[1];
            spiral.most = std::max(spiral.most, std::fabs(spiral.side));
            if (p.throttle < kRollThrottle) spiral.cut += dt;
        }
        const float leads = (v[0] * ahead[0] + v[1] * ahead[1]) / std::max(std::hypot(ahead[0], ahead[1]), 0.1f);  // m/s over the ground, below 0: backwards
        if (std::fabs(m_pitch) < 25) m_came = leads;
        if (std::fabs(m_long_pitch) < 25) m_long_came = leads;
        m_twist = std::fabs(m_pitch) < 30 ? 0 : m_twist + wz * dt;
        m_low = std::min(m_low, height), m_high = std::max(m_high, height);
        if (inverted) {
            if (m_inverted == 0) m_inverted_at = height, m_roll_in = std::fabs(m_roll);
            m_inverted += dt;
        }
        // Yaw spin: a whole turn on the spot or on the way, level and quick. After one, 300 degrees more for the next.
        if (seen_level > kSpinLevel && std::fabs(wz) >= kSpinRate) {
            const int way = wz > 0 ? 1 : -1;
            if (way != m_spin_way) m_spin = 0, m_spin_way = way;
            m_spin += std::fabs(wz) * dt, m_spin_off = 0;
        } else if ((m_spin_off += dt) >= 0.1f) {
            m_spin = 0, m_spin_way = 0;
        }
        if (m_spin >= 300 && m_wait_yaw == 0) award(YawSpin), m_wait_yaw = 0.65f, m_spin -= 360, m_yaw = 0;

        // The half turns of a Vanny Roll. The second one counts once the nose leads again.
        if (seen_level > 0.4f && std::fabs(wz) >= kHalfRate) {
            const int way = wz > 0 ? 1 : -1;
            if (way != m_half_way) m_half = 0, m_half_way = way;
            m_half += std::fabs(wz) * dt, m_half_off = 0;
            if (m_half >= kHalfLeast && forward > 0 && m_vanny == way && m_now - m_vanny_at <= kVannyTime) award(VannyRoll), m_vanny = 0;
        } else if ((m_half_off += dt) >= 0.12f && m_half > 0) {
            if (m_half >= kHalfLeast && m_half <= kHalfMost) m_halved = m_half_way, m_halved_at = m_now;
            m_half = 0;
        }

        // Rewind: over on one axis, and back the same way with little of the other turns: those make a Split-S or a cube.
        for (int a = 0; a < 2; ++a) {  // pitch, roll
            Back &b = m_back[a];
            b.sum += (a ? wy : wx) * dt;
            if (std::fabs(b.peak) < kRewindOver) {
                if (b.sum * b.peak <= 0 || std::fabs(b.sum) > std::fabs(b.peak)) b.peak = b.sum;
            } else if (b.sum * b.peak > 0 && std::fabs(b.sum) > std::fabs(b.peak)) {
                b.peak = b.sum, b.age = b.other = 0;
            } else {
                b.age += dt, b.other += (std::fabs(a ? wx : wy) + std::fabs(wz)) * dt;
            }
            if (std::fabs(b.sum) >= 305 || b.age > kRewindTime || b.other > kRewindOther) {
                b = {};
            } else if (std::fabs(b.peak) >= kRewindOver && std::fabs(b.peak - b.sum) >= kRewindBack && lies && m_wait_back == 0) {
                award(Rewind), m_wait_back = 0.9f;
                m_back[0] = m_back[1] = {};
                m_pitch = m_roll = m_inverted = m_roll_time = 0;
                clear_long(height);
            }
        }

        // Juicy flick: a snap over and back at once on one axis.
        {
            const float w[2] = {wx, wy};
            Flick &k = m_flick;
            if (k.axis < 0 && up[2] > kFlickLevel)
                if (const int a = std::fabs(wy) > std::fabs(wx); std::fabs(w[a]) >= 200) k = {}, k.axis = a, k.way = w[a] > 0 ? 1.0f : -1.0f;
            if (k.axis >= 0) {
                const float r = w[k.axis] * k.way;
                k.time += dt, k.other += (std::fabs(w[1 - k.axis]) + std::fabs(wz)) * dt;
                k.hold = std::fabs(r) < 100 ? k.hold + dt : 0;
                if (r > 0 && k.back == 0) k.over += r * dt, k.out_rate = std::max(k.out_rate, r);
                else if (r < 0) k.back -= r * dt, k.back_rate = std::max(k.back_rate, -r);
                if (k.time > kFlickTime || k.over >= kRewindOver || k.other > 45 || k.hold > kFlickHold) {
                    k.axis = -1;
                } else if (k.back >= 0.75f * k.over && up[2] > kFlickLevel) {
                    if (k.over >= kFlickLeast && k.out_rate >= kFlickOut && k.back_rate >= kFlickBack) m_flicked = kFlickHold;
                    k.axis = -1;
                }
            }
            if (m_flicked > 0) {
                if (up[2] < kFlickLevel) m_flicked = 0;
                else if ((m_flicked -= dt) <= 0 && m_wait_flick == 0) award(JuicyFlick), m_wait_flick = 0.5f;
            }
        }

        // Wall ride: on its side, fast along a wall. A frame without the wall (a window) does not end it.
        if (p.altitude >= 1.5f && speed >= kRideSpeed && up[2] < kRideBank && up[2] > -0.2f && about.wall >= 0 && about.wall < kRideDistance) {
            const bool counted = m_ride >= kRideHold;
            m_ride += dt, m_ride_off = 0;
            if (!counted && m_ride >= kRideHold && m_wait_ride == 0) award(WallRide), m_wait_ride = 1.4f;
        } else if ((m_ride_off += dt) >= 0.1f) {
            m_ride = 0;
        }

        orbit(m_orbit, Orbit, kOrbitTurn, dt, p, ahead, upright, level, height, award);
        if (orbit(m_trippy, TrippySpin, kTrippyTurn, dt, p, ahead, up[2] < kTrippyOver, level, height, award)) {  // its turns make nothing else
            m_yaw = m_roll = m_pitch = m_inverted = 0, m_wait_yaw = 1, m_wait_roll = m_wait_tail = 1.5f;
            clear_long(height);
        }

        // Stall: up on its momentum with the throttle down, hanging at the top, then falling. Braking to a hover is none.
        if (speed >= kStallFast) m_fast = 0, m_fast_at = height;
        else m_fast += dt;
        if (speed < kStallSlow && p.throttle < kStallThrottle && m_fast <= kStallTime && height - m_fast_at >= kStallClimb) {
            m_hang += dt;
        } else if (m_hang > 0) {
            if (m_hang >= kStallHang && v[2] < -1.5f && m_wait_stall == 0) award(Stall), m_wait_stall = 1;
            if (speed >= kStallSlow || v[2] < -1.5f) m_hang = 0;
        }

        // Slow, wide moves: a power loop over seconds, a Split-S with a long inverted glide. Their own sums, which a slow
        // rate does not clear while the drone climbs, is pitched up or rolls: only calm level flight does, or kLongMove.
        // ponytail: a window that restarts, not a sliding one; a loop flown in a long chain of tricks can be cut in two.
        m_long_calm = lies && rate < 75 && std::fabs(v[2]) < 1.5f && ahead[2] < 0.35f && std::fabs(right[2]) < 0.35f ? m_long_calm + dt : 0;
        if (m_long_calm > 0.35f || (m_long_t += dt) > kLongMove) clear_long(height);
        m_long_pitch += wx * dt, m_long_roll += wy * dt;
        m_long_low = std::min(m_long_low, height), m_long_high = std::max(m_long_high, height);
        if (inverted) {
            if (m_long_inverted == 0) m_long_inverted_at = height, m_long_roll_in = std::fabs(m_long_roll);
            m_long_inverted += dt;
        }

        // Rubik's cube: quick turns of 90 degrees or more, pitch and roll by turns, hardly any yaw, and the drone flies on
        // the way it went (with momentum, or hovering): rotation only, no thrust that turns its way.
        m_yaw_sum += wz * dt;
        bool cube_soon = false;  // the last half turn of one runs: its flip waits
        {
            const auto steady = [&](size_t from) {
                const Turn &first = m_cube[from];
                const auto along = [&](const float *now, float fallen) {  // slower than 3 m/s: any way, a cube in a hover
                    const float b[3] = {now[0], now[1], now[2] + fallen};
                    const float sa = std::sqrt(first.v[0] * first.v[0] + first.v[1] * first.v[1] + first.v[2] * first.v[2]);
                    const float sb = std::sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
                    return sa < kCubeSlow || sb < kCubeSlow || (first.v[0] * b[0] + first.v[1] * b[1] + first.v[2] * b[2]) >= kCubeWay * sa * sb;
                };
                // straight on, or on the curve that its weight makes
                const auto same_way = [&](const float *b, double at) { return along(b, 0) || along(b, 9.81f * float(at - first.at)); };
                bool good = same_way(v, m_now) && std::fabs(m_yaw_sum - first.yaw) < kCubeYaw;
                for (size_t i = from; i < m_cube.size(); ++i) good = good && same_way(m_cube[i].v, m_cube[i].at);
                return good;
            };
            const auto cube = [&] {
                award(RubiksCube);
                m_wait_flip = m_wait_roll = 0.6f, m_pitch = m_roll = m_inverted = m_roll_time = 0, m_cube.clear();
                clear_long(height);
            };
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
                    m_cube.push_back({was, m_turn_at, m_turn_yaw, {m_turn_v[0], m_turn_v[1], m_turn_v[2]}, m_turn_deg});
                    while (m_cube.size() > 1 && m_now - m_cube.front().at > kCubeWindow) m_cube.erase(m_cube.begin());  // a long roll alone is older than the window
                    if (m_cube.size() >= 4 && steady(0)) cube();
                }
                m_turn = now_turn, m_turn_deg = std::fabs(w[a]) * dt, m_turn_off = 0, m_turn_at = m_now;
                m_turn_yaw = m_yaw_sum, std::copy(v, v + 3, m_turn_v);
            }
            if (const size_t n = m_cube.size(); n >= 2 && m_turn) {  // half a flip, a whole roll, half a flip; or the other way round
                const Turn &half = m_cube[n - 2], &whole = m_cube[n - 1];
                cube_soon = (m_turn - 1) / 2 == half.axis && half.degrees >= kCubeHalf && half.degrees < kCubeWhole && whole.degrees >= kCubeWhole &&
                            m_now - half.at <= kCubeWindow && steady(n - 2);
                if (cube_soon && m_turn_deg >= kCubeHalf) cube();
            }
        }

        // Split-S: rolled over, held, pulled through, and lower at the end; slowly, with a long glide, within kSlowSplitS. Pulled
        // over first it is an Immelmann, and with a whole roll a Barrel Roll
        const bool split = m_roll_in >= kOverFirst && std::fabs(m_roll) < 260 && m_inverted >= 0.08f && std::fabs(m_roll) >= 120 && std::fabs(m_pitch) >= 110 && m_inverted_at - height >= 3.5f;
        const bool slow_split = m_long_roll_in >= kOverFirst && std::fabs(m_long_roll) < 260 && m_long_t <= kSlowSplitS &&
                                m_long_inverted >= 0.08f && std::fabs(m_long_roll) >= 120 &&
                                std::fabs(m_long_pitch) >= 110 && m_long_inverted_at - height >= 3.5f;
        if (m_wait_flip == 0 && m_wait_roll == 0 && lies && (split || slow_split) && v[2] < 4) {
            award(SplitS);
            m_wait_flip = m_wait_roll = 0.7f;
            m_roll = m_pitch = m_inverted = m_roll_time = 0;
            clear_long(height);
            return;
        }
        // Immelmann: pulled over, rolled upright at the top, and higher at the end; slowly too, within kSlowSplitS
        const bool immel = m_inverted >= 0.08f && m_pitch >= 110 && std::fabs(m_roll) >= 120 && m_roll_in < kOverFirst && height - m_low >= kImmelClimb;
        const bool slow_immel = m_long_t <= kSlowSplitS && m_long_inverted >= 0.08f && m_long_pitch >= 110 && std::fabs(m_long_roll) >= 120 &&
                                m_long_roll_in < kOverFirst && height - m_long_low >= kImmelClimb;
        if (m_wait_flip == 0 && m_wait_roll == 0 && lies && (immel || slow_immel) && std::fabs(wy) < kImmelRate) {
            award(Immelmann);
            m_back[0] = m_back[1] = {};  // its half roll is no half of a Rewind
            m_wait_flip = m_wait_roll = 0.7f;
            m_roll = m_pitch = m_inverted = m_roll_time = 0;
            clear_long(height);
            return;
        }
        // Backwards Dive: it falls tail first, the nose up. It counts when the pilot caught it, and is no Power Dive too.
        if (v[2] < -kBackDive && forward < kTailFirst * speed && up[2] > -0.2f && p.altitude > 3) {
            m_tail += dt;
        } else if (m_tail > 0 && v[2] > -4) {
            if (m_tail >= kBackDiveHold && m_wait_tail == 0) award(BackwardsDive), m_wait_tail = m_wait_dive = 1.2f, m_diving = false, m_dive = m_wall = 0;
            m_tail = 0;
        } else if (forward > 0.3f * speed) {
            m_tail = 0;  // the nose came over: an ordinary dive
        }
        if (v[2] < -15 && p.altitude > 3) {
            if ((m_dive += dt) >= 0.9f) m_diving = true;
            if (about.wall >= 0 && about.wall < kWallDistance) m_wall += dt;
        } else if (m_diving && v[2] > -4 && upright && m_wait_dive == 0) {
            award(m_wall >= kWallTime ? BuildingDive : PowerDive);
            m_wait_dive = 1.2f, m_diving = false, m_dive = m_wall = 0;
        } else if (v[2] > -8 && !m_diving) {
            m_dive = m_wall = 0;
        }
        if (inverted && m_wait_yaw == 0 && std::fabs(m_yaw) >= 270) award(InvertedYaw), m_wait_yaw = 0.65f, m_yaw = 0;
        // Barani: a front flip with half a twist on the way.
        if (m_wait_flip == 0 && m_inverted >= 0.08f && m_pitch <= -300 && std::fabs(m_twist) >= kTwist) {
            award(Barani);
            m_wait_flip = 0.6f, m_wait_yaw = 0.5f, m_pitch = m_inverted = m_yaw = 0;
            m_low = m_high = height;
            clear_long(height);
        }
        // A flip pushed forward that ends flying backwards: over something and back under it, a Matty Flip. If it flew backwards
        // already when it began, it is a power loop without a view, a Blind Loop; at its end it may still come straight down.
        const auto loop = [&](float pitch, float came) { return pitch < 0 && came < -2 && leads < 2 ? BlindLoop : pitch < 0 && came > 2 && leads < -2 ? MattyFlip : PowerLoop; };
        // A slow, wide power loop: over the top, back to upright, higher on the way. A climb and a dive without the
        // turn have no pitch to sum.
        if (m_wait_flip == 0 && !cube_soon && upright && m_long_inverted >= 0.08f && std::fabs(m_long_pitch) >= 300 && m_long_high - m_long_low >= 4.5f &&
            (level >= 5.5f || loop(m_long_pitch, m_long_came) == BlindLoop) && !(m_long_pitch > 0 && forward < -2)) {
            if (const int t = loop(m_long_pitch, m_long_came); award(t), t != PowerLoop) m_wait_tail = 1.5f;
            m_wait_flip = 0.6f, m_pitch = m_inverted = 0;
            m_low = m_high = height;
            clear_long(height);
        }
        if (m_wait_flip == 0 && !cube_soon && m_inverted >= 0.08f && std::fabs(m_pitch) >= 300) {  // a hard flat turn pulls pitch too
            const int t = loop(m_pitch, m_came);
            const bool matty = t == MattyFlip || (m_pitch > 0 && forward < -2);
            award(matty ? MattyFlip : m_high - m_low >= 4.5f && (level >= 5.5f || t == BlindLoop) ? t : m_pitch > 0 ? BackFlip : FrontFlip);
            if (matty || t == BlindLoop) m_wait_tail = 1.5f;  // its way back down is no dive of its own
            m_wait_flip = 0.6f, m_pitch -= std::copysign(360.0f, m_pitch), m_inverted = 0;
            m_low = m_high = height;
            clear_long(height);
        }
        if (m_wait_roll == 0 && !cube_soon && m_rolled >= 0.03f && std::fabs(m_roll) >= 305) {
            if (forward < -2 && m_halved && m_now - m_halved_at <= kVannyTime) m_vanny = m_halved, m_vanny_at = m_now;
            m_halved = 0;
            award(spiral.is() ? BarrelRoll : m_roll_time < 0.45f ? SnapRoll : Roll);  // faster than about 700 degrees a second
            m_wait_roll = 0.55f, m_roll -= std::copysign(360.0f, m_roll), m_inverted = m_rolled = m_roll_time = 0;
            m_long_roll = 0;
        }
    }

private:
    // Where the nose points, ten times a second, while the drone flies sideways. After a whole turn: do the lines of sight
    // meet in one place, always ahead and about as far? Nothing has to stand there.
    struct Look {
        float px, py, x, y, turn;  // from where, which way, and degrees turned so far
    };
    struct Circle {  // an orbit so far
        std::vector<Look> looks;
        float off = 0, wait = 0;
    };
    template <class Award>
    bool orbit(Circle &o, int trick, float whole, float dt, const Pose &p, const float ahead[3], bool lies, float level, float height, const Award &award) {
        const float flat = std::hypot(ahead[0], ahead[1]);
        const bool sideways = lies && flat > 0.3f && level >= kOrbitSpeed &&
                              std::fabs(ahead[0] * p.velocity[0] + ahead[1] * p.velocity[1]) < kOrbitSide * flat * level;
        if (!sideways) {
            if ((o.off += dt) > 0.5f) o.looks.clear();
            return false;
        }
        std::vector<Look> &looks = o.looks;
        o.off = 0;
        if ((o.wait -= dt) > 0) return false;
        o.wait = 0.1f;
        Look now{p.position[0], p.position[1], ahead[0] / flat, ahead[1] / flat, 0};
        if (!looks.empty()) {
            const Look &l = looks.back();
            now.turn = l.turn + std::atan2(l.x * now.y - l.y * now.x, l.x * now.x + l.y * now.y) * 57.29578f;
        }
        looks.push_back(now);
        if (looks.size() > kOrbitLooks) looks.erase(looks.begin());
        if (std::fabs(looks.back().turn - looks.front().turn) < whole) return false;
        float a = 0, b = 0, c = 0, u = 0, w = 0;  // the point closest to all lines: [a b; b c] m = (u, w)
        for (const Look &l : looks) {
            const float xx = 1 - l.x * l.x, xy = -l.x * l.y, yy = 1 - l.y * l.y, px = l.px - now.px, py = l.py - now.py;
            a += xx, b += xy, c += yy, u += xx * px + xy * py, w += xy * px + yy * py;
        }
        const float det = a * c - b * b, n = float(looks.size());
        bool good = det > 0.01f * n * n;
        if (good) {
            const float mx = (c * u - b * w) / det + now.px, my = (a * w - b * u) / det + now.py;
            float away = 0, miss = 0, least = 1e9f, most = 0;
            for (const Look &l : looks) {
                const float dx = mx - l.px, dy = my - l.py, along = dx * l.x + dy * l.y, beside = dx * l.y - dy * l.x;
                away += along / n, miss += beside * beside / n, least = std::min(least, along), most = std::max(most, along);
            }
            good = away >= kOrbitNear && away <= kOrbitFar && std::sqrt(miss) <= kOrbitMiss * away && least > 0.4f * away && most < 1.8f * away;
            if (good) {
                award(trick);
                landed.back().position[0] = mx, landed.back().position[1] = my, landed.back().position[2] = height;
                looks.clear();
            }
        }
        while (!looks.empty() && std::fabs(looks.back().turn - looks.front().turn) >= whole) looks.erase(looks.begin());
        return good;
    }
    void forget() {  // what is beside the drone
        m_skim = 0, m_gap = false, m_sides.clear(), m_car = 0;
    }
    void clear(float height) {
        m_pitch = m_roll = m_yaw = m_idle = m_inverted = m_dive = m_knife = m_knife_off = m_roll_time = 0;
        m_low = m_high = m_inverted_at = height;
        m_diving = false;
        m_wall = m_spin = m_spin_off = m_hang = 0, m_spin_way = 0, m_fast = kStallTime + 1;
        m_twist = m_flicked = m_ride = m_ride_off = 0, m_flick = {}, m_orbit.looks.clear(), m_trippy.looks.clear();
        m_rolled = m_tail = m_half = m_half_off = 0, m_half_way = m_halved = m_vanny = 0;
        m_back[0] = m_back[1] = {};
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
        float degrees;
    };
    struct Back {  // a rewind on one axis, degrees
        float sum = 0, peak = 0, age = 0, other = 0;  // the turn so far, the furthest, seconds since, the other turns since
    };
    struct Flick {
        int axis = -1;  // 0 pitch, 1 roll, -1 none
        float way = 0, over = 0, back = 0, out_rate = 0, back_rate = 0, time = 0, hold = 0, other = 0;
    };
    Around m_near;
    std::vector<std::vector<double>> m_trail;  // x y z time, the last 1.2 s
    double m_now = 0;
    float m_skim = 0, m_pitch = 0, m_roll = 0, m_yaw = 0, m_idle = 0, m_inverted = 0, m_inverted_at = 0, m_low = 0, m_high = 0;
    float m_dive = 0, m_knife = 0, m_knife_off = 0, m_roll_time = 0, m_low_time = 0, m_grass_flip = 0, m_slide = 0, m_slide_off = 0;
    float m_wait_flip = 0, m_wait_roll = 0, m_wait_yaw = 0, m_wait_dive = 0, m_wait_gap = 0, m_wait_knife = 0, m_wait_slide = 0, m_wait_back = 0, m_wait_stall = 0;
    float m_wall = 0, m_spin = 0, m_spin_off = 0, m_fast = kStallTime + 1, m_fast_at = 0, m_hang = 0;
    int m_spin_way = 0;
    Back m_back[2];
    float m_twist = 0, m_flicked = 0, m_ride = 0, m_ride_off = 0, m_wait_flick = 0, m_wait_ride = 0;
    bool m_ground = false;  // this slide has its Grind
    float m_perch = 0, m_down = 0, m_off = 0, m_aloft = 0;  // seconds still on it, in contact, without, in the air before
    bool m_perch_good = false;
    double m_bounced = -10;
    int m_tap = None;  // a touch that may become one
    float m_tapped = 0, m_wait_tap = 0;
    float m_rolled = 0;  // seconds upside down by its bank, for a roll
    float m_edge = 0, m_edge_off = 0, m_tail = 0, m_wait_tail = 0, m_came = 0, m_long_came = 0, m_roll_in = 0, m_long_roll_in = 0;
    float m_half = 0, m_half_off = 0;  // degrees of the quick yaw turn that runs
    int m_half_way = 0, m_halved = 0, m_vanny = 0;  // the way of that turn, of the last half turn, of a Vanny Roll that waits for its second one
    double m_halved_at = 0, m_vanny_at = 0;
    Flick m_flick;
    Circle m_orbit, m_trippy;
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
