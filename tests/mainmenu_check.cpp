// The main menu with the game stubbed out: keys go in, and the state and the picture's letters come out. With a file
// name it writes what it draws, page by page, for a look at it. Build: -I src, libfpv's, ViceHook's and ReShade's
// headers, -DLIBFPV_STATIC. This file alone: it takes menu.cpp in.
#undef NDEBUG
#include <cassert>
#include <cstring>
#include <fstream>
#include <iterator>

#include "../src/menu.cpp"
#include "../src/o4osd.cpp"
#include "../src/trackmenu.cpp"
#include "../src/ui_font.h"

static bool g_flying = false, g_loaded = false, g_bezel = false, g_sticks = false, g_home = false, g_challenge = false;
static bool g_options[drone::OptionCount], g_hud[hud::SwitchCount];
static int g_lights = 3, g_beam = 0, g_people = 1, g_look = 0, g_laps = 3, g_gates = 0, g_osd = 0, g_vk[keys::ActionCount], g_asked = -1, g_went = -1;
static float g_aim = -5, g_fov = 120, g_tilt = -1;
static bool g_top = false, g_moved = false, g_wind = true;
static std::string g_notified;
static std::string g_preset = "Freestyler (5\" 6S)";
static race::GhostLook g_ghost;
static std::vector<nav::Spot> g_places;

namespace fpvlog {
std::string mod_dir() { return "."; }
}  // namespace fpvlog
namespace keys {
int vk(Action a) { return g_vk[a]; }
const char *name(int vk) {
    static char text[256][8];
    if (vk >= VK_F1 && vk <= VK_F12) std::snprintf(text[vk], 8, "F%d", vk - VK_F1 + 1);
    else std::snprintf(text[vk], 8, vk >= '0' && vk <= 'Z' ? "%c" : "VK%d", vk);
    return text[vk];
}
const char *label(Action a) { return a == Launch ? "Launch / land" : a == Camera ? "Camera view" : a == RaceNext ? "Race: close / open the track" : "Another key"; }
const char *owner(int vk, bool *blocked) { return *blocked = vk == VK_F10, *blocked ? "LarpCity (settings menu)" : nullptr; }
bool set(Action a, int vk, const char **why) {
    bool blocked;
    *why = owner(vk, &blocked);
    return blocked ? false : (g_vk[a] = vk, true);
}
void reset() {
    for (int i = 0; i < ActionCount; ++i) g_vk[i] = 'A' + i;
    g_vk[Launch] = VK_F3, g_vk[Tracks] = VK_F1;
}
}  // namespace keys
namespace drone {
bool active() { return g_flying; }
static bool g_own = true;
bool own_tracks() { return g_flying && g_own; }
bool position(float at[3]) { return at[0] = at[1] = at[2] = 0, true; }
bool pilot_spot(float at[4]) { return at[0] = 3, at[1] = at[2] = 0, at[3] = 90, true; }
Status status() {
    Status s;
    s.loaded = g_loaded, s.flying = g_flying;
    s.keyboard = false;
    std::strcpy(s.device, "Radiomaster TX16S");
    return s;
}
bool osd_frame(fpv_frame *f) { return *f = {}, f->battery.voltage = 23.6f, f->battery.cell_voltage = 3.93f, g_flying; }
bool option(Option o) { return g_options[o]; }
void set_option(Option o, bool on) { g_options[o] = on; }
bool home_on_every_arm() { return g_home; }
void set_home_on_every_arm(bool on) { g_home = on; }
int headlights() { return g_lights; }
void set_headlights(int mode) { g_lights = mode; }
static int g_led = 0;
int led_color() { return g_led; }
void set_led_color(int color) { g_led = color; }
int headlight_beam() { return g_beam; }
void set_headlight_beam(int beam) { g_beam = beam; }
int people() { return g_people; }
void set_people(int mode) { g_people = mode; }
static bool g_react = true;
bool reactions() { return g_react; }
void set_reactions(bool on) { g_react = on; }
bool race_waits() { return g_flying && g_people == PeopleRace; }
float *headlight_angle() { return &g_aim; }
void save_headlight_angle() {}
void move_player_here() { g_moved = true, g_flying = false; }
std::string preset() { return g_preset; }
bool set_preset(const char *name) { return g_preset = name, true; }
int own_look(const std::string &name) { return name == "LeonidaFPV" ? 1 : -1; }
bool leaving() { return false; }
}  // namespace drone
namespace wind {
bool on() { return g_wind; }
void set_on(bool on) { g_wind = on; }
static bool g_shelter = true;
bool shelter() { return g_shelter; }
void set_shelter(bool on) { g_shelter = on; }
}  // namespace wind
namespace models {
int look() { return g_look; }
void set_look(int look) { g_look = look; }
}  // namespace models
namespace hud {
Osd osd() { return Osd(g_osd); }
void set_osd(Osd style) { g_osd = style; }
const char *osd_name(Osd style) { return style == Analog ? "ANALOG" : style == Hd ? "HD" : "O4 STYLE"; }
bool on(Switch s) { return g_hud[s]; }
void set(Switch s, bool on) { g_hud[s] = on; }
bool sticks_at_top() { return g_top; }
void set_sticks_at_top(bool top) { g_top = top; }
}  // namespace hud
namespace osd {
bool stick_overlay() { return g_sticks; }
void set_stick_overlay(bool on) { g_sticks = on; }
}  // namespace osd
namespace lens {
void toggle_goggles() { g_bezel = !g_bezel; }
}
namespace render {
ImVec2 msvc_vec2(ImVec2 (*)()) { return {}; }
bool bezel() { return g_bezel; }
}
namespace nav {
std::vector<Spot> spots() { return g_places; }
bool add_spot(const float at[4], const std::string &name) { return g_places.push_back({at[0], at[1], at[2], at[3], name}), true; }
bool rename_spot(size_t i, const std::string &name) { return g_places.at(i).name = name, true; }
bool delete_spot(size_t i) { return g_places.erase(g_places.begin() + int(i)), true; }
void go_to(size_t i) { g_went = int(i); }
void go_to(const Spot &) { g_went = 100; }
static int g_copied = -1;
bool copy_spot(size_t i) { return g_copied = int(i), true; }
std::string paste_spots() { return g_places.push_back({1, 2, 3, 0, "Pasted"}), "Spot added: Pasted"; }
std::string submit_spots(const std::vector<size_t> &which) { return std::to_string(which.size()) + " sent"; }
std::vector<Spot> player_spots(const std::string &) { return {{100, 200, 10, 90, "Pier jump", "Sam"}}; }
}  // namespace nav
namespace online {
void refresh_spots() {}
std::string spots_status() { return ""; }
static int g_asked = 0;
static bool g_came = false;
void refresh() { ++g_asked; }
bool tick() { return std::exchange(g_came, false); }
std::string status() { return g_asked ? "2 new tracks!" : ""; }
}  // namespace online
namespace race {
int laps() { return g_laps; }
void set_laps(int n) { g_laps = n; }
int auto_gates() { return g_gates; }
void set_auto_gates(int n) { g_gates = n; }
GhostLook ghost() { return g_ghost; }
void set_ghost(const GhostLook &look, bool) { g_ghost = look; }
static bool g_recording = false;
bool recording() { return g_recording; }
void ask_recording(bool freestyle) { g_asked = freestyle; }
TrackInfo track() {
    TrackInfo t;
    t.loaded = true, t.gates = 12, t.best_lap = 58.12;
    std::strcpy(t.name, g_challenge ? "Pier tricks" : "Beach loop"), std::strcpy(t.author, "Ann");
    if (g_challenge) t.tricks = 6, t.target = 12400;
    return t;
}
// the saved tracks: a list here, files in menu_check.cpp
static std::vector<TrackRow> g_saved;
static std::string g_just_saved, g_by, g_loaded_file, g_copied;
static std::vector<std::string> g_sent;
static bool g_started = false;
static void save(const char *file, const char *name, const char *author, bool shipped, float x, float metres, int tricks = 0) {
    TrackRow r;
    r.file = file, r.name = name, r.author = author, r.area = "Vice Beach", r.shipped = shipped, r.start[0] = x, r.metres = metres;
    r.gates = tricks ? 0 : 5, r.tricks = tricks, r.target = tricks ? 12400 : 0, r.point_to_point = true;
    g_saved.push_back(r);
}
static TrackRow *saved(const std::string &file) {
    for (TrackRow &r : g_saved)
        if (r.file == file) return &r;
    return nullptr;
}
std::vector<TrackRow> tracks() { return g_saved; }
std::string take_saved() { return std::exchange(g_just_saved, ""); }
void load_track(const std::string &file) {
    for (TrackRow &r : g_saved) r.loaded = r.file == file;
    g_loaded_file = file;
}
void start_track() { g_started = true; }
bool rename_track(const std::string &file, const std::string &name) { return saved(file)->name = name, true; }
bool delete_track(const std::string &file) { return g_saved.erase(g_saved.begin() + (saved(file) - g_saved.data())), true; }
std::string author() { return g_by; }
void set_author(const char *name) { g_by = name; }
bool copy_track(const std::string &file) { return g_copied = file, true; }
std::string paste_track() { return save("pasted", "From a friend", "Cat", false, 50, 70), "Track added: From a friend"; }
std::string put_pilot(const std::string &file) { return saved(file)->has_spot = true, "Saved: the pilot of this track stands where you are."; }
std::string submit_tracks(const std::vector<std::string> &files) {
    for (const std::string &f : g_sent = files) saved(f)->sent = true;
    return "Your browser has a form with " + std::to_string(files.size()) + " tracks. Read it and press Create.";
}
}  // namespace race
namespace race {
static std::string g_url;
void (*open_url)(const std::string &) = [](const std::string &url) { g_url = url; };
}  // namespace race
namespace trainer {
static std::vector<Info> g_all;
static std::string g_now;
static bool g_refuses = false;
std::vector<Info> lessons(bool) { return g_all; }
std::string start(const std::string &name) { return g_refuses ? "Save your recording first." : (g_now = name, ""); }
void stop() { g_now.clear(); }
std::string current() { return g_now; }
static void load() {  // the files that come with the mod; the second one is done
    for (const char *file : {"01-roll.txt", "02-yaw-spin.txt", "03-split-s.txt", "04-power-loop.txt", "05-rewind.txt"}) {
        std::ifstream in(std::string(TRICKS_DIR "/") + file, std::ios::binary);
        Info i{};
        std::string why;
        assert(lesson::parse({std::istreambuf_iterator<char>(in), {}}, i.lesson, why));
        i.done = g_all.size() == 1;
        g_all.push_back(i);
    }
}
}  // namespace trainer
namespace fpvapi {
Api fpv;
bool loaded() { return g_loaded; }
bool load() { return g_loaded = true; }
}  // namespace fpvapi

