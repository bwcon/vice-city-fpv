// The lists of tracks behind the menu's pages, with real files and the game stubbed out: what is in them, the order,
// the search, the list from the web page, and what race.cpp does to them. The pages are in mainmenu_check.cpp.
#undef NDEBUG
#include <atomic>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "../src/drone.h"
#include "../src/keys.h"
#include "../src/log.h"
#include "../src/online.h"
#include "../src/race.h"
#include "../src/track.h"
#include "../src/trackmenu.h"
#include "../src/world.h"

namespace fpvlog {
std::string mod_dir() { return (std::filesystem::current_path() / "menu_check_data").string(); }
void write(const char *, ...) {}
}  // namespace fpvlog
namespace keys {
const char *name(int vk) { return vk == VK_F3 ? "F3" : "N"; }
int vk(Action a) { return a == Tracks ? VK_F1 : a == Launch ? VK_F3 : 0xE8 + int(a); }
static int g_pressed = 0;
bool merge_press(int vk, bool seen) { return vk == g_pressed ? g_pressed = 0, true : seen; }
}  // namespace keys
static bool g_flying = false, g_own = true;
namespace drone {
bool own_model() { return false; }
void own_ghost(const float *, const float *, int) {}
uint64_t prop_model(float *) { return 0; }
bool active() { return g_flying; }
bool own_tracks() { return g_flying && g_own; }
bool position(float at[3]) { return at[0] = at[1] = at[2] = 0, true; }
bool pilot_spot(float at[4]) { return at[0] = 3, at[1] = at[2] = 0, at[3] = 90, true; }
}  // namespace drone
namespace world {
int raycast(void *, const float *, const float *, float, fpv_raycast_hit *) { return 0; }
}
namespace shv {
uint64_t entity_model(Entity) { return 0; }
bool load_model(uint64_t, int) { return false; }
void release_model(uint64_t) {}
Entity spawn_model(uint64_t, Vector3) { return {}; }
void delete_entity(Entity &) {}
void set_entity_quaternion(Entity, const float *) {}
}  // namespace shv

extern "C" {
void nativeInit(uint64_t) {}
void nativePush64(uint64_t) {}
uint64_t *nativeCall() {
    static uint64_t zeros[4];
    return zeros;
}
void showNotification(const char *) {}
BOOL nativeExists(uint64_t) { return FALSE; }
void *getGameBase() { return nullptr; }
}

