#include "race.h"
#include "keys.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "drone.h"
#include "log.h"
#include "marker.h"
#include "racesound.h"
#include "autogate.h"
#include "shv.h"
#include "toast.h"
#include "track.h"
#include "world.h"

namespace race {
namespace {

namespace fs = std::filesystem;
constexpr float kRadToDeg = 57.2957795f;
constexpr float kZoneRadius = 14;       // metres: where a challenge's trick counts
constexpr double kGhostStep = 1.0 / 30;  // seconds between ghost samples

// The way through a gate, a unit vector.
std::array<float, 3> way(const Gate &g) {
    const float h = g.heading / kRadToDeg, p = g.pitch / kRadToDeg;
    return {-std::sin(h) * std::cos(p), std::cos(h) * std::cos(p), std::sin(p)};
}

struct Settings {
    int mark_aux = 3;       // [Race] MarkSwitch: AUX number of the gate mark switch
    float radius = 2.0f;    // [Race] GateRadius, metres
    int laps = 3;           // [Race] Laps: laps in a circuit race, 0 endless
    bool ghost = true;      // [Race] Ghost: race your best lap's ghost
    int ghost_alpha = 230;  // [Race] GhostAlpha: 0 (invisible) to 255 (solid)
    int ghost_color[3] = {0, 220, 255};  // [Race] GhostColor: r,g,b of its glow
    int gate_color[3] = {255, 80, 185};  // [Race] GateColor: the rings when the game has no markers for us
    int auto_gates = 0;     // [Race] AutoGates: gates placed on a recorded flight, 0: as many as fit
    float gate_size = 1;    // [Race] MarkerSize: the game's markers against the gate's real size
    bool ghost_glow = true; // [Race] GhostGlow: a coloured halo and light, to see it from afar and at night
    std::string author;     // [Race] Author: your name on the tracks you record
};

// One pose of the ghost: seconds into the lap, position, rotation (x, y, z, w).
struct Sample {
    float t, p[3], q[4];
};

std::mutex g_mutex;  // the HUD and the tab read from the render thread
Track g_track;
std::string g_file;     // the loaded race's file name, empty: none
std::string g_id;       // the loaded track's id (track_id)
bool g_recording = false;
bool g_freestyle = false;       // the recording is a challenge
int g_score = 0;                // note_tricks()
bool g_new_run = false;
std::vector<tricks::Landed> g_landed;  // since the last tick
std::vector<size_t> g_marks;    // where in g_path each gate of the recording is
std::vector<int> g_mark_scores;  // and the score then
int g_undone = 0;                // points of tricks that were taken back
std::atomic<int> g_ask{0};      // ask_recording(): 1 a track, 2 a challenge
int g_final_score = 0;          // of the run that just ended
std::string g_saved;      // the recording saved last, until take_saved() asks
// A race started with K, as the game's own: the pad, 3-2-1, the race.
enum class Phase { None, Wanted, ToPad, Countdown, Race };
Phase g_phase = Phase::None;
Place g_start{};          // the pad, in front of the first gate
double g_go = 0;          // sim time of GO
std::vector<autogate::Point> g_path;  // the flight being recorded, or the last one
std::string g_path_file;                // the track its gates went into
float g_path_metres = 0;
double g_jump_until = 0;  // sim time: the quad was put elsewhere, that is not a flown line
std::vector<Ring> g_rings;  // what the overlay draws
constexpr double kCountdown = 3;
int g_next = 0;         // the gate to fly through next
bool g_running = false; // a race is under way (the start gate was passed)
bool g_finished = false;  // the last race is over; g_total is its time
double g_race_start = 0, g_lap_start = 0, g_last_lap = 0, g_total = 0;
double g_best_lap = 0;    // the track's personal best lap (point to point: run), all time
double g_best_race = 0;   // the personal best race of g_settings.laps laps
double g_new_pb_until = 0;  // sim time until which the HUD says NEW PB
int g_laps = 0;         // laps done in this race; point to point: runs done
double g_sim_time = 0;
float g_prev[3];
bool g_have_prev = false;
bool g_switch_was_on = false;
Settings g_settings;
bool g_settings_read = false;
std::map<std::string, double> g_bests;  // bests.txt: "lap <id>" and "race <id> <laps>" -> seconds
bool g_bests_read = false;
std::vector<Sample> g_rec, g_ghost;  // this lap so far; the best lap's ghost
double g_rec_last = -1;
Entity g_ghost_entity;
uint64_t g_ghost_model = 0;  // a ghost of this model is wanted: tick() makes it, without the lock
std::vector<racesound::Sound> g_sounds;  // to play, without the lock
size_t g_ghost_cursor = 0;

std::string game_dir() {
    return fpvlog::mod_dir();
}

fs::path races_dir() { return fs::path(game_dir()) / "fpv-data" / "races"; }

// The tracks from players: one text of share lines, the newest track last. It
// comes with the mod (tools/tracks/tracks.py writes it), and the web page has a
// newer one, kept in fpv-data. These tracks are only read. They have no files,
// so their "file" is kShipped and the track's id.
constexpr char kShipped[] = "tracks/";
constexpr char kListMark[] = "# Vice City FPV tracks";  // the first line of a list
bool is_shipped(const std::string &file) { return file.rfind(kShipped, 0) == 0; }
fs::path shipped_list() { return fs::path(game_dir()) / "tracks" / "tracks.txt"; }
fs::path online_list() { return races_dir() / "from-players.txt"; }
struct Player {
    Track track;
    std::string id;
};
std::vector<Player> g_players;
bool g_players_read = false;

std::string ini_path() { return game_dir() + "\\ViceCityFPV.ini"; }

// Under g_mutex.
void read_settings() {
    if (g_settings_read) return;
    g_settings_read = true;
    const std::string ini = ini_path();
    char buf[64];
    auto value = [&](const char *key, const char *fallback) {
        GetPrivateProfileStringA("Race", key, "", buf, sizeof buf, ini.c_str());
        if (!buf[0]) {
            WritePrivateProfileStringA("Race", key, fallback, ini.c_str());  // documents the key
            std::snprintf(buf, sizeof buf, "%s", fallback);
        }
        return std::atof(buf);
    };
    g_settings.mark_aux = std::clamp(int(value("MarkSwitch", "3")), 1, FPV_CHANNEL_COUNT - 4);
    g_settings.radius = std::clamp(float(value("GateRadius", "2.0")), 0.5f, 20.0f);
    g_settings.gate_size = std::clamp(float(value("MarkerSize", "1")), 0.1f, 10.0f);
    g_settings.laps = std::clamp(int(value("Laps", "3")), 0, 99);
    g_settings.auto_gates = std::clamp(int(value("AutoGates", "0")), 0, 99);
    g_settings.ghost = value("Ghost", "1") != 0;
    g_settings.ghost_alpha = std::clamp(int(value("GhostAlpha", "230")), 0, 255);
    g_settings.ghost_glow = value("GhostGlow", "1") != 0;
    auto colour = [&](const char *key, int (&out)[3]) {
        GetPrivateProfileStringA("Race", key, "", buf, sizeof buf, ini.c_str());
        int c[3];
        if (std::sscanf(buf, "%d,%d,%d", &c[0], &c[1], &c[2]) == 3) {
            for (int i = 0; i < 3; ++i) out[i] = std::clamp(c[i], 0, 255);
        } else {
            std::snprintf(buf, sizeof buf, "%d,%d,%d", out[0], out[1], out[2]);
            WritePrivateProfileStringA("Race", key, buf, ini.c_str());
        }
    };
    colour("GhostColor", g_settings.ghost_color);
    colour("GateColor", g_settings.gate_color);
    GetPrivateProfileStringA("Race", "Author", "", buf, sizeof buf, ini.c_str());
    g_settings.author = buf;
}

// Edge-detected key press; the first reading of each key is only a baseline.
bool key_pressed(int vk) {
    static bool was_down[256], seen[256];
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    bool down = pid == GetCurrentProcessId() && (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool pressed = seen[vk] && down && !was_down[vk];
    was_down[vk] = down;
    seen[vk] = true;
    return keys::merge_press(vk, pressed);  // ViceHook's events too: the game often hides keys from the first source
}

void reset_lap() {
    g_next = 0;
    g_running = false;
    g_lap_start = 0;
    g_have_prev = false;
    g_rec.clear();
}

bool write_file(const fs::path &file, const std::string &text) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    FILE *f = _wfopen(file.c_str(), L"wb");
    if (!f) return false;
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    std::fclose(f);
    return ok;
}

bool read_file(const fs::path &file, std::string &text) {
    FILE *f = _wfopen(file.c_str(), L"rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    text.clear();
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    std::fclose(f);
    return true;
}

// Personal bests: fpv-data\races\bests.txt, "lap <id> <seconds>" (a point to
// point race's run counts as its lap) and "race <id> <laps> <seconds>".
void read_bests() {
    if (g_bests_read) return;
    g_bests_read = true;
    std::string text;
    if (!read_file(races_dir() / "bests.txt", text)) return;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        char id[32];
        int laps;
        double s;
        if (std::sscanf(line.c_str(), "lap %31s %lf", id, &s) == 2) g_bests["lap " + std::string(id)] = s;
        if (std::sscanf(line.c_str(), "score %31s %lf", id, &s) == 2) g_bests["score " + std::string(id)] = s;
        if (std::sscanf(line.c_str(), "race %31s %d %lf", id, &laps, &s) == 3)
            g_bests["race " + std::string(id) + " " + std::to_string(laps)] = s;
    }
}

void write_bests() {
    std::string text = "# ViceCityFPV personal bests: lap <track id> <seconds>, race <track id> <laps> <seconds>\n";
    char buf[96];
    for (const auto &[key, s] : g_bests) {
        std::snprintf(buf, sizeof buf, "%s %.3f\n", key.c_str(), s);
        text += buf;
    }
    write_file(races_dir() / "bests.txt", text);
}

double best(const std::string &key) {
    read_bests();
    auto it = g_bests.find(key);
    return it == g_bests.end() ? 0 : it->second;
}

std::string race_key() { return "race " + g_id + " " + std::to_string(g_settings.laps); }

// Ghosts: fpv-data\races\ghosts\<track id>.ghost, "GFPVGHO1", a sample count,
// then the samples as floats.
fs::path ghost_file(const std::string &id) { return races_dir() / "ghosts" / (id + ".ghost"); }

void save_ghost() {
    std::string data("GFPVGHO1", 8);
    const uint32_t n = uint32_t(g_ghost.size());
    data.append(reinterpret_cast<const char *>(&n), sizeof n);
    data.append(reinterpret_cast<const char *>(g_ghost.data()), g_ghost.size() * sizeof(Sample));
    if (!write_file(ghost_file(g_id), data)) fpvlog::write("race: cannot write the ghost");
}

void load_ghost() {
    g_ghost.clear();
    std::string data;
    if (!read_file(ghost_file(g_id), data) || data.size() < 12 || data.compare(0, 8, "GFPVGHO1") != 0) return;
    uint32_t n;
    std::memcpy(&n, data.data() + 8, sizeof n);
    if (data.size() < 12 + size_t(n) * sizeof(Sample)) return;
    g_ghost.resize(n);
    std::memcpy(g_ghost.data(), data.data() + 12, n * sizeof(Sample));
}

void use(Track t, const std::string &file) {
    g_track = std::move(t);
    g_file = file;
    g_id = track_id(g_track);
    g_laps = 0;
    g_finished = false;
    g_last_lap = 0;
    g_best_lap = best("lap " + g_id);
    g_best_race = best(race_key());
    load_ghost();
    g_phase = Phase::None;
    reset_lap();
}

bool read_track(const fs::path &file, Track &t) {
    std::string text;
    if (!read_file(file, text) || !parse(text, t)) return false;
    if (t.name.empty()) t.name = file.stem().string();
    return true;
}

// The tracks from players, each one once.
const std::vector<Player> &players() {
    if (g_players_read) return g_players;
    g_players_read = true;
    g_players.clear();
    std::set<std::string> have;
    auto add = [&](const fs::path &file) {
        std::string text;
        std::vector<Player> list;
        if (!read_file(file, text)) return list;
        for (Track &t : parse_all(text)) {
            std::string id = track_id(t);
            if (t.name.empty() || !have.insert(id).second) continue;
            list.push_back({std::move(t), std::move(id)});
        }
        return list;
    };
    const std::vector<Player> newer = add(online_list());
    g_players = add(shipped_list());
    g_players.insert(g_players.end(), newer.begin(), newer.end());
    return g_players;
}

// A track by its file: the player's own, or one from players.
bool read_saved(const std::string &file, Track &t) {
    if (!is_shipped(file)) return read_track(races_dir() / file, t);
    for (const Player &p : players())
        if (file.compare(sizeof kShipped - 1, std::string::npos, p.id) == 0) return t = p.track, true;
    return false;
}

bool load(const std::string &file) {
    Track t;
    if (!read_saved(file, t)) return false;
    use(std::move(t), file);
    return true;
}

// The player's own, by age.
std::vector<std::string> saved_races() {
    std::vector<std::string> files;
    std::error_code ec;
    for (const auto &e : fs::directory_iterator(races_dir(), ec))
        if (e.is_regular_file(ec) && e.path().extension() == ".race") files.push_back(e.path().filename().string());
    std::sort(files.begin(), files.end());
    return files;
}

// Which tracks went into a form: fpv-data\races\sent.txt, one id a line.
std::set<std::string> read_sent() {
    std::set<std::string> ids;
    std::string text;
    if (!read_file(races_dir() / "sent.txt", text)) return ids;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find_first_of("\r\n", at), text.size());
        if (end > at) ids.insert(text.substr(at, end - at));
        at = end + 1;
    }
    return ids;
}

