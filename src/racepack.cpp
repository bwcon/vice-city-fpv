#include "racepack.h"

#include <windows.h>

#include <string>

#include "log.h"
#include "shv.h"

namespace racepack {
namespace {

constexpr uint32_t joaat(const char *s) {
    uint32_t h = 0;
    for (; *s; ++s) h += uint8_t(*s), h += h << 10, h ^= h >> 6;
    h += h << 3, h ^= h >> 11;
    return h + (h << 15);
}
static_assert(joaat("americasstory000") == 0x54C15720);

constexpr uint64_t kLoad = 0x7191C011FD1040FDull;    // _LOAD_GAMEMODE_CONTENT (pack, item, requester)
constexpr uint64_t kUnload = 0xB0584804833510A0ull;  // _UNLOAD_GAMEMODE_CONTENT, the same
constexpr uint64_t kActive = 0x7A6B9C85D0AEC247ull;  // _IS_GAMEMODE_CONTENT_ACTIVE (pack, item, false)
constexpr uint32_t kPack = joaat("americasstory000");

// What the race script loads at its start, for the vans' free flight too. Its
// _1stperson twin belongs to the game's own drone view, which the mod replaces.
constexpr uint32_t kItem = joaat("general_optimization_dronerace");

bool g_asked = false;
int g_want = -1;       // [View] RacePack, -1: not read yet
int g_check_ticks = 0;  // until the log says whether the game took it

std::string ini_path() { return fpvlog::mod_dir() + "\\ViceCityFPV.ini"; }

}  // namespace

bool on() {
    if (g_want < 0) g_want = GetPrivateProfileIntA("View", "RacePack", 1, ini_path().c_str()) != 0;
    return g_want;
}

void tick(bool flying) {
    static const bool there = nativeExists(kLoad) && nativeExists(kUnload) && nativeExists(kActive);
    if (!there) return;
    if (const bool want = flying && on(); want != g_asked) {
        const bool ok = vh::invoke<bool>(want ? kLoad : kUnload, kPack, kItem, 0);
        g_asked = want;
        g_check_ticks = 100;
        fpvlog::write("race pack: %s%s", want ? "asked for" : "given back", ok ? "" : " (the game said no)");
    }
    if (g_check_ticks > 0 && --g_check_ticks == 0)
        fpvlog::write("race pack: active in the game: %d", vh::invoke<bool>(kActive, kPack, kItem, false));
}

const char *toggle() {
    g_want = !on();
    WritePrivateProfileStringA("View", "RacePack", g_want ? "1" : "0", ini_path().c_str());
    return g_want ? "Race pack ON: the game draws less" : "Race pack OFF";
}

}  // namespace racepack