int main() {
    namespace fs = std::filesystem;
    using namespace trackmenu;
    fs::remove_all(fpvlog::mod_dir());
    static std::string url;
    race::open_url = [](const std::string &u) { url = u; };
    static std::string web;  // the list on the web page, empty: no connection
    static std::atomic<int> asked{0};
    online::fetch = [](const std::string &u, std::string &text) {
        assert(u == "https://bwcon.github.io/vice-city-fpv/tracks.txt");
        return ++asked, text = web, !web.empty();
    };
    auto settle = [] {  // the download is on its own thread
        bool came = false;
        for (int i = 0; i < 400 && online::status().find("Looking for") != std::string::npos; ++i) Sleep(5), came |= online::tick();
        return came;
    };
    List list;
    auto names = [&] {
        std::string all;
        for (const race::TrackRow &r : list.rows) all += r.name + "|";
        return all;
    };
    // nothing yet
    list.refresh();
    assert(list.rows.empty() && list.submit() == "You have no tracks yet. Fly, and press N to record one." && url.empty());
    list.tab = PlayersTracks, list.refresh(), online::refresh();
    assert(!settle() && asked == 1 && list.rows.empty() && online::status().find("No connection") == 0);

    const fs::path dir = fs::path(fpvlog::mod_dir()) / "fpv-data" / "races", shipped = fs::path(fpvlog::mod_dir()) / "tracks";
    fs::create_directories(dir), fs::create_directories(shipped);
    std::ofstream(dir / "a.race") << "name Track 2026-12-14 03:08\ngate 0 0 5 0 2\ngate 0 40 5 0 2\ngate 30 40 5 0 2\n";
    std::ofstream(dir / "b.race") << "name A very long name for a track, 48 signs, wwwwwwww\nmode point_to_point\ngate 2000 1000 5 0 2\ngate 2000 1400 5 0 2\n";
    auto made = [](const char *name, const char *author, float x, float y, float metres) {
        race::Track t;
        t.name = name, t.author = author, t.point_to_point = true, t.gates = {{x, y, 5, 0, 2}, {x, y + metres, 5, 0, 2}};
        return race::share_line(t);
    };
    const std::string port = made("Port sprint", "Ann", 100, 0, 90);
    std::ofstream(shipped / "tracks.txt") << "# Vice City FPV tracks\n" << port;
    race::take_list("# Vice City FPV tracks\n");  // reads the lists again
    web = "# Vice City FPV tracks\n" + port + made("Pier loop", "Bob", 1350, 2240, 400) + made("Airport run", "Ann", -1640, -540, 200);
    // the player's own: name one, send one, delete one, paste one
    list.tab = MyTracks, list.refresh();
    assert(list.rows.size() == 2 && list.rows[0].name == "Track 2026-12-14 03:08" && list.rows[0].gates == 3 && list.unsent().size() == 2);
    assert(list.away(list.rows[0]) < 1 && list.away(list.rows[1]) > 2000);
    const std::string mine = list.rows[0].file, other = list.rows[1].file;
    assert(race::rename_track(mine, "beach") && !race::rename_track(mine, "\\"));
    list.refresh();
    assert(list.find(mine)->name == "beach" && !list.find("no such file"));
    assert(race::submit_tracks({mine}).find("press Create") != std::string::npos && url.find("title=%5BTracks%5D+beach") != std::string::npos);
    list.refresh();
    assert(list.find(mine)->sent && list.unsent() == std::vector<std::string>{other});
    url.clear(), list.submit(), list.refresh();
    assert(url.find("beach") == std::string::npos && list.unsent().empty());  // only the new one went
    url.clear(), list.submit();
    assert(!url.empty());  // none is new: all of them once more
    assert(race::delete_track(other));
    list.refresh();
    assert(list.rows.size() == 1 && !list.find(other));
    assert(race::add_tracks(made("From a friend", "Cat", 50, 0, 70)) == "Track added: From a friend");
    list.refresh();
    assert(list.rows.size() == 2 && names().find("From a friend|") != std::string::npos && list.unsent().size() == 1);
    race::set_author("sam");
    assert(race::author() == "sam");
    list.tab = MyChallenges, list.refresh();
    assert(list.rows.empty() && list.submit() == "You have no challenges yet. Fly, and press N to record one.");
    // from players: the one that came with the mod at once, then the list from the web page
    list.tab = PlayersTracks, list.refresh();
    assert(names() == "Port sprint|" && !race::rename_track(list.rows[0].file, "Mine now") && !race::delete_track(list.rows[0].file));
    bool came = false;
    for (const ULONGLONG start = GetTickCount64(); asked < 2 && GetTickCount64() - start < 10000; Sleep(100)) online::refresh(), came |= online::tick();  // it tries again after 5 s
    came |= settle();
    list.refresh();
    assert(came && asked == 2 && online::status() == "2 new tracks!" && names() == "Airport run|Pier loop|Port sprint|");  // the newest one first
    assert(list.rows[1].area == "Vice Beach" && std::lround(list.rows[1].metres) == 400);
    list.sort = Nearest, list.refresh();
    assert(names() == "Port sprint|Airport run|Pier loop|");
    list.sort = Shortest, list.refresh();
    assert(names() == "Port sprint|Airport run|Pier loop|");
    list.sort = ByName, list.refresh();
    assert(names() == "Airport run|Pier loop|Port sprint|");
    list.search = "beach BOB", list.refresh();  // an area and a player
    assert(names() == "Pier loop|");
    list.search = "beach bobx", list.refresh();
    assert(list.rows.empty());
    list.tab = MyTracks, list.refresh();
    assert(list.rows.size() == 2);  // the search is not for the player's own
    list.search.clear(), list.tab = PlayersTracks, list.refresh();
    // a race: not in one of the game's own
    g_flying = true, g_own = false;
    assert(why_no_race().find("game's own races") != std::string::npos);
    g_own = true;
    assert(why_no_race().empty());
    race::load_track(list.rows[2].file), race::start_track();
    assert(race::start_wanted() && race::track().name == std::string("Port sprint"));
    list.refresh();
    assert(list.rows[2].loaded && !list.rows[0].loaded);
    race::stop();
    // a recording in flight: its file is in the player's own list, for the menu to ask its name
    fpv_frame f{};
    auto race_key = [&](keys::Action a) { keys::g_pressed = keys::vk(a), f.sim_time += 1, race::tick(f, true); };
    race_key(keys::RaceRecord), race_key(keys::RaceGate);
    assert(why_no_race() == "End your recording first.");
    f.position[1] = 50;
    race_key(keys::RaceGate), race_key(keys::RaceRecord);
    const std::string saved = race::take_saved();
    list.tab = MyTracks, list.refresh();
    assert(!saved.empty() && list.find(saved) && race::take_saved().empty());
    assert(race::rename_track(saved, "jetty") && race::track().name == std::string("jetty"));
    online::stop();
    fs::remove_all(fpvlog::mod_dir());
    std::puts("menu_check ok");
}
