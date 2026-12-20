#include "nav.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <set>

#include "drone.h"
#include "hud.h"
#include "lens.h"
#include "log.h"
#include "online.h"
#include "project.h"
#include "race.h"
#include "shv.h"
#include "ui.h"
#include "world.h"

namespace nav {
namespace {

namespace fs = std::filesystem;

constexpr ImU32 kHome = IM_COL32(56, 217, 245, 255);
constexpr float kSide = 68, kDegrees = 57.2957795f;  // the strip shows 68 degrees to each side

float turn(float degrees) { return std::remainder(degrees, 360.0f); }

void compass(ImDrawList *dl, render::api_runtime *runtime, const render::Rect &r, float k, const fpv_frame &f, const float *home) {
    const float heading = project::heading(f.camera.forward, f.camera.up);
    const float w = 420 * k, h = 30 * k, cx = (r.x0 + r.x1) * 0.5f, x = cx - w * 0.5f, y = r.y0 + 16 * k, step = (w - 28 * k) / 140;
    const ImU32 white = IM_COL32(255, 255, 255, 235);
    // `top` is where the original's line starts, ui::text's is lower
    auto text = [&](float at, float top, float px, ImU32 col, const char *s) {
        ui::text(dl, runtime, ui::ExtraBold, at, top + 1.6f * k + 0.285f * px, px, 0.5f, col, s, 1);
    };
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(18, 14, 24, 184), 3 * k, 0);
    dl->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(255, 255, 255, 46), 3 * k, 0, std::max(1.3f * k, 1.0f));
    dl->AddTriangleFilled(ImVec2(cx - 4 * k, y), ImVec2(cx + 4 * k, y), ImVec2(cx, y + 5 * k), white);
    static const char *const kNames[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    for (int a = 0; a < 360; a += 15) {
        const float off = turn(float(a) - heading), at = cx + off * step;
        if (std::fabs(off) > kSide) continue;
        if (a % 45 == 0) text(at, y + 5 * k, 13 * k, a ? white : kHome, kNames[a / 45]);
        else dl->AddRectFilled(ImVec2(at - 0.8f * k, y + h - 8 * k), ImVec2(at + 0.8f * k, y + h - 2 * k), IM_COL32(255, 255, 255, 97), 0, 0);
    }
    if (!home) return;
    const float dx = home[0] - f.position[0], dy = home[1] - f.position[1], away = std::hypot(dx, dy);
    const float off = away > 0.2f ? turn(std::atan2(dx, dy) * kDegrees - heading) : 0, at = cx + std::clamp(off, -kSide, kSide) * step;
    dl->AddTriangleFilled(ImVec2(at, y + h - 10 * k), ImVec2(at + 5.5f * k, y + h), ImVec2(at - 5.5f * k, y + h), kHome);
    char s[32];
    std::snprintf(s, sizeof s, "%s%.0fm", off < -kSide ? "< HOME " : off > kSide ? "HOME > " : "HOME ", away);  // not "H": that is the height in the O4 view
    text(std::clamp(at, x + 58 * k, x + w - 58 * k), y + h + 3 * k, 13 * k, kHome, s);
}

// A diamond over the pilot's head. The lens effect ran already, so its place is bent as in osd.cpp's draw_gates.
void marker(ImDrawList *dl, render::api_runtime *runtime, const render::Rect &picture, float k, const float *home) {
    project::View v;
    if (!drone::camera_view(&v)) return;
    const bool bent = lens::showing();
    const render::Rect r = bent ? picture : render::picture_rect_of_window();
    v.x0 = r.x0, v.y0 = r.y0, v.w = r.w(), v.h = r.h();
    if (bent) {
        const drone::LensState lens = drone::lens_state();
        v.k1 = lens.k1, v.k2 = lens.k2;
    }
    const float head[3] = {home[0], home[1], home[2] + 1.45f};
    const float away = std::hypot(head[0] - v.pos[0], head[1] - v.pos[1], head[2] - v.pos[2]);
    float x, y;
    if (away < 2.5f || !project::to_screen(v, head, x, y)) return;
    const float mx = picture.w() * 0.04f, my = picture.h() * 0.04f;
    if (x < picture.x0 + mx || x > picture.x1 - mx || y < picture.y0 + my || y > picture.y1 - my) return;
    const float size = 9 * k;
    const ImVec2 p[4] = {{x, y - size}, {x + size, y}, {x, y + size}, {x - size, y}};
    dl->AddPolyline(p, 4, IM_COL32(0, 0, 0, 178), ImDrawFlags_Closed, std::max(4.5f * k, 2.8f));
    dl->AddPolyline(p, 4, kHome, ImDrawFlags_Closed, std::max(2 * k, 1.4f));
    dl->AddCircleFilled(ImVec2(x, y), std::max(2.4f * k, 1.5f), kHome, 12);
    char s[32];
    std::snprintf(s, sizeof s, "PILOT %.0fm", away);
    ui::text(dl, runtime, ui::ExtraBold, x, y - size - 15 * k, 13 * k, 0.5f, kHome, s, 1);
}

std::mutex g_mutex;  // guards these six
std::vector<Spot> g_spots;
bool g_read = false;
std::vector<Spot> g_players;  // the spots from players, each place once
bool g_players_read = false;
bool g_wanted = false;  // go_to was called, g_goal is where
Spot g_goal;

// Script fiber: the player is held at the spot until its ground is there.
bool g_wait = false;
int g_wait_until = 0;  // the game's timer, which stops in the pause menu
int g_ground = 0;      // probes in a row that hit
Ped g_ped;
Spot g_at;

fs::path file() { return fs::path(fpvlog::mod_dir()) / "fpv-data" / "spots.txt"; }

// False when the file is there but cannot be read: then it must not be written over.
bool read() {
    if (g_read) return true;
    FILE *f = _wfopen(file().c_str(), L"rb");
    if (!f) {
        std::error_code ec;
        return g_read = !fs::exists(file(), ec) && !ec;
    }
    char line[512];
    while (std::fgets(line, sizeof line, f)) {
        Spot s{};
        int n = 0;
        if (std::sscanf(line, "%f %f %f %f %n", &s.x, &s.y, &s.z, &s.heading, &n) < 4 || !n) continue;
        if (!std::isfinite(s.x) || !std::isfinite(s.y) || !std::isfinite(s.z) || !std::isfinite(s.heading)) continue;
        s.name = line + n;
        s.name.erase(s.name.find_last_not_of(" \r\n\t") + 1);
        g_spots.push_back(s);
    }
    std::fclose(f);
    return g_read = true;
}

// Into a new file first, so that a full disk does not cost the old text.
bool write_text(const fs::path &to, const std::string &text) {
    std::error_code ec;
    const fs::path fresh = fs::path(to).replace_extension(".new");
    fs::create_directories(to.parent_path(), ec);
    FILE *f = _wfopen(fresh.c_str(), L"wb");
    bool ok = f != nullptr;
    if (f) {
        ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
        ok = std::fclose(f) == 0 && ok;
    }
    if (ok) fs::rename(fresh, to, ec);
    return ok && !ec;
}

bool read_text(const fs::path &from, std::string &text) {
    FILE *f = _wfopen(from.c_str(), L"rb");
    if (!f) return false;
    char buf[16384];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
    std::fclose(f);
    return true;
}

bool save(const std::vector<Spot> &spots) {
    std::string text;
    char buf[96];
    for (const Spot &s : spots) {
        std::snprintf(buf, sizeof buf, "%.2f %.2f %.2f %.1f ", s.x, s.y, s.z, s.heading);
        text += buf + s.name + "\n";
    }
    if (!write_text(file(), text)) {
        fpvlog::write("nav: fpv-data\\spots.txt could not be saved");
        return false;
    }
    g_spots = spots;
    return true;
}

// One line, not too long for the menu.
std::string clean(std::string name) {
    for (char &c : name)
        if (static_cast<unsigned char>(c) < 32) c = ' ';
    if (name.size() > 60) {
        size_t end = 60;
        while (end && (name[end] & 0xc0) == 0x80) --end;  // not through a UTF-8 letter
        name.resize(end);
    }
    name.erase(0, name.find_first_not_of(' '));
    name.erase(name.find_last_not_of(' ') + 1);
    return name.empty() ? "Spot" : name;
}

void hold(bool on) {
    ENTITY::FREEZE_ENTITY_POSITION(g_ped, on);
    ENTITY::SET_ENTITY_INVINCIBLE(g_ped, on);
    world::ignore_entity(on ? g_ped : Entity{});
}

// ---- Sharing (spot_code.h), as race.cpp shares tracks

// The repository with the form, and the version that the form says: race.cpp's.
constexpr char kRepo[] = "https://github.com/bwcon/vice-city-fpv", kVersion[] = VICECITYFPV_NUMBER;

// The spots from players: one text of share lines, the newest spot last. It
// comes with the mod (tools/spots/spots.py writes it), and the web page has a
// newer one, kept in fpv-data.
fs::path shipped_list() { return fs::path(fpvlog::mod_dir()) / "spots" / "spots.txt"; }
fs::path online_list() { return fs::path(fpvlog::mod_dir()) / "fpv-data" / "spots-from-players.txt"; }
// Which spots went into a form: one id a line.
fs::path sent_list() { return fs::path(fpvlog::mod_dir()) / "fpv-data" / "spots-sent.txt"; }

// Under g_mutex.
const std::vector<Spot> &players() {
    if (g_players_read) return g_players;
    g_players_read = true;
    g_players.clear();
    std::set<std::string> have;
    auto add = [&](const fs::path &from) {
        std::string text;
        std::vector<Spot> list;
        if (!read_text(from, text)) return list;
        for (Spot &s : spot_code::parse_all(text))
            if (!s.name.empty() && have.insert(spot_code::spot_id(s)).second) list.push_back(std::move(s));
        return list;
    };
    const std::vector<Spot> newer = add(online_list());
    g_players = add(shipped_list());
    g_players.insert(g_players.end(), newer.begin(), newer.end());
    return g_players;
}

const bool g_hooked = (online::take_spots = &take_spot_list, true);

bool has(const std::string &text, const std::string &part) {
    return std::search(text.begin(), text.end(), part.begin(), part.end(),
                       [](char a, char b) { return std::tolower(uint8_t(a)) == std::tolower(uint8_t(b)); }) != text.end();
}

bool to_clipboard(std::string text) {
    for (size_t i = 0; (i = text.find('\n', i)) != std::string::npos; i += 2) text.insert(i, "\r");
    if (!OpenClipboard(nullptr)) return false;
    EmptyClipboard();
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);
    bool ok = false;
    if (mem) {
        std::memcpy(GlobalLock(mem), text.c_str(), text.size() + 1);
        GlobalUnlock(mem);
        ok = SetClipboardData(CF_TEXT, mem) != nullptr;
        if (!ok) GlobalFree(mem);
    }
    CloseClipboard();
    return ok;
}

