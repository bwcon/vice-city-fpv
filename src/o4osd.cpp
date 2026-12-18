#include "o4osd.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

#include "hud.h"
#include "keys.h"
#include "ui.h"

namespace o4osd {
namespace {

constexpr int kWhite = 0xFFFFFF, kOrange = 0xE88318, kRed = 0xE31B23, kRecord = 0xF31628, kCard = 0x1D2022, kCyan = 0x22D3EE;

ImU32 colour(int rgb, float alpha = 1) { return IM_COL32(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255, int(alpha * 255 + 0.5f)); }

// The icons, x y x y, in the units of the drawings they were made from.
constexpr float kCraft[] = {2.99, 22, 12, 17.82, 21.01, 22, 12, 2};      // 24 x 24
constexpr float kBars[4][8] = {{0, 17.5, 6.8, 17.5, 6.8, 8.6, 0, 10.5},  // 34 x 18
                               {8.8, 17.5, 15.6, 17.5, 15.6, 6.1, 8.8, 8},
                               {17.6, 17.5, 24.4, 17.5, 24.4, 3.6, 17.6, 5.5},
                               {26.4, 17.5, 33.2, 17.5, 33.2, 1.1, 26.4, 3}};
// 186 x 104: the frame's outline, then its opening's, and back along the same way so that it is one outline.
constexpr float kGoggles[] = {
    36.61,  0.09,   35.08,  0.55,   33.71,  1.38,   8.24,   21.51,  7.42,   22.28,  6.75,   23.18,  6.27,   24.17,  5.98,   25.25,
    0.18,   58.52,  0.19,   59.59,  0.39,   60.63,  1.02,   62.10,  23.92,  100.56, 24.90,  101.82, 25.55,  102.38, 26.28,  102.85,
    27.88,  103.47, 29.62,  103.64, 30.51,  103.55, 63.39,  97.67,  79.07,  103.28, 80.12,  103.58, 81.23,  103.67, 104.21, 103.67,
    105.31, 103.58, 106.37, 103.28, 122.04, 97.67,  154.95, 103.55, 155.92, 103.64, 156.89, 103.59, 157.82, 103.39, 158.71, 103.07,
    159.54, 102.62, 160.30, 102.04, 160.97, 101.36, 161.53, 100.56, 184.42, 62.10,  184.88, 61.14,  185.17, 60.11,  185.27, 59.05,
    185.19, 57.99,  179.45, 25.25,  179.16, 24.17,  178.68, 23.18,  178.03, 22.28,  177.22, 21.51,  151.73, 1.38,   150.36, 0.55,
    148.83, 0.09,   147.76, 0,      37.68,  0,
    39.63,  11.54,  145.81, 11.54,  168.15, 29.17,  173.20, 58.00,  153.24, 91.52,  122.71, 86.08,  121.54, 85.97,  120.60, 86.04,
    119.38, 86.34,  103.22, 92.16,  82.22,  92.16,  66.06,  86.34,  64.95,  86.07,  64.01,  85.97,  62.75,  86.08,  32.20,  91.52,
    12.24,  58.00,  17.28,  29.17,
    39.63,  11.54,  37.68,  0};
constexpr int kFrame = 51, kOpening = 18;  // points of the two outlines
constexpr float kLenses[] = {41.50,  20.99, 25.75,  32.49, 21.82,  55.53, 37.57,  82.43, 65.15,  78.57, 84.83,  51.69,
                             100.58, 51.69, 120.28, 78.57, 147.88, 82.43, 163.64, 55.53, 159.69, 32.49, 143.94, 20.99};

struct Pen {
    ImDrawList *dl;
    render::api_runtime *runtime;
    float k;  // the size of a pixel of the 1080p design

    float s(float px) const { return px * k; }

