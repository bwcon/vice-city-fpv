// The trick trainer (src/lesson.h): the files that come with the mod, broken files, and tries flown through the judge,
// each with the hint that it must give. With recorded flights as arguments (GFPVGHO1 files) it counts the tries in them.
#undef NDEBUG
#include "../src/lesson.h"
#include "flight.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

using namespace lesson;

static std::string read(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    assert(f);
    return {std::istreambuf_iterator<char>(f), {}};
}
static Lesson shipped(const char *file) {
    Lesson l;
    std::string why;
    if (!parse(read(std::string(TRICKS_DIR "/") + file), l, why)) std::printf("%s: %s\n", file, why.c_str()), assert(false);
    return l;
}

struct Pilot {
    Coach c;
    tricks::Pose p{};
    float now[3] = {}, round = 0, noise = 0;  // the rates follow the sticks in about 40 ms
    int tries = 0, tick = 0;
    Pilot(const Lesson &l, float speed = 8, float height = 50) {
        c.set(l);
        p.armed = true, p.rotation[3] = 1, p.altitude = height, p.position[2] = height, p.velocity[1] = speed;
    }
    void fly(float seconds, float pitch, float roll, float yaw, float up = 0) {
        const float want[3] = {pitch, roll, yaw};
        p.velocity[2] = up;
        const float k = std::cos(round * kTick / 57.29578f), n = std::sin(round * kTick / 57.29578f);  // round: the way it flies turns, degrees a second
        for (float s = 0; s < seconds - kTick / 2; s += kTick, ++tick) {
            const float vx = p.velocity[0], vy = p.velocity[1];
            p.velocity[0] = vx * k - vy * n, p.velocity[1] = vx * n + vy * k;
            for (int i = 0; i < 3; ++i) now[i] += (want[i] - now[i]) * 0.35f;
            turn(p, now[0] + noise * std::sin(tick * 1.7f), now[1] + noise * std::sin(tick * 2.3f), now[2] + noise * std::sin(tick * 1.1f));
            tries += c.step(kTick, p, Hit::None);
        }
    }
    void rest(float seconds, float up = 0) { fly(seconds, 0, 0, 0, up); }
    void level() {  // the try runs out, then upright again, as after a reset
        rest(10), std::fill(p.rotation, p.rotation + 3, 0.0f), p.rotation[3] = 1;
        c.clear(), rest(1);
    }
    void crash(Hit hit) { tries += c.step(kTick, p, hit); }
    // Exactly one try since the last call, and what came out of it: "clean" or the hint.
    std::string result() {
        if (tries != 1) return std::to_string(tries) + " tries, the last: " + c.last.hint;
        tries = 0;
        return c.last.clean ? "clean" : c.last.hint.empty() ? "no hint" : c.last.hint;
    }
};
#define SAYS(pilot, text) \
    do { \
        const std::string got = (pilot).result(); \
        if (got != (text)) std::printf("line %d: \"%s\", not \"%s\"\n", __LINE__, got.c_str(), text), ++g_wrong; \
    } while (0)
static int g_wrong = 0;

