#include "ui.h"

#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "log.h"
#include "ui_font.h"

namespace ui {
namespace {

namespace api = reshade::api;

struct Texture {
    int width = 0, height = 0;
    bool missing = false;  // no such picture: said once, not tried again
    api::resource resource{0};
    api::resource_view view{0};
};
std::map<std::string, Texture> g_textures;  // the pictures by name; the letters are ""
api::device *g_device = nullptr;
api::command_queue *g_queue = nullptr;

void destroy_all(bool wait) {
    if (!g_device) return;
    if (wait && g_queue) g_queue->wait_idle();  // the last frame may still sample them
    for (auto &[name, t] : g_textures) {
        if (t.view.handle) g_device->destroy_resource_view(t.view);
        if (t.resource.handle) g_device->destroy_resource(t.resource);
        const bool missing = t.missing;
        t = Texture{};
        t.missing = missing;
    }
    g_device = nullptr;
    g_queue = nullptr;
}

using Pixels = std::vector<uint8_t>;  // RGBA, straight alpha

// Half the size. Clear pixels do not count for the colour, so they do not darken the edges.
Pixels half(const Pixels &in, int w, int h) {
    const int w2 = std::max(w / 2, 1), h2 = std::max(h / 2, 1);
    Pixels out(size_t(w2) * h2 * 4);
    for (int y = 0; y < h2; ++y)
        for (int x = 0; x < w2; ++x) {
            int sum[3] = {}, alpha = 0;
            for (int i = 0; i < 4; ++i) {
                const uint8_t *p = &in[(size_t(std::min(y * 2 + i / 2, h - 1)) * w + std::min(x * 2 + i % 2, w - 1)) * 4];
                for (int c = 0; c < 3; ++c) sum[c] += p[c] * p[3];
                alpha += p[3];
            }
            uint8_t *o = &out[(size_t(y) * w2 + x) * 4];
            for (int c = 0; c < 3; ++c) o[c] = uint8_t(alpha ? sum[c] / alpha : 255);
            o[3] = uint8_t((alpha + 2) / 4);
        }
    return out;
}

// With smaller copies of itself: small letters and pictures drawn from the big image alone flicker.
bool upload(Texture &t, Pixels &&pixels, int w, int h, int levels) {
    std::vector<Pixels> chain;
    std::vector<api::subresource_data> data;
    chain.push_back(std::move(pixels));
    for (int i = 0, lw = w, lh = h; i < levels; ++i, lw = std::max(lw / 2, 1), lh = std::max(lh / 2, 1)) {
        if (i + 1 < levels) chain.push_back(half(chain[i], lw, lh));
        api::subresource_data d{};
        d.data = chain[i].data(), d.row_pitch = uint32_t(lw) * 4, d.slice_pitch = uint32_t(lw) * lh * 4;
        data.push_back(d);
    }
    const api::resource_desc desc(uint32_t(w), uint32_t(h), 1, uint16_t(levels), api::format::r8g8b8a8_unorm, 1,
                                  api::memory_heap::default_, api::resource_usage::shader_resource);
    if (!g_device->create_resource(desc, data.data(), api::resource_usage::shader_resource, &t.resource)) return false;
    if (!g_device->create_resource_view(t.resource, api::resource_usage::shader_resource,
                                        api::resource_view_desc(api::format::r8g8b8a8_unorm, 0, uint32_t(levels), 0, 1), &t.view)) {
        g_device->destroy_resource(t.resource);
        t.resource = {0};
        return false;
    }
    t.width = w, t.height = h;
    return true;
}

Pixels letters() {
    auto six = [](char c) {
        return c >= 'a' ? c - 'a' + 26 : c >= 'A' ? c - 'A' : c >= '0' ? c - '0' + 52 : c == '+' ? 62 : 63;
    };
    constexpr size_t n = size_t(ui_font::kWidth) * ui_font::kHeight;
    Pixels out(n * 4, 255);
    for (size_t i = 0; i < n; i += 3) {
        const char *c = ui_font::kAlpha + i / 3 * 2;
        const int v = six(c[0]) << 6 | six(c[1]);
        for (size_t k = 0; k < 3 && i + k < n; ++k) out[(i + k) * 4 + 3] = uint8_t((v >> (8 - 4 * k) & 15) * 17);
    }
    return out;
}

// A PNG through Windows' own decoder. ole32 is looked up and the GUIDs are written out: nothing more to link.
bool decode(const std::string &file, Pixels &out, int &w, int &h) {
    static const GUID kFactory = {0xcacaf262, 0x9370, 0x4615, {0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a}};   // CLSID_WICImagingFactory
    static const GUID kIFactory = {0xec5ec8a9, 0xc395, 0x4314, {0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70}};  // IID_IWICImagingFactory
    static const GUID kRgba = {0xf5c7ad2d, 0x6a8d, 0x43dd, {0xa7, 0xa8, 0xa2, 0x99, 0x35, 0x26, 0x1a, 0xe9}};      // GUID_WICPixelFormat32bppRGBA
    const HMODULE ole = LoadLibraryA("ole32.dll");
    if (!ole) return false;
#define OLE_FN(name) const auto name##_ = reinterpret_cast<decltype(&::name)>(reinterpret_cast<void *>(GetProcAddress(ole, #name)))
    OLE_FN(CoInitializeEx);
    OLE_FN(CoUninitialize);
    OLE_FN(CoCreateInstance);
#undef OLE_FN
    wchar_t wide[MAX_PATH];
    if (!CoInitializeEx_ || !CoUninitialize_ || !CoCreateInstance_) return false;
    if (!MultiByteToWideChar(CP_ACP, 0, file.c_str(), -1, wide, MAX_PATH)) return false;
    const bool com = SUCCEEDED(CoInitializeEx_(nullptr, COINIT_MULTITHREADED));  // fails when the thread has COM another way: fine
    IWICImagingFactory *factory = nullptr;
    IWICBitmapDecoder *decoder = nullptr;
    IWICBitmapFrameDecode *frame = nullptr;
    IWICFormatConverter *rgba = nullptr;
    UINT uw = 0, uh = 0;
    bool ok = SUCCEEDED(CoCreateInstance_(kFactory, nullptr, CLSCTX_INPROC_SERVER, kIFactory, reinterpret_cast<void **>(&factory))) &&
              SUCCEEDED(factory->CreateDecoderFromFilename(wide, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) &&
              SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(factory->CreateFormatConverter(&rgba)) &&
              SUCCEEDED(rgba->Initialize(frame, kRgba, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
              SUCCEEDED(rgba->GetSize(&uw, &uh)) && uw && uh && uw <= 8192 && uh <= 8192;
    if (ok) {
        out.resize(size_t(uw) * uh * 4);
        ok = SUCCEEDED(rgba->CopyPixels(nullptr, uw * 4, UINT(out.size()), out.data()));
        w = int(uw), h = int(uh);
    }
    if (rgba) rgba->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (factory) factory->Release();
    if (com) CoUninitialize_();
    return ok;
}

// ponytail: a picture is read and decoded in the frame that first shows it, a few ms each; a thread if that is ever seen
const Texture *texture(const char *name, render::api_runtime *runtime) {
    if (g_device != runtime->get_device()) destroy_all(true);
    g_device = runtime->get_device();
    g_queue = runtime->get_command_queue();
    Texture &t = g_textures[name];
    if (t.view.handle) return &t;
    if (t.missing) return nullptr;
    bool ok;
    if (!*name) {
        ok = upload(t, letters(), ui_font::kWidth, ui_font::kHeight, 3);  // the gaps between the letters last for 3
    } else {
        Pixels pixels;
        int w = 0, h = 0, levels = 1;
        ok = decode(fpvlog::mod_dir() + "\\ui\\" + name + ".png", pixels, w, h);
        while (levels < 6 && std::min(w, h) >> levels >= 8) ++levels;
        ok = ok && upload(t, std::move(pixels), w, h, levels);
    }
    if (ok) return &t;
    t.missing = true;
    fpvlog::write("ui: cannot load %s", *name ? (std::string("the picture ui\\") + name + ".png").c_str() : "the letters");
    return nullptr;
}

// The next letter of UTF-8 text, '?' for one the fonts do not have.
const ui_font::Glyph &next(Font font, const char *&s) {
    unsigned code = static_cast<unsigned char>(*s++);
    if (code >= 0xc0) {
        int more = code >= 0xf0 ? 3 : code >= 0xe0 ? 2 : 1;
        for (code &= 0x3fu >> more; more && (*s & 0xc0) == 0x80; --more) code = code << 6 | (*s++ & 0x3f);
    }
    int i = code >= 32 && code < 127 ? int(code) - 32 : '?' - 32;
    for (int k = 0; k < ui_font::kLetters - 95; ++k)
        if (ui_font::kMore[k] == code) i = 95 + k;
    return ui_font::kGlyphs[font][i];
}

}  // namespace

float width(Font font, float size, const char *text) {
    float w = 0;
    while (*text) w += next(font, text).advance;
    return w * size / ui_font::kEm;
}

void text(ImDrawList *dl, render::api_runtime *runtime, Font font, float x, float y, float size, float align, ImU32 colour,
          const char *text, float shadow) {
    const Texture *t = *text ? texture("", runtime) : nullptr;
    if (!t) return;
    const float k = size / ui_font::kEm;
    if (align != 0) x -= width(font, size, text) * align;
    y += size * 0.85f;  // the baseline: capitals are in the middle of the line
    int n = 0;
    for (const char *s = text; *s;) n += next(font, s).w > 0;
    if (!n) return;
    dl->PushTexture(ImTextureRef(t->view.handle));
    auto copy = [&](float dx, float dy, ImU32 col) {
        dl->PrimReserve(n * 6, n * 6);
        float at = x + dx;
        for (const char *s = text; *s;) {
            const ui_font::Glyph &g = next(font, s);
            if (g.w > 0) {  // half a pixel more on each side, for the soft edge
                const float x0 = at + (g.left - 0.5f) * k, y0 = y + dy + (g.top - 0.5f) * k, x1 = x0 + (g.w + 1) * k, y1 = y0 + (g.h + 1) * k;
                const float u0 = (g.x - 0.5f) / ui_font::kWidth, u1 = (g.x + g.w + 0.5f) / ui_font::kWidth;
                const float v0 = (g.y - 0.5f) / ui_font::kHeight, v1 = (g.y + g.h + 0.5f) / ui_font::kHeight;
                const ImVec2 a(x0, y0), b(x1, y0), d(x1, y1), e(x0, y1), ua(u0, v0), ub(u1, v0), ud(u1, v1), ue(u0, v1);
                dl->PrimVtx(a, ua, col), dl->PrimVtx(b, ub, col), dl->PrimVtx(d, ud, col);
                dl->PrimVtx(a, ua, col), dl->PrimVtx(d, ud, col), dl->PrimVtx(e, ue, col);
            }
            at += g.advance * k;
        }
    };
    if (shadow > 0) {  // two rings of faint dark copies
        const float alpha = float(colour >> IM_COL32_A_SHIFT) * std::min(shadow, 1.0f), reach = std::max(size * 0.035f, 0.9f);
        for (int i = 0; i < 16; ++i) {
            const float a = (i + (i >= 8 ? 0.5f : 0.0f)) * 0.7853982f, r = i < 8 ? reach * 2 : reach;
            copy(std::cos(a) * r, std::sin(a) * r, IM_COL32(0, 0, 0, int(alpha * (i < 8 ? 0.09f : 0.26f))));
        }
    }
    copy(0, 0, colour);
    dl->PopTexture();
}

bool picture(ImDrawList *dl, render::api_runtime *runtime, const char *name, float sx, float sy, float sw, float sh, float x,
             float y, float w, float h, ImU32 tint, float degrees) {
    const Texture *t = *name ? texture(name, runtime) : nullptr;
    if (!t) return false;
    if (sw == 0) sx = sy = 0, sw = float(t->width), sh = float(t->height);
    const float u0 = sx / t->width, v0 = sy / t->height, u1 = (sx + sw) / t->width, v1 = (sy + sh) / t->height;
    const float a = degrees / 57.2957795f, c = std::cos(a), s = std::sin(a), cx = x + w * 0.5f, cy = y + h * 0.5f;
    auto corner = [&](int right, int low) {
        const float px = (right - 0.5f) * w, py = (low - 0.5f) * h;
        dl->PrimVtx(ImVec2(cx + px * c - py * s, cy + px * s + py * c), ImVec2(right ? u1 : u0, low ? v1 : v0), tint);
    };
    dl->PushTexture(ImTextureRef(t->view.handle));
    dl->PrimReserve(6, 6);
    corner(0, 0), corner(1, 0), corner(1, 1);
    corner(0, 0), corner(1, 1), corner(0, 1);
    dl->PopTexture();
    return true;
}

void release_device(api::device *device) {
    if (device == g_device) destroy_all(false);  // the device is going away: nothing to wait for
}

void release_all() { destroy_all(true); }

}  // namespace ui