void unload() {
    g_track = Track{};
    g_file.clear();
    g_id.clear();
    g_ghost.clear();
    g_marks.clear(), g_mark_scores.clear(), g_undone = 0;
    g_phase = Phase::None;
    reset_lap();
}

// L: closes the track, or opens the last one again (the first saved one before that). The menu has the others.
void open_or_close() {
    static std::string last;
    if (!g_track.gates.empty()) {
        last = g_file;
        unload();
    } else if (last.empty() || !load(last)) {
        for (const std::string &file : saved_races())
            if (load(file)) break;
    }
    fpvlog::write("race: %s", g_file.empty() ? "off" : g_file.c_str());
}

void mark(const fpv_frame &f) {
    // Across the way the drone flies, up or down too. When it hovers, upright
    // and the way its nose points.
    float fx = f.velocity[0], fy = f.velocity[1];
    const float flat = std::hypot(fx, fy), speed = std::hypot(flat, f.velocity[2]);
    const float pitch = speed < 2 ? 0 : std::atan2(f.velocity[2], flat) * kRadToDeg;
    if (flat < std::max(0.5f, speed * 0.05f) || speed < 2) {  // hovering, or straight up or down
        // host forward (0, 1, 0) rotated by the drone's quaternion (x, y, z, w)
        const float *q = f.rotation;
        fx = 2 * (q[0] * q[1] - q[3] * q[2]);
        fy = 1 - 2 * (q[0] * q[0] + q[2] * q[2]);
    }
    Gate g{f.position[0], f.position[1], f.position[2], std::atan2(-fx, fy) * kRadToDeg, g_settings.radius, pitch};
    g_track.gates.push_back(g);
    g_marks.push_back(g_path.size()), g_mark_scores.push_back(g_score);
    fpvlog::write("race: gate %d at %.1f %.1f %.1f heading %.0f pitch %.0f", int(g_track.gates.size()), g.x, g.y, g.z,
                  g.heading, g.pitch);
    g_sounds.push_back(racesound::Gate);  // heard without looking
}

