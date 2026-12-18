// Gates along a flown path: the path is smoothed into a racing line, and the
// gates go on it, closer together in the turns. No game calls here:
// tests/gates_check.cpp runs it.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace autogate {

using Point = std::array<float, 3>;
struct Gate {
    Point pos;
    float heading;  // radians, GTA's: 0 north, positive to the west
    float pitch;    // radians, up from level
};
struct Result {
    std::vector<Gate> gates;
    bool closed = false;  // the path came back to its start: laps
    float metres = 0;
};

inline float distance(const Point &a, const Point &b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

// Points `step` metres apart along the path.
inline std::vector<Point> even(const std::vector<Point> &path, float step) {
    std::vector<Point> out;
    if (path.empty()) return out;
    out.push_back(path[0]);
    for (size_t i = 1; i < path.size(); ++i)
        for (float d; (d = distance(out.back(), path[i])) >= step;) {
            Point p;
            for (int k = 0; k < 3; ++k) p[k] = out.back()[k] + (path[i][k] - out.back()[k]) * step / d;
            out.push_back(p);
        }
    return out;
}

constexpr float kStep = 0.5f;
constexpr float kCorridor = 1.0f;  // m: the line stays this near to what was flown, so it hits nothing new
constexpr float kMetresPerGate = 28.0f;

// `count`: how many gates, or 0 to choose by the path. Empty for a path too
// short for a track.
inline Result place(const std::vector<Point> &flown, int count) {
    Result r;
    std::vector<Point> path = even(flown, kStep);
    if (path.size() < 40) return r;  // 20 m

    // Back near the start at the end: laps. Cut where it passes the start, the same way round if it does so at all.
    const auto same_way = [&](size_t i) {
        float dot = 0;
        for (int k = 0; k < 3; ++k) dot += (path[10][k] - path[0][k]) * (path[i][k] - path[i - 10][k]);
        return dot > 0;
    };
    const auto miss = [&](size_t i) { return distance(path[i], path[0]) + (same_way(i) ? 0 : 12); };
    const size_t tail = path.size() - path.size() / 4;
    size_t back = tail;
    for (size_t i = tail; i < path.size(); ++i)
        if (miss(i) < miss(back)) back = i;
    r.closed = distance(path[back], path[0]) < 12 && path.size() > 120;
    // Home from the other side: the lap ends short of the start, so there is room to turn and no gate in the turn.
    const bool turn = r.closed && !same_way(back);
    while (turn && back > 60 && distance(path[back], path[0]) < 12) --back;
    if (r.closed) path.resize(back);
    const bool round_trip = r.closed && !turn;

    // The racing line: pull each point towards the middle of its neighbours.
    const int n = int(path.size());
    const std::vector<Point> was = path;
    auto at = [&](int i) { return round_trip ? (i % n + n) % n : std::clamp(i, 0, n - 1); };
    for (int round = 0; round < 400; ++round) {
        const int kReach = 1 + round % 4;  // up to 2 m each way; one reach alone leaves a ripple
        std::vector<Point> next = path;
        for (int i = round_trip ? 0 : 1; i < (round_trip ? n : n - 1); ++i) {
            const int reach = round_trip ? kReach : std::min({kReach, i, n - 1 - i});
            const Point &a = path[at(i - reach)], &b = path[at(i + reach)];
            for (int k = 0; k < 3; ++k) next[i][k] += 0.5f * ((a[k] + b[k]) / 2 - path[i][k]);
            const float off = distance(next[i], was[i]);
            if (off > kCorridor)
                for (int k = 0; k < 3; ++k) next[i][k] = was[i][k] + (next[i][k] - was[i][k]) * kCorridor / off;
        }
        path = std::move(next);
    }

    // How much flying each part is: its length, and more where it turns.
    std::vector<float> cost(1, 0);
    const int parts = round_trip ? n : n - 1;
    for (int i = 0; i < parts; ++i) {
        const Point &a = path[at(i - 4)], &m = path[at(i)], &b = path[at(i + 4)], &c = path[at(i + 1)];
        float dot = 0, la = distance(a, m), lb = distance(m, b);
        for (int k = 0; k < 3; ++k) dot += (m[k] - a[k]) * (b[k] - m[k]);
        const float turn = la > 0.1f && lb > 0.1f ? std::acos(std::clamp(dot / (la * lb), -1.0f, 1.0f)) / 2 : 0;  // radians a metre, about
        const float metres = distance(m, c);
        r.metres += metres;
        cost.push_back(cost.back() + metres * (1 + 6 * turn));
    }
    if (count <= 0) count = int(std::lround(cost.back() / kMetresPerGate)) + (r.closed ? 0 : 1);
    count = std::clamp(count, 3, std::clamp(int(r.metres / 5), 3, 99));

    // The first gate 8 m on: the race starts in front of it.
    const float from = r.closed ? 0 : std::min(8.0f, cost.back() / 10);
    for (int g = 0; g < count; ++g) {
        const float want = from + (cost.back() - from) * g / (round_trip ? count : count - 1);
        const int i = std::min(int(std::lower_bound(cost.begin(), cost.end(), want) - cost.begin()), n - 1);
        // the way through: from 2 m before to 2 m after, wider where it goes straight up or down
        float dx = 0, dy = 0;
        for (int reach = 4; reach <= 40; reach += 4) {
            const Point &a = path[at(i - reach)], &b = path[at(i + reach)];
            dx = b[0] - a[0], dy = b[1] - a[1];
            if (std::hypot(dx, dy) > 0.3f) break;
        }
        const Point &a = path[at(i - 4)], &b = path[at(i + 4)];
        r.gates.push_back({path[i], std::atan2(-dx, dy), std::atan2(b[2] - a[2], std::hypot(b[0] - a[0], b[1] - a[1]))});
    }
    return r;
}

}  // namespace autogate
