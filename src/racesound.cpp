#include "racesound.h"

#include <cstdio>

#include "image.h"
#include "log.h"

namespace racesound {
namespace {

constexpr uint32_t kBank = 0x813EB4E6;  // the drone race's sound bank
constexpr uint64_t kCreateBank = 0x75974C32670BA685ull;  // _AUDIO_SOUNDBANK_CREATE (bank, false) -> handle
constexpr uint64_t kLoadBank = 0xA8423A60990371F0ull;    // _AUDIO_SOUNDBANK_LOAD (handle)
constexpr uint64_t kBankLoaded = 0x89AAC13D88289B4Eull;  // _AUDIO_SOUNDBANK_IS_LOADED (handle) -> bool
constexpr uint64_t kSoundExists = 0xD98399CEB2DD4D4Bull; // _AUDIO_SOUNDBANK_CHECK_SOUND_EXISTS (handle, sound) -> bool

// The engine's "play a sound of a bank", as its race code calls it for a gate.
using PlayFn = void (*)(void *player, uint32_t sound, uint32_t bank, uint32_t, uint32_t, float volume);
constexpr uint32_t kPlay = 0x1D28D60, kPlayer = 0xAB43450;
constexpr uint8_t kPlayBytes[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                                  0x48, 0x81, 0xec, 0x48, 0x04, 0x00, 0x00, 0xc5, 0xf8, 0x29, 0xbc, 0x24};

constexpr uint32_t joaat(const char *s) {
    uint32_t h = 0;
    for (; *s; ++s) h += uint8_t(*s), h += h << 10, h ^= h >> 6;
    h += h << 3, h ^= h >> 11;
    return h + (h << 15);
}
static_assert(joaat("3") == Three && joaat("2") == Two && joaat("1") == One && joaat("go") == Go);

int g_bank = -1;
bool g_loaded = false;

}  // namespace

void tick() {
    if (g_loaded || !nativeExists(kCreateBank) || !nativeExists(kLoadBank) || !nativeExists(kBankLoaded)) return;
    if (g_bank == -1) {
        g_bank = vh::invoke<int>(kCreateBank, kBank, false);
        if (g_bank != -1) vh::invoke<void>(kLoadBank, g_bank);
        return;
    }
    if (!vh::invoke<bool>(kBankLoaded, g_bank)) return;
    g_loaded = true;
    char has[128] = "";
    int n = 0;
    for (Sound s : {Three, Two, One, Go, Gate, Finish, FinishBest})
        n += std::snprintf(has + n, sizeof has - n, " %08X:%d", unsigned(s), vh::invoke<bool>(kSoundExists, g_bank, uint32_t(s)));
    fpvlog::write("race sounds: loaded,%s", has);
}

void play(Sound s) {
    static const auto fn = reinterpret_cast<PlayFn>(image::at(kPlay, kPlayBytes));
    if (fn && g_loaded) fn(static_cast<uint8_t *>(getGameBase()) + kPlayer, s, kBank, 1, 1, 0.0f);
}

}  // namespace racesound