// Gates along the recorded flight, [Race] AutoGates of them (0: as many as fit).
bool gates_from_path(Track &t) {
    const autogate::Result r = autogate::place(g_path, g_settings.auto_gates);
    if (r.gates.empty()) return false;
    t.gates.clear();
    t.point_to_point = !r.closed;
    for (const autogate::Gate &g : r.gates)
        t.gates.push_back({g.pos[0], g.pos[1], g.pos[2], g.heading * kRadToDeg, g_settings.radius, g.pitch * kRadToDeg});
    fpvlog::write("race: %d gates placed on a flight of %.0f m, %s", int(t.gates.size()), r.metres, r.closed ? "laps" : "start to finish");
    return true;
}

// Where the pilot stands now goes with the track, if that is near its start.
bool set_spot(Track &t) {
    float at[4];
    if (!drone::pilot_spot(at) || std::hypot(at[0] - t.gates[0].x, at[1] - t.gates[0].y) > kSpotMax) return false;
    t.has_spot = true;
    std::copy(at, at + 4, t.spot);
    return true;
}

// A trick landed while a challenge is recorded: its zone, wide enough for a
// trick that travels. A skim is no place, so it only scores.
void mark_trick(const tricks::Landed &l) {
    if (l.trick == tricks::Skim) return;
    Gate g{l.position[0], l.position[1], l.position[2], l.heading * kRadToDeg, kZoneRadius};
    g.trick = l.trick;
    g_track.gates.push_back(g);
    g_marks.push_back(g_path.size()), g_mark_scores.push_back(g_score);
    fpvlog::write("race: trick zone %d, %s, at %.1f %.1f %.1f", int(g_track.gates.size()), tricks::name(l.trick), g.x, g.y, g.z);
    g_sounds.push_back(racesound::Gate);
}

// The gate on the recorded flight `metres` before (negative) or after its point `from`.
Gate gate_on_path(size_t from, float metres) {
    size_t i = std::min(from, g_path.size() - 1);
    const int step = metres < 0 ? -1 : 1;
    for (float left = std::fabs(metres); left > 0 && i + step < g_path.size(); i += step) left -= autogate::distance(g_path[i], g_path[i + step]);
    const size_t a = i >= 3 ? i - 3 : 0, b = std::min(i + 3, g_path.size() - 1);
    const autogate::Point &p = g_path[i];
    const float dx = g_path[b][0] - g_path[a][0], dy = g_path[b][1] - g_path[a][1], dz = g_path[b][2] - g_path[a][2];
    return {p[0], p[1], p[2], std::atan2(-dx, dy) * kRadToDeg, std::max(g_settings.radius, 3.0f), std::atan2(dz, std::hypot(dx, dy)) * kRadToDeg};
}

// The recorded tricks get a start 25 m before the first one and a finish 25 m after the last one, or where the flight ends.
bool finish_challenge(Track &t) {
    if (!trick_count(t) || g_path.size() < 2 || g_marks.size() != t.gates.size()) return false;
    const Gate finish = gate_on_path(g_marks.back(), 25);
    t.gates.insert(t.gates.begin(), gate_on_path(g_marks.front(), t.gates[0].trick ? -45 : -25));  // a trick is marked after it: 20 m more
    t.gates.push_back(finish);
    t.point_to_point = true;
    t.target = std::max(g_score - g_undone, 0);
    return true;
}

void toggle_recording(bool freestyle = false) {
    if (!g_recording) {
        g_recording = true;
        g_freestyle = freestyle;
        g_new_run = freestyle;
        g_score = 0;
        unload();
        g_path.clear();
        g_path_file.clear();
        g_path_metres = 0;
        g_finished = false;
        fpvlog::write("race: recording");
        return;
    }
    g_recording = false;
    const bool from_path = !g_freestyle && g_track.gates.size() < 2;  // no gates marked: from the flight
    if (g_freestyle && !finish_challenge(g_track)) {
        unload();
        fpvlog::write("race: challenge dropped, no trick landed");
        toast::show("Nothing saved: land at least one trick.", toast::Warn);
        return;
    }
    if (from_path && !gates_from_path(g_track)) {
        unload();
        fpvlog::write("race: recording dropped, %.0f m flown and no gates marked", g_path_metres);
        toast::show("Nothing saved: fly at least 20 m, or mark two gates.", toast::Warn);
        return;
    }
    char file[64], name[64];
    std::time_t t = std::time(nullptr);
    std::strftime(file, sizeof file, "race_%Y-%m-%d_%H%M%S.race", std::localtime(&t));
    std::strftime(name, sizeof name, g_freestyle ? "Freestyle %Y-%m-%d %H:%M" : "Track %Y-%m-%d %H:%M", std::localtime(&t));
    Track track = g_track;
    track.name = name;
    track.author = g_settings.author;
    set_spot(track);
    const fs::path path = races_dir() / file;
    parse(format(track), track);  // rounded as in the file, or its id is another one after the next load
    if (write_file(path, format(track)))
        fpvlog::write("race: saved %d gates to %s", int(track.gates.size()), path.string().c_str());
    else
        fpvlog::write("race: cannot write %s", path.string().c_str());
    if (g_freestyle) {
        char text[96];
        std::snprintf(text, sizeof text, "Challenge saved: %d tricks, %d points to beat. %s flies it.", trick_count(track), track.target,
                      keys::name(keys::vk(keys::RaceStart)));
        toast::show(text, toast::Good);
    }
    if (from_path) {
        g_path_file = file;
        char text[96];
        std::snprintf(text, sizeof text, "%d gates placed on %.0f m: %s. %s races it.", int(track.gates.size()), g_path_metres,
                      track.point_to_point ? "start to finish" : "laps", keys::name(keys::vk(keys::RaceStart)));
        toast::show(text, toast::Good);
    }
    use(std::move(track), file);
    g_saved = file;
}

// While recording: where the quad flies. A reset starts the flight again.
void record_path(const fpv_frame &f) {
    if (!g_recording || !(f.flags & FPV_DRONE_ARMED)) return;
    const autogate::Point p = {f.position[0], f.position[1], f.position[2]};
    if (!g_path.empty()) {
        const float d = autogate::distance(g_path.back(), p);
        if (d < 0.3f) return;
        if (d > 15) {
            g_path.clear(), g_path_metres = 0;
            if (g_freestyle) g_track.gates.clear(), g_marks.clear(), g_mark_scores.clear(), g_undone = 0, g_new_run = true;  // the tricks were on that flight
        }
        else g_path_metres += d;
    }
    if (g_path.size() < 200000) g_path.push_back(p);
}

// The drone's path this frame went through the gate's disc, front to back.
bool crossed(const Gate &g, const float *a, const float *b) {
    const auto w = way(g);
    auto past = [&](const float *p) { return (p[0] - g.x) * w[0] + (p[1] - g.y) * w[1] + (p[2] - g.z) * w[2]; };
    const float da = past(a), db = past(b);
    if (!(da < 0 && db >= 0)) return false;
    float t = da / (da - db), p[3];
    for (int i = 0; i < 3; ++i) p[i] = a[i] + (b[i] - a[i]) * t;
    float dx = p[0] - g.x, dy = p[1] - g.y, dz = p[2] - g.z;
    return dx * dx + dy * dy + dz * dz <= g.radius * g.radius;
}

