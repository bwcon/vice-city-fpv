#include "keys.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "log.h"
#include "shv.h"

namespace keys {
namespace {

struct Info {
    const char *ini;    // the [Keys] entry
    const char *label;  // shown in the tab
    int fallback;
};
const Info kActions[ActionCount] = {
    {"Launch", "Launch / land", VK_F3},
    {"Camera", "Camera view", 'C'},
    {"Respawn", "Respawn", 'R'},
    {"MovePlayer", "Move player here", 'Y'},
    {"OsdStyle", "OSD: analog / HD / O4 style", 'O'},
    {"Goggles", "Goggles bezel", 'G'},
    {"NewProps", "New props", 'P'},
    {"RaceRecord", "Race: record / save", 'N'},
    {"RaceGate", "Race: mark gate", 'M'},
    {"RaceUndo", "Race: undo gate", 'U'},
    {"RaceFinish", "Race: finish here", 'E'},
    {"RaceNext", "Race: close / open the track", 'L'},
    {"Headlights", "Headlights: flood / spot / wide / off-road / off", 'H'},
    {"RaceStart", "Race: start / start again", 'K'},
    {"Tracks", "Menu", VK_F1},
    {"Calm", "People reactions: on / off", VK_MULTIPLY},
    {"Freestyle", "Freestyle: record a challenge / save", 'J'},
};

std::atomic<int> g_vk[ActionCount];
std::atomic<bool> g_read{false};

std::string ini_path() { return fpvlog::mod_dir() + "\\ViceCityFPV.ini"; }

// The key names this file writes; a name not listed is "VK<code>".
struct Name {
    int vk;
    const char *name;
};
const Name kNames[] = {
    {VK_F1, "F1"},   {VK_F2, "F2"},   {VK_F3, "F3"},   {VK_F4, "F4"},   {VK_F5, "F5"},       {VK_F6, "F6"},
    {VK_F7, "F7"},   {VK_F8, "F8"},   {VK_F9, "F9"},   {VK_F10, "F10"}, {VK_F11, "F11"},     {VK_F12, "F12"},
    {VK_INSERT, "Insert"}, {VK_DELETE, "Delete"}, {VK_HOME, "Home"}, {VK_END, "End"}, {VK_PRIOR, "Page Up"},
    {VK_NEXT, "Page Down"}, {VK_OEM_3, "`"}, {VK_PAUSE, "Pause"}, {VK_SCROLL, "Scroll Lock"},
    {VK_NUMPAD0, "Num 0"}, {VK_NUMPAD1, "Num 1"}, {VK_NUMPAD2, "Num 2"}, {VK_NUMPAD3, "Num 3"},
    {VK_NUMPAD4, "Num 4"}, {VK_NUMPAD5, "Num 5"}, {VK_NUMPAD6, "Num 6"}, {VK_NUMPAD7, "Num 7"},
    {VK_NUMPAD8, "Num 8"}, {VK_NUMPAD9, "Num 9"}, {VK_MULTIPLY, "Num *"}, {VK_ADD, "Num +"},
    {VK_SUBTRACT, "Num -"}, {VK_DIVIDE, "Num /"}, {VK_DECIMAL, "Num ."},
};

int parse(const char *s) {
    for (const Name &n : kNames)
        if (lstrcmpiA(s, n.name) == 0) return n.vk;
    if (s[0] && !s[1] && ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= '0' && s[0] <= '9'))) return s[0];
    if (s[0] >= 'a' && s[0] <= 'z' && !s[1]) return s[0] - 'a' + 'A';
    if ((s[0] == 'V' || s[0] == 'v') && (s[1] == 'K' || s[1] == 'k')) return std::atoi(s + 2);
    return 0;
}

void save(Action a) {
    WritePrivateProfileStringA("Keys", kActions[a].ini, name(g_vk[a]), ini_path().c_str());
}

