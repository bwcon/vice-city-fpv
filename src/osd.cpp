#include "osd.h"

#include "log.h"

#include <windows.h>

#include <atomic>
#include <algorithm>
#include <vector>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "drone.h"
#include "dvr.h"
#include "fpvapi.h"
#include "hud.h"
#include "lens.h"
#include "nav.h"
#include "o4osd.h"
#include "project.h"
#include "race.h"
#include "radio.h"
#include "trainer.h"
#include "tricks.h"
#include "ui.h"

namespace osd {
namespace {

constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kShadow = IM_COL32(0, 0, 0, 160);

void text(ImDrawList *dl, float size, const ImVec2 &pos, ImU32 col, const char *s) {
    dl->AddText(ImGui::GetFont(), size, ImVec2(pos.x + 1, pos.y + 1), kShadow, s, nullptr, 0.0f, nullptr);
    dl->AddText(ImGui::GetFont(), size, pos, col, s, nullptr, 0.0f, nullptr);
}

// The radio station for a moment after it changes, top centre of the picture.
void draw_radio_notice(ImDrawList *dl, const render::Rect &r) {
    char s[96];
    if (!radio::notice(s, sizeof s)) return;
    // ponytail: approximate centring (ImGui's text measuring returns ImVec2, an MSVC ABI trap).
    float half = float(std::strlen(s)) * 3.5f, cx = (r.x0 + r.x1) * 0.5f, y = r.y0 + r.h() * 0.08f;
    dl->AddRectFilled(ImVec2(cx - half - 10, y - 6), ImVec2(cx + half + 10, y + 22), IM_COL32(0, 0, 0, 140), 6.0f, 0);
    dl->AddText(ImVec2(cx - half, y), kWhite, s, nullptr);
}

// The goggles' own status bar over the Betaflight OSD: link signal on the
// left with bitrate and latency (DJI, HD) or the video channel (analog), and
// the recording dot and timer on the right.
// ponytail: bitrate and latency are derived from libfpv's signal and noise, not a link model.
void draw_goggles_hud(ImDrawList *dl, const render::Rect &r, const fpv_frame &f, bool hd) {
    const float size = r.h() * 0.026f, top = r.y0 + r.h() * 0.015f, side = r.w() * 0.02f;
    const float signal = f.video.signal_strength, noise = f.video.noise;

    // Four signal bars.
    const int lit = signal > 0.75f ? 4 : signal > 0.5f ? 3 : signal > 0.25f ? 2 : signal > 0.05f ? 1 : 0;
    for (int i = 0; i < 4; ++i) {
        float h = size * (0.35f + 0.2f * float(i)), x = r.x0 + side + float(i) * size * 0.32f;
        dl->AddRectFilled(ImVec2(x, top + size - h), ImVec2(x + size * 0.22f, top + size),
                          i < lit ? kWhite : IM_COL32(255, 255, 255, 70), 1.0f, 0);
    }
    char s[64];
    float mbps = lit ? 50.0f * signal * (1.0f - 0.6f * noise) : 0.0f;
    int ms = lit ? int(24.0f + 60.0f * noise) : 0;
    if (hd) std::snprintf(s, sizeof s, "%.1fMbps  %dms", mbps, ms);
    else std::snprintf(s, sizeof s, "R1 5658MHz");  // raceband 1, the usual analog channel
    text(dl, size, ImVec2(r.x0 + side + size * 1.5f, top), kWhite, s);

    // Recording dot (blinking while the DVR records) and the flight timer.
    double t = drone::flight_seconds();
    int secs = t > 0 ? int(t) : 0;
    std::snprintf(s, sizeof s, "%02d:%02d", secs / 60, secs % 60);
    const float right = r.x1 - side - size * 3.0f;
    if (dvr::recording() && secs % 2 == 0)
        dl->AddCircleFilled(ImVec2(right - size * 0.6f, top + size * 0.5f), size * 0.28f, IM_COL32(230, 40, 40, 255), 16);
    text(dl, size, ImVec2(right, top), kWhite, s);
}

// A race, laid out as the game shows its own: the clock bottom right with the
// best time under it, the countdown and the result in the middle.
void draw_race(ImDrawList *dl, const render::Rect &r, render::api_runtime *runtime) {
    using render::race_text;
    const float h = r.h(), cx = (r.x0 + r.x1) * 0.5f;
    char s[200];
    int medal = -1;
    if (drone::race_hud(s, sizeof s, &medal)) {  // one of the game's races has its own clock: only the target time
        const ImU32 medal_colours[] = {IM_COL32(255, 205, 60, 255), IM_COL32(215, 222, 235, 255), IM_COL32(225, 145, 80, 255),
                                       IM_COL32(255, 70, 60, 255)};
        // under the OSD's home arrow, and at the end under the game's own FINISHED
        race_text(dl, runtime, cx, r.y0 + h * (std::strncmp(s, "FINISHED", 8) == 0 ? 0.24f : 0.145f), h * 0.04f, 0.5f, medal < 0 ? kWhite : medal_colours[medal], s);
        return;
    }
    if (!drone::own_tracks()) return;
    const race::Hud hud = race::hud();
    if (!hud.show) return;
    auto box = [&](float x0, float y0, float x1, float y1, ImU32 col) { dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), col, 0, 0); };
    if (hud.big) {  // timed on a recording of the game's own: it shrinks in, stays, fades
        const float age = hud.big_age, in = std::clamp(age / 0.1f, 0.0f, 1.0f), stay = hud.big == 'G' ? 1.2f : 0.4f;
        const float out = std::clamp((age - stay) / 0.13f, 0.0f, 1.0f);
        render::race_big(dl, runtime, cx, r.y0 + h * 0.235f, h * 0.135f * (1.15f - 0.15f * in), in * (1 - out), hud.big);
    }
    if (!hud.title.empty()) {  // the result, or a recording
        race_text(dl, runtime, cx, r.y0 + h * 0.15f, h * 0.1f, 0.5f, kWhite, hud.title.c_str());
        const float size = h * 0.055f, half = render::race_text_width(size, hud.clock.c_str()) * 0.5f + size * 0.3f, y = r.y0 + h * 0.255f;
        box(cx - half, y, cx + half, y + size, IM_COL32(20, 22, 30, 200));
        race_text(dl, runtime, cx, y, size, 0.5f, hud.new_best ? IM_COL32(255, 205, 60, 255) : kWhite, hud.clock.c_str());
        race_text(dl, runtime, cx, y + size * 1.2f, h * 0.032f, 0.5f, kWhite, hud.hint.c_str());
        return;
    }
    const float right = r.x1 - r.w() * 0.05f, bottom = r.y1 - h * 0.19f;  // above the OSD's battery corner
    if (!hud.clock.empty()) race_text(dl, runtime, right, bottom - h * 0.11f, h * 0.075f, 1, kWhite, hud.clock.c_str(), true);
    if (!hud.tag.empty()) {  // the name on white, the time on dark
        const float size = h * 0.034f, pad = size * 0.35f, value = render::race_text_width(size, hud.tag_value.c_str()) + 2 * pad,
                    name = render::race_text_width(size, hud.tag.c_str()) + 2 * pad, y = bottom - h * 0.03f;
        box(right - value, y, right, y + size, IM_COL32(20, 22, 30, 200));
        box(right - value - name, y, right - value, y + size, IM_COL32(225, 225, 230, 235));
        race_text(dl, runtime, right - pad, y, size, 1, kWhite, hud.tag_value.c_str());
        race_text(dl, runtime, right - value - pad, y, size, 1, IM_COL32(20, 22, 30, 255), hud.tag.c_str());
    }
    std::string above = hud.lap;
    if (!hud.gate.empty()) above += (above.empty() ? "" : "   ") + hud.gate;
    if (!above.empty()) race_text(dl, runtime, right, bottom - h * 0.15f, h * 0.036f, 1, kWhite, above.c_str(), true);
    if (hud.trick) {  // the challenge's next one
        const float size = h * 0.06f;
        tricks::tag(dl, runtime, hud.trick, 1, cx - size * 0.95f, r.y0 + h * 0.17f, size);
    }
    if (!hud.hint.empty()) race_text(dl, runtime, cx, r.y0 + h * 0.15f, h * 0.036f, 0.5f, kWhite, hud.hint.c_str());
}

