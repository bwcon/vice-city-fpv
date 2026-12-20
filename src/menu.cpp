// The menu in two halves: the script fiber makes a list of rows from the mod's state and runs what a key does to them;
// the render thread draws a copy of that list, in the look of look.h. The first design was LeonidaFPV's, by DeraFPV (GPL-3.0).
#include "menu.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "drone.h"
#include "fpvapi.h"
#include "hud.h"
#include "keys.h"
#include "led_color.h"
#include "lens.h"
#include "log.h"
#include "look.h"
#include "models.h"
#include "nav.h"
#include "online.h"
#include "osd.h"
#include "race.h"
#include "radio_views.h"
#include "shv.h"
#include "toast.h"
#include "track.h"
#include "trackmenu.h"
#include "trainer.h"
#include "ui.h"
#include "wind.h"

namespace menu {
namespace {

// The key that opens the menu.
constexpr keys::Action kMenuKey = keys::Tracks;

// ---- libfpv's newer functions: null with an older libfpv.dll.
#define MENU_FUNCTIONS(X) X(fpv_preset_count) X(fpv_preset_name) X(fpv_radio_setup_start) X(fpv_radio_setup_get) X(fpv_radio_setup_next) \
    X(fpv_radio_setup_skip) X(fpv_radio_setup_back) X(fpv_radio_setup_set_momentary) X(fpv_radio_setup_take_conflict) X(fpv_radio_setup_cancel)
struct Lib {
#define FPV_FN(name) decltype(&::name) name = nullptr;
    MENU_FUNCTIONS(FPV_FN)
#undef FPV_FN
} fpv;

void bind() {
    const HMODULE dll = GetModuleHandleA("libfpv.dll");
    if (!dll) return;
#define FPV_FN(name) fpv.name = reinterpret_cast<decltype(fpv.name)>(reinterpret_cast<void *>(GetProcAddress(dll, #name)));
    MENU_FUNCTIONS(FPV_FN)
#undef FPV_FN
}

// The game's own controls that the mouse and the pad reach past the menu: looking, shooting, aiming, the weapon
// wheel, the camera. The game takes control actions by joaat of their names, as Red Dead Redemption 2 does
// (joaat("INPUT_LOOK_LR") is RDR2's 0xA987235F). ponytail: names from RDR2 and GTA V, not checked in this game;
// a name the game does not have is a no-op. If the mouse still turns the camera, log GET_CONTROL_NORMAL to find it.
constexpr uint32_t joaat(const char *t) {
    uint32_t h = 0;
    for (; *t; ++t) h += uint32_t(*t >= 'A' && *t <= 'Z' ? *t + 32 : *t), h += h << 10, h ^= h >> 6;
    h += h << 3, h ^= h >> 11, h += h << 15;
    return h;
}
static_assert(joaat("INPUT_LOOK_LR") == 0xA987235F);
constexpr uint32_t kBlocked[] = {
    joaat("INPUT_LOOK_LR"), joaat("INPUT_LOOK_UD"), joaat("INPUT_LOOK_UP_ONLY"), joaat("INPUT_LOOK_DOWN_ONLY"),
    joaat("INPUT_LOOK_LEFT_ONLY"), joaat("INPUT_LOOK_RIGHT_ONLY"), joaat("INPUT_LOOK_BEHIND"), joaat("INPUT_LOOK_LEFT"),
    joaat("INPUT_LOOK_RIGHT"), joaat("INPUT_LOOK_UP"), joaat("INPUT_LOOK_DOWN"), joaat("INPUT_ATTACK"),
    joaat("INPUT_ATTACK2"), joaat("INPUT_AIM"), joaat("INPUT_MELEE_ATTACK"), joaat("INPUT_NEXT_CAMERA"),
    joaat("INPUT_SELECT_WEAPON"), joaat("INPUT_OPEN_WHEEL_MENU"), joaat("INPUT_NEXT_WEAPON"), joaat("INPUT_PREV_WEAPON"),
    joaat("INPUT_SELECT_NEXT_WEAPON"), joaat("INPUT_SELECT_PREV_WEAPON"), joaat("INPUT_WEAPON_WHEEL_NEXT"),
    joaat("INPUT_WEAPON_WHEEL_PREV"), joaat("INPUT_VEH_AIM"), joaat("INPUT_VEH_ATTACK"), joaat("INPUT_VEH_ATTACK2"),
    joaat("INPUT_VEH_LOOK_BEHIND"), joaat("INPUT_VEH_MOUSE_CONTROL_OVERRIDE"),
    joaat("INPUT_COVER"), joaat("INPUT_FRONTEND_LB"), joaat("INPUT_FRONTEND_RB"),
};

// ---- What both halves know

enum Tab { Fly, Realism, Drone, Osd, Tracks, Freestyle, Radio, About, TabCount };
const char *const kTabs[TabCount] = {"Fly", "Realism", "Drone", "OSD", "Tracks", "Freestyle", "Radio", "About"};
enum Page { Main, Presets, Spots, Spot, Name, Keys, Setup, Players, TrackList, TrackPage, Lessons, LessonPage, PageCount };
constexpr int kRows = 9;  // at once on the screen; under a heading one less

struct Row {
    enum Kind { Action, Opens, Toggle, Choice, Slider } kind = Action;
    std::string label, value;
    float at = 0;       // a switch: 0 or 1; a slider: 0 to 1
    std::string about;  // the sentence at the bottom
    std::string what;   // a small second line under the label, for a credit
};
struct Line {
    std::string label, value;
    unsigned dot = 0;  // the colour of a light before the value
};
struct Pane {
    std::string title, sub, text;
    int quad = -1;   // a cell of the picture "quads"
    int radio = -1;  // a view of the picture "radio"
    float sticks[4] = {};  // roll, pitch, throttle, yaw
    unsigned glow = 0;     // the LED strip's colour under the drone, 0: none
    bool beam = false;     // the headlights shine from its nose
    std::string by;        // a line under `sub`
    std::vector<Line> lines;
};
struct View {
    bool open = false;
    int tab = Fly, page = Main, sel = 0, top = 0, count = 0;  // sel: of the rows here; -1: the tabs
    std::vector<Row> rows;
    std::string heading, intro, good, bad, edit, about, foot;
    bool editing = false, warn = false;
    float progress = 0;
    Pane pane;
    std::vector<std::pair<const char *, const char *>> hints;
};
std::mutex g_mutex;
View g_view;
std::atomic<bool> g_flying_on{false};

// ---- The script's half: keys

enum Key { None, Toggle, Up, Down, Left, Right, PageUp, PageDown, TabLeft, TabRight, Ok, Back, Escape, Char };
struct Press {
    Key key;
    bool held;
    char c = 0;
};
constexpr DWORD kResumeMs = 2000, kQuietMs = 600, kAfterMs = 300, kNoteMs = 5000;

bool g_open = false, g_launch = false;
bool g_again = false;  // after this landing, start again
int g_tab = Fly, g_page = Main, g_sel[PageCount], g_top[PageCount];
ULONGLONG g_resume_at = 0, g_quiet_until = 0, g_note_until = 0;
std::string g_note;
std::string g_edit;       // the text of the page Name
enum class Edit { Spot, Track, Author, Search } g_edit_what = Edit::Spot;
int g_edit_back = Spots;  // the page after the name
trackmenu::List g_list;   // the tracks or challenges of the page TrackList
std::string g_file;       // the one of the page TrackPage
bool g_after_recording = false;  // the name is for a track that was just recorded
std::vector<nav::Spot> g_spots;
std::vector<nav::Spot> g_players;  // spots from players
size_t g_spot = 0;
std::string g_lesson;  // the one of the page LessonPage
bool g_ask_delete = false;
int g_capture = -1;  // the action that waits for its new key
fpv_radio_setup g_setup{};  // while the page Setup is open

std::vector<Press> g_keys;
Key g_held = None;
DWORD g_held_since = 0, g_repeat_at = 0;
int g_new_key = 0;
BYTE g_down[256];
bool g_listening = false, g_pad = false;  // g_pad: the last press came from the pad

bool repeats(Key k) { return k == Up || k == Down || k == Left || k == Right || k == PageUp || k == PageDown; }

void key_down(Key k) {
    if (k == None || (k != Toggle && !g_open)) return;
    g_keys.push_back({k, false});
    if (!repeats(k)) return;
    g_held = k, g_held_since = GetTickCount(), g_repeat_at = g_held_since + 350;
}

// The character of a key, with the player's own keyboard layout.
char char_of(DWORD key, BYTE scan) {
    wchar_t w[8];
    const HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
    const int n = ToUnicodeEx(key, scan, g_down, w, 8, 4, layout);  // 4: leave the dead keys alone
    return n == 1 && w[0] < 128 && race::name_char(char(w[0])) ? char(w[0]) : 0;
}

void on_key(DWORD key, WORD, BYTE scan, BOOL, BOOL, BOOL was_down, BOOL up) {
    if (key < 256) g_down[key] = up ? 0 : 0x80;
    const Key k = int(key) == keys::vk(kMenuKey) ? Toggle
                  : key == VK_UP ? Up : key == VK_DOWN ? Down : key == VK_LEFT ? Left : key == VK_RIGHT ? Right
                  : key == VK_PRIOR ? PageUp : key == VK_NEXT ? PageDown : key == VK_RETURN ? Ok : key == VK_BACK ? Back
                  : key == VK_ESCAPE ? Escape : key == 'Q' ? TabLeft : key == 'E' ? TabRight : None;
    if (up) {
        if (k == g_held) g_held = None;
        return;
    }
    const bool naming = g_open && g_page == Name;
    if (was_down && !(naming && k == Back)) return;
    g_pad = false;
    if (g_open && g_capture >= 0) {
        const bool modifier = key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU || (key >= VK_LSHIFT && key <= VK_RMENU);
        const bool pad = key >= 0xC3 && key <= 0xDA;  // ViceHook sends the pad's buttons as keys too
        if (!modifier && !pad) g_new_key = int(key);
        return;
    }
    if (naming && (k != Toggle || key < VK_F1)) {  // a letter can be the menu's key
        if (k == Ok || k == Back || k == Escape) g_keys.push_back({k, false});
        else if (const char c = char_of(key, scan)) g_keys.push_back({Char, false, c});
        return;
    }
    key_down(k);
}

struct Pad {
    WORD buttons;
    BYTE left_trigger, right_trigger;
    SHORT lx, ly, rx, ry;
};

// The buttons that are down now; ~0: not for us, and what is down then was not pressed for us. LB + right stick click opens
// and closes. LB and RB change the tab when they go up, and only if no other button was down with them: they are also in the
// combinations that open other mods' menus. For the same reason the D-pad does nothing while one of them is down.
void pad_buttons(unsigned now) {
    static const struct { unsigned bit; Key key; } kMap[] = {{0x0001, Up}, {0x0002, Down}, {0x0004, Left}, {0x0008, Right}, {0x1000, Ok}, {0x2000, Back}};
    constexpr unsigned kLeft = 0x0100, kRight = 0x0200, kTabKeys = kLeft | kRight, kOpen = kLeft | 0x0080, kDpad = 0x000F;
    static unsigned before = 0;
    static bool alone = false;
    if (now == ~0u) return alone = false, void(before = now);
    const unsigned down = now & ~before, up = before == ~0u ? 0 : before & ~now;
    before = now;
    if (down) g_pad = true;
    if (down & kTabKeys) alone = true;
    if ((now & kTabKeys) && (now & (now - 1))) alone = false;  // two buttons or more
    if ((now & kOpen) == kOpen && (down & kOpen)) key_down(Toggle);
    if (alone && (up & kTabKeys)) alone = false, key_down(up & kLeft ? TabLeft : TabRight);
    for (const auto &m : kMap) {
        if ((down & m.bit) && !((m.bit & kDpad) && (now & kTabKeys))) key_down(g_page == Name && m.key == Back ? Escape : m.key);
        if ((up & m.bit) && m.key == g_held) g_held = None;
    }
}

// Not in flight and not in the radio setup: a radio can look like a pad, and its switches would press buttons.
void read_pad() {
    static const auto state = reinterpret_cast<BOOL (*)(Pad *)>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "getPadState")));
    Pad p{};
    pad_buttons(!state || drone::active() || (g_open && g_page == Setup) || !state(&p) ? ~0u : p.buttons);
}

void repeat_key() {
    const DWORD now = GetTickCount();
    if (!g_open) g_held = None;
    if (g_held == None || int(now - g_repeat_at) < 0) return;
    g_keys.push_back({g_held, true});
    g_repeat_at = now + (now - g_held_since > 1500 ? 40 : 90);
}