// libfpv: three drones, and a radio setup that goes rest, throttle, arm, done
static const char *const kDrones[] = {"BetaFPV Air65 II Freestyle", "Fluid75 II", "Freestyler (5\" 6S)", "LeonidaFPV"};
static fpv_radio_setup g_radio;
static int g_cancelled = 0;
static void radio_step(fpv_radio_setup_step step, const char *title, const char *text) {
    const int momentary = g_radio.momentary;
    g_radio = {}, g_radio.active = 1, g_radio.step = step, g_radio.momentary = momentary;
    std::strcpy(g_radio.title, title), std::strcpy(g_radio.instruction, text), std::strcpy(g_radio.device_name, "Radiomaster TX16S");
    g_radio.progress = step == FPV_RADIO_SETUP_REST ? 0.08f : step == FPV_RADIO_SETUP_THROTTLE ? 0.16f : step == FPV_RADIO_SETUP_ARM ? 0.58f : 1;
    g_radio.can_skip = g_radio.momentary_choice = step == FPV_RADIO_SETUP_ARM;
}
static void use_libfpv() {
    menu::fpv.fpv_preset_count = [] { return uint32_t(3); };
    menu::fpv.fpv_preset_name = [](uint32_t i) { return i < 3 ? kDrones[i] : nullptr; };
    menu::fpv.fpv_radio_setup_start = [] { return radio_step(FPV_RADIO_SETUP_REST, "Sticks at rest", "Put the throttle all the way down and let go of the other stick. Put every switch in its start position."), FPV_OK; };
    menu::fpv.fpv_radio_setup_get = [](fpv_radio_setup *out) { return assert(out->struct_size == sizeof *out), *out = g_radio, FPV_OK; };
    menu::fpv.fpv_radio_setup_next = [] {
        if (g_radio.step == FPV_RADIO_SETUP_REST) radio_step(FPV_RADIO_SETUP_THROTTLE, "Throttle", "Push the throttle stick all the way up, and hold it there.");
        else if (g_radio.step == FPV_RADIO_SETUP_THROTTLE && !g_radio.detected) return std::strcpy(g_radio.hint, "Move the throttle first."), FPV_ERROR_INVALID_ARGUMENT;
        else if (g_radio.step == FPV_RADIO_SETUP_THROTTLE) radio_step(FPV_RADIO_SETUP_ARM, "Arm switch", "Optional: flip a switch to the position that should turn on TURTLE mode (flip over after crash), or Skip. It can be another position of the beeper's switch. To use it upside down: switch on, arm, hold the stick towards the side to roll over, then switch it off to fly away.");
        else radio_step(FPV_RADIO_SETUP_DONE, "Done", "Your radio is ready."), g_radio.active = 0, g_radio.done = 1;
        return FPV_OK;
    };
    menu::fpv.fpv_radio_setup_skip = [] { return menu::fpv.fpv_radio_setup_next(); };
    menu::fpv.fpv_radio_setup_back = [] { return radio_step(FPV_RADIO_SETUP_REST, "Sticks at rest", "Again."), FPV_OK; };
    menu::fpv.fpv_radio_setup_set_momentary = [](int on) { return g_radio.momentary = on, FPV_OK; };
    menu::fpv.fpv_radio_setup_take_conflict = [](int) { return menu::fpv.fpv_radio_setup_next(); };
    menu::fpv.fpv_radio_setup_cancel = [] { return ++g_cancelled, g_radio = {}, FPV_OK; };
}

static KeyboardHandler g_handler;
extern "C" {
void nativeInit(uint64_t) {}
void nativePush64(uint64_t) {}
uint64_t *nativeCall() {
    static uint64_t zeros[4];
    return zeros;
}
void keyboardHandlerRegister(KeyboardHandler h) { g_handler = h; }
void keyboardHandlerUnregister(KeyboardHandler) { g_handler = nullptr; }
static int g_blocks = 0;
void blockGameInput(uint32_t) { ++g_blocks; }
void showNotification(const char *s) { g_notified = s; }
}