void finish(double total) {
    const bool from_go = g_phase == Phase::Race;  // practice laps have no GO to compare with
    bool best = g_track.point_to_point && g_best_lap == g_last_lap;
    g_running = false;
    g_phase = Phase::None;
    g_finished = true;
    g_total = total;
    g_next = 0;
    if (from_go && !g_track.point_to_point && (g_best_race <= 0 || total < g_best_race)) {
        best = true;
        g_best_race = total;
        g_bests[race_key()] = total;
        write_bests();
    }
    if (trick_count(g_track)) {
        g_final_score = g_score;
        const std::string key = "score " + g_id;
        if (g_score > ::race::best(key)) {
            best = true;
            g_new_pb_until = g_sim_time + 4;
            g_bests[key] = g_score;
            write_bests();
        }
        fpvlog::write("race: challenge score %d, to beat %d", g_score, g_track.target);
    }
    g_sounds.push_back(best ? racesound::FinishBest : racesound::Finish);
    fpvlog::write("race: finished in %.2f s", total);
}

// A lap (point to point: a run) is done: a personal best keeps its ghost.
void lap_done(double t) {
    g_last_lap = t - g_lap_start;
    ++g_laps;
    if (g_best_lap <= 0 || g_last_lap < g_best_lap) {
        g_best_lap = g_last_lap;
        g_new_pb_until = t + 4;
        g_bests["lap " + g_id] = g_last_lap;
        write_bests();
        g_ghost = g_rec;
        save_ghost();
        fpvlog::write("race: new personal best %.2f s", g_last_lap);
    }
    g_rec.clear();
    g_rec_last = -1;
}

// Through g_track.gates[g_next].
void pass_gate(double t) {
    g_sounds.push_back(racesound::Gate);
    const int n = int(g_track.gates.size());
    if (g_track.point_to_point && g_running && g_next == n - 1) {
        lap_done(t);
        finish(g_phase == Phase::Race ? t - g_race_start : g_last_lap);
        return;
    }
    if (g_next == 0) {  // the start, and on a circuit the finish of each lap
        if (g_running && g_lap_start > 0) {
            lap_done(t);
            fpvlog::write("race: lap %d %.2f s (best %.2f s)", g_laps, g_last_lap, g_best_lap);
            if (g_settings.laps > 0 && g_laps >= g_settings.laps) {
                finish(t - g_race_start);
                return;
            }
        } else {
            if (!g_running) g_race_start = t;  // practice; a race's clock runs from GO
            if (g_phase != Phase::Race) g_new_run = true, g_score = 0;  // and the score of a challenge starts here
            g_running = true;
            g_finished = false;
            g_laps = 0;
        }
        g_lap_start = t;
        g_rec.clear();
        g_rec_last = -1;
        g_ghost_cursor = 0;
    }
    g_next = (g_next + 1) % n;
}

void check_gates(const fpv_frame &f) {
    if (g_track.gates.size() < 2 || g_recording || (g_phase != Phase::None && g_phase != Phase::Race)) return;
    const float *b = f.position;
    if (f.sim_time < g_jump_until) {
        g_have_prev = false;
        return;
    }
    if (g_have_prev) {
        float dx = b[0] - g_prev[0], dy = b[1] - g_prev[1], dz = b[2] - g_prev[2];
        // a respawn or a teleport is not a path
        if (!g_track.gates[g_next].trick && dx * dx + dy * dy + dz * dz < 900 && crossed(g_track.gates[g_next], g_prev, b)) pass_gate(f.sim_time);
        // a trick that this version does not know, or a skim, which has no place: flying into the zone is enough
        if (const Gate &g = g_track.gates[g_next]; g.trick && !tricks::sees(g.trick) &&
                                                   std::hypot(std::hypot(b[0] - g.x, b[1] - g.y), b[2] - g.z) <= g.radius)
            pass_gate(f.sim_time);
        for (const tricks::Landed &l : g_landed) {
            const Gate &g = g_track.gates[g_next];
            if (!g.trick || !g_running || !tricks::counts_as(l.trick, g.trick)) continue;
            const float d = std::hypot(std::hypot(l.position[0] - g.x, l.position[1] - g.y), l.position[2] - g.z);
            if (d <= g.radius) pass_gate(f.sim_time);
            else fpvlog::write("race: %s %.0f m beside its zone", tricks::name(l.trick), d);
        }
    }
    std::copy(b, b + 3, g_prev);
    g_have_prev = true;
}

void record(const fpv_frame &f) {
    if (!g_running || g_lap_start <= 0) return;
    const double t = f.sim_time - g_lap_start;
    if (g_rec_last >= 0 && t - g_rec_last < kGhostStep) return;
    g_rec_last = t;
    Sample s{};
    s.t = float(t);
    std::copy(f.position, f.position + 3, s.p);
    std::copy(f.rotation, f.rotation + 4, s.q);
    g_rec.push_back(s);
}

// The ghost as the mod's own quad: drawn by tick(), without the lock, as making it waits too.
struct GhostPose {
    bool show = false;
    float p[3], q[4];
} g_ghost_pose;

void delete_ghost() { shv::delete_entity(g_ghost_entity); }

// q * r for {x, y, z, w} quaternions.
void quat_mul(const float q[4], const float r[4], float out[4]) {
    out[0] = q[3] * r[0] + q[0] * r[3] + q[1] * r[2] - q[2] * r[1];
    out[1] = q[3] * r[1] - q[0] * r[2] + q[1] * r[3] + q[2] * r[0];
    out[2] = q[3] * r[2] + q[0] * r[1] - q[1] * r[0] + q[2] * r[3];
    out[3] = q[3] * r[3] - q[0] * r[0] - q[1] * r[1] - q[2] * r[2];
}

// The best lap's ghost flies along while a lap runs: the same model, see-through.
void play_ghost() {
    g_ghost_pose.show = false;
    if (!g_settings.ghost || !g_running || g_lap_start <= 0 || g_ghost.size() < 2) {
        delete_ghost();
        return;
    }
    float yaw[4];
    const uint64_t model = drone::prop_model(yaw);
    const bool own = drone::own_model();
    if (own) delete_ghost();
    if (!model && !own) return;
    if (g_ghost_entity.valid() && shv::entity_model(g_ghost_entity) != model) delete_ghost();
    if (!own && !g_ghost_entity.valid()) {
        g_ghost_model = model;
        return;
    }
    if (!own) ENTITY::SET_ENTITY_ALPHA(g_ghost_entity, g_settings.ghost_alpha, false);
    const float t = float(g_sim_time - g_lap_start);
    if (t > g_ghost.back().t) {  // the ghost is home
        if (!own) ENTITY::SET_ENTITY_VISIBLE(g_ghost_entity, false);
        return;
    }
    if (g_ghost_cursor >= g_ghost.size() || g_ghost[g_ghost_cursor].t > t) g_ghost_cursor = 0;
    while (g_ghost_cursor + 2 < g_ghost.size() && g_ghost[g_ghost_cursor + 1].t <= t) ++g_ghost_cursor;
    const Sample &a = g_ghost[g_ghost_cursor], &b = g_ghost[g_ghost_cursor + 1];
    const float k = b.t > a.t ? std::clamp((t - a.t) / (b.t - a.t), 0.0f, 1.0f) : 0.0f;
    float p[3], q[4], sign = 0, len = 0;
    for (int i = 0; i < 3; ++i) p[i] = a.p[i] + (b.p[i] - a.p[i]) * k;
    for (int i = 0; i < 4; ++i) sign += a.q[i] * b.q[i];
    for (int i = 0; i < 4; ++i) q[i] = a.q[i] + ((sign < 0 ? -b.q[i] : b.q[i]) - a.q[i]) * k, len += q[i] * q[i];
    len = std::sqrt(len);
    for (float &v : q) v /= len > 0 ? len : 1;
    if (own) {
        g_ghost_pose.show = true;
        std::copy(p, p + 3, g_ghost_pose.p);
        std::copy(q, q + 4, g_ghost_pose.q);
    } else {
        float out[4];
        quat_mul(q, yaw, out);
        ENTITY::SET_ENTITY_VISIBLE(g_ghost_entity, true);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_ghost_entity, shv::vec(p), false, false, false, 0.0f);
        shv::set_entity_quaternion(g_ghost_entity, out);
    }
    if (g_settings.ghost_glow) {  // a light in the ghost's colour (Vice City has no DRAW_MARKER sphere)
        const int *c = g_settings.ghost_color;
        GRAPHICS::DRAW_LIGHT_WITH_RANGE(shv::vec(p), c[0], c[1], c[2], 4.0f, 3.0f);
    }
}