static void files() {
    const Lesson roll = shipped("01-roll.txt"), spin = shipped("02-yaw-spin.txt"), split = shipped("03-split-s.txt"), loop = shipped("04-power-loop.txt"),
                 rewind = shipped("05-rewind.txt");
    assert(roll.name == "Roll" && roll.level == 0 && roll.height == 8 && roll.keep == 4 && roll.steps.size() == 1);
    assert(roll.steps[0].axis == 1 && roll.steps[0].degrees == 360 && roll.steps[0].slack == 35 && roll.steps[0].within == 1.2f);
    assert(spin.name == "Yaw Spin" && spin.steps[0].axis == 2 && spin.steps[0].slack == 40 && spin.steps[0].within == 2 && spin.height == 3 && spin.keep == 3);
    assert(split.name == "Split-S" && split.level == 1 && split.author == "WozFPV" && split.video == "https://www.youtube.com/watch?v=gepPp2OyXUQ" && split.video_by == "headmazta");
    assert(split.steps.size() == 2 && split.steps[1].to_level && split.steps[0].slack == 60 && split.steps[1].slack == 60 && split.steps[1].within == 0 && split.time == 4 && split.drop == 3.5f && split.height == 15);
    assert(split.pause == 2 && roll.pause == 0.5f && split.after == 1);
    assert(loop.level == 1 && loop.speed == 6 && loop.climb == 4.5f && loop.steps[0].axis == 0 && loop.steps[0].degrees == 360 && loop.steps[0].within == 5 && loop.steps[0].slack == 50 && loop.pause == 1);
    assert(rewind.level == 1 && rewind.steps.size() == 2 && rewind.steps[1].degrees == -180 && rewind.pause == 0.4f);
    assert(label(split.steps[0]) == "Roll 180\xC2\xB0" && label(split.steps[1]) == "Pull to level" && label(rewind.steps[1]) == "Roll back 180\xC2\xB0");
    assert(rows(loop).size() == 3 && rows(loop)[2].label == "Climb 4.5 m");

    Lesson l;
    std::string why;
    // from Notepad: its mark, CRLF, a tab, letters that are not ASCII
    assert(parse("\xEF\xBB\xBFtrick\tMy  trick\r\nabout It\xE2\x80\x99s good\r\n\r\npush 360 in 2\r\n", l, why));
    assert(l.name == "My trick" && l.about == "Its good" && l.steps.size() == 1 && l.steps[0].degrees == -360 && l.steps[0].within == 2);
    const auto refuses = [&](const std::string &text, const char *part) {
        why.clear();
        if (parse(text, l, why) || why.find(part) == std::string::npos) std::printf("\"%s\": \"%s\", not \"%s\"\n", text.c_str(), why.c_str(), part), ++g_wrong;
    };
    refuses("", "no name");
    refuses("trick A\n", "1 to 12 steps");
    refuses("roll 360\n", "no name");
    std::string many = "trick A\n";
    for (int i = 0; i < 13; ++i) many += i % 2 ? "pull 180\n" : "roll 180\n";
    refuses(many, "1 to 12 steps");
    refuses("trick A\nroll\n", "needs degrees");
    refuses("trick A\nroll 20\n", "needs degrees");
    refuses("trick A\nroll nan\n", "needs degrees");
    refuses("trick A\nroll 360x\n", "needs degrees");
    refuses("trick A\nroll -180\n", "goes back");
    refuses("trick A\nroll 90\nroll -90\n", "120 degrees");
    refuses("trick A\nspin 90\n", "120 degrees");
    refuses("trick A\nroll 360\nroll 360\n", "one step");
    refuses("trick A\npush 360\npush 180\n", "one step");
    refuses("trick A\nroll to level\n", "only pull and push");
    refuses("trick A\npush 360 with spin 180\n", "\"with\"");
    refuses("trick A\nfloat 2\n", "\"float\"");
    refuses("trick A\nroll 360 +-x\n", "+-5 to +-90");
    refuses("trick A\nroll 360 in\n", "needs seconds");
    refuses("trick A\nroll 360\ndrop\n", "needs a number");
    refuses("trick A\nroll 360\nclimb inf\n", "needs a number");
    refuses("trick A\nroll 360\nlevel easy\n", "beginner");
    for (const char *url : {"https://evil.example/", "http://youtube.com/x", "https://www.youtube.com.evil.example/", "https://youtu.be/a\"b", "file:///C:/x", ""})
        refuses("trick A\nroll 360\nvideo " + std::string(url) + " me\n", "youtube");
    assert(parse("trick A\nroll 360\nabout " + std::string(300, 'a'), l, why));
    refuses("trick A\nroll 360\nabout " + std::string(301, 'a'), "300");
}

