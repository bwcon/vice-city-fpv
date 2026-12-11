// Vice City FPV drone mode (LarpCity, ViceHook), powered by libfpv. This is ViceCityFPV.core.dll;
// the ViceCityFPV.asi loader calls it every script tick and every ReShade frame,
// and hot-reloads it when a new build is deployed.
#include "drone.h"

#include <string>
#include "fpvapi.h"
#include "keys.h"
#include "lens.h"
#include "log.h"
#include "osd.h"
#include "racewatch.h"
#include "render.h"
#include "tab.h"

namespace {

// The first reading of each key is only a baseline (see drone.cpp).
// ViceHook's key events count too (keys::take_press).
bool key_pressed(int vk) {
    static bool was_down[256], seen[256];
    bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool pressed = seen[vk] && down && !was_down[vk];
    was_down[vk] = down;
    seen[vk] = true;
    return keys::merge_press(vk, pressed);  // ViceHook's events: a second source
}

bool takeover_pending = false, waiting_logged = false;

void tick() {
    static bool first = true;
    if (first) {
        first = false;
        fpvlog::write("first script tick");
        keys::listen();
    }
    tab::tick();
    fpvapi::remember_font();
    // Alt+F9 is ShadowPlay's record key (and the DVR presses it): not a toggle.
    bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    // In a drone race the player already flies the game's drone: the mod's own
    // drone stays in until libfpv can take that one over.
    const bool racing = !drone::active() && racewatch::tick();
    // [Race] AutoTakeover (default on): libfpv takes the race drone as soon as
    // the player sits in it, so it is ready, and armed by the pilot's switch,
    // before the countdown ends.
    if (racing && racewatch::just_entered()) {
        static const bool autotake = [] {
            const std::string ini = fpvlog::mod_dir() + "\\ViceCityFPV.ini";
            int v = GetPrivateProfileIntA("Race", "AutoTakeover", -1, ini.c_str());
            if (v < 0) WritePrivateProfileStringA("Race", "AutoTakeover", "1", ini.c_str());
            return v != 0;
        }();
        if (autotake) {
            fpvlog::write("race drone: taking it over by itself ([Race] AutoTakeover)");
            takeover_pending = true;
        }
    }
    if (key_pressed(keys::vk(keys::Launch)) && !alt) {
        if (racing) {
            fpvlog::write("%s pressed in a race drone: taking it over", keys::name(keys::vk(keys::Launch)));
            takeover_pending = true;
        } else {
            fpvlog::write("%s pressed: %s", keys::name(keys::vk(keys::Launch)), drone::active() ? "landing" : "launching");
            drone::toggle();
        }
    }
    // The game parks the race drone below the map until the race puts it on
    // the start line: taken over there, it would start under the ground.
    if (!racing) {
        takeover_pending = false;
    } else if (takeover_pending) {
        if (racewatch::placed()) {
            takeover_pending = false;
            drone::take_over(racewatch::current());
        } else if (!waiting_logged) {
            fpvlog::write("race drone: below the map, waiting for the race to place it");
            waiting_logged = true;
        }
    }
    if (!takeover_pending) waiting_logged = false;
    drone::tick();
    keys::end_tick();
}

}  // namespace

extern "C" __declspec(dllexport) void vicecity_fpv_core_tick() { tick(); }

// ReShade calls, forwarded by the loader on the render thread. The ImGui
// function table belongs to the loader's ReShade registration.
extern "C" __declspec(dllexport) void vicecity_fpv_core_tab(reshade::api::effect_runtime *runtime,
                                                         const imgui_function_table *table) {
    imgui_function_table_instance() = table;
    tab::draw(runtime);
}
extern "C" __declspec(dllexport) void vicecity_fpv_core_overlay(reshade::api::effect_runtime *runtime,
                                                             const imgui_function_table *table) {
    imgui_function_table_instance() = table;
    osd::draw(runtime);
}
extern "C" __declspec(dllexport) void vicecity_fpv_core_begin_effects(reshade::api::effect_runtime *runtime) {
    lens::begin_effects(runtime);
}
extern "C" __declspec(dllexport) void vicecity_fpv_core_reloaded_effects(reshade::api::effect_runtime *runtime) {
    lens::forget(runtime);
}
extern "C" __declspec(dllexport) void vicecity_fpv_core_release_device(reshade::api::device *device) {
    render::release_device(device);
}

// Called before the loader unloads this core: leave nothing pointing into it.
extern "C" __declspec(dllexport) void vicecity_fpv_core_unload() {
    if (drone::active()) drone::toggle();
    keys::forget();
    render::release_all();
    fpvlog::write("core unloaded");
}
