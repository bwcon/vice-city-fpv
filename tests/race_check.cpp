// One of our own races on its own: the pad, 3-2-1, gates, a reset, the finish.
// race.cpp with the game's side stubbed out.
#undef NDEBUG
#include <chrono>
#include <future>
#include <thread>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "../src/drone.h"
#include "../src/keys.h"
#include "../src/log.h"
#include "../src/race.h"
#include "../src/track.h"
#include "../src/world.h"

namespace fpvlog {
std::string mod_dir() { return (std::filesystem::current_path() / "race_check_data").string(); }
void write(const char *, ...) {}
}  // namespace fpvlog
namespace keys {
const char *name(int) { return "X"; }
static int g_pressed = 0;
int vk(Action a) { return 0xE8 + int(a); }  // keys nobody has
bool merge_press(int vk, bool seen) {  // a press that only ViceHook saw
    if (vk != g_pressed) return seen;
    g_pressed = 0;
    return true;
}
}  // namespace keys
namespace drone {
bool own_model() { return false; }
void own_ghost(const float *, const float *, int) {}
uint64_t prop_model(float *) { return 1; }
bool pilot_spot(float at[4]) { return at[0] = 3, at[1] = at[2] = 0, at[3] = 90, true; }
}  // namespace drone
namespace world {
int raycast(void *, const float *, const float *, float, fpv_raycast_hit *) { return 0; }
}  // namespace world
namespace shv {
uint64_t entity_model(Entity) { return 0; }
bool load_model(uint64_t, int) { return true; }
void release_model(uint64_t) {}
static int g_spawned = 0;
// In the game this waits for the next frames, and the overlay draws them.
Entity spawn_model(uint64_t, Vector3) {
    ++g_spawned;
    std::promise<void> drawn;
    std::thread overlay([&] { race::hud(), drawn.set_value(); });
    const bool ok = drawn.get_future().wait_for(std::chrono::seconds(2)) == std::future_status::ready;
    if (!ok) std::puts("the overlay waits for the race while an entity is made: the game would stand still"), std::_Exit(1);
    overlay.join();
    return {};
}
void delete_entity(Entity &) {}
void set_entity_quaternion(Entity, const float *) {}
}  // namespace shv

// ViceHook's side: no game, every native returns zeros.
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

static fpv_frame g_f{};
static void fly(float x, float y, float z, double seconds) {
    const float from[3] = {g_f.position[0], g_f.position[1], g_f.position[2]}, to[3] = {x, y, z};
    const int n = int(seconds * 60);
    for (int k = 1; k <= n; ++k) {
        for (int i = 0; i < 3; ++i) g_f.position[i] = from[i] + (to[i] - from[i]) * k / n;
        g_f.sim_time += 1 / 60.0;
        race::tick(g_f, false);
    }
}
static std::string hud() {
    const race::Hud h = race::hud();
    return std::string(h.big ? 1 : 0, h.big) + "|" + h.title + "|" + h.clock + "|" + h.gate + "|" + h.lap;
}

