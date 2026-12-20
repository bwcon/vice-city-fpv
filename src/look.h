// "Slipstream", the look of the mod's own menu, cards and lessons: everything leans, sea to sand. The shape is shared with
// Ben's other mods, each with its own colours. Render thread only.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "ui.h"

namespace look {

constexpr unsigned kSea = 0x12BFE3, kFoam = 0x62E2BE, kSand = 0xFFF0A6;  // the gradient, left to right
constexpr unsigned kInk = 0x05303F;                                      // letters on it
constexpr unsigned kDeepTop = 0x0A4A5E, kDeep = 0x052736;                // a window, top and bottom
constexpr unsigned kSun = 0xFFE27A;                                      // values, what is on, the open tab
constexpr unsigned kWhite = 0xFFFFFF, kAmber = 0xFFB020, kGreen = 0x3DDC84, kCoral = 0xFF7A66;
constexpr float kLean = 0.14f;  // to the right for each point up

inline std::string upper(std::string t) {
    for (char &c : t)
        if (c >= 'a' && c <= 'z') c = char(c - 32);
    return t;
}

// Draws on a page of points. What leans stands at its own x at the height `mid`.
struct Pen {
    ImDrawList *dl;
    render::api_runtime *runtime;
    float s, ox, oy, alpha, mid = 960;

    ImVec2 at(float x, float y) const { return ImVec2(ox + x * s, oy + y * s); }
    float lean(float x, float y) const { return x + kLean * (mid - y); }
    ImU32 ink(unsigned rgb, float a = 1) const { return IM_COL32(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255, int(std::clamp(a * alpha, 0.0f, 1.0f) * 255 + 0.5f)); }

    // ---- straight
    void box(float x, float y, float w, float h, ImU32 c) const { dl->AddRectFilled(at(x, y), at(x + w, y + h), c, 0, 0); }
    void frame(float x, float y, float w, float h, ImU32 c) const { dl->AddRect(at(x, y), at(x + w, y + h), c, 0, 0, std::max(1.0f, 2 * s)); }
    void dot(float x, float y, float r, ImU32 c) const { dl->AddCircleFilled(at(x, y), r * s, c, 32); }

    // ---- leaning: x, y, w, h as if upright
    void slab(float x, float y, float w, float h, ImU32 c) const {
        const ImVec2 q[4] = {at(lean(x, y), y), at(lean(x, y) + w, y), at(lean(x, y + h) + w, y + h), at(lean(x, y + h), y + h)};
        dl->AddConvexPolyFilled(q, 4, c);
    }
    void rule(float x, float y, float w, float a = 0.16f) const { dl->AddLine(at(lean(x, y), y), at(lean(x, y) + w, y), ink(kWhite, a), std::max(1.0f, 1.5f * s)); }
    // The gradient from left to right, and a window from top to bottom.
    void glow(float x, float y, float w, float h, float a = 1) const {
        const ImU32 c[3] = {ink(kSea, a), ink(kFoam, a), ink(kSand, a)};
        shade(x, y, w / 2, h, c[0], c[1], c[1], c[0], true, false);
        shade(x + w / 2, y, w / 2, h, c[1], c[2], c[2], c[1], false, true);
    }
    void window(float x, float y, float w, float h) const {
        const ImU32 a = ink(kDeepTop, 0.93f), b = ink(kDeep, 0.96f);
        shade(x, y, w, h, a, a, b, b, true, true);
    }
    void arrow(float x, float y, float way, ImU32 c) const {  // a small triangle beside a value, `y` its middle
        const float px = lean(x, y);
        dl->AddTriangleFilled(at(px, y - 8), at(px + way * 10, y), at(px, y + 8), c);
    }

