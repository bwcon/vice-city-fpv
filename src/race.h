// Checkpoint races: gates recorded in flight, drawn as rings, timed per lap.
//
// K (or Start in the tab) races the loaded track as the game runs its own drone
// races: the quad is held in front of the first gate for 3-2-1, the clock runs
// from GO, a reset goes to the last gate passed, and K starts again. Flying
// through the first gate without K times laps as practice.
//
// N starts recording a flight, and N again ends it: the gates are placed along
// it, closer together in the turns. Or mark them yourself:
//
// N starts recording a new race and N again saves it. Each press of M, or
// each flick of the mark switch ([Race] MarkSwitch, AUX3 by default), drops a
// gate where the drone is, across the way it flies, climbing or diving too. U removes the last gate.
// E instead of N drops a last gate there and saves a point to point race,
// which finishes at that gate. L cycles through the saved races in
// <game>\fpv-data\races and off. The first gate is the start. On a circuit it
// is also the finish line: a lap is every gate in order and back to it, and
// the race is [Race] Laps laps (0: endless practice).
//
// A freestyle challenge is a track too. J records one: every trick that lands
// (trick_rules.h) becomes a zone where it was flown, the mark switch adds gates
// to fly through, and J again saves it, with your score as the one to beat. Who
// flies it does the same tricks in the same places, against the clock and for
// points.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "libfpv.h"
#include "trick_rules.h"

namespace race {

// Script thread, every flight tick: keys, the mark switch, gate crossings and
// the gate markers. `keys` is false while the overlay owns the keyboard.
void tick(const fpv_frame &frame, bool keys);

// Before tick(): the tricks that landed, and the score since GO or since the recording began.
void note_tricks(const std::vector<tricks::Landed> &landed, int score);
// A challenge or its recording began: true once, the score starts at zero.
bool take_new_run();
// A lap of a track without tricks is flown: no combos on the screen.
bool racing();

// A trick zone to draw: a ball around it with the trick's name. Any thread.
struct Zone {
    float pos[3], radius;
    int trick;
    bool next;  // false: the one after it
};
std::vector<Zone> zones();

// The quad was put somewhere else (a reset). Practice starts again at the first
// gate; a race goes on.
void restart();

// A place and the way to face there (radians, GTA's heading).
struct Place {
    float pos[3];
    float heading;
};
// K or the tab asked for the start: true once, with the place to hold the quad.
bool take_start(Place *place);
// The tab asked for a start while nobody flies: the drone launches for it.
bool start_wanted();
// The quad is on its start pad and the ground there is loaded: 3-2-1.
void at_start();
// Until GO the quad stays on the pad.
bool holding();
// Where a reset goes in a race: the last gate passed, or the start (`start`
// true), facing the next gate. False outside a race.
bool reset_place(Place *place, bool *start);

// A ring to draw around a gate. Any thread.
struct Ring {
    float pos[3];
    float heading, pitch, radius;  // radians, radians up from level, metres
    unsigned char r, g, b, a;
    // The chevron points to the next gate, in the ring's plane: right and up,
    // a unit vector. Straight up for a gate straight ahead. 0, 0: no chevron.
    float point[2];
};
std::vector<Ring> rings();

// The flight ends: the ghost goes. Script thread.
void stop();

// What the race display shows; empty parts are left out. Any thread.
struct Hud {
    bool show = false;
    char big = 0;                  // the countdown: '3', '2', '1', 'G' for go!
    float big_age = 0;             // seconds since it came up
    std::string title;             // "FINISHED", "RECORDING"
    std::string clock, gate, lap;  // "01:06.252", "GATE 3/7", "LAP 1/3"
    std::string tag, tag_value;    // "BEST", "00:58.120"
    std::string hint;
    bool new_best = false;
    int trick = 0;  // do this one now
};
Hud hud();

// [Race] AutoGates: how many gates a recorded flight gets, 0: as many as fit.
// Changed right after a recording, its gates are placed again. Any thread.
int auto_gates();
void set_auto_gates(int gates);

// [Race] Laps, shown in the tab. Any thread.
int laps();
void set_laps(int laps);

// Tracks to share. A track's id comes from its gates, so a renamed copy keeps
// its id, and personal bests (fpv-data/races/bests.txt) and the best lap's
// ghost (fpv-data/races/ghosts/<id>.ghost) follow the course, not the file.
struct TrackInfo {
    bool loaded = false;
    std::string file;
    char name[64] = {}, author[64] = {};
    char id[9] = {};  // the first 8 hex digits
    bool point_to_point = false;
    int gates = 0;
    double best_lap = 0;  // personal best lap (point to point: run), 0 none
    bool has_ghost = false;
    int tricks = 0;          // more than 0: a freestyle challenge
    int target = 0, best_score = 0;
};
TrackInfo track();
// The saved tracks, for the lists: the player's own, then those from players,
// the newest one last. Reads the files.
struct TrackRow {
    std::string file, name, author, area;
    int gates = 0;
    float metres = 0, start[3] = {};
    bool point_to_point = false, loaded = false;
    bool shipped = false;  // from players: no new name, not deleted, not sent
    bool has_spot = false; // it says where the pilot stands
    bool sent = false;     // went into a form on GitHub already
    double best_lap = 0;
    int tricks = 0, target = 0, best_score = 0;  // as in TrackInfo
};
std::vector<TrackRow> tracks();
// A newer list of the tracks from players (online.h). How many tracks are new,
// or -1: this is no list.
int take_list(const std::string &text);
// The player stands where the pilot of this track belongs. Says what happened.
std::string put_pilot(const std::string &file);
void load_track(const std::string &file);
void start_track();  // the loaded one
bool recording();
// No track any more, for a lesson of the trick trainer. False while one is recorded.
bool close_track();
// The menu's button for the record keys. Any thread.
void ask_recording(bool freestyle);
// The file of a recording that was just saved, once: the menu asks for a name.
std::string take_saved();
bool rename_track(const std::string &file, const std::string &name);
bool delete_track(const std::string &file);  // moves it to races\\deleted
std::string author();  // [Race] Author: your name on the tracks you record
void set_author(const char *name);
bool copy_track(const std::string &file);  // to the clipboard as one line of text
std::string paste_track();  // tracks from the clipboard: saved, loaded; says what happened
std::string add_tracks(const std::string &text);  // the same from a text
// Opens the form on GitHub in the browser, with as many of these tracks as fit
// in it. The player reads it there and sends it, or not: the mod sends nothing.
std::string submit_tracks(const std::vector<std::string> &files);
extern void (*open_url)(const std::string &url);  // a test looks at it

// [Race] Ghost, GhostAlpha, GhostColor, GhostGlow: the best lap's ghost flies
// along, see-through, with a halo and a light in its colour. Any thread.
struct GhostLook {
    bool on = true;
    int alpha = 200;  // 0 invisible .. 255 solid
    float color[3] = {0, 0.86f, 1};
    bool glow = true;
};
GhostLook ghost();
void set_ghost(const GhostLook &look, bool save);

}  // namespace race