// ---- The script's half: what is in the menu

// A row and what a key does to it: 0 Enter, -1 and 1 the arrows.
struct Item : Row {
    std::function<void(int)> act;
};

void note(const std::string &text) { g_note = text, g_note_until = GetTickCount64() + kNoteMs; }

void go(int page) {
    g_page = page;
    g_sel[page] = g_top[page] = 0;
    g_ask_delete = false;
    g_capture = -1;
}

void close(bool fly_on) {
    if (g_page == Setup) fpv.fpv_radio_setup_cancel();
    go(Main);
    g_open = g_after_recording = false;
    g_quiet_until = GetTickCount64() + kQuietMs;
    g_resume_at = GetTickCount64() + (fly_on ? kResumeMs : 0);
}

Item action(const std::string &label, const std::string &value, const std::string &about, std::function<void()> run, Row::Kind kind = Row::Action) {
    Item i;
    i.kind = kind, i.label = label, i.value = value, i.about = about;
    i.act = [run](int step) { if (!step) run(); };
    return i;
}
Item opens(const std::string &label, const std::string &value, const std::string &about, std::function<void()> run) { return action(label, value, about, run, Row::Opens); }
Item toggle(const char *label, bool on, const std::string &about, std::function<void(bool)> set) {
    Item i;
    i.kind = Row::Toggle, i.label = label, i.at = on, i.about = about;
    i.act = [on, set](int) { set(!on); };
    return i;
}
Item choice(const char *label, const std::vector<const char *> &names, int at, const std::string &about, std::function<void(int)> set) {
    const int n = int(names.size());
    Item i;
    i.kind = Row::Choice, i.label = label, i.value = names[std::clamp(at, 0, n - 1)], i.about = about;
    i.act = [n, at, set](int step) { set((at + (step ? step : 1) + n) % n); };
    return i;
}
Item slider(const char *label, float value, float most, float step, const std::string &shown, const std::string &about, std::function<void(float)> set, float least = 0) {
    Item i;
    i.kind = Row::Slider, i.label = label, i.value = shown, i.about = about, i.at = std::clamp((value - least) / (most - least), 0.0f, 1.0f);
    i.act = [=](int s) { if (s) set(std::clamp(value + float(s) * step, least, most)); };
    return i;
}
Item option(const char *label, drone::Option o, const std::string &about) {
    return toggle(label, drone::option(o), about, [o](bool on) { drone::set_option(o, on); });
}

std::string key(keys::Action a) { return keys::name(keys::vk(a)); }

// Which quad model flies for a preset. models.cpp goes by the motors' distance; here only the name is known.
int quad_cell(const std::string &preset) {
    const auto has = [&](const char *word) { return preset.find(word) != std::string::npos; };
    const int size = has("65") || has("Bayside") ? 1 : has("75") || has("hoop") || has("obula") ? 2 : 0;
    const int look = drone::own_look(preset) >= 0 && preset != drone::preset() ? drone::own_look(preset) : models::look();
    return (look == 1 ? 3 : 0) + size;
}
// The drones to choose from, this mod's own first.
std::vector<std::string> drone_names() {
    std::vector<std::string> all;
    for (uint32_t i = 0; i < fpv.fpv_preset_count(); ++i)
        if (const char *name = fpv.fpv_preset_name(i)) all.push_back(name);
    std::stable_partition(all.begin(), all.end(), [](const std::string &name) { return drone::own_look(name) >= 0; });
    return all;
}
// The names of our own models; the second look has its maker's.
const char *model_name(int cell) { return cell >= 3 ? "LeonidaFPV" : cell ? "Bayside Buzz" : "Leonida Lightning"; }

void start_setup() {
    if (!fpv.fpv_radio_setup_start || !fpv.fpv_radio_setup_get || !fpv.fpv_radio_setup_cancel) return note("This libfpv.dll has no guided setup. Use ReShade's ViceCityFPV tab.");
    if (drone::active()) return note("Land the drone first: while it waits in the air, its radio waits too.");
    const fpv_result r = fpv.fpv_radio_setup_start();
    if (r == FPV_ERROR_BUSY) return note("ReShade's ViceCityFPV tab sets up a radio now. Finish it there first.");
    if (r != FPV_OK) return note("No radio found. Plug it in, turn it on, and choose USB joystick on it.");
    g_setup = {};
    g_pad = false;  // from here on only the keyboard works: the hints name its keys
    go(Setup);
}

void edit_name(const std::string &name, int back, Edit what = Edit::Spot) { g_edit = name, g_edit_back = back, g_edit_what = what, go(Name); }

void add_spot() {
    float at[4];
    if (!drone::pilot_spot(at)) return note("You cannot save a place here.");
    const std::string name = "Spot " + std::to_string(g_spots.size() + 1);
    if (!nav::add_spot(at, name)) return note("The place could not be saved.");
    g_spots = nav::spots();
    if (g_spots.empty()) return;
    g_spot = g_spots.size() - 1;
    edit_name(name, Spots);
}

std::string distance_text(float m) {
    char buf[32];
    if (m < 1000) std::snprintf(buf, sizeof buf, "%.0f m", m);
    else std::snprintf(buf, sizeof buf, "%.1f km", m / 1000);
    return buf;
}

std::string distance_text(const nav::Spot &s) {
    const shv::Vec3 p = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), false);
    return distance_text(std::hypot(s.x - p.x, s.y - p.y));
}

// The rows above the tracks from players: the search and the sort. Nothing to search in an empty list.
int heads() { return g_list.from_players() && !(g_list.rows.empty() && g_list.search.empty()) ? 2 : 0; }

void open_tracks(int tab) {
    g_list.tab = tab;
    g_list.refresh();
    go(TrackList);
    if (g_list.from_players()) online::refresh();
}

// Reads the list again. The same row stays selected in a changed list.
void reload_tracks() {
    int &sel = g_sel[TrackList];
    const int at = sel - heads(), before = int(g_list.rows.size());
    const std::string file = at >= 0 && at < before ? g_list.rows[at].file : "";
    g_list.refresh();
    const int now = int(g_list.rows.size());
    if (at >= before && !g_list.from_players()) sel += now - before;  // a row under the tracks
    for (int i = 0; i < now && !file.empty(); ++i)
        if (g_list.rows[i].file == file) sel = heads() + i;
    if (g_page == TrackPage && !g_list.find(g_file)) g_page = TrackList;
}

Item record_row(bool freestyle) {
    const std::string k = key(freestyle ? keys::Freestyle : keys::RaceRecord);
    const bool on = race::recording();
    return action(on ? "Save the recording" : freestyle ? "Record a challenge" : "Record a track", k,
                  on ? "Ends the recording and saves it. Do it on the tab where you started it." : freestyle ? "Do your tricks, then press " + k + ". Each one becomes a place on the map." : "Fly your track, then press " + k + ". The gates are placed for you.", [freestyle] {
        if (!drone::active()) return note("Start the drone first.");
        if (!drone::own_tracks()) return note("This is one of the game's own races. End it first.");
        race::ask_recording(freestyle);
        close(true);
    });
}

void fly_rows(std::vector<Item> &r) {
    const bool flying = drone::active();
    r.push_back(action(flying ? "Land the drone" : "Start the drone", key(keys::Launch),
                       flying ? "Ends the flight and goes back to you." : "The drone takes off in front of you.", [] { close(false), g_launch = true; }));
    if (fpvapi::loaded())
        r.push_back(toggle("New home at every arm", drone::home_on_every_arm(), "The home arrow points to the place where you armed last. Off: where you armed first.",
                           [](bool on) { drone::set_home_on_every_arm(on); }));
    r.push_back(action("Move the player to the drone", key(keys::MovePlayer), "Ends the flight and puts you on foot under the drone. Then \"Save this place\" saves that spot.", [] {
        if (!drone::active()) return note("Start the drone first. Then this puts you where the drone is.");
        drone::move_player_here();
        close(false);
    }));
    r.push_back(opens("Saved spots", "", "Save the place where you stand, and come back to it later.", [] { g_spots = nav::spots(), go(Spots); }));
}

void realism_rows(std::vector<Item> &r) {
    r.push_back(toggle("People reactions", drone::reactions(), "People see the drone and react to it. Off: nobody minds it, and the police leave you alone. " + key(keys::Calm) + " changes it in flight.",
                       [](bool on) { drone::set_reactions(on); }));
    static const char *const kTypes[drone::PeopleCount] = {
        "Calm: people look at the drone, but it hurts nobody and the police stay away.",
        "Normal: people look at the drone, and it hurts them when it hits them.",
        "Race reactions: as in the game's drone races, people look, point and run. A copy of you stays at the start."};
    const int people = std::clamp(drone::people(), 0, drone::PeopleCount - 1);
    if (drone::reactions())
        r.push_back(choice("Reaction type", {"Calm", "Normal", "Race reactions"}, people, kTypes[people], [](int v) { drone::set_people(v); }));
    if (drone::reactions() && drone::race_waits())
        r.push_back(action("Start again with race reactions", "", "This flight began without them. This lands the drone and starts it again in front of you.", [] { close(false), g_launch = g_again = true; }));
    r.push_back(toggle("Wind", wind::on(), "Wind from the game's weather pushes the drone, as the trees and hair show. Off: still air.", [](bool on) { wind::set_on(on); }));
    if (wind::on())
        r.push_back(toggle("Buildings block the wind", wind::shelter(),
                           "Calm air behind buildings and gusts around them. It costs extra collision checks in the city: turn it off if the game gets slower.",
                           [](bool on) { wind::set_shelter(on); }));
    r.push_back(option("Repair on arm", drone::RepairOnArm, "Each time you arm you get new props, good motors and a full battery."));
    r.push_back(toggle("Full realism", !drone::option(drone::NewPropsOnDisarm), "Bent props stay bent after you disarm. " + key(keys::NewProps) + " puts new ones on.",
                       [](bool on) { drone::set_option(drone::NewPropsOnDisarm, !on); }));
}

void drone_rows(std::vector<Item> &r) {
    r.push_back(opens("Drone", drone::preset(), "Choose the drone that you fly, from tiny whoops to long range.", [] {
        if (!fpv.fpv_preset_count || !fpv.fpv_preset_name) return note("libfpv is not ready, so there are no drones to choose from.");
        go(Presets);
        const std::vector<std::string> names = drone_names();
        const auto now = std::find(names.begin(), names.end(), drone::preset());
        if (now != names.end()) g_sel[Presets] = int(now - names.begin());
    }));
    r.push_back(choice("Model", {model_name(quad_cell(drone::preset()) % 3), model_name(3)}, models::look(), "How the drone looks. It flies the same. The second look is from LeonidaFPV.", [](int v) { models::set_look(v); }));
    r.push_back(option("LED strip", drone::LedLights, "Lights on the arms. They also light the ground."));
    if (drone::option(drone::LedLights)) {
        std::vector<const char *> colors;
        for (const leds::Color &c : leds::kColors) colors.push_back(c.name);
        r.push_back(choice("LED color", colors, drone::led_color(),
                           drone::led_color() ? "One color for all LEDs, on every drone. \"Betaflight\" goes back to the colors of each drone's own setup."
                                              : "Each drone shows its own setup. Change it in Betaflight Configurator, or on the LEDs page of ReShade's ViceCityFPV tab.",
                           [](int v) { drone::set_led_color(v); }));
    }
    r.push_back(choice("Headlights", {"Off", "On", "Bright", "Auto"}, drone::headlights(), "Auto turns them on at night.",
                       [](int v) { drone::set_headlights(v); }));
    const char *const beam_about[drone::BeamCount] = {
        "Flood: a wide beam on the ground ahead, for most flying.", "Spot: one narrow beam that reaches far, for fast lines.",
        "Wide: close and very wide, for whoops and indoors.", "Off-road: low and very wide, for the ground just ahead."};
    const int beam = std::clamp(drone::headlight_beam(), 0, drone::BeamCount - 1);
    r.push_back(choice("Headlight beam", {"Flood", "Spot", "Wide", "Off-road"}, beam, std::string(beam_about[beam]) + " " + key(keys::Headlights) + " goes through them in flight, then off.",
                       [](int v) { drone::set_headlight_beam(v); }));
    const float aim = std::round(*drone::headlight_angle());
    r.push_back(slider("Headlight angle", aim, 65, 5, std::to_string(int(aim)) + "\xC2\xB0", "How high the headlights shine, from 30 degrees down to 65 up. 0 is along the frame.",
                       [](float v) { *drone::headlight_angle() = v, drone::save_headlight_angle(); }, -30));
    // the FPV camera
    const auto &api = fpvapi::fpv;
    if (api.fpv_camera_get_fov && api.fpv_camera_set_fov) {
        const float fov = std::round(api.fpv_camera_get_fov());
        r.push_back(slider("Camera FOV", fov, 150, 5, std::to_string(int(fov)) + "\xC2\xB0", "How wide the FPV camera sees, from 60 to 150 degrees.",
                           [](float v) { fpvapi::fpv.fpv_camera_set_fov(v); }, 60));
    }
    if (api.fpv_camera_get_uptilt && api.fpv_camera_set_uptilt) {
        const float tilt = api.fpv_camera_get_uptilt();  // -1: the drone's own
        r.push_back(slider("Camera uptilt", std::max(tilt, 0.0f), 70, 5, tilt < 0 ? "Drone's" : std::to_string(int(std::lround(tilt))) + "\xC2\xB0",
                           "How far the camera tilts up. More tilt for faster flying. Left from 0 goes back to the drone's own.",
                           [tilt](float v) { fpvapi::fpv.fpv_camera_set_uptilt(v <= 0 && tilt <= 0 ? -1 : v); }));
    }
}