bool from_clipboard(std::string &text) {
    if (!OpenClipboard(nullptr)) return false;
    if (HANDLE h = GetClipboardData(CF_TEXT)) {
        if (const char *p = static_cast<const char *>(GlobalLock(h))) text.assign(p, strnlen(p, 1 << 20));
        GlobalUnlock(h);
    }
    CloseClipboard();
    return true;
}

}  // namespace

void draw(ImDrawList *dl, render::api_runtime *runtime, const render::Rect &r, const fpv_frame &frame, const float *home) {
    if (r.w() <= 10 || r.h() <= 10) return;
    const float k = std::min(r.h() / 1080, r.w() / 1920);
    if (hud::on(hud::Compass)) compass(dl, runtime, r, k, frame, home);
    if (home && hud::on(hud::Pilot)) marker(dl, runtime, r, k, home);
}

std::vector<Spot> spots() {
    std::lock_guard<std::mutex> lock(g_mutex);
    read();
    return g_spots;
}

bool add_spot(const float at[4], const std::string &name) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!read()) return false;
    std::vector<Spot> now = g_spots;
    now.push_back({at[0], at[1], at[2], at[3], clean(name), "", ""});
    return save(now);
}

bool rename_spot(size_t i, const std::string &name) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!read() || i >= g_spots.size()) return false;
    std::vector<Spot> now = g_spots;
    now[i].name = clean(name);
    return save(now);
}