    static float line(ui::Font font, float px) { return (font == ui::OpenSans ? 1.362f : 1.574f) * px; }  // Flash's textHeight
    // Text as the original places it: `top` is the top of Flash's line, which is higher than ui::text's. Returns the width.
    float text(ui::Font font, float x, float top, float px, float align, ImU32 col, const char *t, float shadow = 1) const {
        const float ascent = font == ui::OpenSans ? 1.069f : 1.135f;
        ui::text(dl, runtime, font, x, top + s(1.6f) + (ascent - 0.85f) * px, px, align, col, t, shadow);
        return ui::width(font, px, t);
    }
    template <size_t N>
    void fill(const float (&points)[N], float x, float y, float scale, ImU32 col) const {
        constexpr int n = int(N / 2);
        float area = 0;
        for (int i = 0, j = n - 1; i < n; j = i++) area += points[j * 2] * points[i * 2 + 1] - points[i * 2] * points[j * 2 + 1];
        ImVec2 p[n];
        for (int i = 0; i < n; ++i) {
            const int from = area > 0 ? i : n - 1 - i;  // ImGui wants them clockwise
            p[i] = ImVec2(x + points[from * 2] * scale, y + points[from * 2 + 1] * scale);
        }
        dl->AddConcavePolyFilled(p, n, col);
    }
    void rect(float x, float y, float w, float h, float round, ImU32 col) const {
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), col, round, 0);
    }
    void disc(float x, float y, float r, ImU32 col) const { dl->AddCircleFilled(ImVec2(x, y), r, col, 24); }
};

template <size_t N>
void icon(const Pen &d, const float (&points)[N], float x, float y, float scale, int rgb, float alpha) {
    d.fill(points, x + d.s(1.3f), y + d.s(1.5f), scale, colour(0, alpha * 0.45f));
    d.fill(points, x, y, scale, colour(rgb, alpha));
}

void goggles(const Pen &d, float x, float y, float scale) {
    constexpr int n = int(std::size(kGoggles) / 2);
    static_assert(n == kFrame + kOpening + 2);
    // A soft edge would show where the frame's outline meets itself. So the fill has a hard one, and lines soften the outside.
    const ImDrawListFlags was = d.dl->Flags;
    d.dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
    icon(d, kGoggles, x, y, scale, kWhite, 1);
    d.dl->Flags = was;
    ImVec2 p[n];
    for (int i = 0; i < n; ++i) p[i] = ImVec2(x + kGoggles[i * 2] * scale, y + kGoggles[i * 2 + 1] * scale);
    d.dl->AddPolyline(p, kFrame, colour(kWhite), ImDrawFlags_Closed, 1);
    d.dl->AddPolyline(p + kFrame, kOpening, colour(kWhite), ImDrawFlags_Closed, 1);
    icon(d, kLenses, x, y, scale, kWhite, 1);
}

// The middle of the picture: a short cross with an open centre.
void crosshair(const Pen &d, float x, float y) {
    const float from = d.s(7), len = d.s(13), thick = std::max(d.s(2.2f), 1.0f);
    for (int pass = 0; pass < 2; ++pass) {
        const float by = pass ? 0 : std::max(d.s(1.3f), 1.0f);  // the shadow first
        const ImU32 col = pass ? colour(kWhite, 0.9f) : colour(0, 0.45f);
        const float cx = x + by, cy = y + by;
        for (const float side : {-1.0f, 1.0f}) {
            const float at = side < 0 ? -from - len : from;
            d.rect(cx + at, cy - thick * 0.5f, len, thick, 0, col);
            d.rect(cx - thick * 0.5f, cy + at, thick, len, 0, col);
        }
    }
}

// The camera's angle on a rail at the right edge.
void ladder(const Pen &d, float right, float top, float degrees) {
    constexpr int kTicks = 53;
    const float left = right - d.s(106), w = d.s(26), y0 = top + d.s(228), h = d.s(610), cx = left + w * 0.5f;
    for (int i = 0; i < kTicks; ++i) {
        const bool big = i % 10 == 2, middle = i % 5 == 2;
        const float y = y0 + h * i / (kTicks - 1), tw = d.s(big ? 24 : middle ? 17 : 10), th = d.s(big ? 2.2f : 1.8f), alpha = big ? 1 : 0.85f;
        d.rect(cx - tw * 0.5f + d.s(1.2f), y - th * 0.5f + d.s(1.4f), tw, th, 0, colour(0, alpha * 0.45f));
        d.rect(cx - tw * 0.5f, y - th * 0.5f, tw, th, 0, colour(kWhite, alpha));
    }
    const float y = y0 + h * std::clamp((75 - degrees) / 160, 0.04f, 0.96f), r = d.s(9), x = left + w - d.s(4) - r, px = d.s(29);
    d.disc(x + d.s(1.2f), y + d.s(1.4f), r, colour(0, 0.45f));
    d.disc(x, y, r, colour(kWhite));
    char t[16];
    std::snprintf(t, sizeof t, "%d°", int(std::lround(degrees)));
    d.text(ui::BoldItalic, x - r - d.s(18), y - Pen::line(ui::BoldItalic, px) * 0.54f, px, 1, colour(kWhite), t);
}

