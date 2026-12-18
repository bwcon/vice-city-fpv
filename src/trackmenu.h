// The lists of saved tracks and freestyle challenges: which ones, and in which order. The main menu shows them
// (menu.cpp, the pages TrackList and TrackPage). Script fiber only.
#pragma once

#include <string>
#include <vector>

#include "race.h"

namespace trackmenu {

enum Tab { MyTracks, PlayersTracks, MyChallenges, PlayersChallenges };
enum Sort { Newest, Nearest, Shortest, ByName, SortCount };

struct List {
    int tab = MyTracks, sort = Newest;  // the sort and the search: only for the lists from players
    std::string search;
    std::vector<race::TrackRow> rows;

    bool from_players() const { return tab & 1; }
    bool freestyle() const { return tab & 2; }
    void refresh();  // reads the files again
    const race::TrackRow *find(const std::string &file) const;
    float away(const race::TrackRow &r) const;  // metres from the drone or the player to its start
    std::vector<std::string> unsent() const;
    // Opens the form on GitHub with the new ones; with all of them if none is new, for a player who closed the form.
    std::string submit();

private:
    float here_[2] = {};
};

// Empty if the own tracks can run here, or why not.
std::string why_no_race();

// This was a menu with its own keys and window. menu::busy() and menu::holds() answer for its pages now.
// ponytail: only for core.cpp and drone.cpp, delete these four with their calls there.
inline void tick() {}
inline void forget() {}
inline bool busy() { return false; }
inline bool holds() { return false; }

}  // namespace trackmenu