// The gates of our own track, as rings in the world. The lens effect ran
// already, so they are bent the same way here.
void draw_gates(ImDrawList *dl, const render::Rect &picture) {
    project::View v;
    const std::vector<race::Ring> rings = race::rings();
    if (rings.empty() || !drone::camera_view(&v)) return;
    const bool bent = lens::showing();
    const render::Rect r = bent ? picture : render::picture_rect_of_window();
    v.x0 = r.x0, v.y0 = r.y0, v.w = r.w(), v.h = r.h();
    if (bent) {
        const drone::LensState lens = drone::lens_state();
        v.k1 = lens.k1, v.k2 = lens.k2;
    }
    dl->PushClipRect(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), false);
    for (const race::Ring &g : rings) {
        constexpr int kParts = 32;
        const float across[2] = {std::cos(g.heading), std::sin(g.heading)};  // the gate's right
        const float up[3] = {std::sin(g.heading) * std::sin(g.pitch), -std::cos(g.heading) * std::sin(g.pitch), std::cos(g.pitch)};
        float d2 = 0;
        for (int i = 0; i < 3; ++i) d2 += (g.pos[i] - v.pos[i]) * (g.pos[i] - v.pos[i]);
        const float pixels = v.h * 0.06f * g.radius / std::max(std::sqrt(d2), 1.0f);  // a tube 6 % of the ring
        const float thick = std::clamp(pixels, 2.0f, v.h * 0.03f);
        // one line each, so that its own joints don't show through
        auto stroke = [&](const ImVec2 *points, int n, float width) {
            if (n < 2) return;
            dl->AddPolyline(points, n, IM_COL32(g.r, g.g, g.b, g.a / 4), 0, width * 2.2f);  // glow
            dl->AddPolyline(points, n, IM_COL32(g.r, g.g, g.b, g.a), 0, width);
        };
        ImVec2 run[kParts + 1];
        int n = 0;
        for (int i = 0; i <= kParts; ++i) {
            const float a = 6.2831853f * float(i) / kParts, side = std::cos(a) * g.radius, high = std::sin(a) * g.radius;
            const float p[3] = {g.pos[0] + across[0] * side + up[0] * high, g.pos[1] + across[1] * side + up[1] * high, g.pos[2] + up[2] * high};
            if (project::to_screen(v, p, run[n].x, run[n].y)) {
                ++n;
            } else {  // the rest of the ring is behind the camera
                stroke(run, n, thick);
                n = 0;
            }
        }
        stroke(run, n, thick);
        if (g.point[0] == 0 && g.point[1] == 0) continue;
        // the chevron, its tip towards the next gate
        auto put = [&](float along, float beside, ImVec2 &out) {  // in ring radii
            const float x = (g.point[0] * along - g.point[1] * beside) * g.radius, y = (g.point[1] * along + g.point[0] * beside) * g.radius;
            const float p[3] = {g.pos[0] + across[0] * x + up[0] * y, g.pos[1] + across[1] * x + up[1] * y, g.pos[2] + up[2] * y};
            return project::to_screen(v, p, out.x, out.y);
        };
        ImVec2 arrow[3];
        if (put(-0.16f, 0.45f, arrow[0]) && put(0.32f, 0, arrow[1]) && put(-0.16f, -0.45f, arrow[2])) stroke(arrow, 3, thick * 1.8f);
    }
    dl->PopClipRect();
}