static void rolls() {
    const Lesson l = shipped("01-roll.txt");
    for (const float rate : {400.0f, 700.0f, 1000.0f})
        for (const float way : {1.0f, -1.0f}) {
            Pilot f(l);
            f.noise = 15;
            f.rest(1), f.fly(360 / rate, 0, rate * way, 0), f.rest(1.5f);
            SAYS(f, "clean");
            assert(f.c.in_a_row == 1 && f.c.last.rows[0].state == Row::Good && f.c.last.rows[1].state == Row::Good);
        }
    Pilot f(l);
    f.rest(1), f.fly(0.75f, 0, 400, 0), f.rest(1.5f);
    f.level();
    SAYS(f, "ROLL FURTHER: 60 DEGREES WERE MISSING");
    assert(f.c.last.rows[0].state == Row::Wrong && std::abs(std::atoi(f.c.last.rows[0].value.c_str()) - 300) < 3 && f.c.last.rows[1].state == Row::Open);
    f.fly(0.8f, 0, 525, 0), f.rest(1), f.level();
    SAYS(f, "STOP SOONER: 55 DEGREES TOO FAR");
    f.fly(1.8f, 0, 200, 0), f.rest(1);
    SAYS(f, "ROLL FASTER: 1.7 S, TRY UNDER 1.2 S");
    f.fly(0.5f, 0, 360, 0), f.rest(0.8f), f.fly(0.5f, 0, 360, 0), f.rest(1);
    SAYS(f, "ROLL IN ONE GO");
    f.fly(0.3f, 0, 360, 0), f.rest(0.8f), f.fly(0.65f, 0, 360, 0), f.rest(1), f.level();
    SAYS(f, "ROLL IN ONE GO");  // also when the first part is too short for a try
    f.fly(0.9f, 400, 0, 0), f.rest(1);
    SAYS(f, "ROLL, DO NOT PULL");
    f.fly(0.9f, -400, 0, 0), f.rest(1);
    SAYS(f, "ROLL, DO NOT PUSH");
    f.fly(0.9f, 0, 400, 0, -6), f.rest(1);
    SAYS(f, "MORE THROTTLE BEFORE YOU ROLL");
    assert(f.c.last.rows[1].state == Row::Wrong);
    f.fly(0.6f, 0, 400, 0), f.fly(0.3f, 0, 400, 220), f.rest(1), f.level();  // the nose ends elsewhere
    SAYS(f, "KEEP THE YAW STILL");
    f.fly(0.9f, 0, 400, 55), f.rest(1);  // some yaw all the way round: it ends as it began
    SAYS(f, "clean");
    f.fly(0.9f, 0, 350, 200), f.rest(1);  // the camera angle mix: one whole turn to the eye
    SAYS(f, "clean");
    f.level(), f.fly(1.12f, 0, 305, 0), f.rest(0.15f), f.fly(0.1f, 0, 150, 0), f.rest(1);  // a touch-up after it costs no time
    SAYS(f, "clean");
    f.level(), f.fly(0.9f, 0, 400, 0), f.rest(0.17f), f.fly(0.2f, 0, 275, 0), f.fly(1, 60, 0, -50), f.fly(0.2f, 0, -275, 0), f.rest(1);  // on into a turn
    SAYS(f, "clean");
    f.level(), f.fly(0.9f, 0, 400, 0), f.rest(0.1f), f.fly(0.3f, -200, 0, 0, -10), f.rest(1.5f, -12), f.level();  // on into a dive
    SAYS(f, "clean");
    // a short rest in the middle is one roll, and a small correction too
    f.fly(0.45f, 0, 400, 0), f.rest(0.2f), f.fly(0.45f, 0, 400, 0), f.rest(1);
    SAYS(f, "clean");
    f.fly(0.45f, 0, 400, 0), f.fly(0.1f, 0, -150, 0), f.fly(0.49f, 0, 400, 0), f.rest(1);
    SAYS(f, "clean");
    // two at once are too far, two with a breath between them are two
    f.fly(1.8f, 0, 400, 0), f.rest(1);
    SAYS(f, "STOP SOONER: 360 DEGREES TOO FAR");
    assert(f.c.in_a_row == 0);
    f.fly(0.9f, 0, 400, 0), f.rest(0.6f), f.fly(0.9f, 0, 400, 0), f.rest(1);
    assert(f.tries == 2 && f.c.last.clean && f.c.in_a_row == 2);
    f.tries = 0;
    // an unfinished one long ago has no part in the next
    f.fly(0.375f, 0, 400, 0), std::fill(f.now, f.now + 3, 0.0f), std::fill(f.p.rotation, f.p.rotation + 3, 0.0f), f.p.rotation[3] = 1;
    f.rest(0.6f), f.fly(0.9f, 0, 400, 0), f.rest(1);
    SAYS(f, "clean");
    f.level(), f.fly(0.2f, 0, 300, 0), f.rest(0.6f), f.fly(0.9f, 0, 400, 0), f.rest(0.3f), f.fly(0.2f, 0, -300, 0), f.rest(1);  // out of a bank of 60
    SAYS(f, "clean");
    // over, but then it does not level out
    f.fly(0.97f, 0, 400, 0), f.fly(0.2f, 300, 0, 0), f.rest(1.5f);
    SAYS(f, "LEVEL OUT AT THE END");
}

