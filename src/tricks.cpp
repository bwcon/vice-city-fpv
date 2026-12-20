#include "tricks.h"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>

#include "hud.h"
#include "log.h"
#include "ui.h"
#include "world.h"

namespace tricks {
namespace {

std::string ini() { return fpvlog::mod_dir() + "\\ViceCityFPV.ini"; }

std::mutex g_mutex;  // the render thread draws the combo
Tracker g_tracker;
bool g_best_read = false;
std::chrono::steady_clock::time_point g_ticked;  // when the combo's clock last moved: the render thread runs on from it
unsigned g_pinged = 0;                           // landings take_ping() has told


// Eight probes across the way the drone flies: the sides of a gap, what is close for a skim, and a car passed close. A
// fast drone gets more at the left and the right, between where it was and is: it goes past a trunk between two frames.
Around look(const fpv_frame &f, float dt) {
    static uint32_t seen = 0;  // the car of the tick before, and where it was then: its speed
    static float seen_at[3] = {};
    const float *v = f.velocity, speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (speed < kGapSpeed) return seen = 0, Around{};
    const float a[3] = {v[0] / speed, v[1] / speed, v[2] / speed};
    const float flat = std::hypot(a[0], a[1]);
    const float side[3] = {flat > 0.05f ? a[1] / flat : 1, flat > 0.05f ? -a[0] / flat : 0, 0};
    const float up[3] = {side[1] * a[2] - side[2] * a[1], side[2] * a[0] - side[0] * a[2], side[0] * a[1] - side[1] * a[0]};
    const float reach = v[2] < -12 ? kWallDistance : 3;  // further in a dive: is it down a building?
    std::vector<std::vector<float>> points;
    uint32_t car = 0;
    float car_at[3] = {}, car_off = kMissDistance;
    const auto seen_point = [&](const float d[3], const fpv_raycast_hit &hit) {
        points.push_back({f.position[0] + d[0] * hit.distance, f.position[1] + d[1] * hit.distance, f.position[2] + d[2] * hit.distance,
                          hit.normal[0], hit.normal[1], hit.normal[2]});
    };
    for (int i = 0; i < 8; ++i) {
        const float c = std::cos(i * 0.785398f), s = std::sin(i * 0.785398f);
        const float d[3] = {side[0] * c + up[0] * s, side[1] * c + up[1] * s, side[2] * c + up[2] * s};
        fpv_raycast_hit_ex ex{};
        ex.struct_size = sizeof ex;
        if (!world::raycast_moving(nullptr, f.position, d, reach, &ex)) continue;
        const fpv_raycast_hit &hit = ex.hit;
        seen_point(d, hit);
        if (world::kind_of(hit.object_id) == world::Kind::Vehicle && (ex.flags & FPV_RAYCAST_HIT_POSE) && hit.distance <= car_off)
            car = hit.object_id, car_off = hit.distance, std::copy(ex.object_position, ex.object_position + 3, car_at);
    }
    const float step = speed * std::min(dt, 0.1f);
    const int between = std::min(int(step / 0.25f), 3);  // a probe every 25 cm
    for (int k = 1; k <= between; ++k)
        for (const float way : {1.0f, -1.0f}) {
            const float back = step * float(k) / float(between + 1), d[3] = {side[0] * way, side[1] * way, 0};
            const float from[3] = {f.position[0] - a[0] * back, f.position[1] - a[1] * back, f.position[2] - a[2] * back};
            fpv_raycast_hit hit{};
            if (world::raycast(nullptr, from, d, kGapDistance, &hit)) seen_point(d, hit);
        }
    Around out = around(points, f.position, v);
    if (car && car == seen && dt > 0) {  // the first sight has no speed yet
        float rel = 0, own = 0;
        for (int i = 0; i < 3; ++i) {
            const float u = (car_at[i] - seen_at[i]) / dt;
            rel += (v[i] - u) * (v[i] - u), own += u * u;
        }
        out.car_speed = std::sqrt(rel), out.car_own = std::sqrt(own);
    }
    out.car = car, out.car_near = car_off, seen = car;
    std::copy(car_at, car_at + 3, seen_at);
    return out;
}

// What the drone slides on, `below` metres under it and with this normal, ends 45 cm beside it: there it goes 30 cm or more
// down from where a slope would go on. A side with a wall or a kerb has no edge.
bool on_edge(const fpv_frame &f, float below, const float normal[3]) {
    constexpr float kBeside = 0.45f, kOver = 0.15f;
    const float *v = f.velocity, flat = std::hypot(v[0], v[1]), down[3] = {0, 0, -1};
    if (flat < 1 || normal[2] < 0.5f) return false;
    for (const float way : {1.0f, -1.0f}) {
        const float side[3] = {v[1] / flat * way, -v[0] / flat * way, 0}, over[3] = {f.position[0], f.position[1], f.position[2] + kOver};
        fpv_raycast_hit hit{};
        if (world::raycast(nullptr, over, side, kBeside, &hit)) continue;
        const float from[3] = {over[0] + side[0] * kBeside, over[1] + side[1] * kBeside, over[2]};
        const float slope = (normal[0] * side[0] + normal[1] * side[1]) / normal[2] * kBeside;  // so much lower it is there
        const float reach = kOver + below + slope + 0.3f;
        if (reach > 0 && !world::raycast(nullptr, from, down, reach, &hit)) return true;
    }
    return false;
}

// The drone stands on something high and narrow, or at its edge: within 45 cm to some side it goes down a metre or more.
bool on_perch(const fpv_frame &f) {
    constexpr float kBeside = 0.45f, kOver = 0.15f, kDrop = 1, down[3] = {0, 0, -1};
    static float at[3] = {};  // asked again only after it moved
    static bool last = false;
    if (std::fabs(f.position[0] - at[0]) + std::fabs(f.position[1] - at[1]) + std::fabs(f.position[2] - at[2]) < 0.05f) return last;
    std::copy(f.position, f.position + 3, at), last = false;
    fpv_raycast_hit hit{};
    const float below = world::raycast(nullptr, f.position, down, kSlideNear, &hit) ? hit.distance : 0.1f;
    const float over[3] = {f.position[0], f.position[1], f.position[2] + kOver};
    for (int i = 0; i < 8 && !last; ++i) {
        const float side[3] = {std::cos(i * 0.785398f), std::sin(i * 0.785398f), 0};
        if (world::raycast(nullptr, over, side, kBeside, &hit)) continue;  // a wall there
        const float from[3] = {over[0] + side[0] * kBeside, over[1] + side[1] * kBeside, over[2]};
        last = !world::raycast(nullptr, from, down, kOver + below + kDrop, &hit);
    }
    return last;
}

std::string commas(int n) {
    std::string s = std::to_string(n);
    for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(size_t(i), ",");
    return s;
}

struct Piece {
    const char *name;
    float x, y, w, h;  // in combo.png
};
constexpr Piece kBadge{"", 0, 0, 429, 360}, kCracked{"", 431, 0, 640, 258}, kBrush{"", 0, 561, 360, 186},
    kWord{"", 362, 561, 345, 157}, kPoints{"", 709, 561, 250, 145}, kBailed{"", 961, 561, 264, 120};
constexpr Piece kTimes[10] = {{"", 1715, 0, 190, 197}, {"", 0, 362, 212, 197}, {"", 214, 362, 212, 197}, {"", 428, 362, 212, 197}, {"", 642, 362, 212, 197},
                              {"", 856, 362, 212, 197}, {"", 1070, 362, 208, 197}, {"", 1280, 362, 215, 197}, {"", 1497, 362, 215, 197}, {"", 1714, 362, 257, 197}};
constexpr Piece kTags[TrickCount] = {  // written by tools/make_badges.py
    {}, {"", 0, 749, 193, 96}, {"", 195, 749, 188, 96}, {"", 385, 749, 164, 96}, {"", 551, 749, 259, 96},
    {"", 812, 749, 250, 96}, {"", 1064, 749, 202, 96}, {"", 1268, 749, 202, 96}, {"", 1472, 749, 191, 96}, {"", 1665, 749, 199, 96},
    {"", 1866, 749, 169, 96}, {"", 0, 847, 175, 96}, {"", 177, 847, 166, 96}, {"", 345, 847, 213, 96}, {"", 560, 847, 166, 96},
    {"", 728, 847, 216, 96}, {"", 946, 847, 210, 96}, {"", 1158, 847, 151, 96}, {"", 1311, 847, 276, 96}, {"", 1589, 847, 166, 96},
    {"", 1757, 847, 265, 96}, {"", 0, 945, 219, 96}, {"", 221, 945, 167, 96}, {"", 390, 945, 240, 96}, {"", 632, 945, 220, 96},
    {"", 854, 945, 211, 96}, {"", 1067, 945, 339, 96}, {"", 1408, 945, 226, 96}, {"", 1636, 945, 305, 96}, {"", 0, 1043, 198, 96},
    {"", 200, 1043, 195, 96}, {"", 397, 1043, 175, 96}, {"", 574, 1043, 167, 96}, {"", 743, 1043, 207, 96}, {"", 952, 1043, 233, 96},
};

ImU32 white(float a) { return IM_COL32(255, 255, 255, int(255 * std::clamp(a, 0.0f, 1.0f))); }

// The wheel: a carousel on the left side of a circle whose middle is off the picture at the right. Its angle, in
// cards, follows the newest card on a critically damped spring: a landing turns it one card up, smooth, no overshoot.
// Render thread only.
struct Wheel {
    float at = 0, speed = 0;
    bool was_live = false;
    std::chrono::steady_clock::time_point drawn;
    float turn(const std::vector<Entry> &chain, bool live) {
        const auto now = std::chrono::steady_clock::now();
        const float dt = std::clamp(std::chrono::duration<float>(now - drawn).count(), 0.0f, 0.1f), target = float(chain.size()) - 1;
        drawn = now;
        if ((live && !was_live) || at > target + 0.5f) at = target - 1, speed = 0;  // a new chain: its first card comes in from below
        was_live = live;
        constexpr float w = 18, step = 1 / 240.0f;  // rad/s: settles in about 0.3 s
        for (float t = 0; t < dt; t += step) {
            const float h = std::min(step, dt - t);
            speed += (w * w * (target - at) - 2 * w * speed) * h, at += speed * h;
        }
        return at;
    }
} g_wheel;

}  // namespace

Pose pose_of(const fpv_frame &f) {
    Pose p{};
    p.armed = f.flags & FPV_DRONE_ARMED, p.on_ground = f.flags & FPV_DRONE_ON_GROUND, p.crashed = f.flags & FPV_DRONE_CRASHED;
    // a touch in a tight gap is no crash, and the belly on a wall or a ceiling can be a trick
    float ahead[3], up[3];
    axis(f.rotation, 1, ahead), axis(f.rotation, 2, up);
    for (uint32_t i = 0; i < std::min<uint32_t>(f.impact_count, FPV_MAX_IMPACTS); ++i) {
        const fpv_impact &m = f.impacts[i];
        const int tap = world::kind_of(m.object_id) == world::Kind::Ped ? None : tap_of(m.normal, m.speed, up);
        if (tap) p.tap = tap;
        else p.hit |= m.speed > 3;
    }
    const float *const look = f.camera.forward;
    const auto along = [&](const float a[3]) { return look[0] * a[0] + look[1] * a[1] + look[2] * a[2]; };
    p.uptilt = std::clamp(std::atan2(along(up), along(ahead)) * 57.29578f, 0.0f, 70.0f);
    std::copy(f.rotation, f.rotation + 4, p.rotation);
    std::copy(f.angular_velocity, f.angular_velocity + 3, p.spin);
    std::copy(f.velocity, f.velocity + 3, p.velocity);
    std::copy(f.position, f.position + 3, p.position);
    p.altitude = f.altitude < 0 ? 100 : f.altitude;  // nothing below: high up
    p.throttle = f.channels[2];
    return p;
}

void tick(const fpv_frame &f, float dt, bool counting) {
    if (f.flags & FPV_DRONE_PAUSED) return;  // the same frame again and again, with its spin
    const bool wanted = counting;             // also with the display off: a challenge needs them
    Pose p = pose_of(f);
    const Around about = wanted && p.armed && !p.on_ground ? look(f, dt) : Around{};
    const float speed = std::sqrt(f.velocity[0] * f.velocity[0] + f.velocity[1] * f.velocity[1] + f.velocity[2] * f.velocity[2]);
    // ponytail: p.grass stays false, so Lawn Mower never counts. _GET_GROUND_Z_AND_MATERIAL_FOR_3D_COORD (0x004F7197441A49C1)
    // faults with the arguments we guessed; it needs its real ones first.
    // what it slides on or under, while it could be a slide
    if (wanted && !p.crashed && (!p.armed || p.throttle < kSlideThrottle) && speed >= kSlideEnd)
        for (const float way : {-1.0f, 1.0f}) {
            const float d[3] = {0, 0, way};
            fpv_raycast_hit hit{};
            const bool seen = world::raycast(nullptr, f.position, d, kSlideNear, &hit);
            if (seen) p.surface = p.surface < 0 ? hit.distance : std::min(p.surface, hit.distance);
            if (way < 0 && (seen || p.on_ground)) {
                const float flat[3] = {0, 0, 1};
                p.edge = on_edge(f, seen ? hit.distance : 0.1f, seen ? hit.normal : flat);
            }
        }
    p.perch = wanted && p.on_ground && !p.crashed && speed < 2 && on_perch(f);
    int best = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_best_read) g_best_read = true, g_tracker.combo.best = GetPrivateProfileIntA("Freestyle", "HighScore", 0, ini().c_str());
        if (!wanted) return g_tracker.drop(), g_tracker.combo.tick(dt);  // what was banked last still fades out
        const int before = g_tracker.combo.best;
        const size_t had = g_tracker.landed.size();
        g_tracker.step(dt, p, about);
        g_ticked = std::chrono::steady_clock::now();
        for (size_t i = had; i < g_tracker.landed.size(); ++i) {
            const int t = g_tracker.landed[i].trick;
            const Tracker::Spiral &s = g_tracker.spiral;
            if (t == Roll || t == SnapRoll || t == BarrelRoll) fpvlog::write("trick: %s (to the side %.1f m/s, back to %.1f, throttle cut %.2f s)", name(t), s.most, std::fabs(s.side), s.cut);
            else fpvlog::write("trick: %s", name(t));
        }
        if (g_tracker.combo.best > before) best = g_tracker.combo.best;
    }
    if (best) WritePrivateProfileStringA("Freestyle", "HighScore", std::to_string(best).c_str(), ini().c_str());
}