Item tricks_row() {
    return toggle("Count my tricks", hud::on(hud::Tricks), "Shows each trick and your combo score in the goggles.", [](bool on) { hud::set(hud::Tricks, on); });
}

void osd_rows(std::vector<Item> &r) {
    std::vector<const char *> names;
    for (int i = 0; i < hud::OsdCount; ++i) names.push_back(hud::osd_name(hud::Osd(i)));
    r.push_back(choice("OSD style", names, hud::osd(), "Analog is the classic look, HD is sharp, O4 looks like new digital goggles.", [](int v) { hud::set_osd(hud::Osd(v)); }));
    r.push_back(tricks_row());
    r.push_back(toggle("Compass", hud::on(hud::Compass), "A strip at the top shows where north is.", [](bool on) { hud::set(hud::Compass, on); }));
    r.push_back(toggle("Pilot marker", hud::on(hud::Pilot), "Marks the place where you stand, so you find your way back.", [](bool on) { hud::set(hud::Pilot, on); }));
    if (hud::osd() == hud::O4)
        r.push_back(toggle("Crosshair", hud::on(hud::Crosshair), "A small cross in the middle of the O4 picture.", [](bool on) { hud::set(hud::Crosshair, on); }));
    r.push_back(toggle("Stick overlay", osd::stick_overlay(), "Shows your sticks on the screen, good for videos.", [](bool on) { osd::set_stick_overlay(on); }));
    r.push_back(choice("Stick overlay at", {"Bottom", "Top"}, hud::sticks_at_top(), "Where on the screen the stick overlay shows.", [](int v) { hud::set_sticks_at_top(v == 1); }));
    r.push_back(option("Video breakup", drone::VideoBreakup, "The picture breaks up far away and behind buildings. Off: always clean."));
    r.push_back(toggle("Goggles frame", render::bezel(), "Shows the inside of the goggles around the picture.", [](bool) { lens::toggle_goggles(); }));
}

void track_rows(std::vector<Item> &r) {
    r.push_back(opens("My tracks", "", "Race, name and share the tracks that you recorded.", [] { open_tracks(0); }));
    r.push_back(opens("Tracks from players", "", "Tracks that other players made. Pick one and race it.", [] { open_tracks(1); }));
    r.push_back(record_row(false));
    const int laps = race::laps(), gates = race::auto_gates();
    r.push_back(slider("Laps", float(laps), 20, 1, laps ? std::to_string(laps) : "Endless", "How many laps a race has.", [](float v) { race::set_laps(int(v + 0.5f)); }));
    r.push_back(slider("Gates on a new track", float(gates), 60, 1, gates ? std::to_string(gates) : "Auto", "How many gates a recorded flight gets. Auto: as many as fit.",
                       [](float v) { race::set_auto_gates(int(v + 0.5f)); }));
    r.push_back(toggle("Ghost", race::ghost().on, "Your best lap flies along, see-through.", [](bool on) {
        race::GhostLook look = race::ghost();
        look.on = on;
        race::set_ghost(look, true);
    }));
}

void freestyle_rows(std::vector<Item> &r) {
    const std::vector<trainer::Info> lessons = trainer::lessons();
    const int done = int(std::count_if(lessons.begin(), lessons.end(), [](const trainer::Info &l) { return l.done; }));
    r.push_back(opens("Learn tricks", std::to_string(done) + " of " + std::to_string(lessons.size()) + " done", "Pick a trick and fly it. After each try the mod tells you what to change.", [] { trainer::lessons(true), go(Lessons); }));
    r.push_back(opens("My challenges", "", "Fly, name and share the challenges that you recorded.", [] { open_tracks(2); }));
    r.push_back(opens("Challenges from players", "", "Do the tricks that other players set, and beat their score.", [] { open_tracks(3); }));
    r.push_back(record_row(true));
    r.push_back(tricks_row());
}

void lessons_rows(std::vector<Item> &r) {
    const std::string now = trainer::current();
    for (const trainer::Info &l : trainer::lessons())
        r.push_back(opens(l.lesson.name, l.lesson.name == now ? "Running" : l.done ? "Done" : lesson::level_name(l.lesson.level), std::string(lesson::level_name(l.lesson.level)) + ". Three clean tries in a row finish a lesson.",
                          [name = l.lesson.name] { g_lesson = name, go(LessonPage); }));
    if (r.empty()) r.push_back(action("No lessons found", "", "The folder tricks is missing in mods\\ViceCityFPV. Install the mod again.", [] {}));
}

const trainer::Info *lesson_of(const std::vector<trainer::Info> &all) {
    const auto i = std::find_if(all.begin(), all.end(), [](const trainer::Info &l) { return l.lesson.name == g_lesson; });
    return i == all.end() ? nullptr : &*i;
}

// The place to train: a spot with this name, the player's own one before one that comes with the mod.
constexpr char kTrainingPlace[] = "Training place";
bool training_place(nav::Spot &to) {
    for (const std::vector<nav::Spot> &all : {nav::spots(), nav::player_spots(kTrainingPlace)})
        for (const nav::Spot &s : all)
            if (_stricmp(s.name.c_str(), kTrainingPlace) == 0) return to = s, true;
    return false;
}

void lesson_page_rows(std::vector<Item> &r) {
    const std::vector<trainer::Info> all = trainer::lessons();
    const trainer::Info *const l = lesson_of(all);
    if (!l) return;
    if (trainer::current() == g_lesson) {
        r.push_back(action("End the lesson", "", "Back to free flight, with combos and challenges.", [] { trainer::stop(), note("The lesson is over."); }));
    } else {
        r.push_back(action("Start the lesson", "", "Fly the trick as often as you like. Combos, races and challenges are off until you end the lesson.", [] {
            const bool flying = drone::active();
            if (const std::string why = trackmenu::why_no_race(); !why.empty()) return note(why);
            if (const std::string why = trainer::start(g_lesson); !why.empty()) return note(why);
            close(flying);
            g_launch = !flying;
        }));
    }
    if (!l->lesson.video.empty())
        r.push_back(action("Watch the video", l->lesson.video_by, "Opens YouTube in your browser" + (l->lesson.video_by.empty() ? std::string(".") : ". The video is by " + l->lesson.video_by + "."), [url = l->lesson.video] {
            race::open_url(url);
            note("The video opens in your browser.");
        }));
    r.push_back(action("Go to the training place", "", "Takes you to the spot with the name \"Training place\". Save one in an open area.", [] {
        nav::Spot s;
        if (!training_place(s)) return note("There is none yet. Save a spot with the name \"Training place\" in an open area.");
        if (drone::active()) return note("Land the drone first.");
        nav::go_to(s);
        close(false);
    }));
}

void lesson_pane(Pane &p) {
    const std::vector<trainer::Info> all = trainer::lessons();
    const int at = g_sel[Lessons];
    const trainer::Info *const l = g_page == LessonPage ? lesson_of(all) : at >= 0 && at < int(all.size()) ? &all[at] : nullptr;
    if (!l) return;
    p.title = l->lesson.name;
    p.sub = std::string(lesson::level_name(l->lesson.level)) + (l->done ? ", done" : "") + (l->lesson.author.empty() ? "" : ", by " + l->lesson.author);
    p.text = l->lesson.about;
    if (l->lesson.height > 0) p.lines.push_back({"Start at", lesson::number(l->lesson.height) + " m or higher"});
    int n = 0;
    for (const lesson::Row &row : lesson::rows(l->lesson)) p.lines.push_back({std::to_string(++n), row.label});
    const size_t most = (482 - 30 * (p.text.size() / 46 + 1)) / 40;  // what fits over the text: 6 over the longest
    if (p.lines.size() > most) {
        const size_t more = p.lines.size() - most + 1;
        p.lines.resize(most - 1), p.lines.push_back({"", "and " + std::to_string(more) + " more"});
    }
}

void radio_rows(std::vector<Item> &r) {
    r.push_back(opens("Set up my radio", drone::status().needs_setup ? "Needed" : "", "We go through it one step at a time: first the sticks, then the switches.", start_setup));
    r.push_back(opens("Keys", "", "See every key of the mod, and change it.", [] { go(Keys); }));
}

void about_rows(std::vector<Item> &r) {
    // what it is for, short, on the row; the whole sentence at the bottom. Ben's order: Noclip FPV Drone first, the other FPV
    // projects as their work came in, Hammerill's last of them, then the tools
    static const struct { const char *name, *by, *what, *about; } kCredits[] = {
        {"Noclip FPV Drone", "NoclipFPV", "The idea, and how to check for collisions", "NoclipFPV: inspired me to port my mod to this game."},
        {"LarpFPV", "Printathan", "How people notice the drone, and models in the game", "How people notice the drone, and how it gets into the game."},
        {"LeonidaFPV", "DeraFPV", "Original menu design, tricks, O4 style OSD, saved spots, phone app", "The original design of this menu, the tricks, the O4 style OSD, the saved spots and the phone app."},
        {"Lesson videos", "headmazta", "The tutorials behind \"Watch the video\"", "Learn tricks opens these videos on YouTube. The texts of the lessons are our own."},
        {"gtaiv-fpv", "Hammerill", "The base of this mod", "The FPV mod for an older game that this one grew from."},
        {"libfpv", "Hammerill", "Flies the drone, reads your radio", "Flies the drone and reads your radio."},
        // the tools
        {"SimITL", "AJ92", "The physics of the drone", "The physics: motors, props, battery and air."},
        {"Betaflight", "Its team", "The flight controller firmware", "The real flight controller firmware. It runs in this mod."},
        {"ViceHook", "Ethan Aldrich", "Runs the mod in the game", "Lets this mod talk to the game."},
        {"vicerpf", "Ethan Aldrich", "Makes the drone models from your game files", "Reads the game files that our drone models need."},
    };
    for (const auto &c : kCredits) r.push_back(action(c.name, c.by, c.about, [] {})), r.back().what = c.what;
}

void preset_rows(std::vector<Item> &r) {
    const std::string now = drone::preset();
    for (const std::string &name : drone_names()) {
        r.push_back(action(name, name == now ? "Selected" : "", drone::own_look(name) >= 0 ? "Press Enter to fly this one. It brings its own model and OSD style, and you can change both." : "Press Enter to fly this one.", [name] {
            if (drone::set_preset(name.c_str())) note(name + (drone::active() ? " flies now." : " flies next."));
            else note("This drone could not be chosen.");
        }));
    }
}

void spots_rows(std::vector<Item> &r) {
    r.push_back(action("Save this place", "", "Saves where you stand now, and the way you look.", add_spot));
    for (size_t i = 0; i < g_spots.size(); ++i)
        r.push_back(opens(g_spots[i].name, distance_text(g_spots[i]), "Go there, rename it, copy it or delete it.", [i] { g_spot = i, go(Spot); }));
    r.push_back(opens("Spots from players", "", "Good places that other players sent in.", [] {
        online::refresh_spots();
        g_players = nav::player_spots();
        go(Players);
    }));
    r.push_back(action("Paste a spot", "from the clipboard", "Adds spots that a friend copied as text.", [] { note(nav::paste_spots()), g_spots = nav::spots(); }));
    r.push_back(action("Submit my spots", "", "Opens a form on GitHub with your spots in it. You read it and send it. A person checks each spot first.", [] {
        std::vector<size_t> all;
        for (size_t i = 0; i < g_spots.size(); ++i) all.push_back(i);
        note(all.empty() ? std::string("You have no spots yet. Save one first.") : nav::submit_spots(all));
    }));
}

