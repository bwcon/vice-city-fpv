#include "lens.h"

#include <atomic>
#include <cmath>
#include <cstring>
#include <string>

#include "drone.h"
#include "fpvapi.h"
#include "log.h"

namespace lens {
namespace {

namespace api = reshade::api;
using fpvapi::fpv;

constexpr const char *kEffect = "ViceCityFPV_Lens.fx";

enum Var {
    Active, LensK1, LensK2, Noise, Breakup, Digital, RectMin, RectMax,
    Goggles, BezelSize, Fov, SignalLook,  // the player's settings in the effect's ReShade panel
    VarCount
};
const char *const kNames[VarCount] = {"Active",  "LensK1",  "LensK2",    "Noise",     "Breakup", "Digital",
                                      "RectMin", "RectMax", "Goggles", "BezelSize", "Fov",     "SignalLook"};
enum Look { LookAuto, LookAnalog, LookDigital, LookClean };

// Uniform handles come from enumerate_uniform_variables, not find_uniform_variable:
// that one returns a handle struct by value, which MSVC (ReShade) and MinGW
// (this mod) return differently.
api::effect_runtime *g_runtime = nullptr;
api::effect_uniform_variable g_vars[VarCount];
bool g_found = false;
// The technique, switched on only in the FPV view so it costs nothing otherwise.
api::effect_technique g_technique = {0};
int g_refind = 0;  // frames until looking the technique and uniforms up again
std::atomic<bool> g_toggle_goggles{false};
float g_fov_seen = -1;  // the FOV slider's value last frame; -1: take libfpv's

void find(api::effect_runtime *runtime) {
    g_runtime = runtime;
    g_found = false;
    g_technique = {0};
    g_fov_seen = -1;
    runtime->enumerate_techniques(kEffect, [](api::effect_runtime *, api::effect_technique tech) { g_technique = tech; });
    for (auto &v : g_vars) v = {0};
    runtime->enumerate_uniform_variables(kEffect, [](api::effect_runtime *rt, api::effect_uniform_variable var) {
        char name[64] = "";
        size_t size = sizeof name;
        rt->get_uniform_variable_name(var, name, &size);
        for (int i = 0; i < VarCount; ++i)
            if (std::strcmp(name, kNames[i]) == 0) g_vars[i] = var;
    });
    g_found = g_vars[Active].handle != 0;
    if (g_technique.handle) return;
    // ReShade compiles effects in the background after start and after a
    // reload, so the effect can appear later: keep looking every 2 s.
    g_refind = 120;
    static bool reported = false;
    if (!reported) {
        reported = true;
        fpvlog::write("lens: %s is not in ReShade yet (copy it to reshade-shaders\\Shaders)", kEffect);
    }
}

// [View] LensEffect in ViceCityFPV.ini: the ReShade effect (fisheye, analog
// noise, goggles bezel) on or off. Off by default: under LarpCity, the first
// frame that ran it crashed in the GPU driver's Present (behind Streamline
// and frame generation), 2026-12-10. Switching the technique in ReShade's
// own list while flying changes it (remember_toggle).
int wanted = -1;
bool lens_wanted() {
    if (wanted < 0) {
        const std::string ini = fpvlog::mod_dir() + "\\ViceCityFPV.ini";
        wanted = GetPrivateProfileIntA("View", "LensEffect", -1, ini.c_str());
        if (wanted < 0) {
            WritePrivateProfileStringA("View", "LensEffect", "0", ini.c_str());
            wanted = 0;
        }
        fpvlog::write("lens: the ReShade effect is %s ([View] LensEffect)", wanted ? "on" : "off");
    }
    return wanted != 0;
}

// The technique last set here: a different state means the player switched
// it in ReShade, which then becomes [View] LensEffect.
int g_set_state = -1;

void remember_toggle(api::effect_runtime *runtime) {
    if (!g_technique.handle || g_set_state < 0) return;
    const int now = runtime->get_technique_state(g_technique) ? 1 : 0;
    if (now == g_set_state) return;
    wanted = now;
    g_set_state = now;
    WritePrivateProfileStringA("View", "LensEffect", now ? "1" : "0", (fpvlog::mod_dir() + "\\ViceCityFPV.ini").c_str());
    fpvlog::write("lens: switched %s in ReShade, kept in [View] LensEffect", now ? "on" : "off");
}

// The technique runs only while the drone flies in the FPV view, and only
// when LensEffect allows it; it is never saved in the preset (no
// save_current_preset), so the player's own ReShade setup is left alone.
void set_enabled(api::effect_runtime *runtime, bool on) {
    if (!g_technique.handle) return;
    g_set_state = on ? 1 : 0;
    if (runtime->get_technique_state(g_technique) == on) return;
    runtime->set_technique_state(g_technique, on);
    fpvlog::write("lens: effect %s", on ? "on" : "off");
    if (on && !g_found) g_refind = 30;
}

void set(api::effect_runtime *rt, Var v, float x, float y = 0, size_t count = 1) {
    const float values[2] = {x, y};
    if (g_vars[v].handle) rt->set_uniform_value_float(g_vars[v], values, count, 0);
}

float get_float(api::effect_runtime *rt, Var v, float fallback) {
    float x = fallback;
    if (g_vars[v].handle) rt->get_uniform_value_float(g_vars[v], &x, 1, 0);
    return x;
}
int get_int(api::effect_runtime *rt, Var v, int fallback) {
    int x = fallback;
    if (g_vars[v].handle) rt->get_uniform_value_int(g_vars[v], &x, 1, 0);
    return x;
}
bool get_bool(api::effect_runtime *rt, Var v, bool fallback) {
    bool x = fallback;
    if (g_vars[v].handle) rt->get_uniform_value_bool(g_vars[v], &x, 1, 0);
    return x;
}

// The panel's FOV slider and libfpv's own (overlay Camera page) stay equal:
// whichever moved last wins. libfpv saves its value; ReShade saves the slider's.
void sync_fov(api::effect_runtime *rt) {
    if (!g_vars[Fov].handle || !fpv.fpv_camera_get_fov || !fpvapi::loaded()) return;
    float slider = get_float(rt, Fov, 0), lib = fpv.fpv_camera_get_fov();
    if (g_fov_seen >= 0 && slider != g_fov_seen) {
        fpv.fpv_camera_set_fov(slider);
    } else if (std::fabs(slider - lib) > 0.01f) {
        set(rt, Fov, lib);
        slider = lib;
    }
    g_fov_seen = slider;
}

}  // namespace

std::atomic<bool> g_showing{false};

void begin_effects(api::effect_runtime *runtime) {
    if (runtime != g_runtime || (g_refind > 0 && --g_refind == 0)) find(runtime);
    drone::LensState s = drone::lens_state();
    if (s.active) remember_toggle(runtime);  // outside the flight the mod keeps it off
    set_enabled(runtime, s.active && lens_wanted());
    g_showing = g_found && s.active && lens_wanted();
    if (!g_found) {
        render::set_bezel(false);  // nothing draws it
        return;
    }
    bool goggles = get_bool(runtime, Goggles, true);
    if (g_toggle_goggles.exchange(false)) {
        goggles = !goggles;
        runtime->set_uniform_value_bool(g_vars[Goggles], &goggles, 1, 0);
    }
    render::set_bezel(goggles);
    render::set_bezel_scale(get_float(runtime, BezelSize, 1.0f));
    sync_fov(runtime);

    set(runtime, Active, s.active ? 1.0f : 0.0f);
    if (!s.active) return;
    const int look = get_int(runtime, SignalLook, LookAuto);
    const bool clean = look == LookClean;
    set(runtime, LensK1, s.k1);
    set(runtime, LensK2, s.k2);
    set(runtime, Noise, clean ? 0.0f : s.noise);
    set(runtime, Breakup, clean ? 0.0f : s.breakup);
    set(runtime, Digital, (look == LookAuto ? s.digital : look == LookDigital) ? 1.0f : 0.0f);

    // The picture rectangle, as fractions of the window.
    const render::Rect r = render::picture_rect(s.digital);
    const render::Rect screen = render::picture_rect_of_window();
    set(runtime, RectMin, r.x0 / screen.w(), r.y0 / screen.h(), 2);
    set(runtime, RectMax, r.x1 / screen.w(), r.y1 / screen.h(), 2);
}

bool showing() { return g_showing; }

void toggle_goggles() { g_toggle_goggles = true; }

void forget(api::effect_runtime *runtime) {
    if (runtime == g_runtime) g_runtime = nullptr;  // look the handles up again
}

}  // namespace lens