// A challenge's trick zones: a gyroscope of three great circles of the zone's sphere (two upright across each other, a
// cross from above, and one level), its true size in the world like the game's checkpoint markers, over a faint disc,
// with "TRICK ZONE", the trick's tag and how far it is. Inside the next one the picture's edges glow pink and the
// label and the tag are at the top. (The game's marker natives in marker.cpp make only the race's gate: no sphere.)
void draw_zones(ImDrawList *dl, const render::Rect &picture, render::api_runtime *runtime) {
    project::View v;
    const std::vector<race::Zone> zones = race::zones();
    if (zones.empty() || !drone::camera_view(&v)) return;
    const bool bent = lens::showing();
    const render::Rect r = bent ? picture : render::picture_rect_of_window();
    v.x0 = r.x0, v.y0 = r.y0, v.w = r.w(), v.h = r.h();
    if (bent) {
        const drone::LensState lens = drone::lens_state();
        v.k1 = lens.k1, v.k2 = lens.k2;
    }
    const auto rgba = [](ImU32 c, float a) { return (c & ~IM_COL32_A_MASK) | (ImU32(std::clamp(a, 0.0f, 1.0f) * 255) << IM_COL32_A_SHIFT); };
    dl->PushClipRect(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), false);
    const race::Zone *in = nullptr;
    for (const race::Zone &z : zones) {
        float d[3], far_off = 0, x, y;
        for (int i = 0; i < 3; ++i) d[i] = z.pos[i] - v.pos[i], far_off += d[i] * d[i];
        far_off = std::sqrt(far_off);
        if (far_off <= z.radius) {
            if (z.next) in = &z;
            continue;
        }
        if (!project::to_screen(v, z.pos, x, y)) continue;
        // the outline seen from here: a point on the sphere's edge, across the line of sight, as high as it reaches
        float up[3], along = 0, len = 0;
        for (int i = 0; i < 3; ++i) along += v.up[i] * d[i] / far_off;
        for (int i = 0; i < 3; ++i) up[i] = v.up[i] - along * d[i] / far_off, len += up[i] * up[i];
        len = std::sqrt(std::max(len, 1e-6f));
        const float reach = far_off * z.radius / std::sqrt(far_off * far_off - z.radius * z.radius + 1e-3f);
        float edge[3], ex, ey;
        for (int i = 0; i < 3; ++i) edge[i] = z.pos[i] + up[i] / len * reach;
        const float big = project::to_screen(v, edge, ex, ey) ? std::hypot(ex - x, ey - y) : v.h;
        const ImVec2 c(x, y);
        const ImU32 hue = z.next ? IM_COL32(255, 61, 139, 255) : IM_COL32(200, 200, 214, 255);
        const float strength = z.next ? 1 : 0.5f, rad = std::min(big, v.h * 4);
        dl->AddCircleFilled(c, rad, rgba(hue, 0.06f * strength), std::clamp(int(rad / 4), 24, 128));  // a faint disc
        // the three circles, point by point through the lens, cut where they pass behind the camera
        const float thick = std::clamp(v.h * 0.004f * z.radius / std::max(far_off, 1.0f) * 10, 1.5f, v.h * 0.012f);
        const auto stroke = [&](const ImVec2 *points, int n) {
            if (n < 2) return;
            dl->AddPolyline(points, n, rgba(hue, 0.12f * strength), 0, thick * 5);  // the soft glow
            dl->AddPolyline(points, n, rgba(hue, 0.3f * strength), 0, thick * 2.4f);
            dl->AddPolyline(points, n, rgba(IM_COL32(255, 225, 238, 255), 0.9f * strength), 0, thick);
        };
        constexpr int kParts = 48;
        const float axes[3][2][3] = {{{1, 0, 0}, {0, 0, 1}}, {{0, 1, 0}, {0, 0, 1}}, {{1, 0, 0}, {0, 1, 0}}};  // east-up, north-up, level
        for (const auto &ax : axes) {
            ImVec2 run[kParts + 1];
            int n = 0;
            for (int i = 0; i <= kParts; ++i) {
                const float a = 6.2831853f * float(i) / kParts, ca = std::cos(a) * z.radius, sa = std::sin(a) * z.radius;
                const float p[3] = {z.pos[0] + ax[0][0] * ca + ax[1][0] * sa, z.pos[1] + ax[0][1] * ca + ax[1][1] * sa, z.pos[2] + ax[0][2] * ca + ax[1][2] * sa};
                if (project::to_screen(v, p, run[n].x, run[n].y)) {
                    ++n;
                } else {
                    stroke(run, n);
                    n = 0;
                }
            }
            stroke(run, n);
        }
        const float alpha = z.next ? 1 : 0.45f, size = v.h * std::clamp(2.2f / far_off + 0.028f, 0.03f, 0.075f);
        ui::text(dl, runtime, ui::ExtraBoldItalic, x, y - size * 1.25f, size * 0.42f, 0.5f, IM_COL32(255, 255, 255, int(255 * alpha)), "TRICK ZONE", 1);
        tricks::tag(dl, runtime, z.trick, 1, x - size * 0.95f, y, size, alpha);
        char text[24];
        std::snprintf(text, sizeof text, "%.0f m", far_off);
        ui::text(dl, runtime, ui::Strong, x, y + size * 0.6f, v.h * 0.024f, 0.5f, IM_COL32(255, 255, 255, int(255 * alpha)), text, 1);
    }
    if (in) {  // inside: the picture's edges glow, the trick at the top
        const ImU32 pink = IM_COL32(255, 61, 139, 110), none = IM_COL32(255, 61, 139, 0);
        const float e = v.h * 0.12f;
        dl->AddRectFilledMultiColor(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y0 + e), pink, pink, none, none);
        dl->AddRectFilledMultiColor(ImVec2(r.x0, r.y1 - e), ImVec2(r.x1, r.y1), none, none, pink, pink);
        dl->AddRectFilledMultiColor(ImVec2(r.x0, r.y0), ImVec2(r.x0 + e, r.y1), pink, none, none, pink);
        dl->AddRectFilledMultiColor(ImVec2(r.x1 - e, r.y0), ImVec2(r.x1, r.y1), none, pink, pink, none);
        const float size = v.h * 0.07f, w = tricks::tag(dl, runtime, in->trick, 1, -v.w * 4, r.y0, size, 0);  // only its width
        const float mx = (r.x0 + r.x1) / 2, ty = r.y0 + v.h * 0.14f;
        ui::text(dl, runtime, ui::ExtraBoldItalic, mx, ty - size * 1.25f, v.h * 0.034f, 0.5f, IM_COL32(255, 255, 255, 255), "TRICK ZONE", 1);
        tricks::tag(dl, runtime, in->trick, 1, mx - w / 2, ty, size, 1);
    }
    dl->PopClipRect();
}