void players_rows(std::vector<Item> &r) {
    g_players = nav::player_spots();  // read again only when a newer list came
    if (g_players.empty()) r.push_back(action("No spots from players yet", "", online::spots_status(), [] {}));
    for (size_t i = 0; i < g_players.size(); ++i) {
        const nav::Spot &s = g_players[i];
        std::string about = "By " + (s.author.empty() ? std::string("a player") : s.author) + ". Enter: go there.";
        if (!s.note.empty()) about += " " + s.note;
        r.push_back(action(s.name, race::area_of(s.x, s.y), about, [i] {
            if (drone::active()) return note("Land the drone first.");
            if (i < g_players.size()) nav::go_to(g_players[i]);
            close(false);
        }));
    }
}

void spot_rows(std::vector<Item> &r) {
    if (g_spot >= g_spots.size()) return;
    r.push_back(action("Go there", "", "Puts you at this place. Only on foot, not while the drone flies.", [] {
        if (drone::active()) return note("Land the drone first.");
        nav::go_to(g_spot);
        close(false);
    }));
    r.push_back(action("Rename", "", "Gives this place a new name.", [] { edit_name(g_spots[g_spot].name, Spot); }));
    r.push_back(action("Copy as text", "", "Puts this place on the clipboard as one line, to send to a friend.", [] {
        note(nav::copy_spot(g_spot) ? "Copied. Paste it anywhere to share it." : "The clipboard is busy. Try again.");
    }));
    r.push_back(action("Delete", g_ask_delete ? "Sure?" : "", g_ask_delete ? "Press Enter again to delete this place for good." : "Removes this place from the list.", [] {
        if (!g_ask_delete) return void(g_ask_delete = true);
        if (!nav::delete_spot(g_spot)) note("The place could not be deleted.");
        g_spots = nav::spots();
        go(Spots);
    }));
}

void key_rows(std::vector<Item> &r) {
    for (int i = 0; i < keys::ActionCount; ++i) {
        const keys::Action a = keys::Action(i);
        bool blocked = false;
        const char *const who = keys::owner(keys::vk(a), &blocked);
        r.push_back(action(keys::label(a), g_capture == i ? "Press a key..." : keys::name(keys::vk(a)),
                           g_capture == i ? "Press the new key now. Esc keeps the old one." : who ? std::string("This key also belongs to ") + who + "." : "Press Enter, then the new key.",
                           [i] { g_capture = i, g_new_key = 0; }));
    }
    r.push_back(action("Default keys", "", "Puts every key back as it was.", [] { keys::reset(), note("Every key is back on its default."); }));
}

void setup_rows(std::vector<Item> &r) {
    if (g_setup.done) {
        r.push_back(action("Finish", "", "Your radio is saved. You can fly now.", [] { fpv.fpv_radio_setup_cancel(), go(Main); }));
        return;
    }
    if (g_setup.conflict[0]) {
        r.push_back(action("Use it here", "", "Takes the switch away from what it did before.", [] { fpv.fpv_radio_setup_take_conflict(1); }));
        r.push_back(action("Use it for both", "", "One switch then does both things.", [] { fpv.fpv_radio_setup_take_conflict(0); }));
    } else {
        r.push_back(action("Next", "", "Goes on when this step is right.", [] { fpv.fpv_radio_setup_next(); }));
    }
    if (g_setup.momentary_choice)
        r.push_back(toggle("It is a button", g_setup.momentary, "For a button that jumps back: each press turns it on or off.", [](bool on) { fpv.fpv_radio_setup_set_momentary(on); }));
    if (g_setup.can_skip) r.push_back(action("Skip this step", "", "Leaves this one out. You can set it later.", [] { fpv.fpv_radio_setup_skip(); }));
    if (g_setup.step > FPV_RADIO_SETUP_REST) r.push_back(action("One step back", "", "Does the last step again.", [] { fpv.fpv_radio_setup_back(); }));
    r.push_back(action("Stop the setup", "", "Nothing is saved. Your radio works as before.", [] { fpv.fpv_radio_setup_cancel(), go(Main); }));
}

const char *thing() { return g_list.freestyle() ? "challenge" : "track"; }

std::string time_text(double s) {
    const int ms = int(s * 1000 + 0.5);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d:%02d.%03d", ms / 60000, ms / 1000 % 60, ms % 1000);
    return buf;
}

void track_list_rows(std::vector<Item> &r) {
    const std::string one = thing(), many = one + "s";
    const bool players = g_list.from_players();
    const int n = int(g_list.rows.size());
    if (heads()) {
        r.push_back(opens("Search", g_list.search.empty() ? std::to_string(n) + " " + (n == 1 ? one : many) : g_list.search + ": " + std::to_string(n), "Finds a name, a player or an area.",
                          [] { edit_name(g_list.search, TrackList, Edit::Search); }));
        r.push_back(choice("Sort", {"Newest first", "Nearest first", "Shortest first", "By name"}, g_list.sort, "Which " + many + " come first.", [](int v) { g_list.sort = v, reload_tracks(); }));
    } else if (players) {
        r.push_back(action("No " + many + " from players yet", "", "Submit yours, and it can be the first one!", [] {}));
    }
    for (const race::TrackRow &t : g_list.rows) {
        const std::string length = std::to_string(int(std::lround(t.metres))) + " m long";
        const std::string about = players ? t.area + ", " + (g_list.sort == trackmenu::Shortest ? length : distance_text(g_list.away(t)))
                                          : t.tricks ? std::to_string(t.tricks) + " tricks" : std::to_string(t.gates) + " gates";
        const std::string best = t.tricks ? t.best_score ? std::to_string(t.best_score) + " pts" : "" : t.best_lap > 0 ? time_text(t.best_lap) : "";
        r.push_back(opens(t.name, t.loaded ? "Loaded" : !best.empty() ? best : about, players ? "Fly it, load it to practice, or copy it." : "Fly it, rename it, share it or delete it.", [file = t.file] { g_file = file, go(TrackPage); }));
    }
    if (players) return;
    const size_t left = g_list.unsent().size();
    r.push_back(action("Submit my " + many, !n ? "" : left ? std::to_string(left) + " new" : "All sent", "Your browser opens a form on GitHub with your " + many + " in it. Nothing is sent before you press Create.", [] {
        note(g_list.submit());
        reload_tracks();
    }));
    r.push_back(action("Paste a " + one, "from the clipboard", "Adds " + many + " that a friend copied as text.", [] { note(race::paste_track()), reload_tracks(); }));
    const std::string author = race::author();
    r.push_back(opens("Your name", author.empty() ? "Not set" : author, "Everybody sees this name if you share a " + one + ".", [] { edit_name(race::author(), TrackList, Edit::Author); }));
}

void track_page_rows(std::vector<Item> &r) {
    const race::TrackRow *const t = g_list.find(g_file);
    if (!t) return;
    const std::string one = thing();
    r.push_back(action(t->tricks ? "Fly" : "Race", "", "Starts it: 3, 2, 1, go. The drone takes off by itself.", [] {
        if (const std::string why = trackmenu::why_no_race(); !why.empty()) return note(why);
        race::load_track(g_file);
        race::start_track();
        close(false);
    }));
    r.push_back(action("Load to practice", t->loaded ? "Loaded" : "", "Puts it on the map. Fly through its start, and the clock runs.", [name = t->name] {
        if (const std::string why = trackmenu::why_no_race(); !why.empty()) return note(why);
        race::load_track(g_file);
        toast::show(name + " is loaded. Fly through the first gate to start the clock.");
        close(drone::active());
    }));
    if (!t->shipped) r.push_back(action("Rename", "", "Gives this " + one + " a new name.", [name = t->name] { edit_name(race::clean_name(name), TrackPage, Edit::Track); }));
    r.push_back(action("Copy as text", "", "Puts this " + one + " on the clipboard as one line, to send to a friend.", [] {
        note(race::copy_track(g_file) ? "Copied. Paste it anywhere to share it." : "The clipboard is busy. Try again.");
    }));
    if (t->shipped) return;
    r.push_back(action("Submit this " + one, t->sent ? "Sent" : "", "Your browser opens a form on GitHub. You need an account there. Nothing is sent before you press Create.", [] {
        note(race::submit_tracks({g_file}));
        reload_tracks();
    }));
    r.push_back(action("Pilot stands here", t->has_spot ? "Set" : "Not set", "Saves where you stand now, and the way you look. A recording does this too.", [] {
        note(race::put_pilot(g_file));
        reload_tracks();
    }));
    r.push_back(action("Delete", g_ask_delete ? "Sure?" : "", g_ask_delete ? "Press Enter again to delete this " + one + "." : "Removes this " + one + " from the list.", [name = t->name] {
        if (!g_ask_delete) return void(g_ask_delete = true);
        g_ask_delete = false;
        note(race::delete_track(g_file) ? name + " is deleted." : "It could not be deleted.");
        g_page = TrackList;
        reload_tracks();
    }));
}

std::vector<Item> items() {
    std::vector<Item> r;
    switch (g_page) {
        case Main: {
            static void (*const kRowsOf[TabCount])(std::vector<Item> &) = {fly_rows, realism_rows, drone_rows, osd_rows, track_rows, freestyle_rows, radio_rows, about_rows};
            kRowsOf[g_tab](r);
            break;
        }
        case Presets: preset_rows(r); break;
        case Spots: spots_rows(r); break;
        case Spot: spot_rows(r); break;
        case Players: players_rows(r); break;
        case Keys: key_rows(r); break;
        case Setup: setup_rows(r); break;
        case TrackList: track_list_rows(r); break;
        case TrackPage: track_page_rows(r); break;
        case Lessons: lessons_rows(r); break;
        case LessonPage: lesson_page_rows(r); break;
    }
    return r;
}

// ---- The script's half: what a press does

void end_edit(bool save) {
    const std::string name = race::clean_name(g_edit);
    if (g_edit_what != Edit::Spot) {
        if (!save && g_after_recording) return close(drone::active());  // the track keeps its date as a name
        const bool rename = g_edit_what == Edit::Track;
        if (save && g_edit_what == Edit::Author) race::set_author(g_edit.c_str());
        if (save && g_edit_what == Edit::Search) g_list.search = name;
        if (save && rename && !name.empty() && !race::rename_track(g_file, name)) note("The name could not be saved.");
        g_page = g_edit_back;  // not go(): the list keeps its place
        if (rename) g_sel[TrackPage] = g_after_recording ? 0 : 2;  // to Race, or back to Rename
        g_after_recording = false;
        reload_tracks();
        if (save && g_edit_what == Edit::Search) g_sel[TrackList] = g_list.rows.empty() ? 0 : heads(), g_top[TrackList] = 0;  // to the first hit
        return;
    }
    if (save && !name.empty() && !nav::rename_spot(g_spot, name)) note("The name could not be saved.");
    g_spots = nav::spots();
    go(g_edit_back);
    if (g_page == Spots) g_sel[Spots] = int(g_spot) + 1;
}

void go_back(bool all_the_way) {
    if (g_page == Main) return close(drone::active());
    if (g_page == Setup) {
        if (!all_the_way && !g_setup.done && g_setup.step > FPV_RADIO_SETUP_REST) return void(fpv.fpv_radio_setup_back());
        fpv.fpv_radio_setup_cancel();
    }
    if (g_ask_delete) return void(g_ask_delete = false);
    const int from = g_page;
    if (from == TrackPage || from == LessonPage) return void(g_page = from == TrackPage ? TrackList : Lessons);  // at the same row
    go(from == Spot || from == Players ? Spots : Main);
    g_sel[g_page] = from == Players ? int(g_spots.size()) + 1 : from == Spot ? int(g_spot) + 1 : from == Spots ? int(items().size()) - 1 : from == Keys ? 1 : from == TrackList ? int(g_list.from_players()) + int(g_list.freestyle()) : 0;  // the row that opened it
}

