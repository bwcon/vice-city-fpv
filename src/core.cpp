// GTA VI FPV drone mode (LarpCity, ViceHook), powered by libfpv. This is ViceCityFPV.core.dll;
// the ViceCityFPV.asi loader calls it every script tick and every ReShade frame,
// and hot-reloads it when a new build is deployed.
#include "drone.h"
#include "fpvapi.h"
#include "keys.h"
#include "lens.h"
#include "log.h"
#include "osd.h"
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
    bool vh = keys::take_press(vk);
    if (vh && !pressed) fpvlog::write("key %s: seen by ViceHook only", keys::name(vk));
    return pressed || vh;
}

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
    if (key_pressed(keys::vk(keys::Launch)) && !alt) {
        fpvlog::write("%s pressed: %s", keys::name(keys::vk(keys::Launch)), drone::active() ? "landing" : "launching");
        drone::toggle();
    }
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
