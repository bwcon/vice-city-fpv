// ReShade's saved windows with one window's dock changed. No game or ReShade
// calls here: tests/gates_check.cpp runs it on its own.
#pragma once
#include <string>

// `all`: lines that each end in a zero byte, "[Window][name]" and then that
// window's values. `dock`: "DockId=0x..." or empty for a window on its own.
inline std::string dock_lines(const std::string &all, const std::string &window, const std::string &dock) {
    std::string out;
    bool ours = false, found = false;
    for (size_t at = 0; at < all.size();) {
        size_t end = all.find('\0', at);
        if (end == std::string::npos) end = all.size();
        const std::string line = all.substr(at, end - at);
        at = end + 1;
        if (line.empty()) continue;
        if (line[0] == '[') ours = line == window, found |= ours;
        else if (ours && line.rfind("DockId=", 0) == 0) continue;
        out += line + '\0';
        if (ours && line[0] == '[' && !dock.empty()) out += dock + '\0';
    }
    if (!found) out += window + '\0' + "Collapsed=0" + '\0' + (dock.empty() ? "" : dock + '\0');
    return out;
}