void on_press(const Press &p) {
    const Key k = p.key;
    if (k == Toggle) {
        if (g_open) close(drone::active());
        else open();
        return;
    }
    if (!g_open) return;
    g_note_until = 0;  // it was about the press before
    int &sel = g_sel[g_page];
    if (g_page == Name) {
        if (k == Char && g_edit.size() < race::kNameMax) g_edit += p.c;
        else if (k == Back && !g_edit.empty()) g_edit.pop_back();
        else if (k == Ok) end_edit(true);
        else if (k == Escape) end_edit(false);
        return;
    }
    if (g_capture >= 0) {  // only the pad comes here: it has no new key
        if (k == Back) g_capture = -1;
        return;
    }
    if (k == Back || k == Escape) return go_back(k == Escape);
    if (k == TabLeft || k == TabRight || (sel < 0 && (k == Left || k == Right))) {
        if (g_page != Main) return;
        g_tab = (g_tab + (k == TabLeft || k == Left ? TabCount - 1 : 1)) % TabCount;
        sel = std::min(sel, 0);
        return;
    }
    const std::vector<Item> list = items();
    const int n = int(list.size()), first = g_page == Main ? -1 : 0;  // -1: the tabs
    if (n == 0) return;
    sel = std::min(sel, n - 1);
    const int step = k == Up ? -1 : k == Down ? 1 : k == PageUp ? 1 - kRows : k == PageDown ? kRows - 1 : 0;
    if (step) {
        g_ask_delete = false;
        const int to = sel + step;
        if (p.held || std::abs(step) > 1) sel = std::clamp(to, std::min(0, sel), n - 1);  // held: it stops at the ends
        else sel = to < first ? n - 1 : to >= n ? first : to;
        return;
    }
    if (sel < 0) {
        if (k == Ok) sel = 0;
        return;
    }
    const Item &item = list[sel];
    if (p.held && item.kind != Row::Slider) return;
    if (k == Ok) item.act(0);
    else if ((k == Left || k == Right) && item.kind != Row::Action && item.kind != Row::Opens) item.act(k == Left ? -1 : 1);
}

// A recording was saved: the menu opens by itself and asks for a name.
void name_recording() {
    const std::string file = race::take_saved();
    if (file.empty() || g_open) return;
    static const bool ask = GetPrivateProfileIntA("Race", "AskName", 1, (fpvlog::mod_dir() + "\\ViceCityFPV.ini").c_str()) != 0;
    if (!ask || GetTickCount64() - toast::g_drawn > 1000) return;  // without ReShade nobody would see why the drone waits
    for (const race::TrackRow &t : race::tracks()) {
        if (t.file != file) continue;
        open();
        g_tab = t.tricks ? Freestyle : Tracks;
        open_tracks(t.tricks ? trackmenu::MyChallenges : trackmenu::MyTracks);
        for (size_t i = 0; i < g_list.rows.size(); ++i)
            if (g_list.rows[i].file == file) g_sel[TrackList] = int(i);
        g_file = file, g_after_recording = true;
        return edit_name("", TrackPage, Edit::Track);
    }
}

void take_new_key() {
    if (g_capture < 0 || !g_new_key) return;
    const keys::Action a = keys::Action(g_capture);
    const int k = std::exchange(g_new_key, 0);
    g_capture = -1;
    if (k == VK_ESCAPE) return;
    for (const int own : {VK_RETURN, VK_BACK, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_PRIOR, VK_NEXT})
        if (k == own) return note("The menu and the radio need this key themselves. Pick another key.");
    const char *why = nullptr;
    if (!keys::set(a, k, &why)) return note(std::string(keys::name(k)) + " belongs to " + (why ? why : "something else") + ". Pick another key.");
    for (int i = 0; i < keys::ActionCount; ++i)
        if (i != a && keys::vk(keys::Action(i)) == k) return note(std::string(keys::name(k)) + " is also the key for \"" + keys::label(keys::Action(i)) + "\".");
    if (why) note(std::string(keys::name(k)) + " also belongs to " + why + ".");
}

void poll_setup() {
    if (g_page != Setup) return;
    fpv_radio_setup now{};
    now.struct_size = sizeof now;
    if (fpv.fpv_radio_setup_get(&now) != FPV_OK || (!now.active && !now.done)) return go(Main), note("The setup ended, nothing is saved.");
    if (now.step != g_setup.step || !now.conflict[0] != !g_setup.conflict[0]) g_sel[Setup] = 0;  // other rows
    g_setup = now;
}

// ---- The script's half: the copy for the render thread

Line radio_line(const drone::Status &s) {
    if (s.needs_setup) return {"Radio", "Needs setup", look::kAmber};
    if (s.lost) return {"Radio", "Not connected", look::kAmber};
    return {"Radio", s.keyboard ? "Keyboard" : s.device, s.keyboard ? 0 : look::kGreen};
}

std::string how_to_race() {
    return "Start the drone with " + key(keys::Launch) + ". Press " + key(keys::RaceRecord) + ", fly your track, and press " + key(keys::RaceRecord) + " again: the gates are placed for you.\n"
           "To place them yourself, press " + key(keys::RaceGate) + " at each gate. " + key(keys::RaceUndo) + " removes the last one.\n" +
           key(keys::RaceStart) + " starts the race, or starts it again. " + key(keys::RaceNext) + " closes the track.";
}

// The picture of the radio for each step of the setup, see radio_views.h.
int view_of(fpv_radio_setup_step step) {
    switch (step) {
        case FPV_RADIO_SETUP_REST:
        case FPV_RADIO_SETUP_CALIBRATE: return 2;  // the front
        case FPV_RADIO_SETUP_THROTTLE:
        case FPV_RADIO_SETUP_YAW: return 3;  // the left stick
        case FPV_RADIO_SETUP_PITCH:
        case FPV_RADIO_SETUP_ROLL: return 4;  // the right stick
        case FPV_RADIO_SETUP_ARM:
        case FPV_RADIO_SETUP_BEEPER: return 6;  // the switches on the left
        case FPV_RADIO_SETUP_ANGLE:
        case FPV_RADIO_SETUP_TURTLE: return 7;  // and on the right
        case FPV_RADIO_SETUP_AIR_MODE:
        case FPV_RADIO_SETUP_OSD_OFF: return 5;  // the top edge
        default: return step == FPV_RADIO_SETUP_DONE ? 1 : 0;
    }
}

// libfpv's sticks (throttle, yaw, pitch, roll) for the picture (roll, pitch, throttle, yaw). A stick whose
// step has not come yet rests.
void setup_sticks(const fpv_radio_setup &s, float out[4]) {
    static const int kTo[4] = {2, 3, 1, 0};  // throttle, yaw, pitch, roll: their places in `out`
    for (int i = 0; i < 4; ++i) {
        const bool mapped = s.step >= FPV_RADIO_SETUP_THROTTLE + i;  // steps 2 to 5; the stick of this step moves too, from the moment it is found
        out[kTo[i]] = mapped ? s.sticks[i] : i == 0 ? -1 : 0;
    }
}

// The LED strip's glow and the headlights' beam for the picture of the drone.
void lights(Pane &p, const fpv_frame *frame) {
    if (drone::option(drone::LedLights)) {
        const auto &own = leds::kColors[drone::led_color()].rgb;
        p.glow = unsigned(own[0]) << 16 | unsigned(own[1]) << 8 | own[2];
        for (uint32_t i = 0; frame && i < frame->led_count && i < FPV_MAX_LEDS; ++i) {
            const uint8_t *c = frame->led_rgb[i];
            if (c[0] + c[1] + c[2] >= 24) { p.glow = unsigned(c[0]) << 16 | unsigned(c[1]) << 8 | c[2]; break; }  // the first one that is on
        }
    }
    const int mode = drone::headlights(), hour = mode == 3 ? CLOCK::GET_CLOCK_HOURS() : 0;
    p.beam = mode == 1 || mode == 2 || (mode == 3 && (hour >= 19 || hour < 7));  // as drone.cpp: auto is on from 19:00 to 07:00
}

void main_pane(Pane &p, const std::string &preset) {
    const drone::Status s = drone::status();
    const std::string title = preset.empty() ? "Your drone" : preset;
    static fpv_frame f;
    const bool frame = drone::active() && drone::osd_frame(&f);
    switch (g_tab) {
        case Fly: {
            p.title = title, p.sub = drone::active() ? "In the air" : "Ready to fly", p.quad = quad_cell(preset);
            char volts[48] = "Full at the start";
            if (frame) std::snprintf(volts, sizeof volts, "%.1f V, %.2f V a cell", f.battery.voltage, f.battery.cell_voltage);
            p.lines = {{"Battery", volts}, {"OSD", hud::osd_name(hud::osd())}, radio_line(s)};
            lights(p, frame ? &f : nullptr);
            break;
        }
        case Realism:
            p.title = "Realism", p.sub = "How much the world joins in";
            p.text = "The drone itself always flies like a real one: Betaflight runs in it, with real motors, props and a battery.\n"
                     "For an easy start: no people reactions, no wind, and repair on arm.\n"
                     "For the real thing: race reactions, wind and full realism.";
            break;
        case Drone:
            p.title = title, p.quad = quad_cell(preset), p.sub = std::string("Model: ") + model_name(p.quad);
            lights(p, frame ? &f : nullptr);
            break;
        case Osd:
            p.title = hud::osd_name(hud::osd()), p.sub = "OSD style";
            p.text = key(keys::OsdStyle) + " changes the style in flight, and " + key(keys::Goggles) + " shows or hides the goggles frame.\n"
                     "You can move the OSD parts, and change the font and the camera, in ReShade's ViceCityFPV tab.";
            break;
        case Tracks: {
            const race::TrackInfo t = race::track();
            const bool is = t.loaded && !t.tricks;
            p.title = is ? t.name : "No track loaded", p.sub = is ? "Loaded track" : "Pick one on the left, or record your own";
            if (is) p.lines = {{"Gates", std::to_string(t.gates) + (t.point_to_point ? ", from A to B" : ", laps")}, {"Best time", t.best_lap > 0 ? time_text(t.best_lap) : "None yet"}};
            if (is && t.author[0]) p.lines.push_back({"Made by", t.author});
            p.text = how_to_race();
            break;
        }
        case Freestyle: {
            const race::TrackInfo t = race::track();
            const bool is = t.loaded && t.tricks;
            p.title = is ? t.name : "Freestyle", p.sub = is ? "Loaded challenge" : "Tricks, combos and challenges";
            if (is) p.lines = {{"Tricks", std::to_string(t.tricks)}, {"Score to beat", std::to_string(t.target)}, {"Your best", t.best_score ? std::to_string(t.best_score) : "None yet"}};
            p.text = "Do one trick after the other without a long break: each new kind of trick makes the combo worth more. A crash loses it.\n"
                     "In a challenge, do the right trick at each place. " + key(keys::RaceStart) + " starts it. To make your own, press " + key(keys::Freestyle) + ", do your tricks, and press " + key(keys::Freestyle) + " again.";
            break;
        }
        case Radio:
            p.title = s.keyboard || s.lost ? "No radio" : s.device, p.sub = s.needs_setup ? "Needs setup" : s.lost ? "It is off or unplugged" : s.keyboard ? "You fly with the keyboard" : "Ready to fly", p.radio = 0;
            std::copy(s.sticks, s.sticks + 4, p.sticks);  // live: move yours, and these move
            break;
        case About:
            p.title = "Vice City FPV", p.sub = VICECITYFPV_VERSION, p.by = "by WozFPV";
            if (fpvapi::loaded() && fpvapi::fpv.fpv_version_string) p.lines = {{"libfpv", fpvapi::fpv.fpv_version_string()}};
            p.text = "A free mod under the GPL-3.0. The makers of the game have no part in it.\n"
                     "There are more settings in ReShade: press Home, and open the ViceCityFPV tab. Rates, camera, OSD parts and LEDs are there.";
            break;
    }
}

// Before the player picks a challenge: how one works.
const char *const kZones = "Fly into the zone of three rings. The edges of your picture glow pink while you are inside: that is the moment to do the trick.";

void track_pane(Pane &p, const race::TrackRow &t) {
    p.title = t.name;
    p.sub = t.shipped ? "By " + (t.author.empty() ? std::string("a player") : t.author) : std::string("Your ") + thing();
    const std::string length = std::to_string(int(std::lround(t.metres))) + " m";
    if (t.tricks) {
        p.lines = {{"Tricks", std::to_string(t.tricks)}, {"Length", length}};
        if (t.target) p.lines.push_back({"Points to beat", std::to_string(t.target)});
        p.lines.push_back({"Your best", t.best_score ? std::to_string(t.best_score) : "Not flown yet"});
        p.text = kZones;
    } else {
        p.lines = {{"Gates", std::to_string(t.gates) + (t.point_to_point ? ", from A to B" : ", laps")}, {"Length", length},
                   {t.point_to_point ? "Your best time" : "Your best lap", t.best_lap > 0 ? time_text(t.best_lap) : "None yet"}};
    }
    p.lines.push_back({"Start", t.area + ", " + distance_text(g_list.away(t)) + " away"});
}

