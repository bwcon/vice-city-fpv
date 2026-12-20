// Small cards at the top right, in the menu's look, for what the mod tells the player: they slide in, stay 4 s, and
// at most 3 stack, the oldest at the top. Cards of other mods can be there too: they share a list of places. Without ReShade nothing draws them, so then the text goes to the game's own notification.
#pragma once

#include <windows.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <string>

#include "main.h"  // ViceHook's showNotification

namespace reshade::api {
struct effect_runtime;
}

namespace toast {

enum Kind {
    Info, Warn, Good,  // a card; its bar: pink to orange, amber, teal
    // A badge like the trick tags instead, at the top in the middle, 2 s, one at a time: a slanted sticker in this
    // colour. Its text's first line is on the sticker, a second line (after '\n') under it.
    BadgeTeal, BadgeOrange, BadgePink, BadgeCyan
};

struct Card {
    std::string text;
    int kind;
    ULONGLONG at;  // GetTickCount64 when it came
    int place = -1;  // of places(), once it is drawn
};
constexpr size_t kMost = 3;
constexpr ULONGLONG kShowMs = 4000, kBadgeMs = 2000;

// The places of the cards of all mods in this game, so that none covers another: each card stands under the older ones. The
// layout is shared with HUD Meters and Mission Replay: change it only together with them.
struct Place {
    volatile LONG64 until;  // GetTickCount64 when the card goes. In the past: the place is free
    volatile LONG64 since;  // when it came
    float height;           // with the gap under it, on a screen of 1080 lines
    float spare;
};
static_assert(sizeof(Place) == 24);
constexpr int kPlaces = 16;
inline Place *places() {
    static Place *const all = [] {
        static Place own[kPlaces];  // without the shared memory: only our cards
        const std::string name = "Local\\ViceCityModCards." + std::to_string(GetCurrentProcessId());
        // neither is closed: the places live as long as the game
        const HANDLE map = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof own, name.c_str());
        void *const at = map ? MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof own) : nullptr;
        return at ? static_cast<Place *>(at) : own;
    }();
    return all;
}
inline void take_place(Card &c, LONG64 now, float height) {
    Place *const all = places();
    for (int i = 0; i < kPlaces && c.place < 0; ++i) {
        const LONG64 old = all[i].until, until = LONG64(c.at + kShowMs);
        if (old > now || InterlockedCompareExchange64(&all[i].until, until, old) != old) continue;
        all[i].since = LONG64(c.at), all[i].height = height, c.place = i;
    }
}
inline void leave_place(const Card &c) {
    if (c.place >= 0) InterlockedCompareExchange64(&places()[c.place].until, 0, LONG64(c.at + kShowMs));  // only if it is still ours
}
// The heights of the older cards, from whichever mod.
inline float above(const Card &c, LONG64 now) {
    const Place *const all = places();
    float sum = 0;
    for (int i = 0; i < kPlaces; ++i) {
        const LONG64 since = all[i].since, mine = LONG64(c.at);
        if (i != c.place && all[i].until > now && (since < mine || (since == mine && i < c.place))) sum += all[i].height;
    }
    return sum;
}

inline std::mutex g_mutex;
inline std::deque<Card> g_cards;  // the newest first
inline Card g_badge{"", 0, 0};    // the badge, if its text is not empty
inline std::atomic<ULONGLONG> g_drawn{0};  // the last frame that drew them

// Any thread.
inline void show(const std::string &text, int kind = Info) {
    const ULONGLONG now = GetTickCount64();
    if (now - g_drawn > 1000) {
        std::string line = text;
        if (const size_t nl = line.find('\n'); nl != std::string::npos) line.replace(nl, 1, ": ");
        return showNotification(line.c_str());
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (kind >= BadgeTeal) return void(g_badge = {text, kind, now});
    g_cards.push_front({text, kind, now});
    if (g_cards.size() > kMost) leave_place(g_cards.back()), g_cards.pop_back();
}

// Every frame, after menu::draw(). Render thread only. It lives in menu.cpp: it draws with the menu's brush.
void draw(reshade::api::effect_runtime *runtime);

}  // namespace toast
