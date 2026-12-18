#include "radio.h"

#include <windows.h>

#include <cstdio>
#include <mutex>

#include "keys.h"
#include "log.h"
#include "shv.h"

namespace radio {
namespace {

constexpr int kRadioOff = 255;
constexpr DWORD kNoticeMs = 2500;

bool g_on = false;
int g_station = -1;  // last station picked while flying, kept across flights

std::mutex g_notice_mutex;
char g_notice[96];
DWORD g_notice_until = 0;

bool game_has_focus() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

// Edge-detected key press; the first reading of each key is only a baseline.
bool key_pressed(int vk) {
    static bool was_down[256], seen[256];
    bool down = game_has_focus() && (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool pressed = seen[vk] && down && !was_down[vk];
    was_down[vk] = down;
    seen[vk] = true;
    return keys::merge_press(vk, pressed);
}

}  // namespace

// ponytail: Vice City has no mobile radio natives in ViceHook's table yet
// (SET_MOBILE_RADIO_ENABLED_DURING_GAMEPLAY and its kin): no radio while flying.
void start() {}
void stop() {}
void tick(bool) {}

bool notice(char *out, size_t size) {
    std::lock_guard<std::mutex> lock(g_notice_mutex);
    if (!g_notice_until || GetTickCount() > g_notice_until) return false;
    std::snprintf(out, size, "%s", g_notice);
    return true;
}

}  // namespace radio