void track_list_pane(Pane &p, const std::string &heading) {
    const std::string many = std::string(thing()) + "s";
    const int at = g_sel[TrackList] - heads(), n = int(g_list.rows.size());
    if (at >= 0 && at < n) {
        track_pane(p, g_list.rows[at]);
    } else {
        p.title = heading, p.sub = std::to_string(n) + " " + (n == 1 ? thing() : many);
        if (n) p.text = g_list.from_players() ? "Other players made these, and a person checked them. Submit yours, and it can be here too." : "Choose one to fly it, to name it or to share it.";
        else if (!g_list.search.empty()) p.text = "Nothing fits your search. Try one word, or an empty search.";
        else if (g_list.from_players()) p.text = "There are no " + many + " from players yet.";
        else p.text = "You have no " + many + " yet. Start the drone with " + key(keys::Launch) + ". Press " + key(g_list.freestyle() ? keys::Freestyle : keys::RaceRecord) +
                      (g_list.freestyle() ? ", do your tricks, and press it again." : ", fly, and press it again.");
        if (g_list.freestyle()) p.text += std::string("\n") + kZones;
    }
    if (g_list.from_players()) p.by = online::status();
}

void name_view(View &v) {
    v.editing = true, v.edit = g_edit;
    Pane &p = v.pane;
    if (g_edit_what == Edit::Search) {
        v.heading = p.title = std::string("Search the ") + thing() + "s", p.sub = "From players";
        p.text = "A name, a player or an area, for example \"vice beach\".\nLeave it empty to see all of them.";
    } else if (g_edit_what == Edit::Author) {
        v.heading = p.title = "Your name", p.sub = "On your tracks and challenges";
        p.text = "Everybody sees this name if you share a track. Use a nickname, or leave it empty.";
    } else {
        v.heading = !g_after_recording ? std::string("A new name for this ") + thing() : g_list.freestyle() ? "Challenge saved! What is its name?" : "Track saved! What is its name?";
        v.about = g_after_recording ? "Short names are best, for example \"Beach loop\". You can also change it later, in this menu." : "Short names are best, for example \"Beach loop\".";
        if (const race::TrackRow *t = g_list.find(g_file)) track_pane(p, *t);
    }
}

void publish() {
    View v;
    v.open = true, v.tab = g_tab, v.page = g_page;
    const std::vector<Item> list = items();
    int &sel = g_sel[g_page], &top = g_top[g_page];
    const int n = int(list.size()), shown = g_page == Setup ? 4 : kRows - (g_page != Main);
    sel = std::clamp(sel, g_page == Main ? -1 : 0, std::max(n - 1, 0));
    top = std::clamp(top, std::max(0, sel - shown + 1), std::clamp(n - shown, 0, std::max(sel, 0)));
    v.sel = sel < 0 ? -1 : sel - top, v.top = top, v.count = n;
    for (int i = top; i < std::min(n, top + shown); ++i) v.rows.push_back(list[i]);
    v.about = sel < 0 ? "Left and right change the tab." : sel < n ? list[sel].about : "";
    v.foot = std::string("DRONE MOD  \xC2\xB7  ") + (drone::active() ? "THE DRONE WAITS FOR YOU" : VICECITYFPV_VERSION);
    Pane &p = v.pane;
    switch (g_page) {
        case Main: main_pane(p, drone::preset()); break;
        case Presets:
            v.heading = "Choose a drone";
            if (n) p.title = list[sel].label, p.sub = list[sel].value, p.quad = quad_cell(list[sel].label);
            break;
        case TrackList:
            v.heading = std::string(g_list.from_players() ? "" : "My ") + thing() + "s" + (g_list.from_players() ? " from players" : "");
            track_list_pane(p, v.heading);
            break;
        case TrackPage:
            if (const race::TrackRow *t = g_list.find(g_file)) v.heading = t->name, track_pane(p, *t);
            break;
        case Lessons:
        case LessonPage:
            v.heading = g_page == Lessons ? "Learn tricks" : g_lesson;
            lesson_pane(p);
            break;
        case Spots:
        case Spot:
        case Name: {
            if (g_page == Name && g_edit_what != Edit::Spot) {
                name_view(v);
                break;
            }
            const bool one = g_page != Spots && g_spot < g_spots.size();
            v.heading = g_page == Name ? "The name of this place" : one ? g_spots[g_spot].name : "Saved spots";
            p.title = one ? g_spots[g_spot].name : "Saved spots";
            p.sub = one ? distance_text(g_spots[g_spot]) + " from here" : std::to_string(g_spots.size()) + (g_spots.size() == 1 ? " place" : " places");
            p.text = "Did you find a good bando, a garage or a bridge? Save it, and you can go back there at any time.\nYou must be on foot to go to a place.";
            if (g_page == Name) v.editing = true, v.edit = g_edit, v.about = "Short names are best, for example \"Beach bando\".";
            break;
        }
        case Players:
            v.heading = "Spots from players", p.title = "Spots from players";
            p.sub = std::to_string(g_players.size()) + (g_players.size() == 1 ? " place" : " places");
            p.text = "Places that other players sent in, and a person checked. Choose one to go there. You must be on foot.\n" + online::spots_status();
            break;
        case Keys:
            v.heading = "Keys", p.title = "Your keys", p.sub = "Choose one and press its new key";
            p.text = "Some keys belong to the mod loader, and you cannot use them: F2, F6, F7, F9, F10, Insert and `.\n"
                     "On a pad, LB and a click on the right stick open this menu.";
            break;
        case Setup:
            v.heading = g_setup.title, v.intro = g_setup.instruction;
            v.good = g_setup.detected ? g_setup.detected_label : "", v.bad = g_setup.conflict, v.progress = g_setup.progress;
            if (g_setup.hint[0]) v.about = g_setup.hint, v.warn = true;
            p.title = g_setup.device_name[0] ? g_setup.device_name : "Your radio", p.radio = view_of(g_setup.step);
            setup_sticks(g_setup, p.sticks);
            break;
    }
    if (GetTickCount64() < g_note_until) v.about = g_note, v.warn = true;
    const char *const ok = g_pad ? "A" : "ENTER", *const no = g_pad ? "B" : "ESC";
    if (g_page == Name) v.hints = {{ok, g_edit_what == Edit::Search ? "Search" : "Save"}, {no, "Cancel"}};
    else if (g_capture >= 0) v.hints = {{no, "Cancel"}};
    else if (g_page == Main) v.hints = {{ok, "Select"}, {"< >", "Change"}, {g_pad ? "LB RB" : "Q E", "Tabs"}, {no, "Close"}};
    else if (g_page == Setup) v.hints = {{ok, "Select"}, {"BACKSPACE", "Back"}, {no, "Stop"}};
    else v.hints = {{ok, "Select"}, {no, "Back"}};
    if (!g_pad && g_page != Name && g_page != Setup && g_capture < 0) v.hints.insert(v.hints.end() - 1, {"BACKSPACE", ""});  // it does the same as Esc
    std::lock_guard<std::mutex> lock(g_mutex);
    g_view = std::move(v);
}

// ---- The render thread's half. The look is in look.h; the numbers are places on a page of 1920 x 1080 points.

constexpr float kTabX = 150, kTabW = 210, kTabH = 56, kTabStep = 68;
constexpr float kTop = 232, kHigh = 640;                  // both windows
constexpr float kLeft = 372, kLeftW = 590, kRight = 974, kRightW = 690;
constexpr float kRowX = kLeft + 26, kRowW = kLeftW - 52, kTextW = kRowW - 24;
constexpr float kPaneX = kRight + 36, kPaneW = kRightW - 80, kPaneTop = kTop + 124, kPaneEnd = kTop + kHigh - 18;
constexpr float kHelpSize = 22, kHelpSmall = 20, kPaneText = 22, kPaneStep = 30;
constexpr float kWhatSize = 20;  // the second line of a credit
constexpr const char *kTitle = "VICE CITY FPV";

using Pen = look::Pen;

// About 130 ms to the target.
void glide(float &v, float to, float dt) {
    v += (to - v) * (1 - std::exp(-dt * 22));
    if (std::fabs(to - v) < 0.005f) v = to;
}

struct Motion {
    float open = 0, page = 1, sel = -1, knob[kRows] = {}, cross = 1;
    int tab = -1, at_page = -1, top = -1, radio = -1, radio_before = -1;
};

// `y` the top of the row, `h` its height.
void draw_row(const Pen &p, const Row &r, float y, float h, float w, bool on, float knob) {
    const float size = std::min(27.0f, (h + 6) * 0.44f), mid = y + h / 2, base = mid + size * 0.36f, right = kRowX + w - 16;
    const ImU32 ink = p.ink(on ? look::kInk : look::kWhite), value = p.ink(on ? look::kInk : look::kSun);
    if (!r.what.empty()) {  // two lines
        const float by = p.write(ui::Value, right + 8, y + h * 0.41f, 22, 1, value, r.value, 240);
        p.write(ui::Strong, kRowX + 12, y + h * 0.41f, 24, 0, ink, r.label, w - by - 50);
        p.write(ui::Value, kRowX + 12, y + h * 0.86f, kWhatSize, 0, p.ink(on ? look::kInk : look::kWhite, on ? 0.9f : 0.75f), r.what, w - 30);
        return;
    }
    float left = right + 8;  // where the label must end
    if (r.kind == Row::Toggle) {
        const float high = h - 20, top = y + 10;
        const bool is = r.at > 0.5f;
        left = right - 112;
        const ImU32 dark = p.ink(0, 0.38f);
        p.slab(left, top, 59, high, is ? dark : p.ink(look::kWhite, 0.4f));
        p.slab(left + 62, top, 59, high, is ? value : dark);
        const float line = top + high / 2 + 7;
        p.write(ui::Strong, left + 29, line, 19, 0.5f, p.ink(look::kWhite, is ? 0.6f : 1), "OFF");
        p.write(ui::Strong, left + 91, line, 19, 0.5f, is ? p.ink(on ? look::kFoam : look::kDeep) : p.ink(look::kWhite, 0.6f), "ON");
    } else if (r.kind == Row::Slider) {
        left = right - 262;
        const int lit = int(std::lround(knob * 12));
        for (int i = 0; i < 12; ++i) p.slab(left + float(i) * 13.5f, y + 13, 9, h - 26, i < lit ? value : on ? p.ink(look::kInk, 0.25f) : p.ink(look::kWhite, 0.22f));
        p.write(ui::Strong, right + 8, base, size, 1, ink, r.value, 96);
    } else {
        if (r.kind != Row::Action) p.arrow(right, mid, 1, value), left -= 22;
        if (!r.value.empty()) left -= p.write(ui::Value, left, base, size - 1, 1, value, r.value, 270);
        if (r.kind == Row::Choice) p.arrow(left - 13, mid, -1, value), left -= 24;
    }
    p.write(ui::Strong, kRowX + 12, base, size, 0, ink, r.label, left - 16 - (kRowX + 12));
}

void draw_stick(const Pen &p, const radio_views::Stick &g, float x, float y, float scale, float right, float up) {
    right = std::clamp(right, -1.0f, 1.0f), up = std::clamp(up, -1.0f, 1.0f);
    const float fx = x + g.middle.x * scale, fy = y + g.middle.y * scale, r = g.radius * scale;
    const float tx = x + (g.tip.x + g.right.x * right + g.up.x * up) * scale, ty = y + (g.tip.y + g.right.y * right + g.up.y * up) * scale;
    const auto shaft = [&](float wide, unsigned rgb, float beside) { p.dl->AddLine(p.at(fx + beside * r, fy), p.at(tx + beside * r, ty), p.ink(rgb), r * wide * p.s); };
    p.dot(fx, fy, r * 0.65f, p.ink(0x0B0A0D)), p.dot(fx, fy, r * 0.47f, p.ink(0x8E939C));
    shaft(1.3f, 0x0B0A0D, 0), shaft(0.95f, 0x8E939C, 0), shaft(0.28f, 0xE9EDF2, -0.18f);
    const auto disc = [&](float size, unsigned rgb, float a = 1, float beside = 0) { p.dot(tx + beside * r, ty + beside * r, r * size, p.ink(rgb, a)); };
    disc(1.6f, look::kSun, 0.22f), disc(1.12f, 0x0B0A0D), disc(1, 0x6F747D), disc(0.78f, 0xB9BEC6), disc(0.5f, 0xE9EDF2, 1, -0.12f), disc(0.2f, 0x4A4E55);
    p.dl->AddCircle(p.at(tx, ty), r * 1.22f * p.s, p.ink(look::kSun), 32, std::max(1.5f, r * 0.16f * p.s));
}