// Making an entity waits for the game's next frames. The overlay takes the lock
// to draw those, so this must run without it: with it, the game stood still for
// good at the first finished lap.
void make_ghost(uint64_t model, const float at[3]) {
    if (!shv::load_model(model, 1)) return;  // next tick
    const Entity e = shv::spawn_model(model, shv::vec(at));
    shv::release_model(model);
    if (!e.valid()) return;
    ENTITY::SET_ENTITY_COLLISION(e, false, false, false);
    ENTITY::FREEZE_ENTITY_POSITION(e, true);
    ENTITY::SET_ENTITY_VISIBLE(e, false);  // play_ghost shows it in its place
    g_ghost_entity = e;
}

// The last lap's way into the first gate: the finish of a race with laps.
bool last_lap() { return g_phase == Phase::Race && g_settings.laps > 0 && g_laps == g_settings.laps - 1 && g_lap_start > 0; }

// Where the chevron in gate `g` points for a next gate `to`, see Ring.
void chevron(const Gate &g, const Gate &to, float out[2]) {
    const float h = g.heading / kRadToDeg, t = g.pitch / kRadToDeg, d[3] = {to.x - g.x, to.y - g.y, to.z - g.z};
    const float right = d[0] * std::cos(h) + d[1] * std::sin(h);
    const float up = (d[0] * std::sin(h) - d[1] * std::cos(h)) * std::sin(t) + d[2] * std::cos(t);
    const float all = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), flat = std::hypot(right, up);
    if (flat < 0.2f * all || flat < 0.01f) out[0] = 0, out[1] = 1;  // within 12 degrees of straight on
    else out[0] = right / flat, out[1] = up / flat;
}

// What shows of gate `i`: the next gate and, in grey, the one after it. While
// recording, the newest gates.
enum class Look { Hidden, Next, After };
constexpr int kRecordedShown = 12;
Look look_of(int i) {
    const int n = int(g_track.gates.size());
    if (g_recording) return i >= n - kRecordedShown ? Look::Next : Look::Hidden;
    if (i == g_next) return Look::Next;
    return i == (g_next + 1) % n && !(g_track.point_to_point && i == 0) ? Look::After : Look::Hidden;
}
// The gate a chevron in gate `i` points to, or -1: the last gate of a point to
// point race, or of the recording so far.
int points_to(int i) {
    const int n = int(g_track.gates.size());
    if (i + 1 < n) return i + 1;
    return g_recording || g_track.point_to_point ? -1 : 0;
}

// The race gates the game draws for them, made again only when one changes.
struct Placed {
    Look look;
    int to;
    bool finish;
    int id;  // the marker's
};
std::map<int, Placed> g_placed;
struct Fading {
    int id;
    double until;  // sim time
};
std::vector<Fading> g_fading;  // just flown through, in the race's own look for it
std::string g_placed_track;
// The race's finish gate, checkered: the last gate of a point to point track,
// or the first one on the last lap.
bool finish_gate(int i) {
    if (g_recording) return false;
    return g_track.point_to_point ? i == int(g_track.gates.size()) - 1 : i == 0 && last_lap();
}

bool g_game_markers = true;  // false after the game refused one

void remove_markers() {
    for (auto &[gate, p] : g_placed) marker::remove(p.id);
    for (Fading &f : g_fading) marker::remove(f.id);
    g_placed.clear();
    g_fading.clear();
}

void update_markers() {
    const std::string track = g_recording ? "recording" : g_id;
    if (track != g_placed_track) remove_markers(), g_placed_track = track;
    const int n = int(g_track.gates.size());
    for (size_t i = 0; i < g_fading.size();) {
        if (g_sim_time < g_fading[i].until) {
            ++i;
            continue;
        }
        marker::remove(g_fading[i].id);
        g_fading.erase(g_fading.begin() + i);
    }
    for (auto it = g_placed.begin(); it != g_placed.end();) {
        Placed &p = it->second;
        const bool there = it->first < n;
        if (there && look_of(it->first) == p.look && points_to(it->first) == p.to && finish_gate(it->first) == p.finish) {
            ++it;
            continue;
        }
        if (there && p.look == Look::After && look_of(it->first) == Look::Next && points_to(it->first) == p.to && finish_gate(it->first) == p.finish) {
            marker::set_state(p.id, marker::State::Pink);  // its turn
            p.look = Look::Next;
            ++it;
            continue;
        }
        if (there && g_running && p.look == Look::Next && it->first == (g_next + n - 1) % n) {
            marker::set_state(p.id, marker::State::Passed);
            g_fading.push_back({p.id, g_sim_time + 1});
            p.id = 0;
        }
        marker::remove(p.id);
        it = g_placed.erase(it);
    }
    for (int i = 0; i < n && g_game_markers; ++i) {
        const Look look = look_of(i);
        if (look == Look::Hidden || g_placed.count(i) || g_track.gates[i].trick) continue;  // trick zones: the overlay draws them
        const Gate &g = g_track.gates[i];
        const float at[3] = {g.x, g.y, g.z};
        const auto w = way(g);
        // the gates around it; past an end, 10 m on along the way through
        float prev[3], next[3];
        for (int k = 0; k < 3; ++k) prev[k] = at[k] - w[k] * 10, next[k] = at[k] + w[k] * 10;
        auto take = [&](int k, float (&out)[3]) {
            const Gate &o = g_track.gates[k];
            out[0] = o.x, out[1] = o.y, out[2] = o.z;
        };
        const bool laps = !g_recording && !g_track.point_to_point;
        if (i > 0 || laps) take((i + n - 1) % n, prev);
        Placed p{look, points_to(i), finish_gate(i), 0};
        if (p.to >= 0) take(p.to, next);
        // the race's usual gate, 1.1, for our usual one of 2 m
        p.id = marker::create_gate(at, g.heading, g.pitch, prev, next, p.finish, 0.55f * g.radius * g_settings.gate_size);
        if (p.id <= 0) {
            fpvlog::write("race: the game gave no marker, the gates are drawn instead");
            g_game_markers = false;
            remove_markers();
            return;
        }
        marker::set_state(p.id, look == Look::Next ? marker::State::Pink : marker::State::Grey);
        g_placed[i] = p;
    }
}

// The same gates for the overlay (osd.cpp), when the game has no markers for
// us. One behind something is dimmer, as the overlay draws over everything.
void update_rings(const fpv_frame &f) {
    g_rings.clear();
    if (g_game_markers) return;
    const int n = int(g_track.gates.size());
    for (int i = 0; i < n; ++i) {
        const Look look = look_of(i);
        if (look == Look::Hidden || g_track.gates[i].trick) continue;
        const Gate &g = g_track.gates[i];
        int a = look == Look::Next ? 255 : 200;
        float d[3] = {g.x - f.position[0], g.y - f.position[1], g.z - f.position[2]};
        const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (len > 1 && !g_recording) {
            for (float &v : d) v /= len;
            fpv_raycast_hit hit{};
            if (world::raycast(nullptr, f.position, d, len - 0.5f, &hit)) a = a * 2 / 5;
        }
        const int grey[3] = {190, 190, 195}, *c = look == Look::Next ? g_settings.gate_color : grey;
        Ring ring{{g.x, g.y, g.z}, g.heading / kRadToDeg, g.pitch / kRadToDeg, g.radius, (unsigned char)c[0], (unsigned char)c[1], (unsigned char)c[2], (unsigned char)a, {0, 0}};
        if (points_to(i) >= 0) chevron(g, g_track.gates[points_to(i)], ring.point);
        g_rings.push_back(ring);
    }
}