// ---- The draw list: what is drawn goes into a text, and into the file
static std::string g_text;
static std::vector<std::pair<std::string, float>> g_at;  // each text and its top
static FILE *g_out;
static bool g_dump = false;
// A draw list for what writes its corners itself (look.h's gradients): the six of one quad, until the next thing is drawn.
alignas(ImDrawList) static char g_list[sizeof(ImDrawList)];
static ImDrawVert g_corner[6];
static ImDrawIdx g_index[6];
static bool g_quad = false;
static ImDrawList *list() { return reinterpret_cast<ImDrawList *>(g_list); }
static void reserve(ImDrawList *, int, int) {
    list()->_VtxWritePtr = g_corner, list()->_IdxWritePtr = g_index, list()->_VtxCurrentIdx = 0, g_quad = true;
}
static void flush(FILE *out) {
    if (!std::exchange(g_quad, false) || !out) return;
    std::fprintf(out, "mesh");
    for (const ImDrawVert &v : g_corner) std::fprintf(out, " %f %f %08X", v.pos.x, v.pos.y, unsigned(v.col));
    std::fprintf(out, "\n");
}
template <class... Args> static void put(const char *format, Args... args) {
    flush(g_dump ? g_out : nullptr);
    if (g_dump) std::fprintf(g_out, format, args...);
}
namespace ui {
float width(Font font, float size, const char *text) {
    float w = 0;
    for (; *text; ++text) w += ui_font::kGlyphs[font][*text >= 32 && *text < 127 ? *text - 32 : '?' - 32].advance;
    return w * size / ui_font::kEm;
}
void text(ImDrawList *, render::api_runtime *, Font font, float x, float y, float size, float align, ImU32 colour, const char *text, float) {
    assert(x - width(font, size, text) * align >= 0 && x + width(font, size, text) * (1 - align) <= ImGui::GetIO().DisplaySize.x);
    g_text += std::string(text) + "\n", g_at.push_back({text, y});
    put("text %d %f %f %f %f %08X %s\n", int(font), x, y, size, align, colour, text);
}
bool picture(ImDrawList *, render::api_runtime *, const char *name, float sx, float sy, float sw, float sh, float x, float y, float w, float h, ImU32 tint, float) {
    put("picture %s %f %f %f %f %f %f %f %f %08X\n", name, sx, sy, sw, sh, x, y, w, h, tint);
    return true;
}
}  // namespace ui
alignas(ImGuiIO) static char g_io[sizeof(ImGuiIO)];
static imgui_function_table g_table;
static void set_table() {
    g_table.GetIO = []() -> ImGuiIO & { return *reinterpret_cast<ImGuiIO *>(g_io); };
    g_table.GetBackgroundDrawList = [](ImGuiViewport *) -> ImDrawList * { return list(); };
    g_table.ImDrawList_AddRectFilled = [](ImDrawList *, const ImVec2 &a, const ImVec2 &b, ImU32 c, float r, ImDrawFlags f) { put("rect %f %f %f %f %08X %f %d\n", a.x, a.y, b.x, b.y, c, r, f); };
    g_table.ImDrawList_AddRect = [](ImDrawList *, const ImVec2 &a, const ImVec2 &b, ImU32 c, float r, ImDrawFlags f, float t) { put("frame %f %f %f %f %08X %f %d %f\n", a.x, a.y, b.x, b.y, c, r, f, t); };
    g_table.ImDrawList_AddRectFilledMultiColor = [](ImDrawList *, const ImVec2 &a, const ImVec2 &b, ImU32 c0, ImU32 c1, ImU32 c2, ImU32 c3) { put("multi %f %f %f %f %08X %08X %08X %08X\n", a.x, a.y, b.x, b.y, c0, c1, c2, c3); };
    g_table.ImDrawList_AddCircleFilled = [](ImDrawList *, const ImVec2 &a, float r, ImU32 c, int) { put("dot %f %f %f %08X\n", a.x, a.y, r, c); };
    g_table.ImDrawList_AddCircle = [](ImDrawList *, const ImVec2 &a, float r, ImU32 c, int, float t) { put("ring %f %f %f %08X %f\n", a.x, a.y, r, c, t); };
    g_table.ImDrawList_AddEllipseFilled = [](ImDrawList *, const ImVec2 &a, const ImVec2 &r, ImU32 c, float, int) { put("ellipse %f %f %f %f %08X\n", a.x, a.y, r.x, r.y, c); };
    g_table.ImDrawList_AddTriangleFilled = [](ImDrawList *, const ImVec2 &a, const ImVec2 &b, const ImVec2 &c, ImU32 col) { put("triangle %f %f %f %f %f %f %08X\n", a.x, a.y, b.x, b.y, c.x, c.y, col); };
    g_table.ImDrawList_AddConvexPolyFilled = [](ImDrawList *, const ImVec2 *p, int n, ImU32 c) {
        put("poly %08X", c);
        for (int i = 0; i < n; ++i) put(" %f %f", p[i].x, p[i].y);
        put("%s\n", "");
    };
    g_table.ImDrawList_PrimReserve = [](ImDrawList *l, int n, int m) { flush(g_dump ? g_out : nullptr), reserve(l, n, m); };
    g_table.ImDrawList_AddLine = [](ImDrawList *, const ImVec2 &a, const ImVec2 &b, ImU32 c, float t) { put("line %f %f %f %f %08X %f\n", a.x, a.y, b.x, b.y, c, t); };
    g_table.ImDrawList_PushClipRect = [](ImDrawList *, const ImVec2 &a, const ImVec2 &b, bool) { put("clip %f %f %f %f\n", a.x, a.y, b.x, b.y); };
    g_table.ImDrawList_PopClipRect = [](ImDrawList *) { put("%s\n", "unclip"); };
    g_table.ImDrawList_AddConcavePolyFilled = [](ImDrawList *, const ImVec2 *p, int n, ImU32 c) {
        put("shape %08X", c);
        for (int i = 0; i < n; ++i) put(" %f %f", p[i].x, p[i].y);
        put("%s\n", "");
    };
    g_table.ImDrawList_AddPolyline = [](ImDrawList *, const ImVec2 *, int, ImU32, ImDrawFlags, float) {};
    imgui_function_table_instance() = &g_table;
}
static void screen(float w, float h) { ImGui::GetIO().DisplaySize = ImVec2(w, h); }
static void frames(int n, float dt = 0.1f) {
    ImGui::GetIO().DeltaTime = dt;
    for (; n > 0; --n) g_text.clear(), menu::draw(nullptr);
}
static void press(int vk) {
    const BYTE scan = BYTE(MapVirtualKeyA(vk, MAPVK_VK_TO_VSC));
    g_handler(vk, 1, scan, FALSE, FALSE, FALSE, FALSE);
    g_handler(vk, 1, scan, FALSE, FALSE, TRUE, TRUE);
    menu::tick(), frames(12);
    if (!menu::g_open) return;
    // every text has its place
    menu::Pen p{};
    p.s = p.alpha = 1;
    const menu::View &v = menu::g_view;
    const int rows = int(v.rows.size());
    const menu::Help help = menu::help_of(p, v.about);
    assert(help.lines.size() <= 3);
    if (v.page != menu::Setup) {
        const bool head = v.page != menu::Main;
        const float step = std::min(64.0f, (head ? 474.0f : 530.0f) / float(std::max(rows, 8))), end = menu::kTop + (head ? 76 : 24) + step * float(rows) - 6;
        assert(help.lines.empty() || end <= menu::kTop + menu::kHigh - 22 - float(help.lines.size() - 1) * help.step - help.size * 0.7f);
    }
    const menu::Room room = menu::room_of(p, v.pane);
    assert(room.end <= menu::kPaneEnd + 1 && (v.pane.quad < 0 && v.pane.radio < 0 ? true : room.picture > 220));
    assert(menu::g_hints_end < menu::kRight + menu::kRightW - 30);
    assert(menu::kTabX + p.wide(ui::Title, 48, menu::kTitle) + 106 + p.wide(ui::Strong, 21, v.foot) < 1500);
    const bool both = menu::g_page != menu::Name && menu::g_page != menu::Setup && menu::g_capture < 0;
    assert(!both || (g_text.find("BACKSPACE\n") != std::string::npos && g_text.find("ESC\n") != std::string::npos));
    for (const menu::Row &r : v.rows) assert(p.wide(ui::Value, menu::kWhatSize, r.what) * 0.8f <= menu::kRowW - 46);  // a long one gets smaller, never "..."
    for (const char *t : menu::kTabs) assert(p.wide(ui::Strong, 27, t) <= menu::kTabW - 34);
}
static void press(int vk, int times) {
    for (; times > 0; --times) press(vk);
}
static bool shows(const char *s) {  // capitals or not, on one line or wrapped
    std::string text = look::upper(g_text), flat = text;
    std::replace(flat.begin(), flat.end(), '\n', ' ');
    return (text + flat).find(look::upper(s)) != std::string::npos;
}
static void page(const char *title) {
    if (!g_out) return;
    std::fprintf(g_out, "page %s %f %f\n", title, ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y);
    g_dump = true, frames(1), flush(g_dump ? g_out : nullptr), g_dump = false;
}