enum Severity { None, Neutral, Info, Ok, Disarmed, Warn, Critical };
struct Style {
    int text, back, border, bar;
    float alpha;
};
constexpr Style kStyles[] = {{},
                             {kWhite, kCard, kWhite, kWhite, 0.82f},
                             {kWhite, kCard, kCyan, kCyan, 0.90f},
                             {0xD1FAE5, 0x10281A, 0x34D399, 0x34D399, 0.90f},
                             {0xFEF08A, 0x2E2206, 0xFBBF24, 0xFBBF24, 0.90f},
                             {kWhite, kCard, kOrange, kOrange, 0.90f},
                             {kWhite, kRed, 0xFF8A8E, kWhite, 0.94f}};

// A message card with its lower right corner at `right`, `bottom`. Returns its top.
float card(const Pen &d, float right, float bottom, Severity sev, const std::string &message) {
    const Style &style = kStyles[sev];
    const bool pill = sev == Neutral || sev == Ok || sev == Disarmed;
    const float px = d.s(sev == Info ? 19.5f : 21), widest = d.s(640), pad_x = d.s(sev == Neutral ? 14 : 20),
                pad_y = d.s(sev == Neutral ? 10 : 12), bar = d.s(sev == Info ? 5 : 6), gap = d.s(sev == Neutral ? 10 : 14);
    const float around = pad_x * 2 + bar + gap;
    std::vector<std::string> lines(1);
    for (size_t i = 0; i < message.size();) {  // word by word
        const size_t end = std::min(message.find(' ', i), message.size());
        const std::string word = message.substr(i, end - i), longer = lines.back().empty() ? word : lines.back() + " " + word;
        if (!lines.back().empty() && ui::width(ui::OpenSans, px, longer.c_str()) > widest - around) lines.push_back(word);
        else lines.back() = longer;
        i = end + 1;
    }
    float w = 0;
    for (const std::string &l : lines) w = std::max(w, ui::width(ui::OpenSans, px, l.c_str()));
    const float least = d.s(sev == Neutral ? 60 : pill ? 72 : sev == Info ? 420 : 260);
    w = std::clamp(w + around + d.s(sev == Neutral ? 0 : pill ? 2 : 12), least, widest);
    const float pitch = px * 1.02f, text_h = Pen::line(ui::OpenSans, px) + pitch * (lines.size() - 1);
    const float content = std::max(d.s(sev == Info ? 26 : 28), text_h + d.s(4)), h = pad_y * 2 + content, x = right - w, y = bottom - h;
    d.rect(x, y, w, h, d.s(4), colour(style.back, style.alpha));
    d.dl->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), colour(style.border, sev == Info ? 0.35f : 0.55f), d.s(4), 0, std::max(d.s(1.2f), 1.0f));
    const float bar_h = std::min(d.s(28), content);
    d.rect(x + pad_x, y + (h - bar_h) * 0.5f, bar, bar_h, d.s(1.5f), colour(style.bar));
    for (size_t i = 0; i < lines.size(); ++i)
        d.text(ui::OpenSans, x + pad_x + bar + gap, y + (h - text_h) * 0.48f - d.s(1.6f) + pitch * i, px, 0, colour(style.text, 0.98f), lines[i].c_str(), 0);
    return y;
}

