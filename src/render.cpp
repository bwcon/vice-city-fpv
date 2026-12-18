#include "render.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

#include "fpvapi.h"
#include "log.h"
#include "race_font.h"

namespace render {
namespace {

using fpvapi::fpv;
namespace api = reshade::api;

// libfpv's font atlases as GPU textures, re-uploaded when their revision changes.
struct Texture {
    uint64_t id;
    uint32_t revision = ~0u;
    api::resource resource{0};
    api::resource_view view{0};
};
constexpr uint64_t kRaceFont = 0x52414345;  // ours, not libfpv's
// the font folder's SD and HD fonts too, when one is selected (fpv_osd_set_font)
Texture g_textures[] = {{FPV_TEXTURE_OVERLAY_FONT}, {FPV_TEXTURE_OSD_FONT}, {FPV_TEXTURE_OSD_FONT_SD},
                        {FPV_TEXTURE_OSD_FONT_HD}, {kRaceFont}};
api::device *g_device = nullptr;
api::command_queue *g_queue = nullptr;

void destroy(Texture &t) {
    if (t.view.handle) g_device->destroy_resource_view(t.view);
    if (t.resource.handle) g_device->destroy_resource(t.resource);
    t = Texture{t.id};
}

void destroy_all(bool wait) {
    if (!g_device) return;
    if (wait && g_queue) g_queue->wait_idle();  // the last frame may still sample them
    for (Texture &t : g_textures) destroy(t);
    g_device = nullptr;
    g_queue = nullptr;
}

ImTextureID texture(uint64_t id, api::effect_runtime *runtime) {
    Texture *t = nullptr;
    for (Texture &c : g_textures)
        if (c.id == id) t = &c;
    fpv_texture src{};
    if (id == kRaceFont) {
        static std::vector<uint8_t> rgba;
        if (rgba.empty()) {
            rgba.resize(race_font::kWidth * race_font::kHeight * 4, 255);
            for (int i = 0; i < race_font::kWidth * race_font::kHeight; ++i)
                rgba[i * 4 + 3] = uint8_t((i & 1 ? race_font::kAlpha[i / 2] & 15 : race_font::kAlpha[i / 2] >> 4) * 17);
        }
        src.rgba = rgba.data(), src.width = race_font::kWidth, src.height = race_font::kHeight, src.revision = 1;
    } else if (!t || fpv.fpv_texture_get(id, &src) != FPV_OK || !src.rgba || !src.width || !src.height) {
        return 0;
    }
    if (g_device != runtime->get_device()) destroy_all(true);
    if (t->view.handle && t->revision == src.revision) return t->view.handle;
    g_device = runtime->get_device();
    g_queue = runtime->get_command_queue();
    if (t->view.handle) {
        g_queue->wait_idle();
        destroy(*t);
    }

    api::subresource_data data{};
    data.data = const_cast<uint8_t *>(src.rgba);
    data.row_pitch = src.width * 4;
    data.slice_pitch = src.width * src.height * 4;
    const api::resource_desc desc(src.width, src.height, 1, 1, api::format::r8g8b8a8_unorm, 1,
                                  api::memory_heap::default_, api::resource_usage::shader_resource);
    if (!g_device->create_resource(desc, &data, api::resource_usage::shader_resource, &t->resource) ||
        !g_device->create_resource_view(t->resource, api::resource_usage::shader_resource,
                                        api::resource_view_desc(api::format::r8g8b8a8_unorm, 0, 1, 0, 1), &t->view)) {
        fpvlog::write("render: cannot create the %ux%u texture %llu", src.width, src.height, (unsigned long long)id);
        destroy(*t);
        return 0;
    }
    t->revision = src.revision;
    return t->view.handle;
}

}  // namespace

// libfpv's vertex is ImDrawVert (pos, uv, IM_COL32 colour).
// ponytail: one vertex per index, no sharing; plenty for overlay- and OSD-sized meshes.
void draw(ImDrawList *dl, const fpv_draw_data *dd, const ImVec2 &origin, api::effect_runtime *runtime) {
    if (!dl || !dd) return;
    constexpr uint32_t kChunk = 3 * 10000;  // whole triangles, well under 64K vertices
    for (uint32_t l = 0; l < dd->list_count; ++l) {
        const fpv_draw_list &list = dd->lists[l];
        for (uint32_t c = 0; c < list.command_count; ++c) {
            const fpv_draw_cmd &cmd = list.commands[c];
            ImTextureID tex = texture(cmd.texture_id, runtime);
            if (!tex || !cmd.index_count) continue;
            dl->PushClipRect(ImVec2(origin.x + cmd.clip_rect[0], origin.y + cmd.clip_rect[1]),
                             ImVec2(origin.x + cmd.clip_rect[2], origin.y + cmd.clip_rect[3]), true);
            dl->PushTexture(ImTextureRef(tex));
            for (uint32_t start = 0; start < cmd.index_count; start += kChunk) {
                int n = int(cmd.index_count - start < kChunk ? cmd.index_count - start : kChunk);
                dl->PrimReserve(n, n);
                for (int i = 0; i < n; ++i) {
                    const fpv_draw_vertex &v = list.vertices[cmd.vertex_offset + list.indices[cmd.index_offset + start + i]];
                    dl->PrimVtx(ImVec2(origin.x + v.pos[0], origin.y + v.pos[1]), ImVec2(v.uv[0], v.uv[1]), v.color);
                }
            }
            dl->PopTexture();
            dl->PopClipRect();
        }
    }
}

namespace {
const race_font::Glyph *glyph(char c) {
    if (c >= 'a' && c <= 'z') c -= 32;
    for (const race_font::Glyph &g : race_font::kGlyphs)
        if (g.c == c) return &g;
    return nullptr;
}
}  // namespace

float race_text_width(float size, const char *text) {
    float w = 0;
    for (; *text; ++text)
        if (const auto *g = glyph(*text)) w += g->advance;
    return w * size / race_font::kRow;
}

void race_text(ImDrawList *dl, api_runtime *runtime, float x, float y, float size, float align, unsigned colour, const char *text,
               bool slanted) {
    const ImTextureID tex = texture(kRaceFont, runtime);
    if (!tex || !*text) return;
    const float k = size / race_font::kRow, lean = slanted ? size * 0.2f : 0;
    x -= race_text_width(size, text) * align;
    int n = 0;
    for (const char *c = text; *c; ++c) n += glyph(*c) != nullptr;
    if (!n) return;
    dl->PushTexture(ImTextureRef(tex));
    dl->PrimReserve(n * 12, n * 12);  // a shadow and the letter
    for (int pass = 0; pass < 2; ++pass) {
        const float off = pass ? 0 : std::max(size * 0.03f, 1.0f);
        const ImU32 col = pass ? colour : (colour & IM_COL32_A_MASK) / 2 & IM_COL32_A_MASK;
        float at = x + off;
        for (const char *c = text; *c; ++c) {
            const auto *g = glyph(*c);
            if (!g) continue;
            const float x0 = at - 2 * k, x1 = x0 + g->w * k, y0 = y + off, y1 = y0 + race_font::kRow * k;
            const float u0 = float(g->x) / race_font::kWidth, u1 = float(g->x + g->w) / race_font::kWidth;
            const float v0 = float(g->y) / race_font::kHeight, v1 = float(g->y + race_font::kRow) / race_font::kHeight;
            const ImVec2 a(x0 + lean, y0), b(x1 + lean, y0), d(x1, y1), e(x0, y1), ua(u0, v0), ub(u1, v0), ud(u1, v1), ue(u0, v1);
            dl->PrimVtx(a, ua, col), dl->PrimVtx(b, ub, col), dl->PrimVtx(d, ud, col);
            dl->PrimVtx(a, ua, col), dl->PrimVtx(d, ud, col), dl->PrimVtx(e, ue, col);
            at += g->advance * k;
        }
    }
    dl->PopTexture();
}

void race_big(ImDrawList *dl, api_runtime *runtime, float x, float y, float size, float alpha, char what) {
    const ImTextureID tex = texture(kRaceFont, runtime);
    const race_font::Big *b = nullptr;
    for (const race_font::Big &c : race_font::kBig)
        if (c.c == what) b = &c;
    if (!tex || !b || alpha <= 0) return;
    constexpr float kDigit = 150, kMargin = 8;  // race_font_big.py
    const float k = size / kDigit, w = b->w * k, h = b->h * k, lean = h * 0.2f;
    const float x0 = x - (w + lean) * 0.5f, y0 = y - (kDigit * 0.5f + kMargin) * k;
    const ImVec2 u0(float(b->x) / race_font::kWidth, float(b->y) / race_font::kHeight),
        u1(float(b->x + b->w) / race_font::kWidth, float(b->y + b->h) / race_font::kHeight);
    constexpr int kRound = 12, kDepth = 5, kAll = kRound + kDepth + 1;
    dl->PushTexture(ImTextureRef(tex));
    dl->PrimReserve(kAll * 6, kAll * 6);
    for (int i = 0; i < kAll; ++i) {  // the edge all around, the depth to the lower right, the face
        float ox = 0, oy = 0;
        if (i < kRound) ox = std::cos(i * 6.2831853f / kRound) * 3.5f, oy = std::sin(i * 6.2831853f / kRound) * 3.5f;
        else if (i < kRound + kDepth) ox = oy = 3 + (i - kRound) * 1.5f;
        const bool face = i == kAll - 1;
        // the dark copies overlap: while fading they would add up, so they fade faster
        const ImU32 col = face ? IM_COL32(250, 250, 250, int(255 * alpha)) : IM_COL32(28, 28, 40, int(255 * alpha * alpha * alpha));
        const float ax = x0 + ox * k, ay = y0 + oy * k;
        const ImVec2 p(ax + lean, ay), q(ax + lean + w, ay), r(ax + w, ay + h), s(ax, ay + h), uq(u1.x, u0.y), us(u0.x, u1.y);
        dl->PrimVtx(p, u0, col), dl->PrimVtx(q, uq, col), dl->PrimVtx(r, u1, col);
        dl->PrimVtx(p, u0, col), dl->PrimVtx(r, u1, col), dl->PrimVtx(s, us, col);
    }
    dl->PopTexture();
}

void release_device(api::device *device) {
    if (device == g_device) destroy_all(false);  // the device is going away: nothing to wait for
}

void release_all() { destroy_all(true); }

namespace {
std::atomic<float> g_screen_w{1920}, g_screen_h{1080};
std::atomic<bool> g_bezel{false};
}  // namespace

void set_screen(float width, float height) {
    if (width < 1 || height < 1) return;
    g_screen_w = width;
    g_screen_h = height;
}
void set_bezel(bool on) { g_bezel = on; }
std::atomic<float> g_bezel_scale{1.0f};
void set_bezel_scale(float scale) { g_bezel_scale = scale > 0.1f ? scale : 1.0f; }
bool bezel() { return g_bezel; }

// The bezel image's opening as window fractions (tools/key_bezel.py prints it).
std::atomic<float> g_bezel_rect[4] = {0.0735f, 0.0860f, 0.9255f, 0.9238f};

void set_bezel_rect(float x0, float y0, float x1, float y1) {
    if (!(x0 >= 0 && y0 >= 0 && x1 <= 1 && y1 <= 1 && x1 - x0 > 0.1f && y1 - y0 > 0.1f)) return;
    g_bezel_rect[0] = x0, g_bezel_rect[1] = y0, g_bezel_rect[2] = x1, g_bezel_rect[3] = y1;
}

// ponytail: both OSD modes use the bezel's (16:9) opening; libfpv centres the
// analog 4:3 OSD grid inside it.
Rect picture_rect(bool) {
    const float w = g_screen_w, h = g_screen_h;
    if (!g_bezel) return {0, 0, w, h};
    // the image is scaled about the window centre; a picture larger than the window is cut at its edges
    const float s = g_bezel_scale;
    auto at = [s](float f, float size) { return std::min(std::max(0.5f + (f - 0.5f) * s, 0.0f), 1.0f) * size; };
    return {at(g_bezel_rect[0], w), at(g_bezel_rect[1], h), at(g_bezel_rect[2], w), at(g_bezel_rect[3], h)};
}

Rect picture_rect_of_window() { return {0, 0, g_screen_w, g_screen_h}; }

float picture_aspect(bool hd) {
    Rect r = picture_rect(hd);
    return r.w() / r.h();
}

ImVec2 msvc_vec2(ImVec2 (*fn)()) {
    ImVec2 out;
    reinterpret_cast<ImVec2 *(*)(ImVec2 *)>(reinterpret_cast<void *>(fn))(&out);
    return out;
}

}  // namespace render