void read_once() {
    if (g_read.exchange(true)) return;
    // every name this file writes reads back as its own key
    for (int vk = 1; vk < 256; ++vk)
        if (parse(name(vk)) != vk) fpvlog::write("keys: the name of key %d (%s) does not read back", vk, name(vk));
    const std::string ini = ini_path();
    for (int i = 0; i < ActionCount; ++i) {
        char buf[32];
        GetPrivateProfileStringA("Keys", kActions[i].ini, "", buf, sizeof buf, ini.c_str());
        int vk = buf[0] ? parse(buf) : 0;
        bool blocked = false;
        if (vk && owner(vk, &blocked) && blocked) {
            fpvlog::write("keys: %s=%s belongs to %s: back to %s", kActions[i].ini, buf, owner(vk, &blocked),
                          name(kActions[i].fallback));
            vk = 0;
        }
        g_vk[i] = vk ? vk : kActions[i].fallback;
        if (!vk) save(Action(i));  // the file documents every key
    }
}

}  // namespace

int vk(Action a) {
    read_once();
    return g_vk[a];
}

bool set(Action a, int key, const char **why) {
    read_once();
    bool blocked = false;
    const char *who = owner(key, &blocked);
    if (why) *why = who;
    if (blocked || key <= 0 || key > 255) return false;
    g_vk[a] = key;
    save(a);
    fpvlog::write("keys: %s = %s", kActions[a].ini, name(key));
    return true;
}

void reset() {
    read_once();
    for (int i = 0; i < ActionCount; ++i) {
        g_vk[i] = kActions[i].fallback;
        save(Action(i));
    }
}

const char *label(Action a) { return kActions[a].label; }

const char *name(int vk) {
    for (const Name &n : kNames)
        if (n.vk == vk) return n.name;
    // a text of its own per key: several are used in one line
    static char texts[256][8];
    if (vk < 0 || vk > 255) return "?";
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) texts[vk][0] = char(vk);
    else std::snprintf(texts[vk], sizeof texts[vk], "VK%d", vk);
    return texts[vk];
}

const char *owner(int vk, bool *blocked) {
    *blocked = true;
    switch (vk) {
        case VK_F2: return "the game runner (mouse release, in some builds)";
        case VK_F6: return "the game runner (mouse release)";
        case VK_F7: return "the game runner (first-person view)";
        case VK_F9: return "the game runner (performance panel)";
        case VK_F10: return "the game runner (settings menu)";
        case VK_INSERT: return "ViceHook (reloads every plugin)";
        case VK_OEM_3: return "ViceHook (its console)";
        case VK_ESCAPE: return "the game (pause)";
    }
    *blocked = false;
    switch (vk) {
        case VK_F4: return "Kerosene (Ghost Observer, by default)";
        case VK_F5: return "Kerosene (its menu, by default)";
        case VK_F8: return "Kerosene (clean recording, by default)";
        case VK_F11: return "Kerosene (noclip, by default)";
        case VK_F12: return "Kerosene (first person, by default)";
    }
    return nullptr;
}

namespace {
bool g_vh_press[256];
bool g_listening = false;
std::atomic<int> g_last_press{0};
void on_key(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    if (key < 256 && !isUpNow && !wasDownBefore) g_vh_press[key] = true, g_last_press = int(key);
}
}  // namespace

void listen() {
    if (g_listening) return;
    keyboardHandlerRegister(&on_key);
    g_listening = true;
}

int last_press() { return g_last_press.exchange(0); }

void forget() {
    if (!g_listening) return;
    keyboardHandlerUnregister(&on_key);
    g_listening = false;
}

bool merge_press(int vk, bool seen) {
    static DWORD last[256];  // when this key last counted
    if (vk <= 0 || vk >= 256) return seen;
    const bool vh = g_vh_press[vk];
    g_vh_press[vk] = false;
    const DWORD now = GetTickCount();
    if (!seen && !vh) return false;
    if (now - last[vk] < 250) return false;  // the other source's copy of a press just counted
    if (vh && !seen) fpvlog::write("key %s: seen by ViceHook only", name(vk));
    last[vk] = now;
    return true;
}

void end_tick() {
    for (bool &p : g_vh_press) p = false;
}

}  // namespace keys
