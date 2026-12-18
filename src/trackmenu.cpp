#include "trackmenu.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>

#include "drone.h"
#include "keys.h"
#include "shv.h"

namespace trackmenu {
namespace {

std::string lower(std::string s) {
    for (char &c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}

// Every word of the search is in the name, the author or the area.
bool fits(const race::TrackRow &r, const std::string &search) {
    const std::string all = lower(r.name + " " + r.author + " " + r.area), words = lower(search) + " ";
    for (size_t at = 0, end; (end = words.find(' ', at)) != std::string::npos; at = end + 1)
        if (all.find(words.substr(at, end - at)) == std::string::npos) return false;
    return true;
}

}  // namespace

void List::refresh() {
    if (float at[3]; drone::position(at)) {
        here_[0] = at[0], here_[1] = at[1];
    } else {
        const shv::Vec3 p = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), false);
        here_[0] = p.x, here_[1] = p.y;
    }
    rows.clear();
    for (const race::TrackRow &r : race::tracks())
        if (r.shipped == from_players() && (r.tricks > 0) == freestyle() && (!from_players() || fits(r, search))) rows.push_back(r);
    if (!from_players()) return;
    std::reverse(rows.begin(), rows.end());  // the newest one is the last in the list
    if (sort != Newest)
        std::stable_sort(rows.begin(), rows.end(), [this](const race::TrackRow &a, const race::TrackRow &b) {
            return sort == Nearest ? away(a) < away(b) : sort == Shortest ? a.metres < b.metres : lower(a.name) < lower(b.name);
        });
}

const race::TrackRow *List::find(const std::string &file) const {
    for (const race::TrackRow &r : rows)
        if (r.file == file) return &r;
    return nullptr;
}

float List::away(const race::TrackRow &r) const { return std::hypot(r.start[0] - here_[0], r.start[1] - here_[1]); }

std::vector<std::string> List::unsent() const {
    std::vector<std::string> files;
    for (const race::TrackRow &r : rows)
        if (!r.shipped && !r.sent) files.push_back(r.file);
    return files;
}

std::string List::submit() {
    std::vector<std::string> files = unsent();
    if (files.empty())
        for (const race::TrackRow &r : rows) files.push_back(r.file);
    if (!files.empty()) return race::submit_tracks(files);
    return std::string("You have no ") + (freestyle() ? "challenges" : "tracks") + " yet. Fly, and press " +
           keys::name(keys::vk(freestyle() ? keys::Freestyle : keys::RaceRecord)) + " to record one.";
}

std::string why_no_race() {
    if (race::recording()) return "End your recording first.";
    if (drone::active() && !drone::own_tracks()) return "This is one of the game's own races. End it first.";
    return "";
}

}  // namespace trackmenu
