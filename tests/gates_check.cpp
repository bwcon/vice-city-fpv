// The gate tracker on its own: gates_check [races.txt [path.txt]]
// races.txt: flies every course too. path.txt: a flown path, "x y z" lines.
#undef NDEBUG
#include "../src/pose.h"
#include "../src/autogate.h"
#include "../src/dock_lines.h"
#include "../src/gates.h"
#include "../src/medals.h"
#include "../src/project.h"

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
    for (float p = -1.4f; p < 1.5f; p += 0.35f)  // the axes that shv::basis_to_euler reads its angles from
        for (float r = -3; r < 3; r += 0.5f)
            for (float h = -3; h < 3; h += 0.5f) {
                float q[4];
                euler_to_quaternion(p, r, h, q);
                const float fx = 2 * (q[0] * q[1] - q[3] * q[2]), fy = 1 - 2 * (q[0] * q[0] + q[2] * q[2]), fz = 2 * (q[1] * q[2] + q[3] * q[0]);
                const float rz = 2 * (q[0] * q[2] - q[3] * q[1]), uz = 1 - 2 * (q[0] * q[0] + q[1] * q[1]);
                assert(std::fabs(std::asin(fz) - p) < 1e-3f && std::fabs(std::atan2(-fx, fy) - h) < 1e-3f && std::fabs(std::atan2(-rz, uz) - r) < 1e-3f);
            }

    {  // the compass: a drone that flies east, from a climb straight up to a dive a little past straight down
        const float north[3] = {0, 1, 0}, west[3] = {-1, 0, 0}, south[3] = {0, -1, 0}, up[3] = {0, 0, 1};
        assert(std::fabs(project::heading(north, up)) < 0.01f && std::fabs(project::heading(west, up) + 90) < 0.01f && std::fabs(std::fabs(project::heading(south, up)) - 180) < 0.01f);
        for (int pitch = 95; pitch >= -95; --pitch) {
            const float p = float(pitch) / 57.2957795f, forward[3] = {std::cos(p), 0, std::sin(p)}, top[3] = {-std::sin(p), 0, std::cos(p)};
            assert(std::fabs(project::heading(forward, top) - 90) < 0.01f);
        }
    }
    {  // the world on the screen: straight ahead in the middle, the lens undone
        project::View v{};
        v.forward[1] = v.right[0] = v.up[2] = 1, v.fov = 90, v.w = 1600, v.h = 900;
        float x, y;
        const float ahead[3] = {0, 10, 0}, top[3] = {0, 10, 10}, behind[3] = {0, -1, 0}, aside[3] = {5, 10, 3};
        assert(project::to_screen(v, ahead, x, y) && std::fabs(x - 800) < 0.1f && std::fabs(y - 450) < 0.1f);
        assert(project::to_screen(v, top, x, y) && std::fabs(y) < 0.1f && !project::to_screen(v, behind, x, y));
        assert(project::to_screen(v, aside, x, y) && std::fabs(x - 1025) < 0.1f && std::fabs(y - 315) < 0.1f);
        v.k1 = 0.2f, v.k2 = 0.1f;
        assert(project::to_screen(v, aside, x, y));
        const float cx = (x - 800) / 900, cy = (y - 450) / 900, corner = 0.5f * std::hypot(16 / 9.0f, 1.0f);
        const float m = project::bend(v, std::hypot(cx, cy) / corner);  // what the effect samples there
        assert(std::fabs(cx * m * 900 - 225) < 0.2f && std::fabs(cy * m * 900 + 135) < 0.2f && x > 1025);
    }
    {  // gates along a flown path, shaky as a pilot flies
        std::vector<autogate::Point> lap, line;
        for (int i = 0; i <= 720; ++i) {  // a 40 x 20 m oval, a little past its start
            const float a = i * 6.4f / 720, shake = 0.3f * std::sin(i * 0.9f);
            lap.push_back({(40 + shake) * std::cos(a), (20 + shake) * std::sin(a), 5 + shake});
        }
        const autogate::Result oval = autogate::place(lap, 0);
        assert(oval.closed && oval.gates.size() >= 6 && oval.gates.size() <= 14 && std::fabs(oval.metres - 194) < 12);
        assert(autogate::place(lap, 20).gates.size() == 20);
        for (size_t i = 0; i < oval.gates.size(); ++i) {  // each faces the way to the next, and is on the oval
            const auto &g = oval.gates[i], &to = oval.gates[(i + 1) % oval.gates.size()];
            assert((to.pos[0] - g.pos[0]) * -std::sin(g.heading) + (to.pos[1] - g.pos[1]) * std::cos(g.heading) > 0);
            assert(std::fabs(std::hypot(g.pos[0] / 40, g.pos[1] / 20) - 1) < 0.1f);
        }
        std::vector<autogate::Point> home;  // off to the east, round a 20 m circle, and home from the east, past the start
        for (int i = 0; i <= 100; ++i) home.push_back({i * 0.6f, 0, 5});
        for (int i = 0; i <= 120; ++i) home.push_back({60 + 20 * std::sin(i * 3.14159f / 120), 20 - 20 * std::cos(i * 3.14159f / 120), 5});
        for (int i = 0; i <= 120; ++i) home.push_back({60 - i * 0.6f, 40 - std::min(i * 0.4f, 38.0f), 5});
        const autogate::Result back = autogate::place(home, 0);
        assert(back.closed && std::fabs(back.gates[0].heading + 1.5708f) < 0.2f);  // the first gate faces east, as flown
        for (size_t i = 1; i < back.gates.size(); ++i) assert(autogate::distance(back.gates[i].pos, back.gates[0].pos) > 8);
        for (int i = 0; i <= 200; ++i) line.push_back({i < 100 ? 0.0f : (i - 100) * 0.5f, i < 100 ? i * 0.5f : 50.0f, 5});
        const autogate::Result bend = autogate::place(line, 6);  // north 50 m, then east 50 m
        assert(!bend.closed && bend.gates.size() == 6 && std::fabs(bend.gates[0].pos[1] - 8) < 1 && std::fabs(bend.gates[0].heading) < 0.1f);
        assert(std::fabs(bend.gates[5].pos[0] - 50) < 1 && std::fabs(bend.gates[5].heading + 1.5708f) < 0.1f);
        assert(std::fabs(bend.gates[2].pitch) < 0.1f);
        assert(autogate::place({{0, 0, 0}, {3, 0, 0}}, 5).gates.empty());
        const autogate::Result climb = autogate::place({{0, 0, 5}, {0, 40, 45}}, 4);  // 45 degrees up
        assert(climb.gates.size() == 4 && std::fabs(climb.gates[1].pitch - 0.7854f) < 0.05f);
    }
    {  // target times: gold, then silver, bronze, out of time
        const medals::Targets m = medals::from_target(100);
        using namespace medals;
        assert(at(m, 89.9) == Gold && at(m, 90.1) == Silver && at(m, 95.1) == Bronze && at(m, 99.9) == Bronze && at(m, 100.1) == Dsq);
        assert(target_text(m, 62.5) == "GOLD 1:30.0  -0:27.5" && target_text(m, 160) == "DSQ  OUT OF TIME");
        assert(!from_length(0) && !from_target(0));
    }
    {  // ReShade's saved windows: ours docked, moved, undocked, the others as they were
        const std::string a = std::string("[Window][x]") + '\0' + "DockId=0x1,0" + '\0', w = "[Window][V]", z(1, '\0');
        const std::string b = dock_lines(a, w, "DockId=0x1");
        assert(b == a + w + z + "Collapsed=0" + z + "DockId=0x1" + z);
        assert(dock_lines(b, w, "DockId=0x2") == a + w + z + "DockId=0x2" + z + "Collapsed=0" + z);
        assert(dock_lines(b, w, "") == a + w + z + "Collapsed=0" + z);
    }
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