std::atomic<int> g_sticks{-1};  // [View] StickOverlay, -1: not read yet

std::string ini_path() {
    return fpvlog::mod_dir() + "\\ViceCityFPV.ini";
}

// The sticks, mode 2: throttle and yaw on the left, pitch and roll on the
// right, each a box with a dot, bottom centre of the picture.
void draw_sticks(ImDrawList *dl, const render::Rect &r, const fpv_frame &f) {
    const float box = r.h() * 0.11f, gap = box * 0.5f, y0 = hud::sticks_at_top() ? r.y0 + r.h() * 0.12f : r.y1 - box - r.h() * 0.05f;
    const float cx = (r.x0 + r.x1) * 0.5f;
    struct Stick {
        float x0, h, v;  // left edge, horizontal and vertical channel (-1..1)
    } const sticks[2] = {
        {cx - gap * 0.5f - box, f.channels[3], f.channels[2]},  // yaw, throttle
        {cx + gap * 0.5f, f.channels[0], f.channels[1]},        // roll, pitch
    };
    for (const Stick &s : sticks) {
        const ImVec2 a(s.x0, y0), b(s.x0 + box, y0 + box), c(s.x0 + box * 0.5f, y0 + box * 0.5f);
        dl->AddRectFilled(a, b, IM_COL32(0, 0, 0, 90), box * 0.08f, 0);
        dl->AddRect(a, b, IM_COL32(255, 255, 255, 150), box * 0.08f, 0, 1.5f);
        dl->AddLine(ImVec2(c.x, a.y + 3), ImVec2(c.x, b.y - 3), IM_COL32(255, 255, 255, 50), 1.0f);
        dl->AddLine(ImVec2(a.x + 3, c.y), ImVec2(b.x - 3, c.y), IM_COL32(255, 255, 255, 50), 1.0f);
        auto clamp = [](float v) { return v < -1 ? -1.0f : v > 1 ? 1.0f : v; };
        const float reach = box * 0.42f;
        const ImVec2 dot(c.x + clamp(s.h) * reach, c.y - clamp(s.v) * reach);
        dl->AddLine(c, dot, IM_COL32(255, 255, 255, 120), 2.0f);
        dl->AddCircleFilled(dot, box * 0.07f, IM_COL32(0, 0, 0, 160), 16);
        dl->AddCircleFilled(dot, box * 0.055f, kWhite, 16);
    }
}

}  // namespace

