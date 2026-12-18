#include "tab.h"
#include "dock_lines.h"

#include <atomic>
#include <cstdio>
#include <string>

#include "drone.h"
#include "gear.h"
#include "keys.h"
#include "osd.h"
#include "race.h"
#include "fpvapi.h"
#include "log.h"
#include "models.h"
#include "render.h"

namespace tab {
namespace {

using fpvapi::fpv;
namespace api = reshade::api;

std::atomic<bool> g_load_requested{false};
std::atomic<DWORD> g_last_draw{0};  // GetTickCount of the last tab frame, 0 = never

void append_utf8(char *&out, unsigned c) {
    if (c < 0x80) {
        *out++ = char(c);
    } else if (c < 0x800) {
        *out++ = char(0xC0 | c >> 6);
        *out++ = char(0x80 | (c & 0x3F));
    } else {
        *out++ = char(0xE0 | c >> 12);
        *out++ = char(0x80 | (c >> 6 & 0x3F));
        *out++ = char(0x80 | (c & 0x3F));
    }
}

// Mouse, wheel, keys and typed text over the overlay area go to libfpv.
void forward_input(const ImVec2 &origin, bool hovered, bool focused) {
    ImGuiIO &io = ImGui::GetIO();
    if (hovered) fpv.fpv_overlay_mouse_move(io.MousePos.x - origin.x, io.MousePos.y - origin.y);
    static bool buttons[3];
    for (int b = 0; b < 3; ++b) {
        bool down = io.MouseDown[b] && (hovered || buttons[b]);  // a drag may leave the area
        if (down != buttons[b]) fpv.fpv_overlay_mouse_button(b, down);
        buttons[b] = down;
    }
    if (hovered && (io.MouseWheel != 0 || io.MouseWheelH != 0)) fpv.fpv_overlay_mouse_wheel(io.MouseWheelH, io.MouseWheel);

    struct Key { ImGuiKey imgui; int fpv; };
    static const Key keys[] = {
        {ImGuiKey_Tab, FPV_KEY_TAB}, {ImGuiKey_Enter, FPV_KEY_ENTER}, {ImGuiKey_KeypadEnter, FPV_KEY_ENTER},
        {ImGuiKey_Escape, FPV_KEY_ESCAPE}, {ImGuiKey_Space, FPV_KEY_SPACE},
        {ImGuiKey_LeftArrow, FPV_KEY_LEFT}, {ImGuiKey_RightArrow, FPV_KEY_RIGHT},
        {ImGuiKey_UpArrow, FPV_KEY_UP}, {ImGuiKey_DownArrow, FPV_KEY_DOWN},
        {ImGuiKey_PageUp, FPV_KEY_PAGE_UP}, {ImGuiKey_PageDown, FPV_KEY_PAGE_DOWN},
        {ImGuiKey_Home, FPV_KEY_HOME}, {ImGuiKey_End, FPV_KEY_END}, {ImGuiKey_Insert, FPV_KEY_INSERT},
        {ImGuiKey_Delete, FPV_KEY_DELETE}, {ImGuiKey_Backspace, FPV_KEY_BACKSPACE},
        {ImGuiKey_LeftShift, FPV_KEY_LSHIFT}, {ImGuiKey_RightShift, FPV_KEY_RSHIFT},
        {ImGuiKey_LeftCtrl, FPV_KEY_LCTRL}, {ImGuiKey_RightCtrl, FPV_KEY_RCTRL},
        {ImGuiKey_LeftAlt, FPV_KEY_LALT}, {ImGuiKey_RightAlt, FPV_KEY_RALT},
    };
    static bool was_down[sizeof(keys) / sizeof(keys[0])];
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        bool down = focused && ImGui::IsKeyDown(keys[i].imgui);
        if (down != was_down[i]) fpv.fpv_input_key(keys[i].fpv, down);
        was_down[i] = down;
    }