static void spins() {
    const Lesson l = shipped("02-yaw-spin.txt");
    for (const float rate : {200.0f, 400.0f, 700.0f})
        for (const float way : {1.0f, -1.0f}) {
            Pilot f(l, 3, 5);
            f.rest(1), f.fly(360 / rate, 0, 0, rate * way), f.rest(1);
            SAYS(f, "clean");
        }
    Pilot f(l, 3, 5);
    f.rest(1), f.fly(0.65f, 0, 0, 400), f.rest(1);
    SAYS(f, "SPIN FURTHER: 100 DEGREES WERE MISSING");
    f.fly(1.2f, 0, 0, 400), f.rest(1);
    SAYS(f, "STOP SOONER: 120 DEGREES TOO FAR");
    f.fly(3, 0, 0, 120), f.rest(1);
    SAYS(f, "SPIN FASTER: 2.7 S, TRY UNDER 2 S");
    f.fly(0.9f, 0, 0, 400, -5), f.rest(1);
    SAYS(f, "HOLD THE THROTTLE WHILE YOU SPIN");
    f.fly(0.15f, 0, 0, 400), f.fly(0.9f, 0, 400, 0), f.rest(1);  // some yaw before another trick is no spin
    SAYS(f, "SPIN, DO NOT ROLL");
    for (const float tilt : {10.0f, 20.0f, 30.0f}) {  // in forward flight, about the world's vertical
        Pilot t(l, 8, 20);
        t.p.rotation[0] = -std::sin(tilt / 2 / 57.29578f), t.p.rotation[3] = std::cos(tilt / 2 / 57.29578f);
        t.rest(1), t.fly(0.9f, 0, -400 * std::sin(tilt / 57.29578f), 400 * std::cos(tilt / 57.29578f)), t.rest(1);
        SAYS(t, "clean");
        t.fly(0.9f, 0, 0, 400), t.rest(1);  // and about its own axis
        SAYS(t, "clean");
    }
    f.fly(0.9f, 0, 0, 400), f.rest(0.1f), f.fly(0.2f, -200, 0, 0, -8), f.rest(1.5f, -10), f.level();  // on into a dive
    SAYS(f, "clean");
    f.fly(0.5f, 0, 0, 360), f.rest(1);  // a half turn: the way back
    assert(f.tries == 0);
}

// The lesson that comes with the mod asks for what the detector's slow Split-S asks for. From Ben's first flight.
static void easy_split() {
    const Lesson l = shipped("03-split-s.txt");
    const auto flown = [&](float roll, float rolling, float glide, float pull, float pulling, float down) {
        Pilot f(l, 12);
        f.rest(1), f.fly(rolling, 0, roll / rolling, 0), f.rest(glide, -1), f.fly(pulling, pull / pulling, 0, 0, down), f.rest(1.2f);
        if (!f.tries) f.level();
        return f.result();
    };
    const auto is = [&](const std::string &got, const char *want, int line) {
        if (got != want) std::printf("line %d: \"%s\", not \"%s\"\n", line, got.c_str(), want), ++g_wrong;
    };
    is(flown(180, 1.3f, 0.1f, 180, 1, -8), "clean", __LINE__);
    is(flown(180, 0.5f, 0.1f, 180, 1.9f, -5), "clean", __LINE__);
    is(flown(219, 0.6f, 0.1f, 150, 1, -8), "clean", __LINE__);
    is(flown(145, 0.5f, 0.1f, 180, 1, -8), "clean", __LINE__);
    is(flown(180, 0.5f, 0.1f, 126, 0.8f, -8), "clean", __LINE__);      // the nose 54 down
    is(flown(180, 0.6f, 1.5f, 170, 1.2f, -5), "clean", __LINE__);      // a long glide upside down
    is(flown(180, 1.2f, 1.6f, 180, 2, -4), "FLY IT FASTER: 4.2 S, TRY UNDER 4 S", __LINE__);
    is(flown(180, 0.5f, 0.1f, 180, 1, -1), "LET IT FALL: LESS THROTTLE WHEN YOU PULL", __LINE__);
    is(flown(180, 0.5f, 0.1f, 100, 0.8f, -8), "PULL FURTHER: THE NOSE WAS 80 DOWN", __LINE__);
    // and the detector sees the slow one too
    tricks::Tracker t;
    Pilot f(l, 12);
    const auto both = [&](float seconds, float pitch, float roll, float up) {
        f.p.velocity[2] = up;
        for (float s = 0; s < seconds; s += kTick) turn(f.p, pitch, roll, 0), t.step(kTick, f.p, {});
    };
    both(1, 0, 0, 0), both(1.3f, 0, 138, 0), both(0.6f, 0, 0, -1), both(1.6f, 112, 0, -5), both(0.5f, 0, 0, 0);
    assert(t.landed.size() == 1 && t.landed[0].trick == tricks::SplitS);
}