bool delete_spot(size_t i) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!read() || i >= g_spots.size()) return false;
    std::vector<Spot> now = g_spots;
    now.erase(now.begin() + std::ptrdiff_t(i));
    return save(now);
}

void go_to(size_t i) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (read() && i < g_spots.size()) g_goal = g_spots[i], g_wanted = true;
}

void go_to(const Spot &s) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_goal = s, g_wanted = true;
}

bool copy_spot(size_t i) {
    Spot s;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!read() || i >= g_spots.size()) return false;
        s = g_spots[i];
    }
    s.author = race::author();
    return to_clipboard(spot_code::share_line(s));
}

std::string paste_spots() {
    std::string text;
    if (!from_clipboard(text)) return "The clipboard is busy. Try again.";
    std::vector<Spot> all = spot_code::parse_all(text);
    if (all.empty()) return "There is no spot on the clipboard.";
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!read()) return "Your spots cannot be read.";
    std::vector<Spot> now = g_spots;
    std::set<std::string> have;
    for (const Spot &s : now) have.insert(spot_code::spot_id(s));
    int added = 0;
    for (const Spot &s : all) {
        if (!have.insert(spot_code::spot_id(s)).second) continue;
        now.push_back({s.x, s.y, s.z, s.heading, clean(s.name.empty() ? "Shared spot" : s.name), "", ""});
        ++added;
    }
    if (!added) return "You already have " + std::string(all.size() > 1 ? "these spots." : "this spot.");
    if (!save(now)) return "The spot could not be saved.";
    fpvlog::write("nav: %d spots pasted", added);
    return added > 1 ? std::to_string(added) + " spots added" : "Spot added: " + now.back().name;
}

