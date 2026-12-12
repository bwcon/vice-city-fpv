// The gate tracker on its own: gates_check [races.txt [path.txt]]
// races.txt: flies every course too. path.txt: a flown path, "x y z" lines.
#undef NDEBUG
#include "../src/gates.h"

#include <cassert>
#include <cstdio>

using gates::Gate;

// Flies straight from gate to gate, `off` metres above each centre, `step`
// metres per frame. Returns how many gates the tracker counted.
static size_t fly(gates::Tracker &t, const std::vector<Gate> &course, float off, float step, float off_one = -1, size_t one = 0) {
    float p[3] = {course[0].pos[0], course[0].pos[1] - 20, course[0].pos[2] + off};
    size_t passes = 0;
    for (size_t g = 0; g <= course.size(); ++g) {
        float to[3];
        const Gate &c = course[std::min(g, course.size() - 1)];
        for (int i = 0; i < 3; ++i) to[i] = c.pos[i];
        to[2] += off_one >= 0 && g == one ? off_one : off;
        if (g == course.size()) to[1] += 20;  // past the finish
        const float len = gates::distance(p, p, to);
        const int n = std::max(1, int(len / step));
        const float from[3] = {p[0], p[1], p[2]};
        for (int k = 1; k <= n; ++k) {
            for (int i = 0; i < 3; ++i) p[i] = from[i] + (to[i] - from[i]) * k / n;
            passes += t.update(p);
        }
    }
    return passes;
}

int main(int argc, char **argv) {
    std::vector<Gate> line;
    for (int i = 0; i < 6; ++i) line.push_back({{0, i * 20.0f, 5}, 1.1f});
    gates::Tracker t;

    t.start(line, 4);
    assert(fly(t, line, 1, 1.5f) == 6 && t.passed() == 6);
    t.start(line, 4);
    assert(fly(t, line, 6, 1.5f) == 0);  // over every ring: none counts

    // gate 3 missed by 8 m: caught up at gate 5
    t.start(line, 4);
    fly(t, line, 0, 1.5f, 8, 2);
    assert(t.passed() == 6);

    // out of order: the last gate first counts nothing
    t.start(line, 4);
    const float far_end[3] = {0, 100, 5}, past[3] = {0, 108, 5};
    assert(!t.update(far_end) && !t.update(past) && t.passed() == 0);

    // a respawn's jump through a gate is not a pass
    t.start(line, 4);
    const float before[3] = {0, -15, 5}, after[3] = {0, 15, 5};
    assert(!t.update(before) && !t.update(after) && !t.update(after) && t.passed() == 0);

    if (argc > 1) {
        std::ifstream f(argv[1]);
        std::string text;
        int courses = 0;
        while (std::getline(f, text)) {
            std::istringstream in(text);
            float s[3];
            in >> s[0] >> s[1] >> s[2];
            gates::Course c;
            assert(gates::load(argv[1], s, c) && c.gates.size() > 20);
            t.start(c.gates, 4);
            fly(t, c.gates, 1, 1.5f);
            if (t.passed() != c.gates.size()) std::printf("course %d: %zu of %zu gates\n", courses, t.passed(), c.gates.size());
            assert(t.passed() == c.gates.size());
            ++courses;
        }
        std::printf("%d courses flown, every gate counted\n", courses);
    }
    if (argc > 2) {
        std::ifstream f(argv[2]);
        std::vector<Gate> path;
        for (Gate g{{}, 1}; f >> g.pos[0] >> g.pos[1] >> g.pos[2];) path.push_back(g);
        gates::Course c;
        assert(!path.empty() && gates::load(argv[1], path[0].pos, c));
        t.start(c.gates, 4);
        float worst = 0;
        for (size_t i = 0; i + 1 < path.size(); ++i)
            for (int k = 0; k < 30; ++k) {
                float p[3];
                for (int a = 0; a < 3; ++a) p[a] = path[i].pos[a] + (path[i + 1].pos[a] - path[i].pos[a]) * k / 30;
                if (t.update(p)) worst = std::max(worst, t.closest());
                if (t.missed() >= 0) std::printf("gate %d missed by %.1f m\n", t.missed() + 1, t.missed_by());
            }
        std::printf("flown path: %zu of %zu gates, at most %.1f m off centre\n", t.passed(), c.gates.size(), worst);
    }
    std::puts("gates_check ok");
}