// Betaflight's arming flags ("THROTTLE ANGLE") as one line for the pilot, "" when nothing real is in the way.
std::string arming_reason(const char *raw) {
    const std::string all = std::string(" ") + raw + " ";
    auto any = [&](std::initializer_list<const char *> words) {
        for (const char *w : words)
            if (all.find(std::string(" ") + w + " ") != std::string::npos) return true;
        return false;
    };
    if (any({"RXLOSS", "NO_RX", "RX_FAILSAFE"})) return "No RC signal. Check controller connection";
    if (any({"THROTTLE"})) return "Lower throttle, then arm to take off";
    if (any({"ANGLE", "CRASH"})) return std::string("Upside down - Press ") + keys::name(keys::vk(keys::Respawn)) + " to start again";
    if (any({"ARM_SWITCH"})) return "Toggle arm switch off, then arm again";
    if (any({"NOPREARM"})) return "Hold pre-arm switch to arm";
    if (any({"BATT"})) return "Battery too low to arm";
    if (any({"CALIB", "BOOT_GRACE", "LOAD", "RPMFILTER"})) return "Calibrating sensors. Hold aircraft steady";
    for (size_t i = 0; (i = all.find_first_not_of(' ', i)) != std::string::npos;) {
        const size_t end = all.find(' ', i);
        const std::string word = all.substr(i, end - i);
        if (word != "CMS" && word != "OSD_MENU" && word != "CLI" && word != "MSP") return "Unable to arm (" + word + ")";
        i = end;
    }
    return "";
}

// What changed lately, for the messages that stay a moment. On libfpv's clock, so they wait while the game is paused.
struct Recent {
    double now = -1, armed_until = 0, tilt_until = 0, over_since = -1, low_since = -1, critical_since = -1;
    bool armed = false;
    int tilt = 0;
} g_recent;

}  // namespace