static void splits() {  // with narrow limits, to see every hint
    Lesson l;
    std::string why;
    assert(parse("trick Split-S\nheight 15\nroll 180 +-30 in 0.8\npull to level in 1.5\ndrop 3.5\n", l, why));
    Pilot f(l, 10);
    const auto split = [&](float roll, float wait, float pull, float rate = 450, float down = -8) {
        f.fly(roll / rate, 0, rate, 0, 0), f.rest(wait, -2), f.fly(pull / 200, 200, 0, 0, down), f.rest(1.2f);
    };
    f.rest(1), split(180, 0.1f, 180);
    SAYS(f, "clean");
    assert(f.c.last.rows.size() == 3 && f.c.last.rows[2].state == Row::Good);
    f.level(), split(180, 0.05f, 180, 700);
    SAYS(f, "clean");
    f.level(), split(180, 0.1f, 145);  // the nose 35 down: fast flight
    SAYS(f, "clean");
    f.level(), f.fly(0.4f, 0, 450, 0), f.fly(0.6f, 200, 0, 0, -8), f.rest(0.2f, -8), f.fly(0.3f, 200, 0, 0, -4), f.rest(1);  // a short rest on the way
    SAYS(f, "clean");
    f.level(), split(180, 0.1f, 120), f.level();
    SAYS(f, "PULL FURTHER: THE NOSE WAS 60 DOWN");
    assert(f.c.last.rows[0].state == Row::Good && f.c.last.rows[1].state == Row::Wrong && f.c.last.rows[2].state == Row::Open);
    split(180, 0.1f, 240), f.level();
    SAYS(f, "STOP SOONER: THE NOSE WAS 60 UP");
    split(120, 0, 180), f.level();
    SAYS(f, "FINISH THE ROLL BEFORE YOU PULL");
    split(80, 0, 200), f.level();  // no more than a hard turn
    assert(f.tries == 0);
    split(180, 0.8f, 180);
    SAYS(f, "PULL SOONER");
    f.level(), f.fly(0.4f, 0, 450, 0), f.fly(0.1f, 120, 0, 0), f.rest(0.7f), f.fly(0.84f, 200, 0, 0, -8), f.rest(1);  // a nudge is no pull
    SAYS(f, "PULL SOONER");
    f.level(), split(180, 0.1f, 180, 150);
    SAYS(f, "ROLL FASTER: 1 S, TRY UNDER 0.8 S");
    f.level(), split(180, 0.1f, 180, 450, 3);
    SAYS(f, "LET IT FALL: LESS THROTTLE WHEN YOU PULL");
    f.level(), f.fly(0.4f, 0, 450, 0), f.rest(0.1f), f.fly(0.9f, -200, 0, 0, -4), f.rest(1);
    SAYS(f, "PULL, DO NOT PUSH");
    f.level(), f.fly(0.4f, 0, 450, 0), f.rest(0.7f), f.fly(0.4f, 0, 450, 0), f.rest(1);
    SAYS(f, "PULL, DO NOT ROLL");
    f.level(), f.fly(0.4f, 0, 450, 0), f.fly(0.4f, 200, 0, 0, -20), f.crash(Hit::Ground);
    SAYS(f, "START HIGHER");
    assert(f.c.last.rows[0].state == Row::Open && f.c.in_a_row == 0);
    f.level(), f.fly(0.4f, 0, 450, 0), f.fly(0.4f, 200, 0, 0, -20), f.crash(Hit::Other);
    SAYS(f, "FIND MORE SPACE");
    f.level(), f.fly(0.4f, 0, 450, 0), f.fly(0.4f, 200, 0, 0, -20), f.p.altitude = 0.3f, f.p.crashed = true, f.crash(Hit::None), f.p.crashed = false;
    SAYS(f, "START HIGHER");  // no impact came with it
    f.p.altitude = 50;
    // what comes after a hit is a tumble, until the drone flew level for a while
    f.level(), f.fly(0.4f, 0, 450, 0), f.crash(Hit::Other), f.fly(0.6f, -700, 0, 0), f.rest(0.3f), f.fly(0.6f, 100, 600, 0), f.rest(0.2f), f.fly(0.5f, 0, 700, 0), f.level();
    SAYS(f, "FIND MORE SPACE");
    f.rest(1), f.crash(Hit::Other), f.rest(0.3f), f.fly(0.6f, 0, 650, 0), f.level();
    assert(f.tries == 0);
    f.fly(0.4f, 0, 450, 0, 8), f.rest(0.1f, 0), f.fly(0.9f, 200, 0, 0, -5), f.rest(1);  // out of a climb: from the top it counts
    SAYS(f, "clean");
    f.level(), f.crash(Hit::Other);  // in level flight: no try
    assert(f.tries == 0);
    // put elsewhere in the middle: what is left is no Split-S
    f.level(), f.fly(0.4f, 0, 450, 0), f.p.position[0] += 100;
    std::fill(f.p.rotation, f.p.rotation + 3, 0.0f), f.p.rotation[3] = 1, f.rest(2);
    assert(f.tries == 0);
    f.fly(0.3f, 0, 450, 0), f.p.position[0] += 100, f.fly(0.5f, 0, 450, 0), f.level();  // the rest of it is none either
    assert(f.tries == 0);
    f.fly(0.4f, 0, 450, 0), std::fill(f.p.rotation, f.p.rotation + 3, 0.0f), f.p.rotation[3] = 1, f.fly(0.2f, 0, 450, 0), f.level();
    assert(f.tries == 0);
    f.fly(0.4f, 0, 450, 0), f.p.armed = false, f.rest(0.5f), f.p.armed = true, f.level();  // disarmed
    assert(f.tries == 0);
}