// The pad: up to 8 m before the first gate, closer if something is there.
Place start_place() {
    const Gate &g = g_track.gates[0];
    const float h = g.heading / kRadToDeg, at[3] = {g.x, g.y, g.z}, back[3] = {std::sin(h), -std::cos(h), 0};
    fpv_raycast_hit hit{};
    float m = 8;
    if (world::raycast(nullptr, at, back, m + 1, &hit)) m = std::max(hit.distance - 1, 0.5f);
    return {{at[0] + back[0] * m, at[1] + back[1] * m, at[2]}, h};
}

void want_start() {
    if (g_recording) return;
    if (g_track.gates.size() < 2) {
        toast::show("No track loaded: choose one in the menu (F1, Tracks), or press N to record one.", toast::Warn);
        return;
    }
    g_phase = Phase::Wanted;
}

// As the game's own races show it: 01:06.252.
std::string clock(double s) {
    const int ms = int(s * 1000 + 0.5);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%02d:%02d.%03d", ms / 60000, ms / 1000 % 60, ms % 1000);
    return buf;
}

// A file name from the track's name and id.
std::string file_name(const Track &t, const std::string &id) {
    std::string s;
    for (char c : t.name) s += std::isalnum(uint8_t(c)) ? c : '_';
    return (s.empty() ? "track" : s.substr(0, 40)) + "_" + id.substr(0, 8) + ".race";
}

}  // namespace

void tick(const fpv_frame &frame, bool keys) {
    racesound::tick();
    std::unique_lock<std::mutex> lock(g_mutex);
    read_settings();
    g_ghost_model = 0;
    g_sim_time = frame.sim_time;
    if (keys) {
        if (key_pressed(keys::vk(keys::RaceRecord)) && !(g_recording && g_freestyle)) toggle_recording();
        if (key_pressed(keys::vk(keys::Freestyle)) && (!g_recording || g_freestyle)) toggle_recording(true);
        if (key_pressed(keys::vk(keys::RaceNext)) && !g_recording) open_or_close();
        if (key_pressed(keys::vk(keys::RaceStart))) want_start();
        if (g_recording && key_pressed(keys::vk(keys::RaceGate))) mark(frame);
        if (g_recording && !g_freestyle && key_pressed(keys::vk(keys::RaceFinish)) && !g_track.gates.empty()) {  // the finish: a point to point race
            mark(frame);
            g_track.point_to_point = true;
            toggle_recording();
        }
        if (g_recording && key_pressed(keys::vk(keys::RaceUndo)) && !g_track.gates.empty()) {
            if (g_freestyle && g_track.gates.back().trick) g_undone += g_mark_scores.back() - (g_mark_scores.size() > 1 ? g_mark_scores[g_mark_scores.size() - 2] : 0);
            g_track.gates.pop_back(), g_marks.pop_back(), g_mark_scores.pop_back();
        }
    }
    if (const int ask = g_ask.exchange(0); ask && (!g_recording || g_freestyle == (ask == 2))) toggle_recording(ask == 2);
    const bool on = frame.channels[3 + g_settings.mark_aux] > 0.5f;  // AETR, then AUX1..
    if (g_recording && on && !g_switch_was_on) mark(frame);
    g_switch_was_on = on;
    record_path(frame);
    if (g_recording && g_freestyle)
        for (const tricks::Landed &l : g_landed) mark_trick(l);
    check_gates(frame);
    g_landed.clear();
    record(frame);
    play_ghost();
    if (g_phase == Phase::Countdown && frame.sim_time >= g_go) {
        g_phase = Phase::Race;
        reset_lap();
        g_running = true;
        g_finished = false;
        g_race_start = g_go;
        g_new_run = true, g_score = 0;
        g_laps = 0;
        g_sounds.push_back(racesound::Go);
        fpvlog::write("race: GO");
    }
    static int called = 0;  // the digit heard last
    const int digit = g_phase == Phase::Countdown ? std::clamp(int(std::ceil(g_go - g_sim_time)), 1, int(kCountdown)) : 0;
    if (digit && digit != called)
        g_sounds.push_back(digit == 3 ? racesound::Three : digit == 2 ? racesound::Two : racesound::One);
    called = digit;
    update_markers();
    update_rings(frame);

    // From here without the lock: see make_ghost.
    const uint64_t model = g_ghost_model;
    float at[3] = {};
    if (model && !g_ghost.empty()) std::copy(g_ghost.front().p, g_ghost.front().p + 3, at);
    const std::vector<racesound::Sound> sounds = std::move(g_sounds);
    g_sounds.clear();
    const GhostPose pose = g_ghost_pose;
    const int alpha = g_settings.ghost_alpha;
    lock.unlock();
    for (racesound::Sound s : sounds) racesound::play(s);
    if (model) make_ghost(model, at);
    drone::own_ghost(pose.show ? pose.p : nullptr, pose.q, alpha);
}

void restart() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_jump_until = g_sim_time + 0.1;
    if (g_phase == Phase::None) reset_lap();  // a race goes on
}

void stop() {
    std::lock_guard<std::mutex> lock(g_mutex);
    delete_ghost();
    g_phase = Phase::None;
    g_rings.clear();
    remove_markers();
    reset_lap();
}

bool start_wanted() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_phase == Phase::Wanted;
}

bool take_start(Place *place) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_phase != Phase::Wanted) return false;
    g_phase = Phase::ToPad;
    reset_lap();
    g_finished = false;
    *place = g_start = start_place();
    fpvlog::write("race: %s, to the start at %.1f %.1f %.1f", g_track.name.c_str(), g_start.pos[0], g_start.pos[1], g_start.pos[2]);
    return true;
}

void at_start() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_phase != Phase::ToPad) return;
    g_phase = Phase::Countdown;
    g_go = g_sim_time + kCountdown;
}

bool holding() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_phase == Phase::ToPad || g_phase == Phase::Countdown;
}

bool reset_place(Place *place, bool *start) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_phase == Phase::None || g_phase == Phase::Wanted) return false;
    const int n = int(g_track.gates.size());
    *start = g_phase != Phase::Race || (g_next == 0 && g_lap_start <= 0);
    if (*start) {
        *place = g_start;
        return true;
    }
    const Gate &g = g_track.gates[(g_next + n - 1) % n];
    const auto w = way(g);  // half a metre past it: it is not passed twice
    *place = {{g.x + w[0] * 0.5f, g.y + w[1] * 0.5f, g.z + w[2] * 0.5f}, g.heading / kRadToDeg};
    // facing the next gate, unless that is straight above or below
    const float dx = g_track.gates[g_next].x - place->pos[0], dy = g_track.gates[g_next].y - place->pos[1];
    if (std::hypot(dx, dy) > 1) place->heading = std::atan2(-dx, dy);
    return true;
}

void note_tricks(const std::vector<tricks::Landed> &landed, int score) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_landed = landed;
    if (!g_new_run) g_score = score;
}

bool take_new_run() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return std::exchange(g_new_run, false);
}

bool racing() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_running && !trick_count(g_track);
}

void ask_recording(bool freestyle) { g_ask = freestyle ? 2 : 1; }

std::vector<Zone> zones() {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<Zone> out;
    for (int i = 0; i < int(g_track.gates.size()); ++i) {
        const Gate &g = g_track.gates[i];
        if (g.trick && look_of(i) != Look::Hidden) out.push_back({{g.x, g.y, g.z}, g.radius, g.trick, look_of(i) == Look::Next});
    }
    return out;
}

std::vector<Ring> rings() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_rings;
}


