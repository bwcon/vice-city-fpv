// The trick trainer with the game stubbed out: files in a folder of its own, lessons that start, end and stay done, and the
// panel's letters. With a file name it writes what it draws, for a look at it. It takes trainer.cpp in.
#undef NDEBUG
#include <cassert>

#include "../src/trainer.cpp"
#include "../src/ui_font.h"
#include "flight.h"

static std::string g_dir, g_log, g_text, g_toast;
static bool g_recording = false, g_loaded = false;
static FILE *g_out;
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
namespace fpvlog {
std::string mod_dir() { return g_dir; }
void write(const char *fmt, ...) {
    char line[2000];
    va_list args;
    va_start(args, fmt), std::vsnprintf(line, sizeof line, fmt, args), va_end(args);
    g_log += std::string(line) + "\n";
}
}  // namespace fpvlog
namespace render {
ImVec2 msvc_vec2(ImVec2 (*)()) { return {}; }
}  // namespace render
namespace race {
bool recording() { return g_recording; }
bool close_track() { return !g_recording && (g_loaded = false, true); }
TrackInfo track() {
    TrackInfo t;
    t.loaded = g_loaded;
    return t;
}
}  // namespace race
extern "C" void showNotification(const char *s) { g_toast = s; }
namespace tricks {
Pose pose_of(const fpv_frame &f) {
    Pose p{};
    p.armed = f.flags & FPV_DRONE_ARMED, p.altitude = f.altitude;
    std::copy(f.rotation, f.rotation + 4, p.rotation), std::copy(f.angular_velocity, f.angular_velocity + 3, p.spin);
    std::copy(f.velocity, f.velocity + 3, p.velocity), std::copy(f.position, f.position + 3, p.position);
    return p;
}
float tag(ImDrawList *, render::api_runtime *, int trick, int, float x, float y, float h, float alpha) {
    if (alpha > 0) g_text += std::string("[") + name(trick) + "]\n";
    if (g_out && alpha > 0) std::fprintf(g_out, "tag %f %f %f %s\n", x, y, h, name(trick));
    return h * 2;
}
}  // namespace tricks
static float g_right = 0;
namespace ui {
float width(Font font, float size, const char *text) {
    float w = 0;
    for (; *text; ++text) w += ui_font::kGlyphs[font][*text >= 32 && *text < 127 ? *text - 32 : '?' - 32].advance;
    return w * size / ui_font::kEm;
}
void text(ImDrawList *, render::api_runtime *, Font font, float x, float y, float size, float align, ImU32 colour, const char *text, float) {
    const float x0 = x - width(font, size, text) * align, x1 = x0 + width(font, size, text);
    assert(x0 >= 0 && x1 <= g_right);
    g_text += std::string(text) + "\n";
    flush(g_out);
    if (g_out) std::fprintf(g_out, "text %d %f %f %f %f %08X %s\n", int(font), x, y, size, align, unsigned(colour), text);
}
}  // namespace ui