static void loops() {
    const Lesson l = shipped("04-power-loop.txt");
    Pilot f(l, 12);
    const auto loop = [&](float degrees, float rate, float up) {
        const float t = degrees / rate / 2;
        f.fly(t, rate, 0, 0, up), f.fly(t, rate, 0, 0, -up), f.rest(1);
    };
    f.rest(1), loop(360, 300, 12);
    SAYS(f, "clean");
    f.noise = 10, loop(360, 100, 5);  // slow and wide: its start is slower than 75 degrees a second for a moment
    SAYS(f, "clean");
    f.noise = 0, f.level(), loop(345, 180, 8);
    SAYS(f, "clean");
    f.level(), f.fly(0.6f, 65, 0, 0, 5), f.fly(1.2f, 120, 0, 0, 5), f.fly(1.18f, 120, 0, 0, -8), f.rest(1);  // it begins so slowly that it still counts as level
    SAYS(f, "clean");
    f.level(), f.fly(1.5f, 35, 0, 0, 5), f.fly(1, 150, 0, 0, 5), f.fly(0.9f, 150, 0, 0, -6), f.rest(1);  // and so slowly that it is no move yet
    SAYS(f, "clean");
    f.level(), f.fly(1.3f, 35, 0, 0, 3), f.fly(1.1f, 150, 0, 0, 1.5f), f.fly(1, 150, 0, 0, -3), f.rest(1);  // the height won while easing in counts
    SAYS(f, "clean");
    f.level(), f.fly(1, 180, 0, 0, 8), f.fly(0.7f, 20, 0, 0), f.fly(0.93f, 180, 0, 0, -8), f.rest(1);  // it floats over the top
    SAYS(f, "clean");
    for (const float yaw : {0.0f, 180.0f}) {  // a correction at the top does not cut it in two
        f.level(), f.fly(1.2f, 150, 0, 0, 8), f.fly(0.2f, 60, 180 - yaw, yaw), f.fly(1.12f, 150, 0, 0, -8), f.rest(1);
        SAYS(f, "clean");
    }
    f.level(), f.fly(0.6f, 300, 0, 0, 12), f.fly(0.4f, 300, 0, 0, -8), f.rest(0.4f), f.fly(0.2f, 300, 0, 0), f.rest(1);  // a rest, almost level
    SAYS(f, "clean");
    f.level(), loop(360, 300, 4);
    SAYS(f, "MAKE THE LOOP BIGGER: MORE THROTTLE ON THE WAY UP");
    f.level(), loop(290, 300, 12), f.level();
    SAYS(f, "PULL FURTHER: 70 DEGREES WERE MISSING");
    f.fly(1.2f, -300, 0, 0), f.rest(1);
    SAYS(f, "PULL, DO NOT PUSH");
    Pilot slow(l, 4.4f);
    slow.rest(1), slow.fly(0.6f, 300, 0, 0, 3), slow.fly(0.6f, 300, 0, 0, -3), slow.rest(1);
    SAYS(slow, "COME IN FASTER: 5 M/S, YOU NEED 6");  // 5.3 with the climb
    assert(slow.c.last.rows[0].state == Row::Wrong);
}

