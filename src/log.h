#pragma once

#include <string>

namespace fpvlog {

// The mod's folder: where ViceCityFPV.asi is (LarpCity's mods folder), with
// its ini, log, data and libfpv.dll. The game's own folder is elsewhere.
std::string mod_dir();

// Appends a timestamped line to ViceCityFPV.log in the mod's folder.
void write(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

}  // namespace fpvlog
