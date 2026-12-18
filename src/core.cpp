// Vice City FPV drone mode (LarpCity, ViceHook), powered by libfpv. This is ViceCityFPV.core.dll;
// the ViceCityFPV.asi loader calls it every script tick and every ReShade frame,
// and hot-reloads it when a new build is deployed.
#include "drone.h"

#include <algorithm>
#include <atomic>
#include <string>
#include "fpvapi.h"
#include "keys.h"
#include "lens.h"
#include "log.h"
#include "menu.h"
#include "models.h"
#include "nav.h"
#include "phone.h"
#include "online.h"
#include "osd.h"
#include "peoplelog.h"
#include "racestate.h"
#include "racewatch.h"
#include "render.h"
#include "tab.h"
#include "toast.h"
#include "trackmenu.h"
#include "ui.h"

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

double seconds() {
    LARGE_INTEGER now, hz;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&hz);
    return double(now.QuadPart) / double(hz.QuadPart);
}

std::atomic<int> g_presents{0};  // pictures shown, frame generation's too

// Once a minute, and when the view changes: the mod's own time in a frame, how
// long the game's frames take and how many pictures are shown. On foot too, to
// compare with.
void measure(double began) {
    static const char *view = "";
    static double last = 0, sum = 0, worst = 0, frames_sum = 0, frame_worst = 0;
    static int n = 0, slow = 0, game_frames = 0, last_count = 0;
    const int count = MISC::GET_FRAME_COUNT();  // more than one on: the host gave us no turn in the game's frames between
    const double now = seconds();
    const char *const is = drone::view_name();
    if (n && (is != view || frames_sum > 60)) {
        if (frames_sum > 5)
            fpvlog::write("perf: %s: the mod takes %.2f ms a frame, at most %.1f; game frames %.1f ms, at most %.0f, %.0f %% over 40 ms; %.0f pictures a second; no turn in %.0f %% of the game's frames",
                          view, sum / n * 1000, worst * 1000, frames_sum / n * 1000, frame_worst * 1000, 100.0 * slow / n, g_presents / frames_sum,
                          100.0 * (game_frames - n) / std::max(game_frames, 1));
        sum = worst = frames_sum = frame_worst = 0;
        n = slow = game_frames = 0;
    }
    if (!n) g_presents = 0;
    view = is;
    if (last > 0 && now - last < 2) {  // not the pause menu or a loading screen
        const double own = now - began, frame = now - last;
        sum += own, worst = std::max(worst, own), frames_sum += frame, frame_worst = std::max(frame_worst, frame);
        ++n, slow += frame > 0.040;
        game_frames += count - last_count;
    }
    last = now;
    last_count = count;
}

bool takeover_pending = false, waiting_logged = false;

void tick() {
    static bool first = true;
    if (first) {
        first = false;
        fpvlog::write("first script tick");
        keys::listen();
        phone::install();
    }
    models::prepare();
    tab::tick();
    fpvapi::remember_font();
    // Alt+F9 is ShadowPlay's record key (and the DVR presses it): not a toggle.
    bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    // In a drone race the player already flies the game's drone: the mod's own
    // drone stays in until libfpv can take that one over.
    const bool racing = !drone::active() && !drone::leaving() && racewatch::tick();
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
        if (autotake && !peoplelog::recording()) {
            fpvlog::write("race drone: taking it over by itself ([Race] AutoTakeover)");
            takeover_pending = true;
        }
    }
    nav::tick();
    menu::tick();
    trackmenu::tick();
    if (phone::take_launch()) {
        fpvlog::write("the app on the phone was chosen");
        menu::open();
    }
    const bool chosen = menu::take_launch();
    if (chosen || (key_pressed(keys::vk(keys::Launch)) && !alt && !trackmenu::busy() && !menu::busy())) {
        if (racing) {
            fpvlog::write("%s pressed in a race drone: taking it over", keys::name(keys::vk(keys::Launch)));
            takeover_pending = true;
        } else {
            fpvlog::write("%s pressed: %s", chosen ? "the menu" : keys::name(keys::vk(keys::Launch)), drone::active() ? "landing" : "launching");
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
    const double began = seconds();
    drone::tick();
    racestate::tick(racing || drone::in_race());
    float at[3];
    const bool flying = drone::position(at);
    peoplelog::tick(flying ? at : nullptr, racing, key_pressed(VK_DECIMAL) && !menu::busy() && !trackmenu::busy(), drone::buzzer());
    measure(began);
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
    ++g_presents;
    osd::draw(runtime);
    menu::draw(runtime);
    toast::draw(runtime);
}
extern "C" __declspec(dllexport) void vicecity_fpv_core_begin_effects(reshade::api::effect_runtime *runtime) {
    lens::begin_effects(runtime);
}
extern "C" __declspec(dllexport) void vicecity_fpv_core_reloaded_effects(reshade::api::effect_runtime *runtime) {
    lens::forget(runtime);
}
extern "C" __declspec(dllexport) void vicecity_fpv_core_release_device(reshade::api::device *device) {
    render::release_device(device);
    ui::release_device(device);
}

// Called before the loader unloads this core: leave nothing pointing into it.
extern "C" __declspec(dllexport) void vicecity_fpv_core_unload() {
    if (drone::active()) drone::toggle();
    drone::leave_now();
    nav::let_go();
    phone::remove();
    racestate::stop();
    peoplelog::stop();
    menu::forget();
    trackmenu::forget();
    online::stop();
    models::quit();
    keys::forget();
    render::release_all();
    ui::release_all();
    fpvlog::write("core unloaded");
}