std::vector<Landed> take() {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<Landed> out;
    out.swap(g_tracker.landed);
    return out;
}

void reset() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_tracker.drop();
}

void start_run() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_tracker.drop();
    g_tracker.combo.total = 0;
}

bool take_ping() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_pinged > g_tracker.combo.landings) g_pinged = g_tracker.combo.landings;
    if (g_pinged == g_tracker.combo.landings) return false;
    ++g_pinged;
    return true;
}

int score() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_tracker.combo.total + g_tracker.combo.score();
}

float tag(ImDrawList *dl, render::api_runtime *runtime, int trick, int count, float x, float y, float h, float alpha) {
    if (trick <= 0 || trick >= TrickCount) return 0;
    const Piece p = kTags[trick];
    const std::string more = count > 1 ? "x" + std::to_string(count) : "";
    float w = p.w * h / 96;
    if (!p.w || !ui::picture(dl, runtime, "combo", p.x, p.y, p.w, p.h, x, y - h / 2, w, h, white(alpha))) {  // no picture: a tag like the others
        std::string text = name(trick);
        for (char &c : text) c = char(std::toupper(uint8_t(c)));
        const float size = h * 0.62f, lean = h * 0.22f;
        w = ui::width(ui::ExtraBoldItalic, size, text.c_str()) + h * 0.7f;
        const auto slab = [&](float grow, ImU32 c) {
            const ImVec2 q[4] = {{x + lean - grow, y - h * 0.38f - grow}, {x + w + grow, y - h * 0.38f - grow}, {x + w - lean + grow, y + h * 0.38f + grow}, {x - grow, y + h * 0.38f + grow}};
            dl->AddConvexPolyFilled(q, 4, c);
        };
        const int a = int(255 * alpha);
        slab(h * 0.05f, IM_COL32(14, 8, 18, a));
        slab(0, level(trick) == 2 ? IM_COL32(240, 45, 130, a) : level(trick) == 1 ? IM_COL32(246, 184, 34, a) : IM_COL32(52, 176, 84, a));
        ui::text(dl, runtime, ui::ExtraBoldItalic, x + w / 2, y - size * 0.55f, size, 0.5f, white(alpha), text.c_str(), 1);
    }
    if (!more.empty()) ui::text(dl, runtime, ui::ExtraBoldItalic, x + w + h * 0.08f, y - h * 0.3f, h * 0.6f, 0, white(alpha), more.c_str(), 1), w += h * 0.14f + ui::width(ui::ExtraBoldItalic, h * 0.6f, more.c_str());
    return w;
}