void draw(ImDrawList *dl, render::api_runtime *runtime, const render::Rect &r, const fpv_frame &f, const Extra &extra) {
    if (r.w() <= 10 || r.h() <= 10) return;
    const Pen d{dl, runtime, std::min(r.h() / 1080, r.w() / 1920)};
    const bool armed = f.flags & FPV_DRONE_ARMED, turtle = f.flags & FPV_DRONE_TURTLE;

    // the drone's own up, and the camera's angle to it
    const float *q = f.rotation, up[3] = {2 * (q[0] * q[2] + q[3] * q[1]), 2 * (q[1] * q[2] - q[3] * q[0]), 1 - 2 * (q[0] * q[0] + q[1] * q[1])};
    const float lift = f.camera.forward[0] * up[0] + f.camera.forward[1] * up[1] + f.camera.forward[2] * up[2];
    const float tilt = std::clamp(std::asin(std::clamp(lift, -1.0f, 1.0f)) * 57.2957795f, -85.0f, 75.0f);

    Recent &m = g_recent;
    if (f.sim_time < m.now || f.sim_time > m.now + 1) {  // a new flight, or back from another camera: nothing is news
        m = Recent{};
        m.armed = armed, m.tilt = int(std::lround(tilt));
    }
    m.now = f.sim_time;
    if (armed != m.armed) m.armed = armed, m.armed_until = m.now + 2;
    if (std::fabs(tilt - m.tilt) > 0.8f) m.tilt = int(std::lround(tilt)), m.tilt_until = m.now + 1.5;
    const bool over = up[2] < 0.2f && ((f.flags & FPV_DRONE_ON_GROUND) || (f.speed_kmh < 6 && std::fabs(f.velocity[2]) < 1.8f));
    if (!over) m.over_since = -1;
    else if (m.over_since < 0) m.over_since = m.now;
    const bool upside_down = over && m.now - m.over_since > 0.7;  // not the top of a flip

    const fpv_battery_state &b = f.battery;
    const float left = b.capacity_mah > 1 && b.mah_drawn > 1 ? std::clamp(1 - b.mah_drawn / b.capacity_mah, 0.0f, 1.0f) : 1;
    const float cell = b.cell_voltage > 0.1f ? b.cell_voltage : 9;  // unknown: no alarm
    // full throttle pulls the voltage down for a moment: only two seconds of it are a low battery
    const auto lasts = [&](bool low, double &since) {
        if (!low) since = -1;
        else if (since < 0) since = m.now;
        return low && m.now - since >= 2;
    };
    const bool critical = lasts(cell <= 3.35f, m.critical_since) || left <= 0.15f, low = lasts(cell <= 3.55f, m.low_since) || left <= 0.25f;
    const int battery = critical ? 2 : low ? 1 : 0;
    const float signal = std::clamp(f.video.signal_strength, 0.0f, 1.0f), video = signal * (1 - std::clamp(f.video.noise, 0.0f, 1.0f));
    const int hd = video <= 0.05f ? 0 : video < 0.30f ? 1 : video < 0.55f ? 2 : video < 0.78f ? 3 : 4;
    const bool link = extra.radio_ok && !(f.flags & FPV_DRONE_FAILSAFE);
    const int rc = !link || extra.rc_quality <= 0 ? 0 : extra.rc_quality < 0.5f ? 1 : extra.rc_quality < 0.7f ? 2 : extra.rc_quality < 0.9f ? 3 : 4;
    const ImU32 white = colour(kWhite);
    char t[64];

    // the time since the arming, top right, with a red dot while the DVR records
    if (armed) {
        const int secs = std::max(int(extra.armed_seconds), 0);
        std::snprintf(t, sizeof t, "%02d:%02d", secs / 60, secs % 60);
        const float px = d.s(27), y = r.y0 + d.s(134), right = r.x1 - d.s(92);
        const float x = right - d.text(ui::ExtraBoldItalic, right, y, px, 1, white, t);
        if (extra.recording) d.disc(x - d.s(31), y + Pen::line(ui::ExtraBoldItalic, px) * 0.56f, d.s(7), colour(kRecord));
    }
    if (hud::on(hud::Crosshair)) crosshair(d, (r.x0 + r.x1) * 0.5f, (r.y0 + r.y1) * 0.5f);
    if (!extra.racing) ladder(d, r.x1, r.y0, tilt);

    // the messages, lower right
    const std::string reason = armed ? "" : arming_reason(f.arming_disable_text), respawn = keys::name(keys::vk(keys::Respawn));
    const bool arm_news = m.now < m.armed_until;
    Severity sev = None;
    std::string message;
    auto say = [&](Severity s, std::string what) { sev = s, message = std::move(what); };
    if (!extra.radio_ok) say(Critical, "No controller detected. Connect a radio or gamepad");
    else if (f.flags & FPV_DRONE_FAILSAFE) say(Critical, "RC signal lost (Failsafe)");
    else if (f.flags & FPV_DRONE_CRASHED) say(Critical, "Crashed - Press " + respawn + " to start again");
    else if (upside_down && !turtle && !(arm_news && armed)) say(Critical, "Upside down - Press " + respawn + " to start again (or use Turtle mode)");
    else if (battery == 2) say(Critical, "Battery level critically low. Land immediately");
    else if (arm_news) say(armed ? Ok : Disarmed, armed ? "ARMED" : "DISARMED");
    else if (m.now < m.tilt_until) say(Neutral, std::to_string(m.tilt) + "°");
    else if (turtle) say(Warn, "Turtle mode active");
    else if (!reason.empty()) say(Warn, reason);
    else if (battery == 1) say(Warn, "Low aircraft battery. Return to home in time");
    else if (hd == 0) say(Warn, "Video signal lost");
    else if (hd == 1 || rc == 1) say(Warn, "Weak signal. Fly with caution");
    float bottom = r.y1 - d.s(132);
    if (sev != None) bottom = card(d, r.x1 - d.s(128), bottom, sev, message) - d.s(10);
    if (!armed && reason.empty() && sev != Critical) card(d, r.x1 - d.s(128), bottom, Info, "Ready: Arm to take off");

    // bottom left: height above the start and distance to it, each with its speed on top
    const float *v = f.velocity;
    float column = r.x0 + d.s(96);
    const auto pair = [&](char what, float metres, float speed) {
        char value[24], fast[24];
        metres = std::round(metres) + 0.0f;  // no "-0m"
        std::snprintf(value, sizeof value, std::fabs(metres) < 1000 ? "%c  %.0fm" : "%c  %.1fkm", what, std::fabs(metres) < 1000 ? metres : metres / 1000);
        std::snprintf(fast, sizeof fast, "%.0fm/s", speed);
        const float px = d.s(34), small_px = d.s(25), wide = ui::width(ui::ExtraBoldItalic, px, value), base = r.y1 - d.s(74) - Pen::line(ui::ExtraBoldItalic, px) * 0.52f;
        d.text(ui::ExtraBoldItalic, column, base, px, 0, white, value);
        d.text(ui::BoldItalic, column + std::max(wide, d.s(110)), base - Pen::line(ui::BoldItalic, small_px) * 0.95f, small_px, 1, white, fast);
        column += std::max(wide, d.s(110)) + d.s(52);
    };
    const float *home = extra.home;
    pair('H', extra.have_home ? f.position[2] - home[2] + 1 : std::max(f.altitude, 0.0f), std::fabs(v[2]));  // the pilot's place is 1 m up
    if (extra.have_home) pair('D', std::hypot(f.position[0] - home[0], f.position[1] - home[1]), std::hypot(v[0], v[1]));

    // the row at the bottom, from the right: goggles, bitrate, links, the drone's battery
    const float cy = r.y1 - d.s(74), gap = d.s(26);
    auto number = [&](float right, float px) {  // returns its left edge
        return right - d.text(ui::ExtraBoldItalic, right, cy - Pen::line(ui::ExtraBoldItalic, px) * 0.52f, px, 1, white, t);
    };
    std::snprintf(t, sizeof t, "%d%%", 100 - std::clamp(int(extra.flight_seconds) / 90, 0, 25));
    float x = number(r.x1 - d.s(91), d.s(34)) - d.s(11 + 58);
    goggles(d, x, cy - d.s(16.5f), d.s(58) / 186);
    x -= gap;

    std::snprintf(t, sizeof t, "%d", int(video * 50 + 0.5f));
    const float big = d.s(27), small_ = d.s(16), big_h = Pen::line(ui::ExtraBoldItalic, big);
    const float w = std::max(ui::width(ui::ExtraBoldItalic, big, t), ui::width(ui::BoldItalic, small_, "Mbps"));
    const float top = cy - (big_h + Pen::line(ui::BoldItalic, small_) - d.s(6)) * 0.52f;
    d.text(ui::ExtraBoldItalic, x - w * 0.5f, top, big, 0.5f, white, t);
    d.text(ui::BoldItalic, x - w * 0.5f, top + big_h - d.s(7), small_, 0.5f, white, "Mbps");
    x -= w + gap + d.s(24 + 8 + 34);

    for (int row = 0; row < 2; ++row) {
        const int level = row ? hd : rc;
        const float y = cy - d.s(22.5f) + d.s(25) * row, bars = x + d.s(32), px = d.s(18);  // two rows of 20, 5 apart
        d.text(ui::BoldItalic, x, y + (d.s(20) - Pen::line(ui::BoldItalic, px)) * 0.5f - d.s(1), px, 0, colour(kWhite, level ? 1 : 0.62f), row ? "HD" : "RC");
        for (int i = 0; i < 4; ++i) {
            const bool lit = i < level;
            if (!level) d.rect(bars + i * d.s(8.8f), y + d.s(8.6f), d.s(6.8f), d.s(2.8f), 0, colour(kWhite, 0.72f));
            else icon(d, kBars[i], bars, y + d.s(1), d.k, !lit || level > 2 ? kWhite : level == 2 ? kOrange : kRed, lit ? 1 : 0.28f);
        }
    }
    x -= gap + d.s(6);

    std::snprintf(t, sizeof t, "%.1fV", b.voltage > 0.1f ? b.voltage : b.cell_voltage * std::max(b.cell_count, 1u));
    x = number(x - d.s(2), d.s(36)) - d.s(14 + 26);
    icon(d, kCraft, x, cy - d.s(14), d.s(26) / 24, kWhite, 1);
}

}  // namespace o4osd