void draw_radio(Pen p, int view, float alpha, const Pane &pane, float x, float y, float w) {
    using namespace radio_views;
    if (view < 0 || alpha <= 0) return;
    p.alpha *= alpha;
    const ImVec2 at = p.at(x, y), end = p.at(x + w, y + w * kHeight / kWidth);
    if (!ui::picture(p.dl, p.runtime, "radio", float(view % kColumns * kWidth), float(view / kColumns * kHeight), kWidth, kHeight, at.x, at.y, end.x - at.x, end.y - at.y, p.ink(look::kWhite))) return;
    p.dl->PushClipRect(at, end, true);
    draw_stick(p, kSticks[view][0], x, y, w / kWidth, pane.sticks[3], pane.sticks[2]);  // mode 2: yaw and throttle on the left
    draw_stick(p, kSticks[view][1], x, y, w / kWidth, pane.sticks[0], pane.sticks[1]);
    p.dl->PopClipRect();
}

// The ground under the picture of the drone, w x 0.75 w: a pad in the menu's colours, and the LED strip's light on it.
void draw_ground(const Pen &p, unsigned glow, float x, float y, float w) {
    const ImVec2 middle = p.at(x + w * 0.5f, y + w * 0.64f);
    const auto pool = [&](float wide, float high, unsigned rgb, float a) { p.pool(middle, w * wide * p.s, w * high * p.s, rgb, a); };
    pool(0.46f, 0.095f, look::kFoam, 0.4f), pool(0.34f, 0.065f, look::kSand, 0.35f);
    if (glow) pool(0.48f, 0.105f, glow, 0.8f);
}

// The headlights: a cone from the camera of the drone in each cell of "quads", to the right where they all look.
// ponytail: the noses are by eye, in parts of the cell.
void draw_beam(const Pen &p, int quad, float x, float y, float w) {
    static const float kNose[6][2] = {{0.6f, 0.52f}, {0.55f, 0.44f}, {0.55f, 0.44f}, {0.55f, 0.47f}, {0.57f, 0.45f}, {0.56f, 0.47f}};
    const float h = w * 0.75f, nx = x + w * kNose[quad % 6][0], ny = y + h * kNose[quad % 6][1], end = x + w, fy = ny + w * 0.1f;
    p.dl->PushClipRect(p.at(x, y), p.at(x + w, y + h), true);
    for (int i = 1; i <= 6; ++i) {
        const float half = w * 0.026f * float(i);
        p.ray(p.at(nx, ny), p.at(end, fy - half), p.at(end, fy + half), p.ink(0xFFF6E8, 0.12f));
    }
    p.dot(nx, ny, w * 0.012f, p.ink(0xFFFFFF, 0.9f));
    p.dl->PopClipRect();
}

// What the right window holds under its heading, from top to bottom: a line, a picture, values, text. The picture gets the
// room that is left; without one the values spread out, 62 points each at most.
struct Room {
    std::vector<std::string> text;
    float line = 0, picture = 0, end = 0;  // a value's height; the picture's; where it all ends
};
Room room_of(const Pen &p, const Pane &pane) {
    Room r;
    r.text = p.wrap(ui::Plain, kPaneText, kPaneW, pane.text);
    const float top = kPaneTop + (pane.by.empty() ? 0 : 34), text = r.text.empty() ? 0 : 16 + kPaneStep * float(r.text.size());
    const float n = float(pane.lines.size()), all = kPaneEnd - top - text;
    const bool picture = pane.quad >= 0 || pane.radio >= 0;
    r.line = n ? std::clamp((all - (picture ? 300 : 0)) / n, 40.0f, picture ? 48.0f : 62.0f) : 0;
    r.picture = picture ? all - r.line * n : 0;
    r.end = top + r.picture + r.line * n + text;
    return r;
}

void draw_pane(const Pen &p, const Pane &pane, Motion &m, float dt) {
    if (pane.title.empty()) return;
    p.write(ui::Title, kPaneX, kTop + 62, 36, 0, p.ink(look::kWhite), look::upper(pane.title), kPaneW - 10);
    p.write(ui::Value, kPaneX, kTop + 96, 24, 0, p.ink(look::kSun), pane.sub, kPaneW);
    const Room room = room_of(p, pane);
    float y = kPaneTop;
    if (!pane.by.empty()) p.write(ui::Strong, kPaneX, y + 14, 23, 0, p.ink(look::kFoam), pane.by, kPaneW), y += 34;
    if (room.picture > 0) {
        const float w = std::min(588.0f, (room.picture - 8) * 4 / 3), h = w * 0.75f, py = y + (room.picture - 8 - h) / 2;
        const float x = p.lean(kRight + kRightW / 2, py + h / 2) - w / 2;  // the picture stands straight in the middle
        const ImVec2 at = p.at(x, py);
        if (pane.quad >= 0) {
            draw_ground(p, pane.glow, x, py, w);
            ui::picture(p.dl, p.runtime, "quads", float(pane.quad % 3) * 480, float(pane.quad / 3) * 360, 480, 360, at.x, at.y, w * p.s, h * p.s, p.ink(look::kWhite));
            if (pane.beam) draw_beam(p, pane.quad, x, py, w);
        }
        if (pane.radio != m.radio) m.radio_before = m.radio, m.radio = pane.radio, m.cross = 0;
        glide(m.cross, 1, dt * 0.6f);
        if (pane.radio >= 0) draw_radio(p, m.radio_before, 1 - m.cross, pane, x, py, w), draw_radio(p, pane.radio, m.cross, pane, x, py, w);
        y += room.picture;
    } else {
        m.radio = -1;
    }
    for (const Line &l : pane.lines) {
        const float base = y + room.line * 0.62f;
        const float wide = p.write(ui::Value, kPaneX + kPaneW, base, 25, 1, p.ink(look::kWhite), l.value, kPaneW - 220);
        p.write(ui::Strong, kPaneX + 4, base, 25, 0, p.ink(look::kWhite, 0.85f), l.label, kPaneW - wide - 40);
        if (l.dot) p.dot(p.lean(kPaneX + kPaneW - wide - 16, base - 9), base - 9, 6, p.ink(l.dot));
        p.rule(kPaneX, y + room.line - 2, kPaneW + 4);
        y += room.line;
    }
    if (!room.text.empty()) y += 16;
    for (const std::string &line : room.text) p.write(ui::Plain, kPaneX, y + 20, kPaneText, 0, p.ink(look::kWhite, 0.94f), line), y += kPaneStep;
}

// The sentence under the rows: two lines, or more in smaller letters. A note that warns is amber.
struct Help {
    std::vector<std::string> lines;
    float size = kHelpSize, step = 29;
};
Help help_of(const Pen &p, const std::string &about) {
    Help h;
    h.lines = p.wrap(ui::Plain, h.size, kTextW, about);
    if (h.lines.size() > 2) h.size = kHelpSmall, h.step = 25, h.lines = p.wrap(ui::Plain, h.size, kTextW, about);
    return h;
}

void draw_left(const Pen &p, const View &v, Motion &m, float dt) {
    const bool head = v.page != Main;
    const int n = int(v.rows.size());
    float y = kTop + (head ? 76 : 24), step = std::min(64.0f, (head ? 474 : 530) / float(std::max(n, 8)));
    if (head) p.write(ui::Title, kRowX + 12, kTop + 52, 31, 0, p.ink(look::kWhite), look::upper(v.heading), kRowW - 20);
    if (v.page == Setup) {
        const std::vector<std::string> intro = p.wrap(ui::Plain, kHelpSize, kTextW, v.intro);
        for (size_t i = 0; i < intro.size(); ++i) p.write(ui::Plain, kRowX + 12, kTop + 92 + 28 * float(i), kHelpSize, 0, p.ink(look::kWhite, 0.94f), intro[i]);
        y = std::max(kTop + 92 + 28 * float(intro.size()) + 14, kTop + 244);
        if (!v.bad.empty()) p.write(ui::Strong, kRowX + 12, y, 25, 0, p.ink(look::kAmber), v.bad, kTextW);
        else if (!v.good.empty()) p.slab(kRowX + 12, y - 17, 12, 17, p.ink(look::kGreen)), p.write(ui::Strong, kRowX + 34, y, 26, 0, p.ink(look::kGreen), v.good, kTextW - 24);
        y += 16;
        p.slab(kRowX + 12, y, kTextW, 8, p.ink(look::kWhite, 0.2f));
        if (v.progress > 0.02f) p.glow(kRowX + 12, y, kTextW * std::min(v.progress, 1.0f), 8);
        y += 22, step = 58;
    }
    if (v.editing) {
        p.slab(kRowX, y, kRowW, 62, p.ink(0, 0.45f));
        p.glow(kRowX, y + 58, kRowW, 4);
        const float w = p.write(ui::Value, kRowX + 18, y + 40, 29, 0, p.ink(look::kWhite), v.edit, kRowW - 50);
        if (GetTickCount() % 1000 < 500) p.slab(kRowX + 21 + w, y + 16, 2.5f, 30, p.ink(look::kSun));
    }
    const float high = step - 6, w = kRowW - (v.count > n ? 16 : 0);
    for (int i = 0; i + 1 < n; ++i)
        if (i != v.sel && i + 1 != v.sel) p.rule(kRowX, y + float(i + 1) * step - 3, w);
    if (v.sel >= 0 && v.sel < n) {
        if (m.sel < 0) m.sel = float(v.sel);
        glide(m.sel, float(v.sel), dt);
        p.glow(kRowX - 14, y + m.sel * step, w + 28, high);
    } else {
        m.sel = -1;
    }
    for (int i = 0; i < n; ++i) draw_row(p, v.rows[i], y + float(i) * step, high, w, i == v.sel, m.knob[i]);
    if (v.count > n) {  // there are more rows
        const float all = float(n) * step - 8, part = all * float(n) / float(v.count), x = kLeft + kLeftW - 24;
        p.slab(x, y, 6, all, p.ink(look::kWhite, 0.18f));
        p.slab(x, y + (all - part) * float(v.top) / float(v.count - n), 6, part, p.ink(look::kSun));
    }
    const Help help = help_of(p, v.about);
    for (size_t i = 0; i < help.lines.size(); ++i)
        p.write(ui::Plain, kRowX + 12, kTop + kHigh - 22 - float(help.lines.size() - 1 - i) * help.step, help.size, 0, v.warn ? p.ink(look::kAmber) : p.ink(look::kWhite, 0.94f), help.lines[i]);
}

float g_hints_end = 0;  // where the key hints end, for the test

// The title, the tabs down the side, the empty windows and the keys at the bottom: they stay while the pages change.
void draw_frame(const Pen &p, const View &v) {
    const float wide = p.wide(ui::Title, 48, kTitle) + 80;
    p.slab(kTabX + 10, 128, wide, 82, p.ink(look::kDeep, 0.75f));
    p.glow(kTabX, 118, wide, 82);
    p.write(ui::Title, kTabX + 40, 178, 48, 0, p.ink(look::kInk), kTitle);
    p.write(ui::Strong, kTabX + wide + 26, 192, 21, 0, p.ink(look::kWhite), v.foot, 0, 1);
    for (int i = 0; i < TabCount; ++i) {
        const bool on = i == v.tab;
        const float y = kTop + float(i) * kTabStep;
        if (!on) p.window(kTabX, y, kTabW, kTabH);
        else if (v.sel < 0 && v.page == Main) p.glow(kTabX - 16, y, kTabW + 20, kTabH);  // the keys change the tab now
        else p.slab(kTabX - 16, y, kTabW + 20, kTabH, p.ink(look::kSun));
        p.write(ui::Strong, kTabX + (on ? 10 : 22), y + 38, 27, 0, p.ink(on ? look::kDeep : look::kWhite), kTabs[i], kTabW - 34);
    }
    p.window(kLeft, kTop, kLeftW, kHigh), p.glow(kLeft, kTop, kLeftW, 5);
    p.window(kRight, kTop, kRightW, kHigh), p.glow(kRight, kTop, kRightW, 5);
    const float y = 886, base = y + 33;
    p.window(kLeft, y, kRight + kRightW - kLeft, 48);
    float x = kLeft + 36;
    for (const auto &[key, what] : v.hints) {
        const ImU32 sun = p.ink(look::kSun);
        if (!std::strcmp(key, "< >")) p.arrow(x + 11, y + 26, -1, sun), p.arrow(x + 24, y + 26, 1, sun), x += 35;
        else x += p.write(ui::Strong, x, base, 21, 0, sun, key);
        x += 14;
        if (*what) x += p.write(ui::Value, x, base, 21, 0, p.ink(look::kWhite), what) + 50;  // without a word: the next key does the same
    }
    g_hints_end = x - 50;
}

}  // namespace

