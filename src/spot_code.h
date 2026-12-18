// A saved spot as text: the share code, the line, and the GitHub form that
// submits it. Pure functions, also built by tests/spot_check.cpp.
// tools/spots/spots.py reads the same code: change both together.
#pragma once

#include "track.h"

namespace spot_code {

struct Spot {
    float x, y, z, heading;  // metres; degrees, the game's: 0 north, 90 west
    std::string name;
    std::string author, note;  // a spot from players; an own spot has neither
};

// ---- The share code: "VS1." and base64url of zigzag varints: flags (1: a
// note follows), x, y and z in 0.1 m, the heading in whole degrees (-180 to
// 180); with a note, its length and its letters (clean_name's). Then 3 bytes
// that show a damaged code, as in VF1. The place is what the id is made of.
constexpr char kCodeMark[] = "VS1.";
constexpr char kListMark[] = "# Vice City FPV spots";  // the first line of a list
constexpr long kMaxTenths = 10000000;

inline long tenths(float v) { return std::lround(std::atof(race::id_number(v, 1).c_str()) * 10); }

// The same place gives the same id, whatever its name: FNV-1a over x y z to 0.1 m.
inline std::string spot_id(const Spot &s) {
    uint64_t h = 1469598103934665603ull;
    for (char c : race::id_number(s.x, 1) + " " + race::id_number(s.y, 1) + " " + race::id_number(s.z, 1)) h = (h ^ uint8_t(c)) * 1099511628211ull;
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)h);
    return buf;
}

inline std::string encode(const Spot &s) {
    std::string b;
    auto put = [&](long v) {
        uint32_t u = uint32_t(v) << 1 ^ uint32_t(v < 0 ? -1 : 0);
        for (; u > 127; u >>= 7) b += char((u & 127) | 128);
        b += char(u);
    };
    const std::string note = race::clean_name(s.note);
    put(note.empty() ? 0 : 1);
    put(tenths(s.x)), put(tenths(s.y)), put(tenths(s.z));
    put(std::lround(std::remainder(s.heading, 360.0f)));
    if (!note.empty()) put(long(note.size())), b += note;
    const uint32_t check = race::code_check(b);
    for (int i = 0; i < 3; ++i) b += char(check >> (8 * i) & 255);
    static const char kSet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out = kCodeMark;
    uint32_t bits = 0;
    int have = 0;
    for (char c : b) {
        bits = bits << 8 | uint8_t(c), have += 8;
        while (have >= 6) have -= 6, out += kSet[bits >> have & 63];
    }
    if (have) out += kSet[bits << (6 - have) & 63];
    return out;
}

// `code` with or without text after it. False: no code, or damaged. Leaves
// name and author as they were.
inline bool decode(const std::string &code, Spot &out) {
    if (code.rfind(kCodeMark, 0) != 0) return false;
    std::string b;
    uint32_t bits = 0;
    int have = 0;
    for (size_t i = sizeof kCodeMark - 1; i < code.size(); ++i) {
        const char c = code[i];
        const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '-' ? 62 : c == '_' ? 63 : -1;
        if (v < 0) break;
        bits = bits << 6 | uint32_t(v), have += 6;
        if (have >= 8) have -= 8, b += char(bits >> have & 255);
    }
    if (b.size() < 8) return false;
    uint32_t check = 0;
    for (int i = 0; i < 3; ++i) check |= uint32_t(uint8_t(b[b.size() - 3 + i])) << (8 * i);
    b.resize(b.size() - 3);
    if (check != race::code_check(b)) return false;
    size_t at = 0;
    bool ok = true;
    auto get = [&]() -> long {
        uint32_t u = 0;
        for (int shift = 0; shift < 35; shift += 7) {
            if (at >= b.size()) break;
            const uint8_t c = uint8_t(b[at++]);
            u |= uint32_t(c & 127) << shift;
            if (c < 128) return long(int32_t(u >> 1 ^ (0u - (u & 1))));
        }
        ok = false;
        return 0;
    };
    const long flags = get(), x = get(), y = get(), z = get(), heading = get();
    if (!ok || (flags != 0 && flags != 1) || std::labs(x) > kMaxTenths || std::labs(y) > kMaxTenths || std::labs(z) > kMaxTenths || std::labs(heading) > 180) return false;
    std::string note;
    if (flags) {
        const long n = get();
        if (!ok || n < 1 || n > long(race::kNameMax) || at + size_t(n) != b.size()) return false;
        note = b.substr(at, size_t(n)), at += size_t(n);
        if (note != race::clean_name(note)) return false;
    }
    if (at != b.size()) return false;
    out.x = x / 10.0f, out.y = y / 10.0f, out.z = z / 10.0f, out.heading = float(heading), out.note = note;
    return true;
}

// One line of the form, and of the clipboard: "Roof of the mall | by Sam | Vice Beach | VS1.…".
// The code, the name and the author count, the area is for people.
inline std::string share_line(const Spot &s) {
    const std::string name = race::clean_name(s.name), author = race::clean_name(s.author);
    return (name.empty() ? "Spot" : name) + " | by " + (author.empty() ? "-" : author) + " | " + race::area_of(s.x, s.y) + " | " + encode(s) + "\n";
}

// Every spot in a text: share lines, or bare codes (no name then).
inline std::vector<Spot> parse_all(const std::string &text) {
    std::vector<Spot> all;
    for (size_t at = 0; (at = text.find(kCodeMark, at)) != std::string::npos; ++at) {
        Spot s{};
        if (!decode(text.substr(at, text.find_first_of(" \r\n", at) - at), s)) continue;
        const size_t line = text.rfind('\n', at) == std::string::npos ? 0 : text.rfind('\n', at) + 1;
        const std::string before = text.substr(line, at - line);
        const size_t bar = before.find('|');
        if (bar != std::string::npos) {
            s.name = race::clean_name(before.substr(0, bar));
            const size_t by = before.find("by ", bar), end = before.find('|', bar + 1);
            if (by != std::string::npos && end != std::string::npos && by < end) s.author = race::clean_name(before.substr(by + 3, end - by - 3));
            if (s.author == "-") s.author.clear();
        }
        all.push_back(std::move(s));
    }
    return all;
}

// The address of the form (.github/ISSUE_TEMPLATE/spots.yml) with the first
// `used` of the lines in it: as many as fit. A line always fits.
inline std::string submit_url(const std::string &repo, const std::string &version, const std::vector<std::string> &lines, size_t &used) {
    used = 0;
    if (lines.empty()) return "";
    const std::string head = repo + "/issues/new?template=spots.yml&version=" + race::url_encode(version) + "&title=", mid = "&spots=";
    std::string body;
    for (const std::string &line : lines) {
        const std::string more = race::url_encode(line);
        if (used && head.size() + mid.size() + 110 + body.size() + more.size() > race::kUrlMax) break;
        body += more, ++used;
    }
    const std::string title = "[Spots] " + (used > 1 ? std::to_string(used) + " spots" : lines[0].substr(0, lines[0].find(" |")));
    return head + race::url_encode(title) + mid + body;
}

}  // namespace spot_code
