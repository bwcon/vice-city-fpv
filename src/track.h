// A track as text: the race file, the share code, and the GitHub form that
// submits it. Pure functions, also built by tests/track_check.cpp.
// tools/tracks/tracks.py reads the same code: change both together.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "areas.h"

namespace race {

struct Gate {
    float x, y, z;
    float heading;  // degrees, the game's: 0 north, 90 west; the way through
    float radius;   // metres
    float pitch = 0;  // degrees, up from level: -90 is flown straight down
    int trick = 0;    // a freestyle challenge: do this trick (tricks::Trick) within the radius. 0: fly through
};

// A race as stored and shared: the gates and how to read them.
struct Track {
    std::vector<Gate> gates;
    bool point_to_point = false;  // the last gate is the finish, not the first
    std::string name, author;
    // Where the pilot stands, for a race van one day: x y z as the game gives a
    // person's place (1 m above the ground), and the way they look in degrees.
    // Not a part of the track's id.
    bool has_spot = false;
    float spot[4] = {};
    int target = 0;  // a freestyle challenge: the author's score, to beat. Not a part of the id
};
// A freestyle challenge is a track with tricks to do on the way.
inline int trick_count(const Track &t) {
    return int(std::count_if(t.gates.begin(), t.gates.end(), [](const Gate &g) { return g.trick != 0; }));
}
constexpr int kMaxTrick = 63, kMaxTarget = 99999999;  // a newer version can have more tricks than this one
constexpr float kSpotMax = 1000;  // metres from the first gate, on the map

// A number as the track's id sees it, without the minus of a "-0.0".
inline std::string id_number(double v, int decimals) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    return buf[0] == '-' && std::atof(buf) == 0 ? buf + 1 : buf;
}

// The same course gives the same id, whatever its name or file: FNV-1a over
// the gates (to 0.1 m) and the mode.
inline std::string track_id(const Track &t) {
    uint64_t h = 1469598103934665603ull;
    auto add = [&](const std::string &s) {
        for (char c : s) h = (h ^ uint8_t(c)) * 1099511628211ull;
    };
    for (const Gate &g : t.gates) {
        add(id_number(g.x, 1) + " " + id_number(g.y, 1) + " " + id_number(g.z, 1) + " " + id_number(g.heading, 0) + " " + id_number(g.radius, 1) + ";");
        // an upright gate keeps the id it had before gates could tilt
        if (const long pitch = std::lround(g.pitch)) add("p" + std::to_string(pitch) + ";");
        if (g.trick) add("t" + std::to_string(g.trick) + ";");
    }
    add(t.point_to_point ? "point_to_point" : "circuit");
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)h);
    return buf;
}

// Metres along the gates; a circuit back to its first one.
inline float track_length(const Track &t) {
    float sum = 0;
    const size_t n = t.gates.size();
    for (size_t i = 0; i + (t.point_to_point ? 1 : 0) < n; ++i) {
        const Gate &a = t.gates[i], &b = t.gates[(i + 1) % n];
        sum += std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y) + (b.z - a.z) * (b.z - a.z));
    }
    return sum;
}