Hud hud() {
    std::lock_guard<std::mutex> lock(g_mutex);
    Hud h;
    char buf[128];
    if (g_recording) {
        h.show = true;
        h.title = g_freestyle ? "RECORDING FREESTYLE" : "RECORDING";
        if (g_freestyle) {
            const int tricks = trick_count(g_track), gates = int(g_track.gates.size()) - tricks;
            std::snprintf(buf, sizeof buf, "%d TRICK%s", tricks, tricks == 1 ? "" : "S");
            h.clock = buf;
            if (gates) h.clock += " + " + std::to_string(gates) + (gates == 1 ? " GATE" : " GATES");
            const std::string save = keys::name(keys::vk(keys::Freestyle));
            h.hint = tricks ? "BUZZER: ADD A GATE     " + std::string(keys::name(keys::vk(keys::RaceUndo))) + ": UNDO     " + save +
                                  ": SAVE. THE START GOES 45 M BEFORE YOUR FIRST TRICK, THE FINISH 25 M AFTER YOUR LAST"
                            : "DO YOUR TRICKS: EACH ONE BECOMES A ZONE     " + save + ": STOP";
            return h;
        }
        if (g_track.gates.empty()) {
            std::snprintf(buf, sizeof buf, "%.0f M", g_path_metres);
            h.clock = buf;
            std::snprintf(buf, sizeof buf, "FLY YOUR LINE, THEN %s: GATES ARE PLACED FOR YOU     OR MARK EACH GATE WITH THE BUZZER", keys::name(keys::vk(keys::RaceRecord)));
        } else {
            std::snprintf(buf, sizeof buf, "%d GATES", int(g_track.gates.size()));
            h.clock = buf;
            std::snprintf(buf, sizeof buf, "BUZZER: ADD GATE     %s: UNDO     %s: SAVE FOR LAPS     %s: FINISH LINE HERE AND SAVE", keys::name(keys::vk(keys::RaceUndo)),
                          keys::name(keys::vk(keys::RaceRecord)), keys::name(keys::vk(keys::RaceFinish)));
        }
        h.hint = buf;
        return h;
    }
    if (g_track.gates.empty()) return h;
    h.show = true;
    const int n = int(g_track.gates.size());
    const std::string start = keys::name(keys::vk(keys::RaceStart));
    const std::string close = std::string("     ") + keys::name(keys::vk(keys::RaceNext)) + ": CLOSE TRACK";
    const int tricks = trick_count(g_track), best_score = int(best("score " + g_id));
    if (tricks && (g_track.target || best_score)) h.tag = best_score > g_track.target ? "YOUR BEST" : "TO BEAT", h.tag_value = std::to_string(std::max(best_score, g_track.target));
    else if (g_best_lap > 0) h.tag = g_track.point_to_point ? "BEST" : "BEST LAP", h.tag_value = clock(g_best_lap);
    if (g_phase == Phase::ToPad || g_phase == Phase::Countdown) {
        h.clock = clock(0.0);
        h.hint = "THROTTLE DOWN, THEN ARM";
        if (g_phase == Phase::Countdown) {
            const int left = std::clamp(int(std::ceil(g_go - g_sim_time)), 1, int(kCountdown));
            h.big = char('0' + left);
            h.big_age = float(left - (g_go - g_sim_time));
        }
        return h;
    }
    if (g_phase == Phase::Race && g_sim_time < g_go + 2) h.big = 'G', h.big_age = float(g_sim_time - g_go);
    if (!g_running) {
        if (g_finished) {
            h.title = "FINISHED";
            h.clock = clock(g_total);
            h.new_best = g_sim_time < g_new_pb_until;
            h.hint = start + ": AGAIN" + close;
            if (tricks) h.title = g_track.target && g_final_score > g_track.target ? "CHALLENGE BEATEN" : "CHALLENGE DONE", h.clock = std::to_string(g_final_score) + " PTS   " + h.clock;
        } else {
            h.hint = start + (tricks ? ": FLY THE CHALLENGE" : ": RACE") + close;
        }
        return h;
    }
    const double lap_time = g_lap_start > 0 ? g_sim_time - g_lap_start : 0;
    h.clock = clock(g_phase == Phase::Race ? g_sim_time - g_race_start : lap_time);
    const bool at_finish = g_track.point_to_point ? g_next == n - 1 : g_next == 0 && g_lap_start > 0;
    std::snprintf(buf, sizeof buf, "GATE %d/%d", at_finish ? n : g_next + 1, n);
    h.gate = buf;
    if (tricks) {
        h.trick = g_track.gates[g_next].trick;
        h.lap = std::to_string(g_score) + " PTS";
    }
    if (at_finish && !g_track.point_to_point) h.gate = last_lap() ? "TO THE FINISH" : "TO THE START LINE";
    if (!g_track.point_to_point) {
        if (g_settings.laps > 0) std::snprintf(buf, sizeof buf, "LAP %d/%d", g_laps + 1, g_settings.laps);
        else std::snprintf(buf, sizeof buf, "LAP %d", g_laps + 1);
        h.lap = buf;
    }
    return h;
}

int laps() {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_settings();
    return g_settings.laps;
}

void set_laps(int laps) {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_settings();
    g_settings.laps = std::clamp(laps, 0, 99);
    WritePrivateProfileStringA("Race", "Laps", std::to_string(g_settings.laps).c_str(), ini_path().c_str());
    if (!g_id.empty()) g_best_race = best(race_key());
}

int auto_gates() {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_settings();
    return g_settings.auto_gates;
}

void set_auto_gates(int gates) {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_settings();
    g_settings.auto_gates = std::clamp(gates, 0, 99);
    WritePrivateProfileStringA("Race", "AutoGates", std::to_string(g_settings.auto_gates).c_str(), ini_path().c_str());
    // the flight just recorded gets its gates again
    if (g_recording || g_path_file.empty() || g_path_file != g_file || g_phase != Phase::None) return;
    Track t = g_track;
    if (!gates_from_path(t)) return;
    write_file(races_dir() / g_file, format(t));
    use(std::move(t), std::string(g_file));
}

GhostLook ghost() {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_settings();
    GhostLook look;
    look.on = g_settings.ghost;
    look.alpha = g_settings.ghost_alpha;
    look.glow = g_settings.ghost_glow;
    for (int i = 0; i < 3; ++i) look.color[i] = g_settings.ghost_color[i] / 255.0f;
    return look;
}

void set_ghost(const GhostLook &look, bool save) {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_settings();
    g_settings.ghost = look.on;
    g_settings.ghost_alpha = std::clamp(look.alpha, 0, 255);
    g_settings.ghost_glow = look.glow;
    for (int i = 0; i < 3; ++i) g_settings.ghost_color[i] = std::clamp(int(look.color[i] * 255 + 0.5f), 0, 255);
    if (!save) return;
    const std::string ini = ini_path();
    char buf[32];
    WritePrivateProfileStringA("Race", "Ghost", look.on ? "1" : "0", ini.c_str());
    WritePrivateProfileStringA("Race", "GhostAlpha", std::to_string(g_settings.ghost_alpha).c_str(), ini.c_str());
    WritePrivateProfileStringA("Race", "GhostGlow", look.glow ? "1" : "0", ini.c_str());
    const int *c = g_settings.ghost_color;
    std::snprintf(buf, sizeof buf, "%d,%d,%d", c[0], c[1], c[2]);
    WritePrivateProfileStringA("Race", "GhostColor", buf, ini.c_str());
}

TrackInfo track() {
    std::lock_guard<std::mutex> lock(g_mutex);
    TrackInfo info;
    if (g_file.empty() || g_recording) return info;
    info.loaded = true;
    info.file = g_file;
    std::snprintf(info.name, sizeof info.name, "%s", g_track.name.c_str());
    std::snprintf(info.author, sizeof info.author, "%s", g_track.author.c_str());
    std::snprintf(info.id, sizeof info.id, "%.8s", g_id.c_str());
    info.point_to_point = g_track.point_to_point;
    info.gates = int(g_track.gates.size());
    info.best_lap = g_best_lap;
    info.tricks = trick_count(g_track);
    info.target = g_track.target;
    info.best_score = int(best("score " + g_id));
    info.has_ghost = g_ghost.size() >= 2;
    return info;
}

