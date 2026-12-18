#include "gamehud.h"

#include <algorithm>
#include <string>

#include "image.h"
#include "log.h"

namespace gamehud {
namespace {

// The game's UI contexts (its eUIContext): HUD parts show or hide by the ones
// that are on. Every drone script of the game sets them through a handle.
constexpr uint32_t kUsingDrone = 0x93C54ABE;  // joaat("ui_ctx_player_using_drone")
constexpr uint32_t kRacing = 0x470856A7;      // no known name; on from GO to the finish, and in the free drone

// What the scripts' own calls end in. Both lock the list they change.
using ActivateFn = bool (*)(int *handle, uint32_t context, uint32_t on);  // handle -1: gets a new one
using ReleaseFn = void (*)(int handle);                                   // drops all of the handle's contexts
constexpr uint32_t kActivate = 0x450A00, kRelease = 0x3888B0, kManager = 0xA02D008;
constexpr uint8_t kActivateBytes[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20, 0x8b, 0x39, 0x44, 0x89, 0xc3,
                                      0x89, 0xd6, 0x83, 0xff, 0xff, 0x75, 0x0a, 0x48, 0x89, 0xcf, 0xe8, 0x05};
constexpr uint8_t kReleaseBytes[] = {0x89, 0xca, 0x48, 0x8b, 0x0d, 0x4f, 0x47, 0xca, 0x09, 0xe9, 0xc2, 0x0d, 0xea, 0x04};

const char *const kNames[] = {"the game's normal HUD", "drone HUD (race countdown)", "drone race HUD"};
int g_want = -1;  // [View] GameHud, -1: not read yet
int g_on = 0;     // what the game has from us now
int g_handle = -1;

std::string ini_path() { return fpvlog::mod_dir() + "\\ViceCityFPV.ini"; }

void read() {
    if (g_want < 0) g_want = std::clamp(int(GetPrivateProfileIntA("View", "GameHud", 2, ini_path().c_str())), 0, 2);
}

}  // namespace

void tick(bool flying) {
    read();
    const int want = flying ? g_want : 0;
    if (want == g_on) return;
    static const auto activate = reinterpret_cast<ActivateFn>(image::at(kActivate, kActivateBytes));
    static const auto release = reinterpret_cast<ReleaseFn>(image::at(kRelease, kReleaseBytes));
    const bool ready = activate && release && *reinterpret_cast<void **>(static_cast<uint8_t *>(getGameBase()) + kManager);
    if (ready) {
        if (g_on) release(g_handle);
        g_handle = -1;
        bool ok = want == 0 || activate(&g_handle, kUsingDrone, 1);
        if (want == 2) ok = activate(&g_handle, kRacing, 1) && ok;
        fpvlog::write("hud: %s%s", kNames[want], ok ? "" : " (the game refused)");
    } else {
        fpvlog::write("hud: not in this game build, the game's HUD stays");
    }
    g_on = want;
}

const char *next() {
    read();
    g_want = (g_want + 1) % 3;
    WritePrivateProfileStringA("View", "GameHud", std::to_string(g_want).c_str(), ini_path().c_str());
    return kNames[g_want];
}

}  // namespace gamehud
