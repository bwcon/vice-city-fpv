// Small cards at the top right, in the menu's look, for what the mod tells the player: they slide in, stay 4 s, and
// at most 3 stack. Without ReShade nothing draws them, so then the text goes to the game's own notification.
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
};
constexpr size_t kMost = 3;
constexpr ULONGLONG kShowMs = 4000, kBadgeMs = 2000;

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
    if (g_cards.size() > kMost) g_cards.pop_back();
}

// Every frame, after menu::draw(). Render thread only. It lives in menu.cpp: it draws with the menu's brush.
void draw(reshade::api::effect_runtime *runtime);

}  // namespace toast