bool stick_overlay() {
    if (g_sticks < 0) g_sticks = GetPrivateProfileIntA("View", "StickOverlay", 0, ini_path().c_str()) != 0;
    return g_sticks == 1;
}

void set_stick_overlay(bool on) {
    g_sticks = on ? 1 : 0;
    WritePrivateProfileStringA("View", "StickOverlay", on ? "1" : "0", ini_path().c_str());
}

void draw(reshade::api::effect_runtime *runtime) {
    if (!fpvapi::loaded()) return;
    const ImGuiIO &io = ImGui::GetIO();
    render::set_screen(io.DisplaySize.x, io.DisplaySize.y);
    const hud::Osd look = hud::osd();  // at once; libfpv's own style may have to wait for the disarm (hud::tick)
    const fpv_osd_style style = look == hud::Analog ? FPV_OSD_STYLE_ANALOG : FPV_OSD_STYLE_HD;
    const render::Rect r = render::picture_rect(style == FPV_OSD_STYLE_HD);
    // The background list sits under ReShade's own windows, so its menu stays readable.
    ImDrawList *dl = ImGui::GetBackgroundDrawList(nullptr);
    draw_gates(dl, r);
    draw_zones(dl, r, runtime);
    draw_radio_notice(dl, r);
    fpv_frame frame;
    if (!drone::osd_frame(&frame)) return;
    using fpvapi::fpv;
    float home[4];
    const bool have_home = drone::home(home);
    if (look == hud::O4) {
        o4osd::Extra extra;
        extra.flight_seconds = drone::flight_seconds();
        extra.armed_seconds = drone::armed_seconds();
        extra.rc_quality = drone::rc_quality();
        extra.recording = dvr::recording();
        extra.have_home = have_home;
        std::copy(home, home + 3, extra.home);
        extra.racing = (drone::own_tracks() && race::hud().show) || tricks::wheel();
        o4osd::draw(dl, runtime, r, frame, extra);
    } else {
        // libfpv centres the grid at 4:3 (analog) or 16:9 (HD) inside the picture.
        render::draw(dl, fpv.fpv_osd_draw_data(&frame, r.w(), r.h(), style), ImVec2(r.x0, r.y0), runtime);
        draw_goggles_hud(dl, r, frame, style == FPV_OSD_STYLE_HD);
    }
    nav::draw(dl, runtime, r, frame, have_home ? home : nullptr);
    tricks::draw(dl, runtime, r);
    if (drone::own_tracks()) trainer::draw(dl, runtime, r);
    if (stick_overlay()) draw_sticks(dl, r, frame);
    draw_race(dl, r, runtime);
}

}  // namespace osd
