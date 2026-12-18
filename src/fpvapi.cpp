#include "fpvapi.h"

#include <cstdio>

#include <windows.h>

#include <atomic>
#include <filesystem>
#include <string>

#include "log.h"

namespace fpvapi {

Api fpv;

namespace {

std::atomic<bool> g_loaded{false};  // the ReShade tab reads it on the render thread
bool g_failed = false;
std::string g_font;  // the font last kept in the ini; "-" for libfpv's built-in ones

std::string ini_path() { return fpvlog::mod_dir() + "\\ViceCityFPV.ini"; }

// mods\ViceCityFPV\fonts\<name> into <data_dir>\fonts\<name>, where libfpv
// looks for font folders: a newer mod's font replaces the copy there.
void install_fonts(const std::string &data_dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path src = fs::u8path(fpvlog::mod_dir()) / "fonts";
    if (!fs::is_directory(src, ec)) return;
    fs::copy(src, fs::u8path(data_dir) / "fonts",
             fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec) fpvlog::write("fonts not installed: %s", ec.message().c_str());
}

// mods\ViceCityFPV\drones\quad: the drones of this mod, next to libfpv's own. Before fpv_global_init, which reads them.
// A file that is there stays: the player may have changed it.
void install_drones(const std::string &data_dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path src = fs::u8path(fpvlog::mod_dir()) / "drones" / "quad", to = fs::u8path(data_dir) / "presets" / "quad";
    if (!fs::is_directory(src, ec)) return;
    fs::create_directories(to, ec);
    int there = 0;
    for (const fs::directory_entry &file : fs::directory_iterator(src, ec)) {  // fs::copy of a folder with skip_existing alone copies nothing
        std::error_code failed;
        fs::copy_file(file.path(), to / file.path().filename(), fs::copy_options::skip_existing, failed);
        if (failed) fpvlog::write("drone %s not installed: %s", file.path().filename().u8string().c_str(), failed.message().c_str());
        else ++there;
    }
    fpvlog::write("this mod's drones: %d files in %s", there, to.u8string().c_str());
}

// [View] OsdFont, this game's own: VICE_CITY_NEON until the player picks another.
void select_font() {
    if (!fpv.fpv_osd_set_font) return;
    char buf[128];
    GetPrivateProfileStringA("View", "OsdFont", "VICE_CITY_NEON", buf, sizeof buf, ini_path().c_str());
    g_font = buf;
    fpv_result r = fpv.fpv_osd_set_font(g_font == "-" ? "" : g_font.c_str());
    fpvlog::write("OSD font %s: %s", g_font.c_str(), r == FPV_OK ? "selected" : fpv.fpv_last_error());
}

std::string game_dir() {
    return fpvlog::mod_dir();
}

void on_fpv_log(void *, fpv_log_level level, const char *message) {
    static const char *names[] = {"debug", "info", "warn", "error"};
    fpvlog::write("libfpv %s: %s", names[level & 3], message);
}

}  // namespace

bool loaded() { return g_loaded; }

void remember_font() {
    if (!g_loaded || !fpv.fpv_osd_get_font) return;
    std::string now = fpv.fpv_osd_get_font();
    if (now.empty()) now = "-";
    if (now == g_font) return;
    g_font = now;
    WritePrivateProfileStringA("View", "OsdFont", now.c_str(), ini_path().c_str());
}

fpv_osd_style osd_style() { return fpv.fpv_osd_get_style ? fpv.fpv_osd_get_style() : FPV_OSD_STYLE_ANALOG; }

void toggle_osd_style() {
    if (!fpv.fpv_osd_set_style) return;
    fpv_osd_style next = osd_style() == FPV_OSD_STYLE_HD ? FPV_OSD_STYLE_ANALOG : FPV_OSD_STYLE_HD;
    fpv.fpv_osd_set_style(next);
    fpvlog::write("OSD style: %s", next == FPV_OSD_STYLE_HD ? "HD" : "analog");
}

bool load() {
    if (g_loaded) return true;
    if (g_failed) return false;
    g_failed = true;  // until proven otherwise; don't retry every key press

    std::string dll = game_dir() + "\\libfpv.dll";
    HMODULE lib = LoadLibraryA(dll.c_str());
    if (!lib) {
        fpvlog::write("cannot load %s (error %lu)", dll.c_str(), GetLastError());
        return false;
    }
    bool ok = true;
#define FPV_FN(name)                                                                                     \
    fpv.name = reinterpret_cast<decltype(fpv.name)>(reinterpret_cast<void *>(GetProcAddress(lib, #name))); \
    if (!fpv.name) {                                                                                     \
        fpvlog::write("libfpv.dll has no %s", #name);                                                    \
        ok = false;                                                                                      \
    }
    FPV_FUNCTIONS(FPV_FN)
#undef FPV_FN
    if (!ok) return false;
#define FPV_FN(name) \
    fpv.name = reinterpret_cast<decltype(fpv.name)>(reinterpret_cast<void *>(GetProcAddress(lib, #name)));
    FPV_FORK_FUNCTIONS(FPV_FN)
#undef FPV_FN

    // The per-user folder every libfpv game shares, so the radio setup and
    // the Betaflight tune follow the pilot. Upstream builds lack it: keep the
    // settings next to the game then.
    std::string data_dir = game_dir() + "\\fpv-data";
    char shared[1024];
    if (fpv.fpv_shared_data_dir && fpv.fpv_shared_data_dir(shared, sizeof shared) == FPV_OK) data_dir = shared;
    fpv_global_config cfg;
    fpv.fpv_global_config_defaults(&cfg);
    cfg.data_dir = data_dir.c_str();
    // Vice City: metres, X east, Y north, Z up.
    cfg.coords = {FPV_AXIS_POS_X, FPV_AXIS_POS_Z, FPV_AXIS_POS_Y, 1.0f};
    // Prefer the loader's callback: libfpv keeps it across core reloads.
    if (auto loader_log = reinterpret_cast<fpv_log_fn>(reinterpret_cast<void *>(
            GetProcAddress(GetModuleHandleA("ViceCityFPV.asi"), "vicecity_fpv_libfpv_log"))))
        cfg.log = loader_log;
    else
        cfg.log = &on_fpv_log;
    cfg.log_level = FPV_LOG_INFO;
    // The pilot's own Betaflight setup (modes, rates, OSD, LEDs...) for every
    // quad libfpv sets up from now on: mods\ViceCityFPV\defaults.diff.txt,
    // optional. Quads already set up keep theirs.
    {
        std::string text;
        if (FILE *f = std::fopen((fpvlog::mod_dir() + "\\defaults.diff.txt").c_str(), "rb")) {
            char buf[4096];
            for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
            std::fclose(f);
        }
        if (!text.empty() && fpv.fpv_set_default_betaflight_diff) {
            fpv.fpv_set_default_betaflight_diff(text.c_str());
            fpvlog::write("default Betaflight setup for new quads: defaults.diff.txt (%u bytes)", unsigned(text.size()));
        }
    }
    install_drones(data_dir);
    fpv_result r = fpv.fpv_global_init(&cfg);
    if (r != FPV_OK && r != FPV_ERROR_ALREADY_INITIALIZED) {
        fpvlog::write("fpv_global_init: %s (%s)", fpv.fpv_result_string(r), fpv.fpv_last_error());
        return false;
    }
    // Vice City pink arm LEDs for drones with none set up yet (13: Betaflight's deep pink)
    if (fpv.fpv_led_set_default_color) fpv.fpv_led_set_default_color(13);
    install_fonts(data_dir);
    select_font();
    g_failed = false;
    g_loaded = true;
    fpvlog::write("libfpv %s initialised, data in %s", fpv.fpv_version_string(), data_dir.c_str());
    return true;
}

}  // namespace fpvapi