static void rewinds() {
    const Lesson l = shipped("05-rewind.txt");
    for (const float rate : {500.0f, 800.0f}) {
        Pilot f(l);
        f.rest(1), f.fly(180 / rate, 0, rate, 0), f.rest(0.05f), f.fly(180 / rate, 0, -rate, 0), f.rest(1);
        SAYS(f, "clean");
    }
    Pilot f(l);
    f.rest(1), f.fly(0.3f, 0, 600, 0), f.rest(0.7f), f.fly(0.3f, 0, -600, 0), f.rest(1);
    SAYS(f, "ROLL BACK SOONER");
    f.fly(0.245f, 0, 600, 0), f.fly(0.245f, 0, -600, 0), f.rest(1);
    SAYS(f, "FINISH THE ROLL BEFORE YOU ROLL BACK");
    f.fly(0.3f, 0, 600, 0), f.rest(0.05f), f.fly(0.22f, 0, -600, 0), f.rest(1), f.level();
    SAYS(f, "ROLL BACK FURTHER: 55 DEGREES WERE MISSING");
    f.fly(0.6f, 0, 600, 0), f.rest(1);
    SAYS(f, "STOP SOONER: 180 DEGREES TOO FAR");
    f.fly(0.3f, 0, 600, 0), f.rest(0.6f), f.fly(0.3f, 0, 600, 0), f.rest(1);
    SAYS(f, "ROLL BACK THE OTHER WAY");
    f.fly(0.9f, 0, 200, 0), f.fly(0.3f, 0, -600, 0), f.rest(1);
    SAYS(f, "ROLL FASTER: 0.8 S, TRY UNDER 0.6 S");
}

// Flying back to the start is no try, in any lesson.
// Fast flight: the nose is 65 degrees down all the time, and that is level.
static void fast() {
    const auto lean = [](Pilot &f) { f.p.rotation[0] = -std::sin(32.5f / 57.29578f), f.p.rotation[3] = std::cos(32.5f / 57.29578f), f.rest(1); };
    Pilot roll(shipped("01-roll.txt"), 35), split(shipped("03-split-s.txt"), 35), rewind(shipped("05-rewind.txt"), 35), spin(shipped("02-yaw-spin.txt"), 35);
    lean(roll), roll.fly(0.48f, 0, 800, 0), roll.rest(1);
    SAYS(roll, "clean");
    lean(split), split.fly(0.4f, 0, 450, 0), split.rest(0.1f), split.fly(0.25f, 200, 0, 0, -12), split.rest(0.15f, -12), split.rest(1);
    SAYS(split, "clean");  // it leaves as it came: the nose 65 down, the other way
    lean(split), split.fly(0.4f, 0, 450, 0), split.rest(0.1f), split.fly(0.9f, 200, 0, 0, -8), split.level();
    SAYS(split, "STOP SOONER: THE NOSE WAS 65 UP");
    lean(rewind), rewind.fly(0.3f, 0, 600, 0), rewind.rest(0.05f), rewind.fly(0.3f, 0, -600, 0), rewind.rest(1);
    SAYS(rewind, "clean");
}

static void long_frame(Pilot &f, float seconds, float pitch, float roll) {  // the game stands still, the drone flies on
    for (float s = 0; s < seconds - kTick / 2; s += kTick) turn(f.p, pitch, roll, 0);
    f.tries += f.c.step(0.1f, f.p, Hit::None);
}
static void stutter() {
    Pilot f(shipped("01-roll.txt")), g(shipped("04-power-loop.txt"), 12);
    f.rest(1), f.fly(0.25f, 0, 500, 0), long_frame(f, 0.2f, 0, 500), f.fly(0.27f, 0, 500, 0), f.rest(1);
    SAYS(f, "clean");
    g.rest(1), g.fly(0.9f, 180, 0, 0, 8), long_frame(g, 0.3f, 180, 0), g.fly(0.8f, 180, 0, 0, -8), g.rest(1);
    SAYS(g, "clean");
}

