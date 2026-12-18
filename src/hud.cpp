#include "hud.h"

#include <windows.h>

#include <atomic>
#include <cstring>
#include <string>

#include "fpvapi.h"
#include "log.h"

namespace hud {
namespace {

std::atomic<int> g_osd{-1}, g_top{-1};  // -1: not read yet
std::atomic<int> g_switch[SwitchCount] = {{-1}, {-1}, {-1}, {-1}};
const char *const kKeys[SwitchCount] = {"Tricks", "Compass", "PilotMarker", "Crosshair"};
const char *const kOsdKeys[OsdCount] = {"analog", "hd", "o4"};

std::string ini() { return fpvlog::mod_dir() + "\\ViceCityFPV.ini"; }
int read(const char *key, int fallback) {
    const int v = GetPrivateProfileIntA("View", key, -1, ini().c_str());
    if (v < 0) WritePrivateProfileStringA("View", key, fallback ? "1" : "0", ini().c_str());  // documents the key
    return v < 0 ? fallback : v != 0;
}

}  // namespace

Osd osd() {
    if (g_osd < 0) {
        char was[16];
        GetPrivateProfileStringA("View", "OsdStyle", "", was, sizeof was, ini().c_str());
        for (int i = 0; i < OsdCount; ++i)
            if (_stricmp(was, kOsdKeys[i]) == 0) g_osd = i;
        // an ini from before this key: the O4 switch, or else libfpv's style, known once it is loaded
        if (g_osd < 0 && GetPrivateProfileIntA("View", "O4Style", 0, ini().c_str())) g_osd = O4;
        if (g_osd < 0 && fpvapi::loaded()) g_osd = fpvapi::osd_style() == FPV_OSD_STYLE_HD ? Hd : Analog;
    }
    return g_osd < 0 ? Analog : Osd(int(g_osd));
}

void set_osd(Osd style) {
    const Osd was = osd();
    g_osd = style;
    WritePrivateProfileStringA("View", "OsdStyle", kOsdKeys[style], ini().c_str());
    fpvlog::write("OSD style: %s, was %s", osd_name(style), osd_name(was));
}

int g_seen = -1;  // libfpv's style after the last tick; -1: not the player's choice, whatever it is
void keep_osd() { g_seen = -1; }

void tick(bool armed) {
    static std::string seen_quad;
    if (!fpvapi::loaded() || !fpvapi::fpv.fpv_osd_set_style) return;
    const char *name = fpvapi::fpv.fpv_preset_selected ? fpvapi::fpv.fpv_preset_selected() : nullptr;
    const std::string quad = name ? name : "";
    const bool same_quad = quad == seen_quad;
    seen_quad = quad;
    int now = fpvapi::osd_style();
    // Changed in libfpv's own OSD page (F8): the player's choice too. Another quad brings its own style: not a choice.
    if (g_seen >= 0 && now != g_seen && same_quad) {
        fpvlog::write("OSD style: changed in libfpv's overlay");
        set_osd(now == FPV_OSD_STYLE_HD ? Hd : Analog);
    }
    const int want = osd() == Analog ? FPV_OSD_STYLE_ANALOG : FPV_OSD_STYLE_HD;  // the O4 style is a digital link
    if (now != want && !armed) {
        fpvapi::fpv.fpv_osd_set_style(fpv_osd_style(want));
        now = fpvapi::osd_style();
        if (now == want) fpvlog::write("OSD style: libfpv's video is %s now", want == FPV_OSD_STYLE_HD ? "digital" : "analog");
    }
    g_seen = now;
}

const char *osd_name(Osd style) { return style == O4 ? "O4 STYLE" : style == Hd ? "HD" : "ANALOG"; }

bool on(Switch s) {
    if (g_switch[s] < 0) g_switch[s] = read(kKeys[s], s != Compass);
    return g_switch[s] == 1;
}

void set(Switch s, bool on) {
    g_switch[s] = on;
    WritePrivateProfileStringA("View", kKeys[s], on ? "1" : "0", ini().c_str());
}

bool sticks_at_top() {
    if (g_top < 0) {
        char at[16];
        GetPrivateProfileStringA("View", "StickOverlayAt", "", at, sizeof at, ini().c_str());
        if (!at[0]) WritePrivateProfileStringA("View", "StickOverlayAt", "bottom", ini().c_str());
        g_top = _stricmp(at, "top") == 0;
    }
    return g_top == 1;
}

void set_sticks_at_top(bool top) {
    g_top = top;
    WritePrivateProfileStringA("View", "StickOverlayAt", top ? "top" : "bottom", ini().c_str());
}

}  // namespace hud