constexpr size_t kNameMax = 48;
inline bool name_char(char c) { return std::isalnum(uint8_t(c)) ? uint8_t(c) < 128 : c && std::strchr(" ',.!?&()/:-", c); }
// Only the allowed characters, one space between words, at most kNameMax long.
inline std::string clean_name(const std::string &text) {
    std::string out;
    for (char c : text)
        if (name_char(c) && (c != ' ' || (!out.empty() && out.back() != ' '))) out += c;
    if (out.size() > kNameMax) out.resize(kNameMax);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// The race file: "name", "author", "mode point_to_point" for a race that ends
// at its last gate, "pilot x y z heading", and one "gate x y z heading radius pitch" line per gate
// (no pitch: upright). A freestyle challenge has a trick's number as the last word of a gate, and "target score".
inline std::string format(const Track &t) {
    std::string s = "# ViceCityFPV race v1: gate x y z heading radius pitch (metres, degrees). The first gate is the start;\n"
                    "# the finish is the first gate again, or the last gate with mode point_to_point.\n";
    char buf[160];
    if (!t.name.empty()) s += "name " + t.name + "\n";
    if (!t.author.empty()) s += "author " + t.author + "\n";
    if (t.point_to_point) s += "mode point_to_point\n";
    if (t.has_spot) {
        std::snprintf(buf, sizeof buf, "pilot %.2f %.2f %.2f %.1f\n", t.spot[0], t.spot[1], t.spot[2], t.spot[3]);
        s += buf;
    }
    if (t.target) s += "target " + std::to_string(t.target) + "\n";
    for (const Gate &g : t.gates) {
        std::snprintf(buf, sizeof buf, g.trick ? "gate %.2f %.2f %.2f %.1f %.2f %.1f %d\n" : "gate %.2f %.2f %.2f %.1f %.2f %.1f\n", g.x, g.y, g.z, g.heading, g.radius, g.pitch, g.trick);
        s += buf;
    }
    return s;
}

// The text after `key` characters, trimmed.
inline std::string rest(const char *line, size_t key) {
    std::string v(line + key);
    while (!v.empty() && (v.back() == '\n' || v.back() == '\r' || v.back() == ' ')) v.pop_back();
    while (!v.empty() && v.front() == ' ') v.erase(0, 1);
    return v.substr(0, 60);
}

inline bool parse(const std::string &text, Track &out) {
    Track t;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        Gate g{};
        char mode[32];
        if (std::sscanf(line.c_str(), "gate %f %f %f %f %f %f %d", &g.x, &g.y, &g.z, &g.heading, &g.radius, &g.pitch, &g.trick) >= 5) {
            g.trick = std::clamp(g.trick, 0, kMaxTrick);
            g.pitch = std::clamp(g.pitch, -90.0f, 90.0f);
            g.radius = std::clamp(g.radius, 0.5f, 20.0f);
            t.gates.push_back(g);
        } else if (float p[4]; std::sscanf(line.c_str(), "pilot %f %f %f %f", &p[0], &p[1], &p[2], &p[3]) == 4) {
            t.has_spot = true;
            std::copy(p, p + 4, t.spot);
        } else if (std::sscanf(line.c_str(), "mode %31s", mode) == 1) {
            t.point_to_point = std::strcmp(mode, "point_to_point") == 0;
        } else if (int target; std::sscanf(line.c_str(), "target %d", &target) == 1) {
            t.target = std::clamp(target, 0, kMaxTarget);
        } else if (line.rfind("name ", 0) == 0) {
            t.name = rest(line.c_str(), 5);
        } else if (line.rfind("author ", 0) == 0) {
            t.author = rest(line.c_str(), 7);
        }
    }
    if (t.gates.size() < 2) return false;
    out = std::move(t);
    return true;
}

// ---- The share code: a track in about 10 characters a gate, so that it fits
// into an address. "VF1." and base64url of: flags (1 point to point, 2 one
// radius for all gates, 4 a pilot's place, 8 a freestyle challenge), the number
// of gates, that radius, the pilot's place as the steps from the first gate, the
// score to beat, and for each gate the steps from the one before, its own radius
// and its trick, all as zigzag varints; then 3 bytes that show
// a damaged code. It keeps what the id is made of, so a track keeps its id.
constexpr char kCodeMark[] = "VF1.";
constexpr size_t kMaxGates = 250;

inline uint32_t code_check(const std::string &bytes) {
    uint32_t h = 2166136261u;
    for (char c : bytes) h = (h ^ uint8_t(c)) * 16777619u;
    return h & 0xFFFFFF;
}