static void flight_back() {
    for (const char *file : {"01-roll.txt", "02-yaw-spin.txt", "03-split-s.txt", "04-power-loop.txt", "05-rewind.txt"}) {
        Pilot f(shipped(file), 12);
        f.noise = 8, f.rest(1);
        for (const float bank : {35.0f, 50.0f, 75.0f, 100.0f}) {  // a banked turn and back out of it, half and whole: pitch and yaw hold the circle
            for (const float turned : {180.0f, 360.0f}) {
                const float rate = 120, t = turned / rate, b = bank / 57.29578f;
                f.fly(0.2f, 0, bank / 0.2f, 0), f.round = -rate, f.fly(t, rate * std::sin(b), 0, -rate * std::cos(b)), f.round = 0;
                f.fly(0.2f, 0, -bank / 0.2f, 0), f.level();
            }
        }
        f.level(), f.fly(0.45f, 0, 0, 400), f.rest(1);                  // a half turn on the yaw
        f.fly(0.3f, -150, 0, 0), f.rest(1), f.fly(0.3f, 150, 0, 0), f.rest(1);  // nose down to go faster, and up
        for (int i = 0; i < 4; ++i) f.fly(0.25f, 0, 240, 0), f.fly(0.5f, 0, -240, 0), f.fly(0.25f, 0, 240, 0);  // a slalom
        f.rest(1);
        if (f.tries) std::printf("%s: %d tries on the way back, \"%s\"\n", file, f.tries, f.c.last.hint.c_str()), ++g_wrong;
    }
}

// A recorded lap (race.cpp's ghosts): "GFPVGHO1", a count, then time, position, rotation.
static void recorded(const char *path) {
    const std::string b = read(path);
    uint32_t n = 0;
    assert(b.size() >= 12 && b.compare(0, 8, "GFPVGHO1") == 0);
    std::memcpy(&n, b.data() + 8, 4);
    const size_t each = (b.size() - 12) / std::max(n, 1u);
    std::printf("%s: %u samples of %zu bytes\n", path, n, each);
    assert(each == 32);
    for (const char *file : {"01-roll.txt", "02-yaw-spin.txt", "03-split-s.txt", "04-power-loop.txt", "05-rewind.txt"}) {
        Pilot f(shipped(file));
        float v[8], last[8];
        for (uint32_t i = 0; i < n; ++i) {
            std::memcpy(v, b.data() + 12 + i * 32, 32);
            if (i && v[0] > last[0]) {
                const float dt = v[0] - last[0];
                const float *q = v + 4, *o = last + 4;  // the turn from o to q, about the world's axes
                float d[4] = {-q[3] * o[0] + q[0] * o[3] - q[1] * o[2] + q[2] * o[1], -q[3] * o[1] + q[1] * o[3] - q[2] * o[0] + q[0] * o[2],
                              -q[3] * o[2] + q[2] * o[3] - q[0] * o[1] + q[1] * o[0], q[0] * o[0] + q[1] * o[1] + q[2] * o[2] + q[3] * o[3]};
                if (d[3] < 0)
                    for (float &x : d) x = -x;
                const float s = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), angle = 2 * std::atan2(s, d[3]);
                for (int a = 0; a < 3; ++a) f.p.spin[a] = s > 1e-6f ? d[a] / s * angle / dt : 0, f.p.velocity[a] = (v[1 + a] - last[1 + a]) / dt;
                std::copy(v + 1, v + 4, f.p.position), std::copy(q, q + 4, f.p.rotation), f.p.altitude = 20;
                if (f.c.step(dt, f.p, Hit::None)) std::printf("  %s at %.1f s: %s\n", file, double(v[0]), f.c.last.clean ? "clean" : f.c.last.hint.c_str());
            }
            std::copy(v, v + 8, last);
        }
    }
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) recorded(argv[i]);
    files(), rolls(), spins(), splits(), easy_split(), loops(), rewinds(), fast(), stutter(), flight_back();
    assert(g_wrong == 0);
    std::puts("ok");
}