bool wheel() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return hud::on(hud::Tricks) && g_tracker.combo.phase != Phase::Idle;
}

// The art and the score at the top left are LeonidaFPV's (Osd.hx); the wheel of cards at the right is new here.
void draw(ImDrawList *dl, render::api_runtime *runtime, const render::Rect &r) {
    Combo c;
    std::chrono::steady_clock::time_point ticked;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        c = g_tracker.combo, ticked = g_ticked;
    }
    if (!hud::on(hud::Tricks) || (c.phase == Phase::Idle && c.score_timer <= 0)) return;
    const float sc = std::min(r.h() / 1080, r.w() / 1920), art = sc * 0.6f, left = r.x0 + 48 * sc;
    const auto piece = [&](const Piece &p, float x, float y, float k, float alpha = 1, float degrees = 0, float part = 1, ImU32 tint = 0) {
        ui::picture(dl, runtime, "combo", p.x, p.y, p.w * part, p.h, x, y, p.w * part * k, p.h * k, tint ? tint : white(alpha), degrees);
    };
    const auto number = [&](float x, float y, float size, const std::string &s, ImU32 col, float align = 0.5f) {
        ui::text(dl, runtime, ui::ExtraBoldItalic, x, y - size * 0.6f, size * 1.2f, align, col, s.c_str(), 1);
    };

    float y = r.y0 + 150 * sc;
    if (c.total > 0 && c.score_timer > 0) {
        const bool high = c.phase == Phase::Idle && c.score_timer < 2.3f;
        const std::string text = high ? (c.total >= c.best ? "NEW HIGH SCORE " : "HIGH SCORE ") + commas(c.best) : "SCORE " + commas(c.total);
        ui::text(dl, runtime, ui::ExtraBold, left, y, 40 * sc, 0, high ? IM_COL32(255, 138, 61, int(255 * std::min(c.score_timer / 0.6f, 1.0f))) : white(1), text.c_str(), 1);
    }

    // The wheel at the right edge, its middle off the picture: the newest card at its left, large, the ones before it up
    // the rim, smaller and fainter. The rim is the combo timer, which drains, its notches turning with the wheel. In the
    // hub, right of the rim: the multiplier and the points, or what became of them.
    const float now = c.clock + std::min(std::chrono::duration<float>(std::chrono::steady_clock::now() - ticked).count(), 0.1f);
    const bool live = c.phase == Phase::Live, banked = c.phase == Phase::Bank && !c.last.empty(), lost = c.phase == Phase::Bail && !c.last.empty();
    const std::vector<Entry> &chain = live ? c.chain : c.last;
    const float wheel = g_wheel.turn(chain, live);
    const float radius = 290 * sc, mid = r.y0 + r.h() * 0.47f, hub = r.x1 - 124 * sc;  // above the race clock
    const ImVec2 o0(r.x1 + 12 * sc, mid);
    const auto on = [&](float rad, float a) { return ImVec2(o0.x - rad * std::cos(a), o0.y - rad * std::sin(a)); };  // a: up from the left
    if (live || banked || lost) {
        const float card = 74 * sc;  // a card's height; the current one kBig times that
        constexpr float kBig = 1.9f, kTop = 1.15f, kBottom = -0.5f;  // the rim's ends, radians
        const auto angle = [](float o) { return 0.24f * o + 0.17f * std::clamp(o, -1.0f, 1.0f); };  // of a card; more room beside the big one
        const float gone = live ? 0 : now - c.ended;  // since the bank or the bail
        const float th = 14 * sc, full = std::clamp(c.timer / kWindow, 0.0f, 1.0f);
        if (live) {
            constexpr int kParts = 48;
            const auto band = [&](float a0, float a1, ImU32 col, float grow) {
                const ImVec2 q[4] = {on(radius + th / 2 + grow, a0), on(radius + th / 2 + grow, a1), on(radius - th / 2 - grow, a1), on(radius - th / 2 - grow, a0)};
                dl->AddQuadFilled(q[0], q[1], q[2], q[3], col);
            };
            const auto at = [&](float t) { return kBottom + (kTop - kBottom) * t; };
            for (int k = 0; k < kParts; ++k) {
                const float t0 = float(k) / kParts, t1 = float(k + 1) / kParts;
                band(at(t0), at(t1), IM_COL32(20, 12, 30, 170), 3 * sc);  // the track
                if (t0 >= full) continue;
                const float e = std::min(t1, full), m = (t0 + e) / 2;
                band(at(t0), at(e), IM_COL32(255, 61 + int(99 * m), 139 - int(79 * m), 70), 4 * sc);  // glow
                band(at(t0), at(e), IM_COL32(255, 61 + int(99 * m), 139 - int(79 * m), 255), 0);
            }
            for (int k = -12; k <= 12; ++k) {  // notches, two a card
                const float a = angle((float(k) - (wheel * 2 - std::floor(wheel * 2))) / 2);
                if (a < kBottom || a > kTop) continue;
                dl->AddLine(on(radius - th / 2 - 2 * sc, a), on(radius + th / 2 + 2 * sc, a), IM_COL32(20, 12, 30, 220), std::max(1.5f, 2.5f * sc));
            }
            const ImVec2 base = on(radius + th / 2 + 4 * sc, 0);  // the payline, pointing at the current card
            dl->AddTriangleFilled(ImVec2(base.x, base.y + 9 * sc), ImVec2(base.x - 12 * sc, base.y), ImVec2(base.x, base.y - 9 * sc), IM_COL32(255, 255, 255, 235));
        }
        std::vector<size_t> order(chain.size());  // the furthest first, the newest last: on top
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return a + 1 != chain.size() && (b + 1 == chain.size() || std::fabs(wheel - float(a)) > std::fabs(wheel - float(b)));
        });
        for (size_t i : order) {
            const float o = wheel - float(i), d = std::fabs(o);  // cards from the payline, up is more
            if (o < -1 || o > 4) continue;
            const bool newest = i + 1 == chain.size();
            // it swells and falls back as it comes in, over 0.35 s (Combo::flash counts down from 0.6)
            const float burst = newest && live ? std::sin(3.14159f * std::clamp((0.55f - c.flash) / 0.35f, 0.0f, 1.0f)) : 0;
            float h = card * std::max(0.4f, 1 - 0.13f * d) * (1 + (kBig - 1) * std::clamp(1 - d, 0.0f, 1.0f)) * (1 + 0.25f * burst);
            float alpha = (o < 0 ? std::min(2 + 2 * o, 1.0f) : std::max(0.3f, 1 - 0.2f * d)) * (o > 3 ? 4 - o : 1);
            const ImVec2 rim = on(radius + 36 * sc, angle(o));  // the middle of the card's right edge
            float cy = rim.y, w = tag(dl, runtime, chain[i].trick, chain[i].count, -r.w() * 4, cy, h, 0), x = rim.x - w;  // drawn far off: only its width
            if (banked) {  // a flash, then into the badge in the hub
                const float t = std::clamp((gone - 0.15f) / 0.45f, 0.0f, 1.0f), e = t * t;
                if (gone < 0.15f) {
                    const float glow = 1 - gone / 0.15f;
                    dl->AddRectFilled(ImVec2(x - 6 * sc, cy - h * 0.45f), ImVec2(x + w + 6 * sc, cy + h * 0.45f), IM_COL32(255, 255, 255, int(90 * glow * alpha)), 8 * sc);
                }
                x += (hub - x) * e, cy += (mid - cy) * e, h *= 1 - 0.8f * e, alpha *= 1 - t;
            } else if (lost) {  // they drop
                const float fall = gone * gone * 2600 * sc;
                cy += fall * (1 + 0.15f * float(i % 3)), x += gone * 60 * sc * (float(i % 2) - 0.5f), alpha *= std::max(1 - gone / 0.9f, 0.0f);
            }
            if (alpha <= 0.01f) continue;
            if (newest && live) {  // the glow behind the current card, white-hot as it lands
                for (int k = 5; k >= 1; --k)
                    dl->AddRectFilled(ImVec2(x - k * 6 * sc, cy - h * 0.38f - k * 6 * sc), ImVec2(x + w + k * 6 * sc, cy + h * 0.38f + k * 6 * sc),
                                      IM_COL32(255, 61 + int(150 * burst), 139 + int(80 * burst), int((15 + 25 * burst) * alpha * (6 - k) / 2)), h * 0.3f + k * 6 * sc);
            }
            tag(dl, runtime, chain[i].trick, chain[i].count, x, cy, h, alpha);
        }
    }
    if (live) {
        const Piece &m = kTimes[c.multiplier() - 1];
        const float pop = art * (1 + 0.4f * c.flash);
        piece(kWord, hub - kWord.w / 2 * art * 0.85f, mid - 144 * sc, art * 0.85f);
        piece(m, hub - m.w / 2 * pop, mid - m.h / 2 * pop, pop);
        piece(kPoints, hub - kPoints.w / 2 * art, mid + 66 * sc, art);
        number(hub, mid + 66 * sc + kPoints.h / 2 * art, 50 * art, commas(c.score()), white(1));
    } else if (c.phase == Phase::Bank) {
        const float a = std::min(c.show * 1.5f, 1.0f), k = art * (c.show > 1.7f ? 1 + (c.show - 1.7f) * 0.6f : 1), cy = mid - 30 * sc;
        piece(kBadge, hub - kBadge.w / 2 * k, cy - kBadge.h / 2 * k, k, a);
        const Piece &m = kTimes[std::clamp(c.result_mult, 1, 10) - 1];
        piece(m, hub - m.w / 2 * k * 0.86f, cy - 100 * k, k * 0.86f, a);
        piece(kWord, hub - kWord.w / 2 * k * 0.61f, cy + 50 * k, k * 0.61f, a);
        piece(kBrush, hub - kBrush.w / 2 * art, cy + 100 * sc, art, a);
        number(hub, cy + 100 * sc + kBrush.h / 2 * art, 58 * art, "+" + commas(c.result), white(a));
    } else if (c.phase == Phase::Bail) {
        const float a = std::min(c.show * 2.5f, 1.0f), cx = r.x1 - 30 * sc - kCracked.w / 2 * art;
        piece(kCracked, cx - kCracked.w / 2 * art, mid - kCracked.h / 2 * art, art, a, -6);
        piece(kBailed, cx - kBailed.w / 2 * art, mid - kBailed.h / 2 * art, art, a, -6);
        const std::string points = commas(c.result);
        const float w = ui::width(ui::ExtraBoldItalic, 60 * art, points.c_str()), ly = mid + 120 * sc;
        number(cx + w / 2, ly, 50 * art, points, IM_COL32(184, 188, 196, int(255 * a)), 1);
        dl->AddLine(ImVec2(cx - w / 2 - 14 * art, ly + 10 * art), ImVec2(cx + w / 2 + 14 * art, ly - 10 * art), IM_COL32(255, 61, 139, int(255 * a)), std::max(2.0f, 6 * art));
    }
}

}  // namespace tricks