std::vector<TrackRow> tracks() {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<TrackRow> rows;
    const std::set<std::string> sent = read_sent();
    auto add = [&](const std::string &file, const Track &t, const std::string &id) {
        TrackRow row;
        row.file = file;
        row.name = t.name;
        row.author = t.author;
        row.gates = int(t.gates.size());
        row.point_to_point = t.point_to_point;
        row.metres = track_length(t);
        row.start[0] = t.gates[0].x, row.start[1] = t.gates[0].y, row.start[2] = t.gates[0].z;
        row.area = area_of(t.gates[0].x, t.gates[0].y);
        row.has_spot = t.has_spot;
        row.shipped = is_shipped(row.file);
        row.loaded = row.file == g_file;
        row.sent = sent.count(id) != 0;
        row.best_lap = best("lap " + id);
        row.tricks = trick_count(t), row.target = t.target, row.best_score = int(best("score " + id));
        rows.push_back(std::move(row));
    };
    for (const std::string &file : saved_races())
        if (Track t; read_saved(file, t)) add(file, t, track_id(t));
    for (const Player &p : players()) add(kShipped + p.id, p.track, p.id);
    return rows;
}

int take_list(const std::string &text) {
    if (text.rfind(kListMark, 0) != 0) return -1;  // some other page
    std::lock_guard<std::mutex> lock(g_mutex);
    const int before = int(players().size());
    if (!write_file(online_list(), text)) return -1;
    g_players_read = false;
    return std::max(0, int(players().size()) - before);
}

void load_track(const std::string &file) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_recording) load(file);
}

bool recording() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_recording;
}

bool close_track() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_recording) return false;
    if (!g_track.gates.empty()) unload();
    return true;
}

std::string take_saved() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return std::exchange(g_saved, std::string());
}

void start_track() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_recording && g_track.gates.size() >= 2) g_phase = Phase::Wanted;
}

bool rename_track(const std::string &file, const std::string &name) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const std::string clean = clean_name(name);
    Track t;
    if (clean.empty() || file.empty() || is_shipped(file) || !read_saved(file, t)) return false;
    t.name = clean;
    if (!write_file(races_dir() / file, format(t))) return false;
    if (file == g_file) g_track.name = clean;
    fpvlog::write("race: %s is now called %s", file.c_str(), clean.c_str());
    return true;
}

std::string put_pilot(const std::string &file) {
    std::lock_guard<std::mutex> lock(g_mutex);
    Track t;
    if (file.empty() || is_shipped(file) || !read_saved(file, t)) return "The track cannot be read.";
    if (!set_spot(t)) return "Too far: stand within 1 km of the first gate.";
    if (!write_file(races_dir() / file, format(t))) return "The place could not be saved.";
    if (file == g_file) g_track.has_spot = true, std::copy(t.spot, t.spot + 4, g_track.spot);
    fpvlog::write("race: the pilot of %s stands at %.1f %.1f %.1f", file.c_str(), t.spot[0], t.spot[1], t.spot[2]);
    return "Saved: the pilot of this track stands where you are.";
}

// Into races\deleted, so that a wrong press loses nothing.
bool delete_track(const std::string &file) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (file.empty() || is_shipped(file) || g_recording) return false;
    std::error_code ec;
    const fs::path bin = races_dir() / "deleted";
    fs::create_directories(bin, ec);
    fs::rename(races_dir() / file, bin / file, ec);
    if (ec) return false;
    if (file == g_file) unload();
    fpvlog::write("race: %s moved to races\\deleted", file.c_str());
    return true;
}

std::string author() {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_settings();
    return g_settings.author;
}

void set_author(const char *name) {
    std::lock_guard<std::mutex> lock(g_mutex);
    read_settings();
    g_settings.author = clean_name(name);
    WritePrivateProfileStringA("Race", "Author", g_settings.author.c_str(), ini_path().c_str());
}

static bool to_clipboard(std::string text) {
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

bool copy_track(const std::string &file) {
    Track t;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (file.empty() || !read_saved(file, t)) return false;
        if (t.author.empty()) t.author = g_settings.author;
    }
    return to_clipboard(t.gates.size() <= kMaxGates ? share_line(t) : format(t));
}

std::string paste_track() {
    std::string text;
    if (!OpenClipboard(nullptr)) return "The clipboard is busy. Try again.";
    if (HANDLE h = GetClipboardData(CF_TEXT)) {
        if (const char *p = static_cast<const char *>(GlobalLock(h))) text.assign(p, strnlen(p, 1 << 20));
        GlobalUnlock(h);
    }
    CloseClipboard();
    return add_tracks(text);
}

std::string add_tracks(const std::string &text) {
    std::vector<Track> all = parse_all(text);
    if (all.empty()) return "There is no track on the clipboard.";
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_recording) return "End your recording first.";
    int added = 0;
    for (Track &t : all) {
        if (t.name.empty()) t.name = "Shared track";
        const std::string id = track_id(t);
        std::string file;
        for (const std::string &saved : saved_races()) {  // already saved: load that one
            Track e;
            if (!read_saved(saved, e) || track_id(e) != id) continue;
            file = saved, t = std::move(e);
            break;
        }
        if (Track e; file.empty() && read_saved(kShipped + id, e)) file = kShipped + id, t = std::move(e);
        if (file.empty()) {
            file = file_name(t, id);
            if (!write_file(races_dir() / file, format(t))) return "Cannot write " + file;
            fpvlog::write("race: pasted %s as %s", t.name.c_str(), file.c_str());
            ++added;
        }
        use(std::move(t), file);
    }
    if (!added) return "You already have this track: " + g_track.name;
    return added > 1 ? std::to_string(added) + " tracks added" : "Track added: " + g_track.name;
}

// The repository with the form, and the version that the form says.
static const char *const kRepo = "https://github.com/bwcon/vice-city-fpv";
static const char *const kVersion = VICECITYFPV_NUMBER;

void (*open_url)(const std::string &) = [](const std::string &url) {
    // on its own thread: the browser can take seconds to start
    std::thread([url] { ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }).detach();
};

std::string submit_tracks(const std::vector<std::string> &files) {
    std::vector<std::string> lines, ids;
    int too_long = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        read_settings();
        for (const std::string &file : files) {
            Track t;
            if (is_shipped(file) || !read_saved(file, t)) continue;
            if (t.gates.size() > kMaxGates) {
                ++too_long;
                continue;
            }
            if (t.author.empty()) t.author = g_settings.author;
            lines.push_back(share_line(t));
            ids.push_back(track_id(t));
        }
    }
    if (lines.empty()) return too_long ? "A track for everybody can have 250 gates at most." : "No track to send.";
    size_t used = 0;
    const std::string url = submit_url(kRepo, kVersion, lines, used);
    const bool paste = used == 0;  // longer than an address can be
    if (paste && !to_clipboard(lines[0])) return "The clipboard is busy. Try again.";
    if (paste) used = 1;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::set<std::string> sent = read_sent();
        sent.insert(ids.begin(), ids.begin() + used);
        std::string text;
        for (const std::string &id : sent) text += id + "\n";
        write_file(races_dir() / "sent.txt", text);
    }
    open_url(url);
    fpvlog::write("race: form opened with %d of %d tracks%s", int(used), int(lines.size()), paste ? ", to paste" : "");
    std::string say = paste ? "Your browser has a form. Paste the track into it: Ctrl+A, Ctrl+V. Then press Create."
                            : "Your browser has a form with " + std::to_string(used) + (used == 1 ? " track" : " tracks") + ". Read it and press Create.";
    if (used < lines.size()) say += " Then send again for the other " + std::to_string(lines.size() - used) + ".";
    return say;
}

}  // namespace race