std::string submit_spots(const std::vector<size_t> &which) {
    const std::string author = race::author();
    std::vector<std::string> fresh, again, fresh_ids, again_ids;
    std::set<std::string> sent;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!read()) return "Your spots cannot be read.";
        std::string text;
        read_text(sent_list(), text);
        for (size_t at = 0; at < text.size();) {
            const size_t end = std::min(text.find_first_of("\r\n", at), text.size());
            if (end > at) sent.insert(text.substr(at, end - at));
            at = end + 1;
        }
        for (size_t i : which) {
            if (i >= g_spots.size()) continue;
            Spot s = g_spots[i];
            s.author = author;
            const std::string id = spot_code::spot_id(s);
            (sent.count(id) ? again : fresh).push_back(spot_code::share_line(s));
            (sent.count(id) ? again_ids : fresh_ids).push_back(id);
        }
    }
    // spots sent before go again only when no other one is left
    const std::vector<std::string> &lines = fresh.empty() ? again : fresh, &ids = fresh.empty() ? again_ids : fresh_ids;
    if (lines.empty()) return "No spot to send.";
    size_t used = 0;
    const std::string url = spot_code::submit_url(kRepo, kVersion, lines, used);
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        sent.insert(ids.begin(), ids.begin() + std::ptrdiff_t(used));
        std::string text;
        for (const std::string &id : sent) text += id + "\n";
        write_text(sent_list(), text);
    }
    race::open_url(url);
    fpvlog::write("nav: form opened with %d of %d spots", int(used), int(lines.size()));
    std::string say = "Your browser has a form with " + std::to_string(used) + (used == 1 ? " spot" : " spots") + ". Read it and press Create.";
    if (used < lines.size()) say += " Then send again for the other " + std::to_string(lines.size() - used) + ".";
    return say;
}

std::vector<Spot> player_spots(const std::string &search) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<Spot> out;
    for (const Spot &s : players())
        if (search.empty() || has(s.name, search) || has(race::area_of(s.x, s.y), search)) out.push_back(s);
    return out;
}

int take_spot_list(const std::string &text) {
    if (text.rfind(spot_code::kListMark, 0) != 0) return -1;  // some other page
    std::lock_guard<std::mutex> lock(g_mutex);
    const int before = int(players().size());
    if (!write_text(online_list(), text)) return -1;
    g_players_read = false;
    return std::max(0, int(players().size()) - before);
}

bool going() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_wait || g_wanted;
}

// Script fiber, core unload: no later tick lets the player go.
void let_go() {
    if (g_wait && !drone::active()) hold(false);
    g_wait = false;
}

void tick() {
    bool go = false;
    if (drone::active()) {  // it holds the player itself now, and lets them go after the flight
        g_wait = false;
        std::lock_guard<std::mutex> lock(g_mutex);
        g_wanted = false;  // no jump out of nowhere when it lands later
        return;
    }
    if (drone::leaving()) return;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::swap(go, g_wanted);
        if (go) g_at = g_goal;
    }
    const shv::Vec3 at = shv::vec(g_at.x, g_at.y, g_at.z);
    if (go) {
        let_go();
        g_ped = PLAYER::PLAYER_PED_ID();
        if (ENTITY::IS_ENTITY_DEAD(g_ped) || PED::IS_PED_IN_ANY_VEHICLE(g_ped, false, false, true)) {
            fpvlog::write("nav: the player is not on foot, not moved");
            return;
        }
        STREAMING::REQUEST_COLLISION_AT_COORD(at);
        hold(true);
        ENTITY::SET_ENTITY_COORDS(g_ped, at, false, false, false, false, 0.0f);
        ENTITY::SET_ENTITY_HEADING(g_ped, g_at.heading / kDegrees);
        g_wait = true, g_wait_until = MISC::GET_GAME_TIMER() + 10000, g_ground = 0;
        return;
    }
    if (!g_wait) return;
    STREAMING::REQUEST_COLLISION_AT_COORD(at);
    const float from[3] = {g_at.x, g_at.y, g_at.z + 0.5f}, down[3] = {0, 0, -1};
    fpv_raycast_hit hit{};
    // one hit is not enough: in the first frames the world around can still be swapped
    g_ground = world::raycast(nullptr, from, down, 4.0f, &hit) ? g_ground + 1 : 0;
    const bool ground = g_ground >= 10;
    if (!ground && MISC::GET_GAME_TIMER() - g_wait_until < 0) return;
    g_wait = false;
    hold(false);
    fpvlog::write("nav: the player is at %s, %.1f %.1f %.1f (ground %s)", g_at.name.c_str(), g_at.x, g_at.y, g_at.z, ground ? "loaded" : "not seen");
}

}  // namespace nav