inline std::string encode(const Track &t) {
    std::string b;
    auto put = [&](long v) {
        uint32_t u = uint32_t(v) << 1 ^ uint32_t(v < 0 ? -1 : 0);
        for (; u > 127; u >>= 7) b += char((u & 127) | 128);
        b += char(u);
    };
    auto tenths = [](float v) { return std::lround(std::atof(id_number(v, 1).c_str()) * 10); };
    const long r0 = t.gates.empty() ? 0 : tenths(t.gates[0].radius);
    const bool same = std::all_of(t.gates.begin(), t.gates.end(), [&](const Gate &g) { return tenths(g.radius) == r0; });
    const bool spot = t.has_spot && !t.gates.empty();
    const bool freestyle = trick_count(t) > 0;
    put((t.point_to_point ? 1 : 0) | (same ? 2 : 0) | (spot ? 4 : 0) | (freestyle ? 8 : 0));
    put(long(t.gates.size()));
    if (same) put(r0);
    if (spot) {
        const float first[3] = {t.gates[0].x, t.gates[0].y, t.gates[0].z};
        for (int i = 0; i < 3; ++i) put(tenths(t.spot[i]) - tenths(first[i]));
        put(std::lround(t.spot[3]));
    }
    if (freestyle) put(t.target);
    long last[5] = {};
    for (const Gate &g : t.gates) {
        const long now[5] = {tenths(g.x), tenths(g.y), tenths(g.z), std::lround(std::atof(id_number(g.heading, 0).c_str())), std::lround(g.pitch)};
        for (int i = 0; i < 5; ++i) put(now[i] - last[i]), last[i] = now[i];
        if (!same) put(tenths(g.radius));
        if (freestyle) put(g.trick);
    }
    const uint32_t check = code_check(b);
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

// `code` with or without text after it. False: no code, or damaged.
inline bool decode(const std::string &code, Track &out) {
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
    if (b.size() < 6) return false;
    uint32_t check = 0;
    for (int i = 0; i < 3; ++i) check |= uint32_t(uint8_t(b[b.size() - 3 + i])) << (8 * i);
    b.resize(b.size() - 3);
    if (check != code_check(b)) return false;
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
    Track t;
    const long flags = get(), n = get();
    if (!ok || n < 2 || n > long(kMaxGates)) return false;
    const long r0 = flags & 2 ? get() : 0;
    long spot[4] = {}, last[5] = {};
    if (flags & 4)
        for (long &v : spot)
            if (v = get(); v < -100000 || v > 100000) return false;
    if (flags & 8)
        if (t.target = int(get()); t.target < 0 || t.target > kMaxTarget) return false;
    for (long i = 0; i < n && ok; ++i) {
        for (long &v : last) {
            v += get();
            if (v < -10000000 || v > 10000000) return false;
        }
        const long r = flags & 2 ? r0 : get(), trick = flags & 8 ? get() : 0;
        if (trick < 0 || trick > kMaxTrick) return false;
        t.gates.push_back({last[0] / 10.0f, last[1] / 10.0f, last[2] / 10.0f, float(last[3]), std::clamp(r / 10.0f, 0.5f, 20.0f),
                           std::clamp(float(last[4]), -90.0f, 90.0f), int(trick)});
    }
    if (!ok || at != b.size()) return false;
    t.point_to_point = flags & 1;
    if (flags & 4) {
        t.has_spot = true;
        const float first[3] = {t.gates[0].x, t.gates[0].y, t.gates[0].z};
        for (int i = 0; i < 3; ++i) t.spot[i] = first[i] + spot[i] / 10.0f;
        t.spot[3] = float(spot[3]);
    }
    out = std::move(t);
    return true;
}

// One line of the form, and of the clipboard:
// "Beach loop | by Sam | laps, 17 gates, 214 m, Vice Beach | VF1.…". The code, the name and
// the author count, the rest is for people.
inline std::string share_line(const Track &t) {
    const std::string name = clean_name(t.name), author = clean_name(t.author);
    char buf[96];
    const int tricks = trick_count(t);
    std::snprintf(buf, sizeof buf, "%s, %d %s, %.0f m, %s", tricks ? "freestyle" : t.point_to_point ? "A to B" : "laps", tricks ? tricks : int(t.gates.size()),
                  tricks ? "tricks" : "gates", track_length(t),
                  t.gates.empty() ? "" : area_of(t.gates[0].x, t.gates[0].y).c_str());
    return (name.empty() ? "Track" : name) + " | by " + (author.empty() ? "-" : author) + " | " + buf + " | " + encode(t) + "\n";
}

// Every track in a text: share lines, or one race file.
inline std::vector<Track> parse_all(const std::string &text) {
    std::vector<Track> all;
    for (size_t at = 0; (at = text.find(kCodeMark, at)) != std::string::npos; ++at) {
        Track t;
        if (!decode(text.substr(at, text.find_first_of(" \r\n", at) - at), t)) continue;
        const size_t line = text.rfind('\n', at) == std::string::npos ? 0 : text.rfind('\n', at) + 1;
        const std::string before = text.substr(line, at - line);
        const size_t bar = before.find('|');
        if (bar != std::string::npos) {
            t.name = clean_name(before.substr(0, bar));
            const size_t by = before.find("by ", bar), end = before.find('|', bar + 1);
            if (by != std::string::npos && end != std::string::npos && by < end) t.author = clean_name(before.substr(by + 3, end - by - 3));
            if (t.author == "-") t.author.clear();
        }
        all.push_back(std::move(t));
    }
    Track t;
    if (all.empty() && parse(text, t)) all.push_back(std::move(t));
    return all;
}

inline std::string url_encode(const std::string &s) {
    std::string out;
    char b[8];
    for (unsigned char c : s) {
        if ((std::isalnum(c) && c < 128) || (c && std::strchr("-_.~", c))) out += char(c);
        else if (c == ' ') out += '+';
        else std::snprintf(b, sizeof b, "%%%02X", c), out += b;
    }
    return out;
}

// The address of the form (.github/ISSUE_TEMPLATE/tracks.yml) with everything
// filled in, for the first `used` of the lines: as many as fit. used 0: not
// even the first one fits, and the form asks to paste it.
constexpr size_t kUrlMax = 2000;  // Windows opens addresses up to about 2080 characters
inline std::string submit_url(const std::string &repo, const std::string &version, const std::vector<std::string> &lines, size_t &used) {
    used = 0;
    if (lines.empty()) return "";
    const std::string head = repo + "/issues/new?template=tracks.yml&version=" + url_encode(version) + "&title=", mid = "&tracks=";
    std::string body;
    for (const std::string &line : lines) {
        const std::string more = url_encode(line);
        if (head.size() + mid.size() + 110 + body.size() + more.size() > kUrlMax) break;
        body += more, ++used;
    }
    const std::string first = lines[0].substr(0, lines[0].find(" |"));
    const std::string title = "[Tracks] " + (used > 1 ? std::to_string(used) + " tracks" : first);
    return head + url_encode(title) + mid + (used ? body : url_encode("Your track is on the clipboard. Click here, press Ctrl+A, then Ctrl+V."));
}

}  // namespace race