static fpv_frame g_f;
static tricks::Pose g_p{};
static void fly(float seconds, float pitch, float roll, float yaw, bool here = true) {
    for (float s = 0; s < seconds - kTick / 2; s += kTick) {
        turn(g_p, pitch, roll, yaw);
        std::copy(g_p.rotation, g_p.rotation + 4, g_f.rotation), std::copy(g_p.spin, g_p.spin + 3, g_f.angular_velocity);
        std::copy(g_p.velocity, g_p.velocity + 3, g_f.velocity), std::copy(g_p.position, g_p.position + 3, g_f.position);
        trainer::tick(g_f, kTick, here);
    }
}
static void see(const char *title, float w = 1920, float h = 1080) {
    static imgui_function_table t;
    t.ImDrawList_AddRectFilled = [](ImDrawList *, const ImVec2 &a, const ImVec2 &b, ImU32 c, float r, ImDrawFlags) { if (flush(g_out), g_out) std::fprintf(g_out, "rect %f %f %f %f %08X %f\n", a.x, a.y, b.x, b.y, unsigned(c), r); };
    t.ImDrawList_AddRect = [](ImDrawList *, const ImVec2 &, const ImVec2 &, ImU32, float, ImDrawFlags, float) {};
    t.ImDrawList_AddCircleFilled = [](ImDrawList *, const ImVec2 &a, float r, ImU32 c, int) { if (g_out) std::fprintf(g_out, "dot %f %f %f %08X\n", a.x, a.y, r, unsigned(c)); };
    t.ImDrawList_AddCircle = [](ImDrawList *, const ImVec2 &a, float r, ImU32 c, int, float) { if (g_out) std::fprintf(g_out, "ring %f %f %f %08X\n", a.x, a.y, r, unsigned(c)); };
    t.ImDrawList_AddLine = [](ImDrawList *, const ImVec2 &a, const ImVec2 &b, ImU32 c, float k) { if (g_out) std::fprintf(g_out, "line %f %f %f %f %08X %f\n", a.x, a.y, b.x, b.y, unsigned(c), k); };
    t.ImDrawList_AddConvexPolyFilled = [](ImDrawList *, const ImVec2 *p, int n, ImU32 c) {
        flush(g_out);
        if (!g_out) return;
        std::fprintf(g_out, "poly %08X", unsigned(c));
        for (int i = 0; i < n; ++i) std::fprintf(g_out, " %f %f", p[i].x, p[i].y);
        std::fprintf(g_out, "\n");
    };
    t.ImDrawList_PrimReserve = [](ImDrawList *l, int n, int m) { flush(g_out), reserve(l, n, m); };
    imgui_function_table_instance() = &t;
    if (g_out) std::fprintf(g_out, "page %s\n", title);
    g_text.clear(), g_right = w;
    trainer::draw(list(), nullptr, {0, 0, w, h}), flush(g_out);
}
static bool shows(const char *s) { return look::upper(g_text).find(look::upper(s)) != std::string::npos; }
static void put(const fs::path &file, const std::string &text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

int main(int argc, char **argv) {
    if (argc > 1) g_out = std::fopen(argv[1], "w");
    const fs::path dir = fs::temp_directory_path() / ("trainer_check_" + std::to_string(GetCurrentProcessId()));
    g_dir = dir.string();
    assert(trainer::lessons().empty());  // no folders at all
    fs::create_directories(dir);
    fs::copy(TRICKS_DIR, dir / "tricks");
    put(dir / "fpv-data" / "tricks" / "mine.txt", "trick My flip\nlevel advanced\npush 360 in 1\n");
    put(dir / "fpv-data" / "tricks" / "broken.txt", "trick Broken\nwiggle 3\n");
    put(dir / "fpv-data" / "tricks" / "same.txt", "trick Roll\nroll 720\n");
    put(dir / "fpv-data" / "tricks" / "big.txt", std::string(9000, '\n') + "trick Big\nroll 360\n");
    put(dir / "fpv-data" / "tricks" / "notes.md", "trick No\nroll 360\n");
    auto all = trainer::lessons(true);
    assert(all.size() == 6 && all[0].lesson.name == "Roll" && all[0].lesson.steps[0].degrees == 360 && all[5].lesson.name == "My flip" && !all[0].done);
    assert(g_log.find("broken.txt is left out: this version does not know \"wiggle\"") != std::string::npos);
    assert(g_log.find("same.txt is left out") != std::string::npos && g_log.find("big.txt is left out") != std::string::npos && g_log.find("notes") == std::string::npos);

    g_f.struct_size = sizeof g_f, g_f.flags = FPV_DRONE_ARMED, g_f.altitude = 40;
    g_p.rotation[3] = 1, g_p.velocity[1] = 8, g_p.position[2] = 40;
    see("nothing");
    assert(g_text.empty() && trainer::current().empty());
    g_recording = true;
    assert(!trainer::start("Roll").empty() && trainer::current().empty());
    g_recording = false, g_loaded = true;
    assert(!trainer::start("No such").empty() && g_loaded);
    assert(trainer::start("Roll").empty() && !g_loaded && trainer::current() == "Roll");
    see("before its first tick");
    assert(g_text.empty());
    fly(1, 0, 0, 0), see("before the first try");
    assert(shows("ROLL\n") && shows("Roll 360") && shows("CLEAN IN A ROW: 0 OF 3") && !shows("START AT"));
    g_f.altitude = 5.7f, fly(0.1f, 0, 0, 0), see("too low");
    assert(shows("START AT 8 M OR") && shows("5 M"));
    g_f.altitude = 40, g_f.flags |= FPV_DRONE_MODE_ANGLE, fly(0.1f, 0, 0, 0), see("angle mode");
    assert(shows("TURN ANGLE MODE OFF"));
    g_f.flags &= ~FPV_DRONE_MODE_ANGLE;
    fly(0.75f, 0, 400, 0), fly(0.15f, 0, 400, 0, false), fly(1.5f, 0, 0, 0);  // it was not here for the end of it
    assert(!trainer::take_ping());
    fly(0.75f, 0, 400, 0), fly(11, 0, 0, 0), see("too little");
    assert(shows("ROLL FURTHER: 60 DEGREES WERE MISSING") && shows("300") && shows("CLEAN IN A ROW: 0 OF 3"));
    fly(0.15f, 0, 400, 0), fly(1.5f, 0, 0, 0);
    for (int i = 1; i <= 3; ++i) {
        fly(0.9f, 0, 400, 0), fly(1.5f, 0, 0, 0);
        assert(trainer::take_ping() && !trainer::take_ping());
        see("clean");
        assert(shows("[Roll]") && shows(("CLEAN: " + std::to_string(i) + " OF 3").c_str()));
    }
    assert(shows("LESSON DONE") && g_toast.find("Lesson done: Roll. The next one is Yaw Spin.") != std::string::npos);
    assert(trainer::lessons()[0].done && trainer::lessons(true)[0].done && !trainer::lessons()[1].done);  // also from the file
    g_toast.clear(), trainer::start("Roll");
    for (int i = 0; i < 3; ++i) fly(0.9f, 0, 400, 0), fly(1.5f, 0, 0, 0);
    assert(g_toast.empty());  // once is enough
    trainer::start("Split-S"), fly(0.4f, 0, 450, 0), fly(0.6f, 200, 0, 0), fly(10, 0, 0, 0), see("split"), see("split, small and narrow", 1280, 1024);
    assert(shows("PULL FURTHER: THE NOSE WAS 60 DOWN"));
    g_p.rotation[0] = g_p.rotation[1] = g_p.rotation[2] = 0, g_p.rotation[3] = 1;
    trainer::start("My flip"), fly(0.9f, -400, 0, 0), fly(1, 0, 0, 0), see("an own one");
    assert(shows("MY FLIP") && trainer::take_ping());
    g_loaded = true, fly(0.1f, 0, 0, 0);  // the pilot opens a track
    assert(trainer::current().empty() && g_loaded);
    g_loaded = false, trainer::start("Roll"), trainer::stop(), fly(0.1f, 0, 0, 0), see("stopped");
    assert(g_text.empty());
    fs::remove_all(dir);
    std::puts("ok");
}
