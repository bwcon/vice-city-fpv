#pragma once

#include <string>

namespace fpvlog {

// The mod's folder, mods\ViceCityFPV beside ViceCityFPV.asi: the core, its
// ini, log, data and libfpv.dll. (LarpCity loads every .dll directly in mods
// as a mod of its own, and none in its subfolders.)
std::string mod_dir();

// Appends a timestamped line to ViceCityFPV.log in the mod's folder.
void write(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// [Debug] Trace=1: the drone's place, impacts and probes too, many lines.
bool trace();

}  // namespace fpvlog
