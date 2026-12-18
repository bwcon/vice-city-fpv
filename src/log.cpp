#include "log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace fpvlog {

std::string mod_dir() {
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(&mod_dir), &self);
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
    std::string p(path, n);
    std::string dir = p.substr(0, p.find_last_of("\\/"));
    // the loader (ViceCityFPV.asi) is in mods, the core in mods\ViceCityFPV
    std::string last = dir.substr(dir.find_last_of("\\/") + 1);
    return lstrcmpiA(last.c_str(), "ViceCityFPV") == 0 ? dir : dir + "\\ViceCityFPV";
}

void write(const char *fmt, ...) {
    static std::mutex mutex;
    // The loader and the core both write this file, so both append; only the
    // loader starts it afresh.
    static FILE *file = [] {
#ifndef FPVLOG_APPEND
        CreateDirectoryA(mod_dir().c_str(), nullptr);  // mods\\ViceCityFPV, on a first run
        const std::string log = mod_dir() + "\\ViceCityFPV.log";
        MoveFileExA(log.c_str(), (mod_dir() + "\\ViceCityFPV.previous.log").c_str(), MOVEFILE_REPLACE_EXISTING);  // the last run's
        if (FILE *f = std::fopen(log.c_str(), "w")) std::fclose(f);
#endif
        return std::fopen((mod_dir() + "\\ViceCityFPV.log").c_str(), "a");
    }();
    if (!file) return;

    std::lock_guard<std::mutex> lock(mutex);
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::fprintf(file, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list args;
    va_start(args, fmt);
    std::vfprintf(file, fmt, args);
    va_end(args);
    std::fputc('\n', file);
    std::fflush(file);
}

bool trace() {
    static const bool on = GetPrivateProfileIntA("Debug", "Trace", 0, (mod_dir() + "\\ViceCityFPV.ini").c_str()) != 0;
    return on;
}

}  // namespace fpvlog
