// Target times of a race: gold, then silver once gold is missed, then bronze,
// then out of time. The game's drone races have one target time each, shown in
// the van's menu: that is bronze, the last time that still counts. Gold and
// silver are ours. No game calls here: tests/gates_check.cpp runs it.
#pragma once
#include <cmath>
#include <cstdio>
#include <string>

namespace medals {

enum Medal { Gold, Silver, Bronze, Dsq };
inline const char *name(Medal m) {
    static const char *const names[] = {"GOLD", "SILVER", "BRONZE", "DSQ"};
    return names[m];
}

struct Targets {
    double seconds[3] = {0, 0, 0};  // gold, silver, bronze; 0: no targets
    explicit operator bool() const { return seconds[0] > 0; }
};

// Gold and silver as shares of the target time.
constexpr double kGold = 0.90, kSilver = 0.95;
// The mean pace of the game's 42 target times, m/s along the straight lines
// from gate to gate: the target for tracks the game has no time for.
constexpr double kPace = 11.9;

inline Targets from_target(double seconds) {
    Targets t;
    if (seconds > 0) t.seconds[0] = seconds * kGold, t.seconds[1] = seconds * kSilver, t.seconds[2] = seconds;
    return t;
}
inline Targets from_length(double metres) { return from_target(metres / kPace); }

// The best medal still possible after `elapsed` seconds, or the one a finish
// at `elapsed` earns.
inline Medal at(const Targets &t, double elapsed) {
    for (int i = 0; i < 3; ++i)
        if (elapsed <= t.seconds[i]) return Medal(i);
    return Dsq;
}

// m:ss.t, cut and not rounded: a clock never shows a second that isn't over.
inline std::string clock(double s) {
    const int tenths = int(s * 10 + 1e-6);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10);
    return buf;
}

// "GOLD 1:35.4  -0:22.6", the target and the time left for it.
inline std::string target_text(const Targets &t, double elapsed) {
    const Medal m = at(t, elapsed);
    if (m == Dsq) return "DSQ  OUT OF TIME";
    return std::string(name(m)) + " " + clock(t.seconds[m]) + "  -" + clock(t.seconds[m] - elapsed);
}

}  // namespace medals