    if (!focused || io.InputQueueCharacters.Size == 0) return;
    char text[256], *out = text;
    for (int i = 0; i < io.InputQueueCharacters.Size && out < text + sizeof text - 4; ++i) {
        unsigned c = io.InputQueueCharacters[i];
        if (c >= 0x20 && c != 0x7F && (c < 0xD800 || c > 0xDFFF)) append_utf8(out, c);  // no controls, no lone surrogates
    }
    *out = 0;
    if (text[0]) fpv.fpv_overlay_text(text);
}

// The loaded track: its name, personal best and ghost, and sharing it as text.
void draw_tracks() {
    static char name[64], author[64];
    static std::string shown_id, message;
    static bool author_read = false;
    if (!author_read) {
        std::snprintf(author, sizeof author, "%s", race::author().c_str());
        author_read = true;
    }
    const race::TrackInfo t = race::track();
    if (t.loaded) {
        if (shown_id != t.id) {  // another track: show its name
            std::snprintf(name, sizeof name, "%s", t.name);
            shown_id = t.id;
        }
        char pb[32] = "none";
        if (t.best_lap > 0) {
            const int m = int(t.best_lap / 60);
            std::snprintf(pb, sizeof pb, "%d:%05.2f%s", m, t.best_lap - m * 60, t.has_ghost ? " (ghost)" : "");
        }
        ImGui::Text("Track %s by %s   %d gates, %s   id %s   PB %s", t.name, t.author[0] ? t.author : "?", t.gates,
                    t.point_to_point ? "point to point" : "circuit", t.id, pb);
        if (ImGui::InputText("track name (Enter saves)", name, sizeof name, ImGuiInputTextFlags_EnterReturnsTrue,
                             nullptr, nullptr))
            race::rename_track(t.file, name);
        if (ImGui::Button("Copy track", ImVec2(0, 0)))
            message = race::copy_track(t.file) ? "copied: paste it anywhere to share it" : "cannot copy to the clipboard";
        ImGui::SameLine(0.0f, -1.0f);
    } else {
        shown_id.clear();
        ImGui::TextUnformatted("No track loaded. N records a flight, N again ends it and places the gates; or mark gates with your buzzer");
    }
    if (t.loaded) {
        if (ImGui::Button("Start race", ImVec2(0, 0))) race::start_track();
        ImGui::SameLine(0.0f, -1.0f);
    }
    // the saved tracks, read again every 2 s
    static std::vector<race::TrackRow> rows;
    static DWORD next_read = 0;
    if (GetTickCount() >= next_read) rows = race::tracks(), next_read = GetTickCount() + 2000;
    if (ImGui::Button("Paste track", ImVec2(0, 0))) message = race::paste_track();
    if (!message.empty()) {
        ImGui::SameLine(0.0f, -1.0f);
        ImGui::TextUnformatted(message.c_str());
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        const race::TrackRow &row = rows[i];
        if (row.shipped) continue;  // hundreds of them: the track menu can search
        ImGui::PushID(int(i));
        if (ImGui::Button("Race", ImVec2(0, 0))) race::load_track(row.file), race::start_track(), next_read = 0;
        ImGui::SameLine(0.0f, -1.0f);
        if (ImGui::Button(row.loaded ? "Loaded" : "Load", ImVec2(0, 0))) race::load_track(row.file), next_read = 0;
        ImGui::SameLine(0.0f, -1.0f);
        char best[24] = "no best yet";
        if (row.best_lap > 0) std::snprintf(best, sizeof best, "best %d:%05.2f", int(row.best_lap) / 60, row.best_lap - int(row.best_lap) / 60 * 60);
        ImGui::Text("%s   %d gates, %s   %s", row.name.c_str(), row.gates, row.point_to_point ? "point to point" : "circuit", best);
        ImGui::PopID();
    }
    if (ImGui::InputText("your name on new tracks (Enter saves)", author, sizeof author,
                         ImGuiInputTextFlags_EnterReturnsTrue, nullptr, nullptr))
        race::set_author(author);
    race::GhostLook look = race::ghost();
    bool changed = ImGui::Checkbox("Ghost: race against your best lap", &look.on);
    bool save = changed;
    if (look.on) {  // live while dragging, saved when let go
        changed |= ImGui::SliderInt("ghost opacity", &look.alpha, 0, 255, "%d", 0);
        save |= ImGui::IsItemDeactivatedAfterEdit();
        changed |= ImGui::ColorEdit3("ghost color", look.color, 0);
        save |= ImGui::IsItemDeactivatedAfterEdit();
        const bool glow = ImGui::Checkbox("ghost glow: a halo and a light in its color", &look.glow);
        changed |= glow;
        save |= glow;
    }
    if (changed || save) race::set_ghost(look, save);
}

// The key that went down now, 0 for none. Three sources: with ReShade's menu open, Windows' own key state reads as
// nothing (ReShade keeps the keys from the game), so ReShade's and ViceHook's are asked too.
int pressed_key(bool held[256]) {
    const auto modifier = [](int k) { return k == VK_SHIFT || k == VK_CONTROL || k == VK_MENU || (k >= VK_LSHIFT && k <= VK_RMENU); };
    struct Range {
        ImGuiKey first;
        int vk, count;
    };
    static const Range ranges[] = {
        {ImGuiKey_A, 'A', 26}, {ImGuiKey_0, '0', 10}, {ImGuiKey_F1, VK_F1, 12}, {ImGuiKey_Keypad0, VK_NUMPAD0, 10},
        {ImGuiKey_KeypadMultiply, VK_MULTIPLY, 1}, {ImGuiKey_KeypadAdd, VK_ADD, 1}, {ImGuiKey_KeypadSubtract, VK_SUBTRACT, 1},
        {ImGuiKey_KeypadDivide, VK_DIVIDE, 1}, {ImGuiKey_KeypadDecimal, VK_DECIMAL, 1}, {ImGuiKey_Insert, VK_INSERT, 1},
        {ImGuiKey_Delete, VK_DELETE, 1}, {ImGuiKey_Home, VK_HOME, 1}, {ImGuiKey_End, VK_END, 1}, {ImGuiKey_PageUp, VK_PRIOR, 1},
        {ImGuiKey_PageDown, VK_NEXT, 1}, {ImGuiKey_Pause, VK_PAUSE, 1}, {ImGuiKey_ScrollLock, VK_SCROLL, 1},
        {ImGuiKey_Space, VK_SPACE, 1}, {ImGuiKey_Tab, VK_TAB, 1}, {ImGuiKey_Escape, VK_ESCAPE, 1}, {ImGuiKey_GraveAccent, VK_OEM_3, 1},
    };
    for (const Range &r : ranges)
        for (int i = 0; i < r.count; ++i)
            if (ImGui::IsKeyPressed(ImGuiKey(r.first + i), false)) return r.vk + i;
    if (const int k = keys::last_press(); k >= 0x08 && !modifier(k)) return k;
    for (int k = 0x08; k < 0xFF; ++k) {
        if (modifier(k)) continue;
        const bool down = (GetAsyncKeyState(k) & 0x8000) != 0, pressed = down && !held[k];
        held[k] = down;
        if (pressed) return k;
    }
    return 0;
}

// The hotkeys: click one, then press its new key (Esc cancels).
void draw_keys() {
    static int capturing = -1;
    static std::string message;
    static bool held[256];
    if (!ImGui::CollapsingHeader("Change the keys (click to open)###Keys")) return;
    for (int i = 0; i < keys::ActionCount; ++i) {
        const keys::Action a = keys::Action(i);
        ImGui::PushID(i);
        const char *shown = capturing == i ? "press a key..." : keys::name(keys::vk(a));
        if (ImGui::Button(shown, ImVec2(ImGui::GetFontSize() * 8, 0))) {
            capturing = i;
            message.clear();
            for (int k = 0; k < 256; ++k) held[k] = (GetAsyncKeyState(k) & 0x8000) != 0;  // not a press yet
            keys::last_press();
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(keys::label(a));
        bool blocked = false;
        if (const char *who = keys::owner(keys::vk(a), &blocked)) {
            ImGui::SameLine();
            ImGui::TextDisabled("(also %s)", who);
        }
        ImGui::PopID();
    }
    if (capturing >= 0) {
        if (const int k = pressed_key(held)) {
            const char *why = nullptr;
            if (k == VK_ESCAPE) {
            } else if (keys::set(keys::Action(capturing), k, &why)) {
                message = why ? std::string(keys::name(k)) + " is also " + why : std::string();
            } else {
                message = std::string(keys::name(k)) + " belongs to " + (why ? why : "something else") + ": pick another";
            }
            capturing = -1;
        }
    }
    if (!message.empty()) ImGui::TextDisabled("%s", message.c_str());
    if (ImGui::Button("Default keys")) {
        keys::reset();
        capturing = -1;
        message.clear();
    }
    ImGui::TextDisabled("The game runner's F2, F6, F7, F9, F10 and ViceHook's Insert and ` cannot be used.");
}

void draw_status() {
    drone::Status s = drone::status();
    if (s.flying) {
        ImGui::Text("Flying   %.0f km/h   %.1f %.1f %.1f", s.speed_kmh, s.position[0], s.position[1], s.position[2]);
        if (s.arming[0]) ImGui::Text("Arming blocked: %s", s.arming);
    } else {
        ImGui::Text("Input: %s%s", s.device[0] ? s.device : "keyboard", s.needs_setup ? " (needs setup)" : "");
    }
    ImGui::Text("%s launch / land   %s camera   %s respawn   %s move player here   %s OSD style   %s goggles   %s new props",
                keys::name(keys::vk(keys::Launch)), keys::name(keys::vk(keys::Camera)), keys::name(keys::vk(keys::Respawn)),
                keys::name(keys::vk(keys::MovePlayer)), keys::name(keys::vk(keys::OsdStyle)),
                keys::name(keys::vk(keys::Goggles)), keys::name(keys::vk(keys::NewProps)));
    ImGui::Text("Races: %s record / save   %s or AUX3 mark gate   %s undo   %s finish here (point to point)   %s close / open the track",
                keys::name(keys::vk(keys::RaceRecord)), keys::name(keys::vk(keys::RaceGate)),
                keys::name(keys::vk(keys::RaceUndo)), keys::name(keys::vk(keys::RaceFinish)),
                keys::name(keys::vk(keys::RaceNext)));
    draw_keys();
    int laps = race::laps();
    int gates = race::auto_gates();
    if (ImGui::SliderInt("gates on a recorded flight (0: as many as fit)", &gates, 0, 60, "%d", 0)) race::set_auto_gates(gates);
    if (ImGui::SliderInt("laps per race (0 endless)", &laps, 0, 20, "%d", 0)) race::set_laps(laps);
    draw_tracks();
    bool realism = !drone::option(drone::NewPropsOnDisarm);
    if (ImGui::Checkbox("Full realism: bent props stay bent until P or R (no new props on disarm)", &realism))
        drone::set_option(drone::NewPropsOnDisarm, !realism);
    bool repair = drone::option(drone::RepairOnArm);
    if (ImGui::Checkbox("Repair on arm: new props, motors and a full battery every time you arm", &repair))
        drone::set_option(drone::RepairOnArm, repair);
    if (fpvapi::loaded()) {
        bool home = drone::home_on_every_arm();
        if (ImGui::Checkbox("New GPS home point at every arm (off: only the first arm)", &home))
            drone::set_home_on_every_arm(home);
    }
    bool leds = drone::option(drone::LedLights);
    if (ImGui::Checkbox("LED strip on the drone (one color for all: F1 menu; layout: libfpv's LEDs page below)", &leds))
        drone::set_option(drone::LedLights, leds);
    bool react = drone::reactions();
    if (ImGui::Checkbox("People reactions (Num *). Off: nobody sees the drone, no wanted level", &react)) drone::set_reactions(react);
    int people = drone::people();
    if (ImGui::Combo("reaction type", &people,
                     "Calm: they look, but nobody gets hurt and the police stay away\0Normal: they look, and the drone can hurt them\0"
                     "Race reactions: as in the game's drone races (from the next launch; you sit in the drone, a copy of you stays)\0", -1))
        drone::set_people(people);
    bool breakup = drone::option(drone::VideoBreakup);
    if (ImGui::Checkbox("Video breakup when the signal is weak, behind buildings or far away (off: always a clean picture)", &breakup))
        drone::set_option(drone::VideoBreakup, breakup);
    bool sticks = osd::stick_overlay();
    if (ImGui::Checkbox("Stick overlay in the goggles view (mode 2)", &sticks)) osd::set_stick_overlay(sticks);
    ImGui::SliderFloat("headlights: angle above the frame, degrees", drone::headlight_angle(), -30.0f, 65.0f, "%.0f");
    if (ImGui::IsItemDeactivatedAfterEdit()) drone::save_headlight_angle();
    // The pilot's gear: live while flying, saved when a slider is let go.
    for (int i = 0; i < gear::ItemCount; ++i) {
        const gear::Item item = gear::Item(i);
        gear::Placement g = gear::placement(item);
        ImGui::PushID(gear::label(item));
        const bool changed = ImGui::Checkbox(gear::label(item), &g.show);
        if (g.show) {
            const bool radio = item == gear::Radio;
            float *const fit = models::fit(radio);
            ImGui::SliderFloat3("right, forward, up (m)", fit, -0.2f, 0.2f, "%.3f");
            bool done = ImGui::IsItemDeactivatedAfterEdit();
            ImGui::SliderFloat("tilt (degrees)", fit + 3, -60.0f, 60.0f, "%.0f");
            done |= ImGui::IsItemDeactivatedAfterEdit();
            if (done) models::save_fit(radio);
            if (radio) {
                ImGui::SliderFloat("hands further apart (m)", models::hand_spread(), 0.0f, 0.15f, "%.3f");
                if (ImGui::IsItemDeactivatedAfterEdit()) models::save_hand_spread();
            }
        }
        ImGui::PopID();
        if (changed) gear::set_placement(item, g, true);
    }
    ImGui::Separator();
}

// ReShade saves its window layout only when one of its own settings changes or
// when the game closes cleanly, which it often does not. So the tab's dock
// is written here when it changes, as ReShade would write it.
// ponytail: only this tab's own line. Docked into a newly split area, the
// area itself still needs ReShade's save.
void keep_dock(api::effect_runtime *runtime) {
    static ImGuiID saved = 0;
    static bool known = false;
    const ImGuiID dock = ImGui::GetWindowDockID();
    if (!known) saved = dock, known = true;
    if (dock == saved) return;
    saved = dock;
    size_t size = 0;
    if (!reshade::get_config_value(runtime, "OVERLAY", "Window", nullptr, &size) || !size) return;
    std::string all(size, 0);
    reshade::get_config_value(runtime, "OVERLAY", "Window", all.data(), &size);
    all.resize(size);
    char id[32];
    std::snprintf(id, sizeof id, "DockId=0x%08X", dock);
    const std::string lines = dock_lines(all, "[Window][ViceCityFPV]", dock ? id : "");
    reshade::set_config_value(runtime, "OVERLAY", "Window", lines.data(), lines.size());
    fpvlog::write("tab: dock %08X saved in ReShade's settings", dock);
}

}  // namespace

void draw(api::effect_runtime *runtime) {
    keep_dock(runtime);
    g_last_draw = GetTickCount() & ~1u;  // never ahead of the clock
    if (!fpvapi::loaded()) {
        ImGui::TextUnformatted(g_load_requested ? "Loading libfpv..." : "libfpv loads on the first F3, or here.");
        if (!g_load_requested && ImGui::Button("Load libfpv", ImVec2(0, 0))) g_load_requested = true;
        return;
    }
    draw_status();

    ImVec2 avail = render::msvc_vec2(imgui_function_table_instance()->GetContentRegionAvail);
    if (avail.x < 400) avail.x = 400;
    if (avail.y < 400) avail.y = 400;
    const ImVec2 origin = render::msvc_vec2(imgui_function_table_instance()->GetCursorScreenPos);
    fpv.fpv_overlay_set_open(1);
    fpv.fpv_overlay_set_display(avail.x, avail.y, 1.0f);
    if (fpv.fpv_overlay_set_embedded) fpv.fpv_overlay_set_embedded(1);  // the tab is its window
    // Takes the mouse over the area, so ReShade does not drag its window instead.
    ImGui::InvisibleButton("##libfpv", avail,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    forward_input(origin, ImGui::IsItemHovered(0), ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows));
    render::draw(ImGui::GetWindowDrawList(), fpv.fpv_overlay_render(ImGui::GetIO().DeltaTime), origin, runtime);
}

void tick() {
    if (g_load_requested.exchange(false)) fpvapi::load();
    DWORD last = g_last_draw;
    // ReShade's menu closed or another tab: hand the keyboard back to the flight.
    // A second without a tab frame, and the tab still not drawn after
    // fpv_overlay_is_open, which can wait on libfpv's lock (a radio setup
    // closed this way at 300 ms, 2026-10-28).
    if (last && GetTickCount() - last > 1000 && fpvapi::loaded() && fpv.fpv_overlay_is_open() &&
        g_last_draw == last) {
        fpv.fpv_overlay_set_open(0);
        g_last_draw = 0;
    }
}

}  // namespace tab
