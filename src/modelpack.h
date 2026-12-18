// Puts the mod's own model files together on the player's computer. The
// download has drone.pack: our meshes and pictures, and a recipe that says
// which bytes come from three small files of the player's own game. vicerpf
// (MIT) reads those. No game calls here: any thread.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace modelpack {

using Bytes = std::vector<uint8_t>;

struct File {
    std::string name;
    Bytes data;
};
constexpr int kSources = 2;
struct Pack {
    std::string path[kSources];  // of the files it needs, in the game folder
    uint8_t sha[kSources][32];
    const uint8_t *files = nullptr, *end = nullptr;
    uint32_t count = 0;
};

// Both are false for a damaged pack. The pack points into `bytes`.
bool open(const Bytes &bytes, Pack &pack);
bool apply(const Pack &pack, const Bytes source[kSources], std::vector<File> &out);

void sha256(const Bytes &data, uint8_t out[32]);

// The folder with levels.rpf in it: `first` (the ini), what the launcher gave
// this process, or the launcher's own settings. Empty: not found.
std::filesystem::path find_game(const std::wstring &first);

enum class Result { Nothing, Current, Built, Failed };  // Nothing: no drone.pack
// Makes the files in `folder` from its drone.pack, unless they are current.
// About a second. `text`: what went wrong, or where the game is.
Result build(const std::filesystem::path &folder, const std::filesystem::path &vicerpf, const std::wstring &game, const std::atomic<bool> &quit,
             std::string &text);

}  // namespace modelpack
