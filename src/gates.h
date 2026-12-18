// The drone race courses (races.txt) and which gate of one the drone passed
// last. No game calls here: tests/gates_check.cpp runs it on its own.
#pragma once
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace gates {

struct Gate {
    float pos[3];
    float scale;  // the ring's size: mostly 1.1, the finish 1.5
};

struct Course {
    float finish[3];
    std::vector<Gate> gates;  // in order, the last one the finish
};

// races.txt: one course per line, "start x y z finish x y z", then "x y z
// scale" per gate (tools/race_gates.py writes it). Finds the course whose
// start is nearest to `start`, within 30 m: the race can hold the drone 19 m
// before the start line, and no two courses start within 54 m.
inline bool load(const std::string &path, const float start[3], Course &out) {
    std::ifstream file(path);
    std::string line;
    float best = 30.0f;
    bool found = false;
    while (std::getline(file, line)) {
        std::istringstream in(line);
        float s[3];
        Course c;
        if (!(in >> s[0] >> s[1] >> s[2] >> c.finish[0] >> c.finish[1] >> c.finish[2])) continue;
        const float d = std::hypot(s[0] - start[0], s[1] - start[1]);
        if (d >= best) continue;
        for (Gate g; in >> g.pos[0] >> g.pos[1] >> g.pos[2] >> g.scale;) c.gates.push_back(g);
        best = d, found = true, out = std::move(c);
    }
    return found;
}

// Distance from point c to the line flown from a to b: a fast drone crosses
// a gate between two frames.
inline float distance(const float a[3], const float b[3], const float c[3]) {
    float len2 = 0, dot = 0, d2 = 0;
    for (int i = 0; i < 3; ++i) len2 += (b[i] - a[i]) * (b[i] - a[i]), dot += (c[i] - a[i]) * (b[i] - a[i]);
    const float t = len2 > 0 ? std::clamp(dot / len2, 0.0f, 1.0f) : 0.0f;
    for (int i = 0; i < 3; ++i) {
        const float d = a[i] + (b[i] - a[i]) * t - c[i];
        d2 += d * d;
    }
    return std::sqrt(d2);
}

// A gate is passed at the closest point to its centre, within radius * scale.
// Only the next gate counts, as courses cross their own line. If the drone
// passes the two gates after it, the game counted one this missed (its gates
// reach further than `radius`): the tracker catches up.
class Tracker {
public:
    void start(std::vector<Gate> course, float radius) {
        m_gates = std::move(course), m_radius = radius;
        m_next = 0, m_have_prev = false;
        expect(0);
    }
    size_t count() const { return m_gates.size(); }
    size_t passed() const { return m_next; }     // gates passed so far
    float closest() const { return m_closest; }  // metres from the last passed gate's centre
    int missed() const { return m_missed; }      // the gate a catch-up skipped, or -1
    float missed_by() const { return m_missed_by; }

    // Once per frame. True when a gate was passed: gate(passed() - 1).
    bool update(const float pos[3]) {
        float from[3];
        for (int i = 0; i < 3; ++i) from[i] = m_have_prev ? m_prev[i] : pos[i], m_prev[i] = pos[i];
        // a respawn is not a flown line
        if (distance(from, from, pos) > 10.0f)
            for (int i = 0; i < 3; ++i) from[i] = pos[i];
        m_have_prev = true;
        m_missed = -1;
        if (m_next >= m_gates.size()) return false;
        m_near = std::min(m_near, distance(from, pos, m_gates[m_next].pos));
        if (pass(m_next, m_now, from, pos)) {
            m_closest = m_now;
            expect(m_next + 1);
            return true;
        }
        if (m_ahead < m_gates.size() && pass(m_ahead, m_then, from, pos)) {
            if (m_ahead == m_next + 1) {
                ++m_ahead, m_then = kFar;
            } else {
                m_missed = int(m_next), m_missed_by = m_near;
                m_closest = m_then;
                expect(m_ahead + 1);
                return true;
            }
        }
        return false;
    }
    const Gate &gate(size_t i) const { return m_gates[i]; }

private:
    static constexpr float kFar = 1e9f;

    void expect(size_t next) {
        m_next = next, m_ahead = next + 1;
        m_now = m_then = m_near = kFar;
    }
    // `closest` is kFar until the drone is inside the gate's radius.
    bool pass(size_t i, float &closest, const float from[3], const float to[3]) const {
        const float d = distance(from, to, m_gates[i].pos);
        const bool inside = d <= m_radius * m_gates[i].scale;
        if (inside) closest = std::min(closest, d);
        return closest < kFar && (!inside || d > closest + 0.5f);
    }

    std::vector<Gate> m_gates;
    float m_radius = 4;
    size_t m_next = 0, m_ahead = 1;
    float m_now = kFar, m_then = kFar, m_near = kFar, m_closest = 0, m_missed_by = 0;
    int m_missed = -1;
    float m_prev[3] = {};
    bool m_have_prev = false;
};

}  // namespace gates