int main(int argc, char **argv) {
    if (argc > 1) g_out = std::fopen(argv[1], "w");
    keys::reset(), set_table(), screen(1920, 1080);
    menu::tick(), frames(3);
    assert(g_text.empty() && !menu::busy());
    press('E');
    assert(g_text.empty());
    press(VK_F1);
    assert(shows("VICE CITY FPV") && shows("START THE DRONE") && shows("SAVED SPOTS") && shows("MOVE THE PLAYER TO THE DRONE") && shows("NEW HOME AT EVERY ARM") && !shows("PEOPLE") && !shows("WIND") && menu::busy() && menu::holds() && g_loaded);
    use_libfpv();
    page("fly");
    // realism: people react or not, and how is one choice of three, its sentence says what the value does
    press('E');
    assert(!shows("NEW HOME AT EVERY ARM") && shows("FULL REALISM") && shows("REPAIR ON ARM") && !shows("SAVED SPOTS"));
    page("realism");
    assert(shows("PEOPLE REACTIONS") && shows("REACTION TYPE") && shows("NORMAL"));
    press(VK_RETURN);
    assert(!drone::reactions() && !shows("REACTION TYPE"));
    press(VK_RETURN), press(VK_DOWN);
    assert(drone::reactions() && shows("Normal: people look at the drone"));
    press(VK_RETURN);
    assert(g_people == drone::PeopleRace && shows("RACE REACTIONS") && shows("Race reactions: as in") && !shows("START AGAIN WITH"));
    press(VK_RIGHT);
    assert(g_people == drone::PeopleCalm && shows("Calm: people look at the drone"));
    press(VK_LEFT);
    assert(g_people == drone::PeopleRace);
    press(VK_RIGHT, 2);
    assert(g_people == drone::PeopleNormal);
    // the switches
    press(VK_DOWN);
    assert(shows("WIND") && shows("Off: still air."));
    press(VK_RETURN);
    assert(!g_wind);
    press(VK_DOWN, 2), press(VK_RETURN);
    assert(drone::option(drone::NewPropsOnDisarm));  // realism was on: it is the opposite
    // fly: the home, the player's move (only with a drone), saved spots
    press('Q'), press(VK_DOWN), press(VK_RETURN);
    assert(g_home);
    press(VK_DOWN), press(VK_RETURN);
    assert(!g_moved && menu::holds() && shows("Start the drone first."));
    press(VK_DOWN), press(VK_RETURN);
    assert(shows("SAVE THIS PLACE") && shows("0 PLACES"));
    press(VK_RETURN);
    assert(shows("THE NAME OF THIS PLACE") && g_places.size() == 1);
    page("spot name");
    press(VK_BACK, 20), press('B'), press('E'), press('Q'), press(VK_RETURN);
    assert(g_places[0].name == "beq" && shows("BEQ"));
    page("spots");
    press(VK_RETURN), press(VK_DOWN, 3), press(VK_RETURN);
    assert(shows("SURE?") && g_places.size() == 1);
    press(VK_ESCAPE), press(VK_UP, 3), press(VK_RETURN);
    assert(g_went == 0 && !menu::holds() && g_text.empty());
    press(VK_F1), press(VK_UP, 2), press(VK_RETURN), press(VK_DOWN), press(VK_RETURN), press(VK_DOWN, 3), press(VK_RETURN), press(VK_RETURN);
    assert(g_places.empty() && shows("0 PLACES"));
    press(VK_ESCAPE);
    // the row of tabs
    press(VK_DOWN);
    assert(shows("Left and right change the tab."));
    press(VK_RIGHT, 2);
    assert(shows("HEADLIGHTS"));
    press(VK_DOWN);
    page("drone");
    press(VK_RETURN);
    assert(shows("CHOOSE A DRONE") && shows("SELECTED"));
    press(VK_UP), press(VK_RETURN);
    assert(g_preset == "Fluid75 II");
    page("presets");
    press(VK_BACK), press(VK_DOWN), press(VK_LEFT);
    assert(g_look == 1);
    press(VK_DOWN, 2), press(VK_RIGHT);
    assert(g_lights == 0);
    press(VK_DOWN);
    assert(shows("HEADLIGHT BEAM") && shows("FLOOD") && shows("Flood: a wide beam"));
    press(VK_RIGHT);
    assert(g_beam == drone::BeamSpot && shows("SPOT") && !shows("Shift+") && shows("then off."));
    press(VK_LEFT, 2);
    assert(g_beam == drone::BeamOffRoad && shows("OFF-ROAD"));
    press(VK_RIGHT);
    assert(g_beam == drone::BeamFlood);
    press(VK_DOWN), press(VK_LEFT, 2);
    assert(std::fabs(g_aim + 15) < 0.001f);
    page("drone, the other model");
    // the FPV camera: its rows come with libfpv's functions
    assert(!shows("CAMERA FOV") && !shows("CAMERA UPTILT"));
    fpvapi::fpv.fpv_camera_get_fov = [] { return g_fov; };
    fpvapi::fpv.fpv_camera_set_fov = [](float v) { return g_fov = v, FPV_OK; };
    fpvapi::fpv.fpv_camera_get_uptilt = [] { return g_tilt; };
    fpvapi::fpv.fpv_camera_set_uptilt = [](float v) { return g_tilt = v, FPV_OK; };
    menu::tick(), frames(3);
    assert(shows("CAMERA FOV") && shows("CAMERA UPTILT") && shows("DRONE'S"));
    press(VK_DOWN), press(VK_RIGHT);
    assert(g_fov == 125);
    press(VK_RIGHT, 10);
    assert(g_fov == 150);
    press(VK_DOWN), press(VK_RIGHT);
    assert(g_tilt == 5);
    press(VK_LEFT);
    assert(g_tilt == 0);
    press(VK_LEFT);
    assert(g_tilt == -1);  // left from 0: the drone's own again
    press(VK_RIGHT, 6);
    assert(g_tilt == 30);
    // the LED strip glows under the picture, the headlights shine from it
    g_options[drone::LedLights] = true, g_lights = 1;
    menu::tick(), frames(1);
    if (g_out) {
        std::fprintf(g_out, "page %s %f %f\n", "drone, lights", ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y);
        g_dump = true, frames(1), flush(g_dump ? g_out : nullptr), g_dump = false;
    }
    // its color: the row is there while the strip is on
    press(VK_UP, 4);
    assert(shows("LED COLOR") && shows("BETAFLIGHT") && g_options[drone::LedLights]);
    press(VK_RIGHT);
    assert(drone::led_color() == 1 && shows("PINK"));
    press(VK_LEFT, 2);
    assert(drone::led_color() == leds::kColorCount - 1 && shows("PURPLE"));
    press(VK_RIGHT);
    assert(drone::led_color() == 0);
    g_options[drone::LedLights] = false, g_lights = 0;
    menu::tick(), frames(1);
    assert(!shows("LED COLOR"));
    press('E');
    press(VK_RIGHT);
    assert(g_osd == hud::Hd);
    for (int i = 0; i < 7; ++i) press(VK_DOWN), press(VK_RETURN);
    assert(g_hud[hud::Tricks] && g_hud[hud::Compass] && g_hud[hud::Pilot] && g_sticks && g_top && drone::option(drone::VideoBreakup) && g_bezel);
    assert(shows("STICK OVERLAY AT") && shows("TOP"));
    page("osd");
    // tracks: laps, then the list
    press('E');
    assert(shows("BEACH LOOP") && shows("0:58.120") && shows("F3"));
    press(VK_DOWN, 2), press(VK_RETURN);
    assert(shows("Start the drone first.") && g_asked < 0);
    press(VK_DOWN), press(VK_LEFT, 5);
    assert(g_laps == 0 && shows("ENDLESS"));
    press(VK_DOWN, 2), press(VK_RETURN);
    assert(!g_ghost.on);
    page("tracks");
    // the player's own tracks
    press(VK_UP, 5), press(VK_RETURN);
    assert(shows("MY TRACKS") && shows("You have no tracks yet. Start the drone with F3.") && shows("SUBMIT MY TRACKS") && !shows("SEARCH"));
    press(VK_RETURN);
    assert(shows("You have no tracks yet. Fly, and press") && race::g_sent.empty());
    race::save("a", "Track 2026-12-14 03:08", "", false, 0, 70), race::save("b", "A very long name for a track, 48 signs, wwwwwwww", "", false, 2000, 400);
    race::save("c", "Pier tricks", "", false, 10, 300, 6), race::save("p", "Port sprint", "Ann", true, 100, 90), race::save("q", "Pier loop", "Bob", true, 2600, 400);
    race::save("r", "Airport run", "A player with a very long name, 48 signs, wwwww", true, 1700, 200), race::save("s", "Crane dive", "Bob", true, 900, 500, 4);
    race::saved("b")->best_lap = 58.12, race::saved("s")->best_score = 9000;
    press(VK_ESCAPE), press(VK_RETURN);
    assert(shows("TRACK 2026-12-14 03:08") && shows("5 GATES") && shows("0:58.120") && shows("2 NEW") && !shows("PORT SPRINT") && !shows("PIER TRICKS"));
    assert(shows("VICE BEACH, 0 M AWAY"));
    page("my tracks");
    press(VK_RETURN);
    assert(shows("RACE") && shows("LOAD TO PRACTICE") && shows("DELETE") && shows("SUBMIT THIS TRACK") && shows("PILOT STANDS HERE"));
    page("my track");
    press(VK_DOWN, 2), press(VK_RETURN);
    assert(shows("A NEW NAME FOR THIS TRACK"));
    press(VK_BACK, 60), press('B'), press('E'), press(VK_ESCAPE);
    assert(race::g_saved[0].name == "Track 2026-12-14 03:08" && shows("LOAD TO PRACTICE"));
    press(VK_RETURN), press(VK_BACK, 60), press('B'), press('E'), press('Q'), press(VK_RETURN);
    assert(race::g_saved[0].name == "beq" && shows("BEQ") && shows("Gives this track a new name."));  // back at Rename
    press(VK_DOWN), press(VK_RETURN);
    assert(race::g_copied == "a" && shows("Copied."));
    press(VK_DOWN), press(VK_RETURN);
    assert(race::g_sent == std::vector<std::string>{"a"} && shows("SENT") && shows("press Create"));
    press(VK_DOWN), press(VK_RETURN);
    assert(race::saved("a")->has_spot && shows("the pilot of this track"));
    // delete asks first
    press(VK_DOWN), press(VK_RETURN);
    assert(shows("SURE?") && race::saved("a"));
    press(VK_ESCAPE);
    assert(!shows("SURE?") && shows("DELETE"));
    press(VK_ESCAPE);
    assert(shows("MY TRACKS") && shows("1 NEW") && menu::g_sel[menu::TrackList] == 0);
    press(VK_RETURN), press(VK_UP), press(VK_RETURN, 2);
    assert(!race::saved("a") && shows("MY TRACKS") && shows("beq is deleted."));
    // the rows under the tracks
    press(VK_DOWN), press(VK_RETURN);
    assert(race::g_sent == std::vector<std::string>{"b"} && shows("ALL SENT"));
    press(VK_DOWN), press(VK_RETURN);
    assert(shows("FROM A FRIEND") && shows("Track added") && race::saved("pasted") && menu::g_sel[menu::TrackList] == 3);  // still at Paste, not at Submit
    press(VK_DOWN), press(VK_RETURN);
    assert(shows("YOUR NAME") && shows("Use a nickname"));
    press('S'), press('A'), press('M'), press(VK_RETURN);
    assert(race::g_by == "sam" && shows("SAM") && shows("MY TRACKS"));
    press(VK_ESCAPE);
    assert(shows("TRACKS FROM PLAYERS") && menu::g_sel[menu::Main] == 0);
    // from players: the newest first; sort and search; no new name, not deleted, not sent
    press(VK_DOWN), press(VK_RETURN);
    const auto order = [](const char *a, const char *b) { return shows(a) && shows(b) && look::upper(g_text).find(a) < look::upper(g_text).find(b); };
    assert(online::g_asked == 1 && shows("3 TRACKS") && shows("2 new tracks!"));
    assert(order("AIRPORT RUN", "PIER LOOP") && order("PIER LOOP", "PORT SPRINT") && !shows("CRANE DIVE") && !shows("SUBMIT MY"));
    press(VK_DOWN), press(VK_RETURN);
    assert(shows("NEAREST FIRST") && order("PORT SPRINT", "AIRPORT RUN") && order("AIRPORT RUN", "PIER LOOP"));
    press(VK_RIGHT);
    assert(shows("SHORTEST FIRST") && shows("VICE BEACH, 400 M LONG"));
    press(VK_RIGHT);
    assert(shows("BY NAME") && order("AIRPORT RUN", "PIER LOOP") && order("PIER LOOP", "PORT SPRINT"));
    press(VK_DOWN, 2);
    assert(shows("BY BOB") && shows("VICE BEACH, 2.6 KM AWAY"));
    page("tracks from players");
    race::save("t", "Aaa new one", "Dan", true, 5, 100), online::g_came = true, menu::tick(), frames(12);  // a newer list comes: the same track stays selected
    assert(shows("AAA NEW ONE") && shows("BY BOB") && menu::g_sel[menu::TrackList] == 4);
    press(VK_UP, 4), press(VK_RETURN);
    assert(shows("SEARCH THE TRACKS"));
    for (const char c : {'B', 'E', 'A', 'C', 'H', ' ', 'B', 'O', 'B'}) press(c);
    page("search");
    press(VK_RETURN);
    assert(shows("BEACH BOB: 1") && shows("PIER LOOP") && !shows("PORT SPRINT") && shows("BY BOB"));
    press(VK_UP, 2), press(VK_RETURN), press('X'), press(VK_RETURN);
    assert(shows("BEACH BOBX: 0") && shows("Nothing fits your search."));
    press(VK_RETURN), press(VK_BACK, 20), press('S'), press('P'), press('R'), press(VK_RETURN, 2);
    assert(shows("BY ANN") && shows("RACE") && shows("COPY AS TEXT") && !shows("DELETE") && !shows("SUBMIT") && !shows("RENAME") && !shows("PILOT STANDS"));
    // not in one of the game's own races, not in a recording
    g_flying = true, drone::g_own = false;
    press(VK_RETURN);
    assert(shows("game's own races") && !race::g_started && menu::holds());
    drone::g_own = true, race::g_recording = true;
    press(VK_RETURN);
    assert(shows("End your recording first.") && !race::g_started);
    race::g_recording = false;
    press(VK_DOWN), press(VK_RETURN);
    assert(race::g_loaded_file == "p" && !race::g_started && menu::holds() && shows("FLYING ON") && g_notified.find("Port sprint is loaded.") == 0);
    g_flying = false;
    press(VK_F1), press(VK_DOWN), press(VK_RETURN), press(VK_DOWN, 2), press(VK_RETURN), press(VK_RETURN);
    assert(race::g_started && !menu::holds() && menu::busy() && g_text.empty());
    race::g_started = false, menu::g_list.search.clear(), g_challenge = true;
    // challenges: how they work is there before one is chosen
    press(VK_F1), press('E');
    assert(shows("PIER TRICKS") && shows("12400"));
    page("freestyle");
    // the lessons
    trainer::load(), menu::tick(), frames(2);
    assert(shows("LEARN TRICKS") && shows("1 OF 5 DONE"));
    press(VK_RETURN);
    assert(shows("YAW SPIN") && shows("DONE") && shows("POWER LOOP") && shows("INTERMEDIATE") && shows("8 M OR HIGHER") && shows("ROLL 360"));
    page("lessons");
    for (int i = 0; i < 5; ++i) press(VK_DOWN);  // press() checks that each text fits
    press(VK_DOWN, 2);
    assert(shows("PULL TO LEVEL") && shows("IN 4 S") && shows("DROP 3.5 M") && shows("INTERMEDIATE, BY WOZFPV"));
    press(VK_RETURN), page("a lesson");
    assert(shows("START THE LESSON") && shows("WATCH THE VIDEO") && shows("HEADMAZTA") && shows("GO TO THE TRAINING PLACE"));
    press(VK_DOWN), press(VK_RETURN);
    assert(race::g_url == "https://www.youtube.com/watch?v=gepPp2OyXUQ" && shows("opens in your browser"));
    g_went = -1;
    press(VK_DOWN), press(VK_RETURN);
    assert(g_went == -1 && shows("There is none yet."));
    g_places.push_back({1, 2, 3, 0, "training PLACE"});
    press(VK_RETURN);
    assert(g_went == 100 && !menu::holds());
    g_places.pop_back();
    press(VK_F1), press(VK_RETURN), press(VK_DOWN, 2), press(VK_RETURN);
    trainer::g_refuses = true, press(VK_RETURN);
    assert(trainer::g_now.empty() && shows("Save your recording first.") && menu::g_open);
    trainer::g_refuses = false, press(VK_RETURN);
    assert(trainer::g_now == "Split-S" && !menu::g_open && menu::take_launch());  // on foot the drone starts too
    press(VK_F1), press(VK_RETURN), press(VK_DOWN, 2);
    assert(shows("RUNNING"));
    press(VK_RETURN), press(VK_RETURN);
    assert(trainer::g_now.empty() && shows("START THE LESSON") && shows("The lesson is over."));
    g_flying = true, press(VK_RETURN);
    assert(trainer::g_now == "Split-S" && !menu::g_open && !menu::take_launch());
    g_flying = false, trainer::stop();
    press(VK_F1), press(VK_RETURN), press(VK_DOWN, 2), press(VK_RETURN), press(VK_ESCAPE);
    assert(menu::g_page == menu::Lessons && menu::g_sel[menu::Lessons] == 2);
    press(VK_ESCAPE);
    assert(shows("MY CHALLENGES") && menu::g_sel[menu::Main] == 0);
    press(VK_DOWN), press(VK_RETURN);
    assert(shows("MY CHALLENGES") && shows("PIER TRICKS") && shows("SUBMIT MY CHALLENGES") && shows("6 TRICKS") && shows("edges of your picture glow pink"));
    press(VK_ESCAPE), press(VK_DOWN), press(VK_RETURN);
    assert(shows("CHALLENGES FROM PLAYERS") && shows("1 CHALLENGE") && shows("CRANE DIVE") && shows("9000 PTS") && shows("zone of three rings"));
    page("challenges from players");
    press(VK_DOWN, 2);
    assert(shows("POINTS TO BEAT") && shows("zone of three rings"));
    page("challenges from players, one");
    press(VK_RETURN);
    assert(shows("FLY") && shows("LOAD TO PRACTICE") && shows("zone of three rings"));
    press(VK_ESCAPE, 2);
    assert(shows("RECORD A CHALLENGE") && menu::g_sel[menu::Main] == 2);
    press(VK_F1);
    // a recording in flight: the menu asks for a name by itself, and everything waits
    g_flying = true, race::save("new", "Track 2026-12-18 05:00", "", false, 0, 120), race::g_just_saved = "new";
    menu::tick(), frames(3);
    assert(!menu::g_open);  // nothing draws: the player would not see why the drone waits
    toast::draw(nullptr), race::g_just_saved = "new", menu::tick(), frames(12);
    assert(shows("TRACK SAVED! WHAT IS ITS NAME?") && menu::holds() && shows("5, FROM A TO B"));
    page("after a recording");
    press(VK_ESCAPE);
    assert(!menu::g_open && menu::holds() && race::saved("new")->name == "Track 2026-12-18 05:00");  // it keeps its date
    toast::draw(nullptr), race::g_just_saved = "new", menu::tick(), frames(12);
    press('J'), press('E'), press('T'), press(VK_RETURN);
    assert(race::saved("new")->name == "jet" && shows("JET") && shows("RACE") && shows("DELETE"));
    press(VK_ESCAPE);
    assert(shows("MY TRACKS") && menu::g_list.rows[size_t(menu::g_sel[menu::TrackList])].file == "new");
    press(VK_ESCAPE);
    assert(shows("RECORD A TRACK"));
    press(VK_F1), g_flying = false;
    toast::g_drawn = 0;
    press(VK_F1), press('E');
    // the game gets nothing while the menu is open, and for 300 ms after it
    menu::tick(), g_blocks = 0, menu::tick();
    assert(menu::g_open && g_blocks == 1);
    press(VK_F1), g_blocks = 0, menu::tick();
    assert(!menu::g_open && g_blocks == 1);
    Sleep(320), menu::tick();
    assert(g_blocks == 1 && menu::busy());
    press(VK_F1);
    // the pad: LB and RB change the tab when they go up alone. tick() has no pad here: one queue for each step
    {
        constexpr unsigned kLb = 0x100, kRb = 0x200, kStick = 0x40, kOpens = 0x80, kRightPad = 0x08, kDownPad = 0x02;
        const auto pads = [](std::vector<unsigned> steps) {
            menu::pad_buttons(0), menu::g_keys.clear();
            for (const unsigned b : steps) menu::pad_buttons(b);
            std::vector<menu::Key> out;
            for (const menu::Press &p : menu::g_keys) out.push_back(p.key);
            menu::g_keys.clear(), menu::g_held = menu::None;
            return out;
        };
        using Keys = std::vector<menu::Key>;
        assert(pads({kLb}).empty() && pads({kRb}).empty());
        assert(pads({kLb, 0}) == Keys{menu::TabLeft} && pads({kRb, 0}) == Keys{menu::TabRight});
        assert(pads({kRb, kRb | kStick, kRb, 0}).empty() && pads({kStick, kStick | kRb, kStick, 0}).empty());  // HUD Meters
        assert(pads({kRb, kRb | kRightPad, kRb, 0}).empty() && pads({kLb, kLb | kRb, kRb, 0}).empty());       // ViceMenu
        assert(pads({kRb, kRb | kRightPad, 0, kRb, 0}) == Keys{menu::TabRight});                               // and then one alone
        assert(pads({kLb, kLb | kOpens, kLb, 0}) == Keys{menu::Toggle});
        assert((pads({kDownPad, 0, kRightPad, 0}) == Keys{menu::Down, menu::Right}));
        assert(pads({~0u, kRb, 0}).empty());  // it was down before the menu listened
        menu::g_pad = false;
    }
    // the radio setup
    press('E');
    assert(shows("RADIOMASTER TX16S"));
    page("radio");
    press(VK_RETURN);
    assert(shows("STICKS AT REST") && !shows("ONE STEP BACK"));
    page("setup, rest");
    press(VK_RETURN), press(VK_RETURN);
    assert(shows("THROTTLE") && shows("Move the throttle first."));
    g_radio.hint[0] = 0, g_radio.detected = 1, std::strcpy(g_radio.detected_label, "axis 3"), g_radio.sticks[0] = 0.8f;
    menu::tick(), frames(12);
    page("setup, throttle");
    press(VK_BACK);
    assert(shows("STICKS AT REST"));
    press(VK_RETURN), g_radio.detected = 1, press(VK_RETURN);
    assert(shows("ARM SWITCH") && shows("SKIP THIS STEP"));
    press(VK_DOWN), press(VK_RETURN);
    assert(g_radio.momentary);
    std::strcpy(g_radio.conflict, "This switch is the beeper already.");
    menu::tick(), frames(12);
    assert(shows("USE IT HERE") && shows("beeper already"));
    page("setup, arm");
    press(VK_RETURN);
    assert(shows("FINISH"));
    page("setup, done");
    const int before = g_cancelled;
    press(VK_RETURN);
    assert(g_cancelled == before + 1 && shows("SET UP MY RADIO"));
    press(VK_RETURN), press(VK_F1);  // closed in the middle of it
    assert(g_cancelled == before + 2 && !menu::holds());
    press(VK_F1), press(VK_RETURN), g_radio = {}, menu::tick(), frames(12);  // the radio's setup ended by itself
    assert(shows("nothing is saved"));
    // the setup's sticks: libfpv sends throttle, yaw, pitch, roll; the picture takes roll, pitch, throttle, yaw. One that
    // is not mapped yet rests, whatever the radio's raw axis does.
    {
        fpv_radio_setup s{};
        float out[4];
        s.sticks[0] = 0.1f, s.sticks[1] = 0.2f, s.sticks[2] = 0.3f, s.sticks[3] = 0.4f;
        s.step = FPV_RADIO_SETUP_REST, menu::setup_sticks(s, out);
        assert(out[0] == 0 && out[1] == 0 && out[2] == -1 && out[3] == 0);
        s.step = FPV_RADIO_SETUP_PITCH, menu::setup_sticks(s, out);  // throttle and yaw are mapped, pitch moves now
        assert(out[0] == 0 && out[1] == 0.3f && out[2] == 0.1f && out[3] == 0.2f);
        for (const fpv_radio_setup_step step : {FPV_RADIO_SETUP_CALIBRATE, FPV_RADIO_SETUP_ARM, FPV_RADIO_SETUP_DONE}) {
            s.step = step, menu::setup_sticks(s, out);
            assert(out[0] == 0.4f && out[1] == 0.3f && out[2] == 0.1f && out[3] == 0.2f);
        }
    }
    // keys
    press(VK_DOWN), press(VK_RETURN), press(VK_DOWN), press(VK_RETURN);
    assert(shows("PRESS A KEY..."));
    press(VK_F10);
    assert(g_vk[keys::Camera] == 'B' && shows("Pick another key."));
    press(VK_RETURN), press(VK_F3);
    assert(g_vk[keys::Camera] == VK_F3 && shows("is also the key for"));
    page("keys");
    press(VK_RETURN), press(VK_ESCAPE);
    assert(g_vk[keys::Camera] == VK_F3 && shows("YOUR KEYS"));
    press(VK_UP, 2), press(VK_RETURN);
    assert(g_vk[keys::Camera] == 'B');
    press(VK_ESCAPE), press('E');
    assert(shows("DERAFPV") && shows("ViceCityFPV") && shows("BY WOZFPV"));
    assert(shows("Original menu design, tricks, O4 style OSD, saved spots, phone app") && shows("The base of this mod") && shows("The physics of the drone"));  // what each is for, without a choice
    press(VK_DOWN), press(VK_UP);
    assert(menu::g_view.rows[0].label == "Noclip FPV Drone" && menu::g_view.rows[5].label == "libfpv" && shows("NoclipFPV: inspired me to port my mod to this game.") && shows("LESSON VIDEOS") && shows("HEADMAZTA"));
    press(VK_DOWN, 9);
    assert(shows("VICERPF") && shows("Reads the game files"));
    page("about, the end");
    press(VK_UP, 9);
    page("about");
    // other screens
    press('E'), screen(5120, 1440), frames(3), page("fly, ultra-wide"), screen(1280, 1024), frames(3), page("fly, 5 to 4"), screen(1920, 1080);
    // start the drone; and in flight it waits
    press(VK_F1), press(VK_F1), press(VK_RETURN);
    assert(menu::take_launch() && !menu::take_launch() && !menu::holds() && menu::busy());
    g_flying = true;
    press(VK_F1);
    assert(shows("LAND THE DRONE") && shows("23.6 V") && shows("MOVE THE PLAYER TO THE DRONE"));
    page("fly, in flight");
    press(VK_DOWN, 2);
    assert(shows("Ends the flight and puts you on foot"));
    press(VK_DOWN);
    assert(shows("Save the place where you stand"));  // it is right before the saved spots
    press(VK_UP), press(VK_RETURN);
    assert(g_moved && !menu::holds() && g_text.empty());
    g_flying = true;
    press(VK_F1);
    press(VK_ESCAPE);
    assert(menu::holds() && shows("FLYING ON"));
    press(VK_F1), press('E', 4), press(VK_DOWN, 2), press(VK_RETURN);
    assert(g_asked == 0);
    // race reactions need a new start: the row lands the drone, and a second later it flies again
    menu::tick(), g_flying = true, g_people = drone::PeopleRace;
    press(VK_F1), press('Q', 3);  // from the tracks
    assert(shows("START AGAIN WITH RACE REACTIONS")), press(VK_DOWN, 2);
    press(VK_RETURN);
    assert(!menu::holds() || !shows("START AGAIN WITH"));
    assert(menu::take_launch());  // lands
    assert(!menu::take_launch());
    g_flying = false;
    assert(!menu::take_launch()), Sleep(1100);
    assert(menu::take_launch() && !menu::take_launch());
    g_flying = true, g_people = drone::PeopleNormal;
    // the cards: the game's own notification until something draws them
    toast::show("Before ReShade");
    assert(g_notified == "Before ReShade");
    menu::tick(), frames(1), toast::draw(nullptr);
    toast::show("Track saved: 12 gates on 840 m, laps. R races it.", toast::Good);
    toast::show("Nothing saved: fly at least 20 m, or mark two gates.", toast::Warn);
    toast::show("No track loaded: choose one in the track menu, or press N to record one.");
    toast::show("People calm down: ON. They do not see the drone.");
    assert(g_notified == "Before ReShade" && toast::g_cards.size() == toast::kMost);
    ImGui::GetIO().DeltaTime = 0.1f;
    for (int i = 0; i < 4; ++i) g_text.clear(), toast::draw(nullptr);
    assert(shows("People calm down: ON.") && !shows("Track saved"));
    if (g_out) {
        std::fprintf(g_out, "page %s %f %f\n", "toasts", ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y);
        g_dump = true, g_text.clear(), toast::draw(nullptr), flush(g_dump ? g_out : nullptr), g_dump = false;
    }
    {  // the oldest at the top; a card of another mod that came before them stands over them all
        const auto y_of = [](const char *start) {
            for (int i = 0; i < 30; ++i) g_at.clear(), toast::draw(nullptr);
            for (const auto &t : g_at)
                if (t.first.find(start) == 0) return t.second;
            return -1.0f;
        };
        const float old = y_of("Nothing saved"), young = y_of("People calm down");
        assert(old > 40 && old < 80 && y_of("No track") > old + 50 && young > y_of("No track") + 50);
        const HANDLE map = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, ("Local\\ViceCityModCards." + std::to_string(GetCurrentProcessId())).c_str());
        auto *const all = static_cast<toast::Place *>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(toast::Place) * toast::kPlaces));
        int used = 0;
        for (int i = 0; i < toast::kPlaces; ++i) used += all[i].until > LONG64(GetTickCount64());
        assert(map && all && used == int(toast::kMost));
        toast::Place &other = all[9];
        other.since = LONG64(toast::g_cards.back().at) - 500, other.height = 104, other.until = LONG64(GetTickCount64()) + 60000;
        assert(std::fabs(y_of("Nothing saved") - old - 104) < 1 && std::fabs(y_of("People calm down") - young - 104) < 1);
        other.since = LONG64(GetTickCount64()) + 500;  // and a younger one moves nothing
        assert(std::fabs(y_of("Nothing saved") - old) < 1);
        other.until = 0;
        toast::leave_place(toast::g_cards.back()), toast::g_cards.pop_back(), toast::draw(nullptr);
        used = 0;
        for (int i = 0; i < toast::kPlaces; ++i) used += all[i].until > LONG64(GetTickCount64());
        assert(used == int(toast::kMost) - 1 && std::fabs(y_of("No track") - old) < 1);  // they move up
    }
    toast::show("One more"), toast::g_cards.back().at -= toast::kShowMs + 1, toast::draw(nullptr);  // and one goes by itself
    assert(toast::g_cards.size() == toast::kMost - 1);
    // the badge: one at a time, beside the cards, gone after 2 s
    toast::show("People: calm\nNobody minds the drone", toast::BadgeTeal);
    toast::show("People: race reactions\nAs in the game's drone races", toast::BadgePink);
    assert(toast::g_cards.size() == toast::kMost - 1 && toast::g_badge.kind == toast::BadgePink);
    for (int i = 0; i < 4; ++i) g_text.clear(), toast::draw(nullptr);
    assert(shows("PEOPLE: RACE REACTIONS") && shows("As in the game's drone races") && !shows("PEOPLE: CALM"));
    if (g_out) {
        std::fprintf(g_out, "page %s %f %f\n", "badge", ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y);
        toast::g_badge.at -= 500;  // all there, no longer on its way in
        g_dump = true, g_text.clear(), toast::draw(nullptr), flush(g_dump ? g_out : nullptr), g_dump = false;
    }
    toast::g_badge.at -= toast::kBadgeMs + 1, g_text.clear(), toast::draw(nullptr);
    assert(!shows("PEOPLE: ") && toast::g_badge.text.empty());
    toast::g_drawn = 0, toast::show("Headlights: bright\nFlood beam", toast::BadgeCyan);
    assert(g_notified == "Headlights: bright: Flood beam" && toast::g_badge.text.empty());
    // the O4 view: what it says is what the drone's data says
    {
        alignas(ImDrawList) static char list[sizeof(ImDrawList)];
        fpv_frame f{};
        f.rotation[3] = 1, f.flags = FPV_DRONE_ARMED, f.position[2] = 20, f.camera.forward[1] = 1, f.speed_kmh = 60;
        f.battery.voltage = 23.6f, f.battery.cell_voltage = 3.93f, f.video.signal_strength = 1;
        o4osd::Extra e;
        e.have_home = true, e.armed_seconds = 65, e.flight_seconds = 400;
        const auto fly = [&](float seconds, const char *title = nullptr) {
            for (float s = 0; s < seconds; s += 0.1f) {
                f.sim_time += 0.1, g_text.clear();
                o4osd::draw(reinterpret_cast<ImDrawList *>(list), nullptr, {0, 0, 1920, 1080}, f, e);
            }
            if (!g_out || !title) return;
            std::fprintf(g_out, "page %s %f %f\n", title, 1920.0, 1080.0), g_dump = true;
            o4osd::draw(reinterpret_cast<ImDrawList *>(list), nullptr, {0, 0, 1920, 1080}, f, e), flush(g_dump ? g_out : nullptr), g_dump = false;
        };
        fly(3, "o4, all good");
        assert(shows("01:05") && shows("50\n") && shows("23.6V") && shows("H  21m") && shows("D  0m") && !shows("signal") && !shows("battery"));
        f.position[2] = -1.2f, fly(1);
        assert(shows("H  0m") && !shows("-0m"));
        f.battery.cell_voltage = 3.2f, fly(1);  // a punch: the voltage sags for a moment
        assert(!shows("attery"));
        f.battery.cell_voltage = 3.9f, fly(0.5f), f.battery.cell_voltage = 3.3f, fly(2.5f, "o4, battery");
        assert(shows("Battery level critically low"));
        f.battery.cell_voltage = 3.9f, e.rc_quality = 0.4f, fly(1, "o4, weak radio");
        assert(shows("Weak signal") && shows("50\n"));  // the radio is weak, the video is not
        e.rc_quality = 1, f.video.signal_strength = 0.02f, f.video.noise = 0.9f, fly(1, "o4, no video");
        assert(shows("Video signal lost") && shows("0\nMbps"));
        e.racing = true, fly(1);
        assert(!shows("\xC2\xB0"));  // no camera ladder under the race clock and the trick wheel
    }
    if (g_out) std::fclose(g_out);
    menu::forget();
    assert(!g_handler);
    std::puts("mainmenu_check ok");
}