void draw(render::api_runtime *runtime) {
    static View v;  // the last open one: it stays while the menu fades out
    static Motion m;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_view.open) v = g_view;
        else v.open = false;
    }
    const ImGuiIO &io = ImGui::GetIO();
    const float dt = std::clamp(io.DeltaTime, 0.0f, 0.1f), w = io.DisplaySize.x, h = io.DisplaySize.y;
    glide(m.open, v.open ? 1 : 0, dt);
    if (m.open <= 0) m = {};
    if (w <= 0 || h <= 0 || (m.open <= 0 && !g_flying_on)) return;
    Pen p{};
    // over the goggles view, under ReShade's own windows
    p.dl = ImGui::GetBackgroundDrawList(nullptr), p.runtime = runtime, p.mid = 960;
    if (g_flying_on) ui::text(p.dl, runtime, ui::Title, w / 2, h * 0.44f, h * 0.05f, 0.5f, IM_COL32_WHITE, "FLYING ON...", 1);
    if (m.open <= 0) return;
    p.s = std::min(h / 1080, w / 1640);  // the page reaches from 226 to 1766: a screen narrower than 16:9 gets a smaller one
    p.ox = (w - 1920 * p.s) / 2, p.oy = (h - 1080 * p.s) / 2 + (1 - m.open) * 18 * p.s;
    p.alpha = m.open;
    p.dl->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), p.ink(0, 0.38f), 0, 0);
    if (m.tab != v.tab || m.at_page != v.page || m.top != v.top) {  // other rows: nothing slides there from the old ones
        if (m.tab != v.tab || m.at_page != v.page) m.page = m.tab < 0 ? 1 : 0, m.sel = -1;
        else m.sel = float(v.sel);
        for (size_t i = 0; i < v.rows.size(); ++i) m.knob[i] = v.rows[i].at;
        m.tab = v.tab, m.at_page = v.page, m.top = v.top;
    }
    for (size_t i = 0; i < v.rows.size(); ++i) glide(m.knob[i], v.rows[i].at, dt);
    glide(m.page, 1, dt);
    draw_frame(p, v);
    p.alpha = m.open * m.page;
    draw_left(p, v, m, dt);
    draw_pane(p, v.pane, m, dt);
}

void open() {
    if (g_open) return;
    g_open = true;
    g_keys.clear();
    g_held = None;
    go(Main);
    g_note_until = 0;
    if (fpvapi::load()) bind();
    else note("libfpv.dll did not start, so the drone cannot fly. The reason is in ViceCityFPV.log.");
}

// On foot: the picture stands still while the menu is open. The mouse turned the game's camera on some starts, with the
// controls above disabled too, so a camera of our own stands where the game's was. In flight the drone has the picture.
void still_camera(bool on) {
    static int cam = 0;
    if (on == (cam != 0)) return;
    if (!on) {
        if (!drone::active()) CAM::RENDER_SCRIPT_CAMS(false, false, 0, true, false, 0);
        CAM::SET_CAM_ACTIVE(cam, false);
        CAM::DESTROY_CAM(cam, false);
        cam = 0;
        return;
    }
    if (drone::active() || drone::leaving() || !CAM::IS_GAMEPLAY_CAM_RENDERING()) return;
    if (PED::IS_PED_IN_ANY_VEHICLE(PLAYER::PLAYER_PED_ID(), false, false, true)) return;  // it would drive out of the picture
    static_assert(joaat("DEFAULT_SCRIPTED_CAMERA") == 0x019286A9);  // as drone.cpp
    cam = CAM::CREATE_CAMERA(joaat("DEFAULT_SCRIPTED_CAMERA"), false);
    if (!cam) return;
    const shv::Vec3 at = CAM::GET_GAMEPLAY_CAM_COORD(), turn = CAM::GET_GAMEPLAY_CAM_ROT(2);
    CAM::SET_CAM_COORD(cam, shv::vec(at.x, at.y, at.z), false);
    CAM::SET_CAM_ROT(cam, shv::vec(turn.x, turn.y, turn.z), 2, false);
    CAM::SET_CAM_FOV(cam, CAM::GET_GAMEPLAY_CAM_FOV());
    CAM::SET_CAM_ACTIVE(cam, true);
    CAM::RENDER_SCRIPT_CAMS(true, false, 0, true, false, 0);
}

bool take_launch() {
    if (std::exchange(g_launch, false)) return true;  // the landing, if g_again
    static ULONGLONG down = 0;                        // since when the drone is gone and the player is back
    if (!g_again || drone::active() || drone::leaving()) return down = 0, false;
    if (!down) down = GetTickCount64();
    if (GetTickCount64() - down < 1000) return false;
    return down = 0, g_again = false, true;
}

void block_game_controls() {
    // Mission Replay found this in the game: group 0 alone did not stop RB from taking cover.
    for (int group = 0; group < 3; ++group)
        for (const uint32_t c : kBlocked) PAD::DISABLE_CONTROL_ACTION(group, c, TRUE);
    for (const uint32_t c : {joaat("INPUT_FRONTEND_LB"), joaat("INPUT_FRONTEND_RB")}) PAD::SET_INPUT_EXCLUSIVE(0, c);
}
bool busy() { return g_open || GetTickCount64() < g_quiet_until; }
bool holds() { return g_open || GetTickCount64() < g_resume_at; }

void tick() {
    if (!g_listening) keyboardHandlerRegister(&on_key), g_listening = true;
    read_pad();
    repeat_key();
    take_new_key();
    std::vector<Press> keys;
    keys.swap(g_keys);
    for (const Press &p : keys) on_press(p);
    if (online::tick() && g_open && (g_page == TrackList || g_page == TrackPage)) reload_tracks();
    name_recording();
    if (g_open) poll_setup();
    g_flying_on = !g_open && holds() && drone::active();
    still_camera(g_open);
    if (g_open || GetTickCount64() + kQuietMs - kAfterMs < g_quiet_until) {  // a moment longer: the Esc or B that closed it is still down
        block_game_controls();
        blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
    }
    if (g_open) {
        publish();
    } else {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_view.open = false;
    }
}

void forget() {
    if (g_open) close(false);  // a radio setup would hold the sticks
    still_camera(false);
    if (g_listening) keyboardHandlerUnregister(&on_key);
    g_listening = false;
}

}  // namespace menu

// ---- The cards of toast.h, in the menu's look

namespace toast {
namespace {

// The badge: a leaning card with the gradient's colours, at the top in the middle, under the compass, above a race's own
// lines. It pops in: bigger for a moment, then its size.
void draw_badge(look::Pen p, const Card &c) {
    const float t = float(g_drawn - c.at) / 1000;
    const size_t nl = c.text.find('\n');
    const std::string word = look::upper(c.text.substr(0, nl)), under = nl == std::string::npos ? "" : c.text.substr(nl + 1);
    const float pop = t < 0.12f ? 0.7f + 0.5f * t / 0.12f : t < 0.24f ? 1.2f - 0.2f * (t - 0.12f) / 0.12f : 1;
    p.alpha = std::min(t / 0.06f, 1.0f) * std::clamp((float(kBadgeMs) / 1000 - t) / 0.25f, 0.0f, 1.0f);
    const unsigned colour = c.kind == BadgeTeal ? look::kFoam : c.kind == BadgeOrange ? look::kSun : c.kind == BadgePink ? look::kCoral : look::kSea;
    constexpr float kMid = 960, kY = 98;
    const float h = 54 * pop, size = 34 * pop, w = p.wide(ui::Title, size, word) + 56 * pop;
    p.mid = kY;  // straight above and under its middle
    p.slab(kMid - w / 2 + 6, kY - h / 2 + 6, w, h, p.ink(look::kDeep, 0.8f));
    p.slab(kMid - w / 2, kY - h / 2, w, h, p.ink(colour));
    p.write(ui::Title, kMid, kY + size * 0.3f, size, 0.5f, p.ink(look::kInk), word);
    if (!under.empty()) p.mid = kY + h / 2 + 34, p.write(ui::Strong, kMid, kY + h / 2 + 34, 26, 0.5f, p.ink(look::kWhite), under, 0, 1);
}

}  // namespace

void draw(render::api_runtime *runtime) {
    struct Shown {
        ULONGLONG at;
        int place;
        float y, in;
    };
    static std::vector<Shown> shown;  // where each card was and how far in, for the slides
    g_drawn = GetTickCount64();
    const ImGuiIO &io = ImGui::GetIO();
    const float dt = std::clamp(io.DeltaTime, 0.0f, 0.1f), sw = io.DisplaySize.x, sh = io.DisplaySize.y;
    if (sw <= 0 || sh <= 0) return shown.clear();
    look::Pen p{};
    p.dl = ImGui::GetBackgroundDrawList(nullptr), p.runtime = runtime, p.alpha = 1;
    p.s = std::min(sh / 1080, sw / 1536);
    p.ox = (sw - 1920 * p.s) / 2, p.oy = 0;
    constexpr float kCardW = 520, kRight = 1920 - 40, kTop = 40, kLine = 32, kGap = 12, kTextW = kCardW - 64;
    const float lines_of_1080 = p.s * 1080 / sh;  // the shared places count on a screen of 1080 lines
    struct Text {
        std::vector<std::string> lines;
        float size = 25;
    };
    const auto text_of = [&](const Card &c) {  // a long one in smaller letters, four lines at most
        Text t;
        t.lines = p.wrap(ui::Strong, t.size, kTextW, c.text);
        if (t.lines.size() > 4) t.size = 21, t.lines = p.wrap(ui::Strong, t.size, kTextW, c.text);
        if (t.lines.size() > 4) t.lines.resize(4);
        return t;
    };
    const auto height_of = [&](size_t lines) { return 28 + kLine * float(lines); };
    std::deque<Card> cards;
    Card badge;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        while (!g_cards.empty() && g_drawn - g_cards.back().at > kShowMs) leave_place(g_cards.back()), g_cards.pop_back();
        for (auto c = g_cards.rbegin(); c != g_cards.rend(); ++c)  // the oldest first
            if (c->place < 0) take_place(*c, LONG64(g_drawn.load()), (height_of(text_of(*c).lines.size()) + kGap) * lines_of_1080);
        if (g_drawn - g_badge.at > kBadgeMs) g_badge.text.clear();
        cards = g_cards, badge = g_badge;
    }
    bool covered;  // the open menu shows the same in its row
    {
        std::lock_guard<std::mutex> lock(menu::g_mutex);
        covered = menu::g_view.open;
    }
    if (!badge.text.empty() && !covered) draw_badge(p, badge);
    if (cards.empty()) return shown.clear();
    p.ox = sw - 1920 * p.s;  // the cards from the top right corner
    std::vector<Shown> now;
    for (const Card &c : cards) {
        const Text text = text_of(c);
        const float h = height_of(text.lines.size()), y = kTop + above(c, LONG64(g_drawn.load())) / lines_of_1080;
        float at = y, in = 0;  // it glides from where it was
        for (const Shown &o : shown)
            if (o.at == c.at && o.place == c.place) at = o.y, in = o.in, menu::glide(at, y, dt);
        in = std::min(in + dt / 0.25f, 1.0f);
        now.push_back({c.at, c.place, at, in});
        const float out = std::clamp((float(kShowMs) - float(g_drawn - c.at)) / 300, 0.0f, 1.0f);
        const float ease = 1 - (1 - in) * (1 - in) * (1 - in), x = kRight - kCardW + (1 - ease) * 56;  // 56: the text stays on the screen
        p.alpha = std::min(in, out);
        p.box(x, at, kCardW, h, p.ink(look::kDeep, 0.95f));
        const unsigned top = c.kind == Info ? look::kSea : c.kind == Warn ? look::kAmber : look::kGreen, low = c.kind == Info ? look::kSand : top;
        p.dl->AddRectFilledMultiColor(p.at(x, at), p.at(x + 7, at + h), p.ink(top), p.ink(top), p.ink(low), p.ink(low));
        for (size_t i = 0; i < text.lines.size(); ++i) {
            const float base = at + 14 + kLine * (float(i) + 0.5f) + text.size * 0.36f;
            p.mid = base;  // a card stands straight
            p.write(ui::Strong, x + 30, base, text.size, 0, p.ink(look::kWhite), text.lines[i], kCardW - 44);
        }
    }
    shown = std::move(now);
}

}  // namespace toast