int main() {
    const auto dir = std::filesystem::path(fpvlog::mod_dir()) / "fpv-data" / "races";
    std::filesystem::remove_all(fpvlog::mod_dir());
    std::filesystem::create_directories(dir);
    // three gates along +y, 40 m apart, 5 m up: 80 m point to point
    std::ofstream(dir / "a.race") << "name Test\nmode point_to_point\ngate 0 0 5 0 2\ngate 0 40 5 0 2\ngate 0 80 5 0 2\n";

    g_f.sim_time = 100;
    g_f.position[1] = -50;
    race::tick(g_f, false);
    assert(race::tracks().size() == 1 && race::tracks()[0].gates == 3);
    // the chevrons: straight on is up, a right turn right, a climb up
    std::ofstream(dir / "b.race") << "mode point_to_point\ngate 0 0 5 0 2\ngate 0 40 5 0 2\ngate 40 60 5 270 2\ngate 60 60 45 270 2\n";
    race::load_track("b.race");
    race::tick(g_f, false);  // no game: the rings are drawn instead of the game's markers
    std::vector<race::Ring> r = race::rings();
    assert(r.size() == 2 && r[0].point[0] == 0 && r[0].point[1] == 1 && r[1].point[0] > 0.99f && std::fabs(r[1].point[1]) < 0.01f);
    assert(r[0].a == 255 && r[1].a < 255 && r[0].r > r[0].g);
    std::filesystem::remove(dir / "b.race");
    race::load_track("a.race");
    race::start_track();
    race::Place p;
    bool start = false;
    assert(race::start_wanted() && race::take_start(&p) && !race::take_start(&p));
    assert(std::fabs(p.pos[1] + 8) < 0.01f && std::fabs(p.pos[0]) < 0.01f && p.pos[2] == 5 && race::holding());
    race::restart();  // the quad is put there
    g_f.position[1] = -8, g_f.position[2] = 5, g_f.sim_time += 0.2;
    race::tick(g_f, false);
    race::at_start();
    fly(0, -8, 5, 0.5);
    assert(race::hud().big == '3' && race::reset_place(&p, &start) && start);
    fly(0, -8, 5, 2.4);
    assert(race::hud().big == '1' && race::hud().big_age < 1 && race::holding());
    fly(0, -8, 5, 0.2);
    assert(race::hud().big == 'G' && !race::holding());
    assert(hud().find("GATE 1/3") != std::string::npos);
    assert(race::reset_place(&p, &start) && start);  // no gate yet: the pad
    fly(0, 20, 5, 2);
    assert(hud().find("GATE 2/3") != std::string::npos && race::rings().size() == 2);
    fly(5, 41, 5, 1);  // beside gate 2
    assert(hud().find("GATE 2/3") != std::string::npos);
    assert(race::reset_place(&p, &start) && !start && std::fabs(p.pos[1] - 0.5f) < 0.01f);
    race::restart();
    g_f.position[0] = 0, g_f.position[1] = 0.5f, g_f.sim_time += 0.2;  // back: no gate counted on the way
    race::tick(g_f, false);
    assert(hud().find("GATE 2/3") != std::string::npos);
    fly(0, 50, 5, 2);
    assert(hud().find("GATE 3/3") != std::string::npos);
    fly(0, 81, 5, 2);
    const std::string end = hud();
    std::printf("%s\n", end.c_str());
    assert(end.rfind("|FINISHED|00:07.", 0) == 0);
    assert(!race::reset_place(&p, &start) && race::tracks()[0].best_lap > 5);
    // recording with the keys, pressed as the game lets them through: N, two gates, N
    auto press = [](keys::Action a) { keys::g_pressed = keys::vk(a), g_f.sim_time += 0.02, race::tick(g_f, true); };
    press(keys::RaceRecord);
    assert(hud().find("RECORDING|0 M") != std::string::npos);
    press(keys::RaceGate);
    g_f.position[1] += 30;
    g_f.channels[6] = 1;  // AUX3, the buzzer
    race::tick(g_f, true);
    g_f.channels[6] = -1;
    assert(hud().find("RECORDING|2 GATES") != std::string::npos);
    press(keys::RaceRecord);
    assert(race::tracks().size() == 2);
    press(keys::RaceStart);
    assert(race::start_wanted());
    race::stop();
    // a flight recorded without marking gates: they are placed along it, as many as asked
    race::set_auto_gates(5);
    g_f.flags = FPV_DRONE_ARMED;
    press(keys::RaceRecord);
    fly(0, 200, 8, 5);
    fly(60, 200, 8, 5);
    press(keys::RaceRecord);
    assert(race::track().loaded && race::track().gates == 5 && race::track().point_to_point);
    race::set_auto_gates(9);  // and again with more
    assert(race::track().gates == 9);
    // gates marked in a dive and a 45 degree climb stand across the flight, and
    // the file keeps it
    g_f.position[0] = 0, g_f.position[1] = 0, g_f.position[2] = 50;
    auto speed = [](float x, float y, float z) { g_f.velocity[0] = x, g_f.velocity[1] = y, g_f.velocity[2] = z; };
    g_f.sim_time += 2;
    press(keys::RaceRecord);
    speed(0, 0, -20);
    press(keys::RaceGate);
    fly(0, 10, 20, 2);
    speed(0, 10, 10);
    press(keys::RaceGate);
    r = race::rings();
    assert(r.size() == 2 && std::fabs(r[0].pitch + 1.5708f) < 0.01f && std::fabs(r[1].pitch - 0.7854f) < 0.01f);
    speed(0, 0, 0);
    press(keys::RaceRecord);
    assert(race::track().loaded && race::track().gates == 2);
    r = race::rings();
    assert(r.size() == 2 && std::fabs(r[0].pitch + 1.5708f) < 0.01f && std::fabs(r[1].pitch - 0.7854f) < 0.01f);
    g_f.position[0] = 0, g_f.position[1] = 0, g_f.position[2] = 40, g_f.sim_time += 2;
    race::restart();
    race::tick(g_f, false);
    fly(0, 0, 60, 1);  // up through the dive gate: the wrong way
    assert(hud().find("GATE 1/2") != std::string::npos || hud().find("GATE") == std::string::npos);
    fly(0, 0, 40, 1);  // and down through it
    assert(hud().find("GATE 2/2") != std::string::npos);
    // a reset faces the next gate, not the way the last one was flown
    std::ofstream(dir / "c.race") << "mode point_to_point\ngate 0 0 5 0 2\ngate 0 40 5 0 2\ngate 40 40.5 5 270 2\n";
    race::load_track("c.race");
    race::start_track();
    assert(race::start_wanted() && race::take_start(&p));
    race::restart();
    g_f.position[0] = 0, g_f.position[1] = -8, g_f.position[2] = 5, g_f.sim_time += 0.2;
    race::tick(g_f, false);
    race::at_start();
    fly(0, -8, 5, 3.2);
    fly(0, 20, 5, 2);
    assert(race::reset_place(&p, &start) && !start && std::fabs(p.heading) < 0.01f);
    fly(0, 41, 5, 1);
    assert(race::reset_place(&p, &start) && !start && std::fabs(p.heading + 1.5708f) < 0.01f);  // east
    // two laps: the second one has a ghost to make
    race::stop();
    std::ofstream(dir / "d.race") << "gate 0 0 5 0 2\ngate 0 40 5 0 2\n";
    race::load_track("d.race");
    for (int lap = 0; lap < 3; ++lap) {
        g_f.position[0] = 0, g_f.position[1] = -8, g_f.position[2] = 5, g_f.sim_time += 1;
        race::tick(g_f, false);
        fly(0, 20, 5, 1);
        fly(0, 45, 5, 1);
        fly(30, 45, 5, 1);
        fly(30, -8, 5, 1);
        fly(0, -8, 5, 1);
    }
    assert(shv::g_spawned > 0);

    // what the track menu does: names, the tracks that came with the mod, the form
    race::take_saved();
    g_f.position[0] = 500, g_f.position[1] = 0, g_f.position[2] = 10, g_f.sim_time += 5;
    press(keys::RaceRecord);
    assert(race::recording() && race::take_saved().empty());
    press(keys::RaceGate);
    fly(500, 30, 10, 1);
    press(keys::RaceGate);
    press(keys::RaceRecord);
    const std::string mine = race::take_saved();
    assert(!mine.empty() && race::take_saved().empty() && race::track().file == mine);
    assert(race::rename_track(mine, " My  <b>loop</b> ") && race::track().name == std::string("My bloop/b") && !race::rename_track(mine, "<>"));
    const auto shipped = std::filesystem::path(fpvlog::mod_dir()) / "tracks";
    std::filesystem::create_directories(shipped);
    race::Track ann;
    ann.name = "Theirs", ann.author = "Ann", ann.gates = {{0, 0, 5, 0, 2}, {0, 90, 5, 0, 2}};
    const std::string theirs = "tracks/" + race::track_id(ann);
    std::ofstream(shipped / "tracks.txt") << "# Vice City FPV tracks\n" << race::share_line(ann);
    race::take_list("# Vice City FPV tracks\n");  // reads the lists again
    auto row = [](const std::string &file) {
        for (const race::TrackRow &t : race::tracks())
            if (t.file == file) return t;
        return race::TrackRow{};
    };
    assert(row(theirs).shipped && row(theirs).author == "Ann" && std::fabs(row(theirs).metres - 180) < 0.1f);
    assert(!race::rename_track(theirs, "Mine") && !race::delete_track(theirs));
    race::load_track(theirs);
    assert(race::track().name == std::string("Theirs"));
    static std::string url;
    race::open_url = [](const std::string &u) { url = u; };
    race::set_author("Sam|");
    assert(!row(mine).sent && race::submit_tracks({mine, theirs}).find("1 track.") != std::string::npos);
    assert(url.find("title=%5BTracks%5D+My+bloop/b") == std::string::npos && url.find("My+bloop%2Fb+%7C+by+Sam+%7C+laps%2C+2+gates%2C+60+m%2C+Waxman+Island+%7C+VF1.") != std::string::npos);
    assert(row(mine).sent && race::submit_tracks({theirs}) == "No track to send.");
    // what a friend gets: the line from the form. His own copy is loaded, not saved twice
    const size_t before = race::tracks().size(), at = url.find("VF1.");
    const std::string code = url.substr(at, url.find('%', at) - at);
    assert(race::add_tracks("x | by y | z | " + code).find("already") != std::string::npos && race::tracks().size() == before && race::track().file == mine);
    assert(race::delete_track(mine) && race::tracks().size() == before - 1 && !race::track().loaded && std::filesystem::exists(dir / "deleted" / mine));
    assert(race::add_tracks("Back | by Sam | z | " + code) == "Track added: Back" && race::tracks().size() == before && row(race::track().file).sent);
    // the pilot's place: from the recording, and put somewhere else by hand
    assert(row(race::track().file).has_spot && !row(theirs).has_spot && race::put_pilot(race::track().file).find("Saved") == 0);
    assert(race::put_pilot(theirs).find("cannot") != std::string::npos);
    // a newer list from the web page: one track more, the old one still once, and no other page
    race::Track far_one = ann;
    far_one.name = "Far", far_one.gates[0].x = 9000, far_one.gates[1].x = 9000;
    const std::string list = "# Vice City FPV tracks\n" + race::share_line(ann) + race::share_line(far_one) + "Broken | by X | y | VF1.AAAAAAAAAA\n";
    assert(race::take_list("<html>" + list) == -1 && race::take_list(list) == 1 && race::take_list(list) == 0);
    assert(race::tracks().back().name == "Far" && race::tracks().size() == before + 1);
    race::load_track("tracks/" + race::track_id(far_one));
    assert(race::track().name == std::string("Far"));
    std::filesystem::remove_all(fpvlog::mod_dir());
    {  // a freestyle challenge: J, fly, a Split-S and a knife edge with a gate between, J; then fly it
        g_f = {};
        g_f.flags = FPV_DRONE_ARMED, g_f.sim_time = 5000, g_f.position[2] = 30, g_f.position[1] = 1000;
        race::tick(g_f, false);
        const auto land = [](int trick, int score, float back = 0) {
            race::note_tricks({{trick, {g_f.position[0], g_f.position[1] - back, g_f.position[2]}, 0}}, score);
            g_f.sim_time += 1 / 60.0;
            race::tick(g_f, false);
            race::note_tricks({}, score);
        };
        press(keys::Freestyle);
        assert(hud().find("RECORDING FREESTYLE|0 TRICKS") != std::string::npos && race::take_new_run() && !race::take_new_run());
        fly(0, 1100, 30, 5), land(tricks::SplitS, 250, 5);
        fly(0, 1150, 30, 3), press(keys::RaceGate);
        fly(0, 1200, 30, 3), land(tricks::Skim, 300), land(tricks::KnifeEdge, 900, 5);
        fly(0, 1300, 30, 5), press(keys::Freestyle);
        const race::TrackInfo t = race::track();
        assert(t.loaded && t.gates == 5 && t.tricks == 2 && t.target == 900 && t.point_to_point);
        race::start_track();
        assert(race::take_start(&p) && p.pos[1] > 1030 && p.pos[1] < 1055);  // 45 m before the Split-S landed, 8 m back
        race::restart();
        std::copy(p.pos, p.pos + 3, g_f.position), g_f.sim_time += 0.2;
        race::tick(g_f, false), race::at_start(), fly(0, p.pos[1], 30, 3.1);
        assert(race::take_new_run() && !race::racing());
        race::note_tricks({}, 0);
        fly(0, 1090, 30, 2);
        assert(race::hud().trick == tricks::SplitS && race::zones().size() == 1 && race::zones()[0].next);
        land(tricks::Roll, 100);
        assert(race::hud().trick == tricks::SplitS);  // not that one
        land(tricks::SplitS, 350);
        assert(race::hud().trick == 0 && race::zones().size() == 1 && !race::zones()[0].next);
        fly(0, 1160, 30, 2);
        assert(race::hud().trick == tricks::KnifeEdge);
        land(tricks::KnifeEdge, 700);  // 35 m too early
        assert(race::hud().trick == tricks::KnifeEdge);
        fly(0, 1195, 30, 2), land(tricks::KnifeEdge, 1500);
        fly(0, 1300, 30, 3);
        const std::string done = hud();
        std::printf("%s\n", done.c_str());
        assert(done.find("CHALLENGE BEATEN|1500 PTS") != std::string::npos && race::track().best_score == 1500);
        race::start_track(), assert(race::take_start(&p)), race::stop();
    }
    std::puts("race_check ok");
}