    // ---- letters: `size` as in a drawing program, `base` the line they stand on
    float wide(ui::Font f, float size, const std::string &t) const { return ui::width(f, size * s, t.c_str()) / s; }
    // Text wider than `most` gets smaller, down to 75 %, then shorter. Returns its width. `x` leans with `base`.
    float write(ui::Font f, float x, float base, float size, float align, ImU32 c, std::string t, float most = 0, float shadow = 0) const {
        float w = wide(f, size, t);
        if (most > 0 && w > most) {
            const float k = std::max(0.75f, most / w);
            size *= k, w *= k;
            if (w > most + 0.5f) {
                while (t.size() > 1 && wide(f, size, t + "...") > most) t.pop_back();
                t += "...", w = wide(f, size, t);
            }
        }
        ui::text(dl, runtime, f, ox + lean(x, base) * s, oy + (base - size * 0.85f) * s, size * s, align, c, t.c_str(), shadow);
        return w;
    }
    std::vector<std::string> wrap(ui::Font f, float size, float most, const std::string &t) const {
        std::vector<std::string> lines;
        for (size_t from = 0; from < t.size();) {
            const size_t end = std::min(t.find('\n', from), t.size());
            std::string line;
            while (from < end) {
                const size_t space = std::min(t.find(' ', from), end);
                const std::string word = t.substr(from, space - from);
                if (!line.empty() && wide(f, size, line + " " + word) > most) lines.push_back(line), line.clear();
                line += (line.empty() ? "" : " ") + word;
                from = space + 1;
            }
            lines.push_back(line);
            from = end + 1;
        }
        return lines;
    }

    // Light from `from` to the side `a` to `b`, where nothing is left of it.
    void ray(ImVec2 from, ImVec2 a, ImVec2 b, ImU32 c) const { quad(from, a, b, b, c, c & ~IM_COL32_A_MASK, c & ~IM_COL32_A_MASK, c & ~IM_COL32_A_MASK); }
    // A pool of light: full in the middle, and nothing is left at its edge.
    void pool(ImVec2 mid, float rx, float ry, unsigned rgb, float a) const {
        constexpr int kRings = 10, kParts = 48;
        const auto on = [&](int ring, int part) {
            const float r = float(ring) / kRings, turn = 6.2831853f * float(part % kParts) / kParts;
            return ImVec2(mid.x + rx * r * std::cos(turn), mid.y + ry * r * std::sin(turn));
        };
        const auto light = [&](int ring) {
            const float r = float(ring) / kRings, left = 1 - r * r;
            return ink(rgb, a * left * left);
        };
        for (int i = 0; i < kRings; ++i)
            for (int k = 0; k < kParts; ++k) quad(on(i, k), on(i + 1, k), on(i + 1, k + 1), on(i, k + 1), light(i), light(i + 1), light(i + 1), light(i));
    }

private:
    void quad(ImVec2 p, ImVec2 q, ImVec2 r, ImVec2 t, ImU32 cp, ImU32 cq, ImU32 cr, ImU32 ct) const {
        const ImVec2 uv = render::msvc_vec2(imgui_function_table_instance()->GetFontTexUvWhitePixel);
        dl->PrimReserve(6, 6);
        dl->PrimVtx(p, uv, cp), dl->PrimVtx(q, uv, cq), dl->PrimVtx(r, uv, cr);
        dl->PrimVtx(p, uv, cp), dl->PrimVtx(r, uv, cr), dl->PrimVtx(t, uv, ct);
    }
    // Four corners with a colour each: left top, right top, right bottom, left bottom. The draw list smooths no edge of such
    // triangles, so a leaning side that is an edge gets a strip of one pixel that fades out.
    void shade(float x, float y, float w, float h, ImU32 lt, ImU32 rt, ImU32 rb, ImU32 lb, bool left, bool right) const {
        const auto level = [](ImVec2 p) { return ImVec2(p.x, std::floor(p.y + 0.5f)); };
        const ImVec2 a = level(at(lean(x, y), y)), b = level(at(lean(x, y) + w, y)), c = level(at(lean(x, y + h) + w, y + h)), d = level(at(lean(x, y + h), y + h));
        quad(a, b, c, d, lt, rt, rb, lb);
        const auto none = [](ImU32 col) { return col & ~IM_COL32_A_MASK; };
        const auto beside = [](ImVec2 p, float by) { return ImVec2(p.x + by, p.y); };
        if (left) quad(beside(a, -1), a, d, beside(d, -1), none(lt), lt, lb, none(lb));
        if (right) quad(b, beside(b, 1), beside(c, 1), c, rt, none(rt), none(rb), rb);
    }
};

}  // namespace look
