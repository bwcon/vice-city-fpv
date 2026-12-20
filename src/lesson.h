// The trick trainer: reads a trick file and judges each try. Pure functions, also built by tests/lesson_check.cpp.
// The format and the rules are in docs/superpowers/specs/2026-12-19-trick-trainer-design.md.
//
// The judge keeps what the drone did since it was last level, cuts it into moves (a turn about one of the drone's own
// axes, one way) and lays the steps of the trick beside them. One hint comes out, for the first thing that went wrong.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <sstream>
#include <string>
#include <vector>

#include "track.h"  // clean_name
#include "trick_rules.h"

namespace lesson {

constexpr size_t kMostSteps = 12, kMostAbout = 300;
// Level: turning slower than this (degrees a second), no more than so far over to a side or with the nose up, and the nose no
// more than kLevelNose down: that is how a drone lies in fast flight.
constexpr float kLevelTilt = 45, kLevelNose = 75, kLevelRate = 75;
constexpr int kCleanTries = 3;                     // in a row: the lesson is done

struct Step {
    int axis = 0;           // 0 pitch, 1 roll, 2 yaw
    float degrees = 0;      // pitch: pull is positive, push negative. Roll, yaw: either way, or negative: back the way it came
    bool to_level = false;  // judged by how the drone lies at the end
    float slack = 30, within = 0;  // degrees; seconds at most, 0: any time
};
struct Lesson {
    std::string name, author, video, video_by, about;
    int level = 0;  // 0 beginner, 1 intermediate, 2 advanced
    float height = 0, climb = 0, drop = 0, keep = 0, speed = 0, time = 0, pause = 0.5f, after = 1;  // 0: not asked; time: for all steps
    std::vector<Step> steps;
};

inline const char *level_name(int level) { return level <= 0 ? "Beginner" : level == 1 ? "Intermediate" : "Advanced"; }

inline std::string number(float v, int digits = 0) {
    char s[24];
    std::snprintf(s, sizeof s, "%.*f", digits, double(v));
    std::string out = s;
    if (digits && out.find('.') != std::string::npos) {
        while (out.back() == '0') out.pop_back();
        if (out.back() == '.') out.pop_back();
    }
    return out == "-0" ? "0" : out;
}
inline std::string fives(float v) { return number(std::round(std::fabs(v) / 5) * 5); }  // nobody flies to the degree
// "PULL", "ROLL BACK"
inline std::string verb(int axis, bool back) { return axis == 0 ? (back ? "PUSH" : "PULL") : std::string(axis == 1 ? "ROLL" : "SPIN") + (back ? " BACK" : ""); }
inline std::string verb(const Step &s) { return verb(s.axis, s.degrees < 0); }
inline std::string label(const Step &s) {
    std::string v = verb(s);
    for (size_t i = 1; i < v.size(); ++i) v[i] = char(std::tolower(uint8_t(v[i])));
    return v + (s.to_level ? " to level" : " " + number(std::fabs(s.degrees)) + "\xC2\xB0");
}

// ---- The file

// Only YouTube, and only letters that an address has: it goes to the browser.
inline bool video_ok(const std::string &url) {
    static const char *const kSites[] = {"https://www.youtube.com/", "https://youtube.com/", "https://youtu.be/"};
    return url.size() < 200 && std::any_of(std::begin(kSites), std::end(kSites), [&](const char *s) { return url.rfind(s, 0) == 0; }) &&
           std::all_of(url.begin(), url.end(), [](char c) { return std::isalnum(uint8_t(c)) ? uint8_t(c) < 128 : c && std::strchr(":/?=&._-", c); });
}

// False: the file has a word or a number that this mod does not know. `why` says which.
inline bool parse(std::string text, Lesson &out, std::string &why) {
    const auto bad = [&](const std::string &reason) { return why = reason, false; };
    const auto value = [](const std::string &word, float least, float most, float &v) {
        char *end = nullptr;
        v = std::strtof(word.c_str(), &end);
        return end != word.c_str() && !*end && v >= least && v <= most;  // false for nan too
    };
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);  // Notepad's mark
    Lesson l;
    bool turned[3] = {};
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        std::string clean;
        for (char c : line)
            if (c >= 32 && c < 127) clean += c;
            else if (c == '\t') clean += ' ';
        std::istringstream words(clean);
        std::string key, word, rest;
        if (!(words >> key)) continue;
        std::getline(words >> std::ws, rest);
        if (key == "trick") l.name = race::clean_name(rest);
        else if (key == "author") l.author = race::clean_name(rest);
        else if (key == "about") l.about = rest;
        else if (key == "level") {
            l.level = rest == "beginner" ? 0 : rest == "intermediate" ? 1 : rest == "advanced" ? 2 : -1;
            if (l.level < 0) return bad("level is beginner, intermediate or advanced");
        } else if (key == "video") {
            const size_t space = rest.find(' ');
            l.video = rest.substr(0, space), l.video_by = space == std::string::npos ? "" : race::clean_name(rest.substr(space));
            if (!video_ok(l.video)) return bad("a video must be on youtube.com or youtu.be");
        } else if (key == "pull" || key == "push" || key == "roll" || key == "spin") {
            Step s;
            s.axis = key == "roll" ? 1 : key == "spin" ? 2 : 0;
            std::istringstream in(rest);
            in >> word;
            if (word == "to") {
                if (!(in >> word) || word != "level" || s.axis != 0) return bad("\"" + clean + "\": only pull and push go to level");
                s.to_level = true, s.degrees = 180, s.slack = kLevelTilt;
            } else if (!value(word, -1440, 1440, s.degrees) || std::fabs(s.degrees) < 45) {
                return bad("\"" + clean + "\" needs degrees, from 45 to 1440");
            }
            if (key == "push") s.degrees = -s.degrees;
            if (l.steps.empty() && std::fabs(s.degrees) < (s.axis == 2 ? 180 : 120)) return bad("the first step must turn 120 degrees or more, a spin 180");
            if (!l.steps.empty() && l.steps.back().axis == s.axis && (l.steps.back().degrees > 0) == (s.degrees > 0))
                return bad("\"" + clean + "\" goes on the same way: write it as one step");
            if (s.axis && s.degrees < 0 && !turned[s.axis]) return bad("\"" + clean + "\" goes back, but nothing went there before it");
            turned[s.axis] = true;
            while (in >> word) {
                if (word.rfind("+-", 0) == 0) {
                    if (!value(word.substr(2), 5, 90, s.slack)) return bad("\"" + word + "\" is from +-5 to +-90");
                } else if (word == "in") {
                    if (!(in >> word) || !value(word, 0.1f, 10, s.within)) return bad("\"" + clean + "\": in needs seconds, from 0.1 to 10");
                } else {
                    return bad("this version does not know \"" + word + "\"");
                }
            }
            l.steps.push_back(s);
        } else {
            float *const to = key == "height" ? &l.height : key == "climb" ? &l.climb : key == "drop" ? &l.drop : key == "keep" ? &l.keep
                              : key == "speed" ? &l.speed : key == "time" ? &l.time : key == "pause" ? &l.pause : key == "after" ? &l.after : nullptr;
            if (!to) return bad("this version does not know \"" + key + "\"");
            if (!value(rest, 0, 200, *to)) return bad("\"" + clean + "\" needs a number");
        }
    }
    if (l.name.empty()) return bad("it has no name");
    if (l.steps.empty() || l.steps.size() > kMostSteps) return bad("a trick has 1 to 12 steps");
    if (l.about.size() > kMostAbout) return bad("its text has more than 300 letters");
    return out = std::move(l), true;
}

// ---- The judge

enum class Hit { None, Ground, Other };
struct Row {
    std::string label, value;
    enum State { Open, Good, Wrong } state = Open;
};
struct Result {
    bool clean = false;
    std::string hint;  // "" with clean false: no clear reason
    std::vector<Row> rows;
};

// What the pilot must do, before the first try.
inline std::vector<Row> rows(const Lesson &l) {
    std::vector<Row> r;
    if (l.speed > 0) r.push_back({"Speed " + number(l.speed, 1) + " m/s", "", Row::Open});
    for (const Step &s : l.steps) r.push_back({label(s), "", Row::Open});
    if (l.time > 0) r.push_back({"In " + number(l.time, 1) + " s", "", Row::Open});
    if (l.climb > 0) r.push_back({"Climb " + number(l.climb, 1) + " m", "", Row::Open});
    if (l.drop > 0) r.push_back({"Drop " + number(l.drop, 1) + " m", "", Row::Open});
    if (l.keep > 0) r.push_back({"Lose at most " + number(l.keep, 1) + " m", "", Row::Open});
    return r;
}

class Coach {
public:
    Result last;
    int in_a_row = 0;  // clean tries

    void set(const Lesson &l) { m_lesson = l, last = {false, "", rows(l)}, in_a_row = 0, clear(); }
    void clear() { m_past.clear(), m_now = 0, m_level = m_calm = 0, m_wait = m_have = false; }  // the drone was put elsewhere

    // One tick of flight. True: a try ended, see `last`.
    bool step(float dt, const tricks::Pose &p, Hit hit) {
        dt = std::clamp(dt, 0.0f, 0.15f);
        if (m_lesson.steps.empty()) return false;
        if (hit != Hit::None || p.crashed) {
            const bool was = first(moves()) >= 0;
            if (was) {
                last = {false, hit == Hit::Ground || (hit == Hit::None && p.altitude < 2) ? "START HIGHER" : "FIND MORE SPACE", rows(m_lesson)};
                in_a_row = 0;
            }
            return clear(), m_wait = true, was;  // it tumbles on: no try
        }
        if (!p.armed || p.on_ground) return clear(), false;
        // The turn since the last tick, about the drone's own axes. Not the gyro's rate times dt: a long frame is cut, and the drone flew on.
        float turn[3] = {}, jump = 0;
        if (m_have) {
            for (int i = 0; i < 3; ++i) jump = std::max(jump, std::fabs(p.position[i] - m_at[i]));
            const float *a = m_turned, *b = p.rotation;
            float d[4] = {a[3] * b[0] - a[0] * b[3] - a[1] * b[2] + a[2] * b[1], a[3] * b[1] - a[1] * b[3] - a[2] * b[0] + a[0] * b[2],
                          a[3] * b[2] - a[2] * b[3] - a[0] * b[1] + a[1] * b[0], a[3] * b[3] + a[0] * b[0] + a[1] * b[1] + a[2] * b[2]};
            const float s = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), angle = 2 * std::atan2(s, std::fabs(d[3])) * 57.29578f;
            for (int i = 0; i < 3 && s > 1e-7f; ++i) turn[i] = (d[3] < 0 ? -d[i] : d[i]) / s * angle;
            if (jump > 15 || (angle > 60 && dt < 0.05f)) clear(), m_wait = true, std::fill(turn, turn + 3, 0.0f);
        }
        std::copy(p.position, p.position + 3, m_at), std::copy(p.rotation, p.rotation + 4, m_turned), m_have = true;

        Sample s{};
        float right[3], up[3];
        tricks::axis(p.rotation, 0, right), tricks::axis(p.rotation, 1, s.ahead), tricks::axis(p.rotation, 2, up);
        for (int a = 0; a < 3; ++a) s.turn[a] = turn[a], s.w[a] = dt > 0 ? turn[a] / dt : 0;
        s.at = m_now += dt, s.up = up[2], s.bank = up[2] / std::max(std::hypot(up[2], right[2]), 0.15f), s.height = p.position[2];
        s.vx = p.velocity[0], s.vy = p.velocity[1];
        s.speed = std::sqrt(p.velocity[0] * p.velocity[0] + p.velocity[1] * p.velocity[1] + p.velocity[2] * p.velocity[2]);
        const float rate = std::sqrt(s.w[0] * s.w[0] + s.w[1] * s.w[1] + s.w[2] * s.w[2]), tilt = std::cos(kLevelTilt / 57.29578f);
        s.level = rate < kLevelRate && s.bank > tilt && s.up > (s.ahead[2] > 0 ? tilt : std::cos(kLevelNose / 57.29578f));
        m_level = s.level ? m_level + dt : 0, m_calm = s.level && rate < kTurning ? m_calm + dt : 0;
        if (m_wait && m_level < 0.5f) return false;
        m_wait = false;
        m_past.push_back(s);

        // ponytail: it cuts the whole past into moves again on each tick, 12 s at most. 43 us at 240 fps; keep the moves if it ever costs time.
        const std::vector<Move> all = moves();
        const int from = first(all);
        if (from < 0) {  // no try: the last of the level flight stays, for the slow start of a loop
            const double keep = s.level ? 2 : kLongest + 2;
            while (m_now - m_past.front().at > keep) m_past.pop_front();
            return false;
        }
        const Judged j = judge(all, size_t(from));
        const bool late = j.done && m_now - j.end > m_lesson.after + 0.1;  // it is not level in time any more
        if (!(j.done && m_level >= 0.2f) && !late && m_calm < kLevelEnds && m_now - m_past[all[size_t(from)].a].at < kLongest) return false;
        last = j.result;
        in_a_row = last.clean ? in_a_row + 1 : 0;
        return clear(), true;
    }

private:
    static constexpr float kTurning = 40;   // degrees a second: slower is a rest
    static constexpr float kSmall = 25;     // degrees: a shorter move is a correction
    static constexpr float kMove = 45;      // a move this long that fits no step is a wrong one; a shorter one does not cut another in two
    static constexpr float kStray = 70;     // so far another axis may turn in half a turn. After a whole one the nose tells
    static constexpr float kOver = -0.45f;  // up's z, or the cosine of the bank: a pitch or a roll went well past the side. A hard turn adds up pitch too, but stays above
    static constexpr float kLevelEnds = 0.7f, kLongest = 10;  // seconds level, and in all: the try is over

    struct Sample {
        float turn[3], w[3], ahead[3], up, bank, height, speed, vx, vy;  // turn, w: pitch, roll, yaw, in degrees and degrees a second; up: its z; bank: a cosine
        double at;
        bool level;
    };
    struct Move {
        int axis, way;
        size_t a, b;  // the first and the last sample
        float degrees;
    };
    struct Judged {
        bool done = false;  // every step was flown far enough
        double end = 0;     // when the last one was over
        Result result;
    };

    float sum(int axis, size_t a, size_t b) const {
        float d = 0;
        for (size_t i = a; i <= b; ++i) d += m_past[i].turn[axis];
        return d;
    }
    // What one sample adds to a move. A roll or a spin about an axis between the two (Betaflight's camera angle mix, or a spin
    // of a tilted drone about the world's vertical) is one whole turn to the eye: both count.
    static float part(const Sample &s, int axis, int way) {
        const float t = s.turn[axis] * float(way), other = axis == 1 ? s.turn[2] : axis == 2 ? s.turn[1] : 0;
        return t > std::fabs(other) ? std::hypot(t, other) : t;
    }
    float turned(int axis, int way, size_t a, size_t b) const {
        float d = 0;
        for (size_t i = a; i <= b; ++i) d += part(m_past[i], axis, way);
        return d;
    }
    // Where a move began that the pilot eased into, slower than kTurning.
    size_t eased(const Move &m) const {
        size_t n = m.a;
        while (n > 0 && m_past[n - 1].turn[m.axis] * float(m.way) > 0) --n;
        return n;
    }
    // The move is as long as a step wants and the drone flew level after it: what comes now is something new.
    bool over(const Move &m, size_t i) const {
        if (m_past[i].at - m_past[m.b].at < 0.05 || !level_between(m.b, i)) return false;
        return std::any_of(m_lesson.steps.begin(), m_lesson.steps.end(), [&](const Step &s) { return s.axis == m.axis && (s.to_level ? m_past[m.b].up > 0.7f : m.degrees >= std::fabs(s.degrees) - s.slack); });
    }
    // A short rest or a small correction does not end a move.
    std::vector<Move> moves() const {
        std::vector<Move> all;
        for (size_t i = 0; i < m_past.size(); ++i) {
            const Sample &s = m_past[i];
            int axis = 0;
            for (int a = 1; a < 3; ++a)
                if (std::fabs(s.w[a]) > std::fabs(s.w[axis])) axis = a;
            if (std::fabs(s.w[axis]) < kTurning) continue;
            const int way = s.w[axis] > 0 ? 1 : -1;
            size_t k = all.size();
            while (k > 0 && (all[k - 1].axis != axis || all[k - 1].way != way) && all[k - 1].degrees < kMove) --k;
            if (k > 0 && all[k - 1].axis == axis && all[k - 1].way == way && s.at - m_past[all[k - 1].b].at <= std::max(m_lesson.pause, 0.1f) && !over(all[k - 1], i)) {
                all.resize(k);
                Move &m = all.back();
                m.degrees += turned(axis, way, m.b + 1, i), m.b = i;
            } else {
                all.push_back({axis, way, i, i, part(s, axis, way)});
            }
        }
        all.erase(std::remove_if(all.begin(), all.end(), [](const Move &m) { return m.degrees < kSmall; }), all.end());
        return all;
    }
    static bool fits(const Step &s, const Move &m, int before) {  // before: the way of the last move about this axis
        if (s.axis != m.axis) return false;
        return s.axis == 0 ? (s.degrees > 0) == (m.way > 0) : s.degrees > 0 || m.way != before;
    }
    bool level_between(size_t a, size_t b) const {
        for (size_t i = a; i < b; ++i)
            if (m_past[i].level) return true;
        return false;
    }
    // A turn that the drone flies, with its nose along: the way it goes turns too. A spin only turns the nose.
    bool flies_round(const Move &m) const {
        float round = 0;
        for (size_t i = std::max<size_t>(m.a, 1); i <= m.b; ++i) {
            const Sample &a = m_past[i - 1], &b = m_past[i];
            if (std::hypot(a.vx, a.vy) > 3 && std::hypot(b.vx, b.vy) > 3) round += std::atan2(a.vx * b.vy - a.vy * b.vx, a.vx * b.vx + a.vy * b.vy) * 57.29578f;
        }
        return round * float(m.way) > 0.5f * m.degrees;
    }
    // The move where the try began, -1: this is no try.
    int first(const std::vector<Move> &all) const {
        const Step &want = m_lesson.steps[0];
        for (size_t i = 0; i < all.size(); ++i) {
            const Move &m = all[i];
            // a roll that stopped upside down is a try; a half turn on the yaw is how a pilot flies back
            if (m.degrees < std::max(100.0f, std::fabs(want.degrees) * (want.axis == 2 ? 0.6f : 0.45f))) continue;
            if (m.axis == 2) {
                if (want.axis != 2 || flies_round(m)) continue;
            } else {
                bool over = false;
                for (size_t k = m.a; k <= m.b; ++k) over |= (m.axis == 1 ? m_past[k].bank : m_past[k].up) < kOver;
                if (!over) continue;
            }
            // it stopped on the way, or the next step came too soon: the try began before this move
            if (i > 0) {
                const Move &pre = all[i - 1];
                const bool one_more = pre.axis == m.axis && pre.way == m.way, second = m_lesson.steps.size() > 1 && fits(m_lesson.steps[1], m, pre.way);
                if (pre.degrees >= 70 && fits(want, pre, 0) && (one_more || second) && !level_between(pre.b, m.a)) return int(i) - 1;
            }
            return int(i);
        }
        return -1;
    }

    Judged judge(const std::vector<Move> &all, size_t k) const {
        const Lesson &l = m_lesson;
        Judged j;
        Result &r = j.result;
        r.rows = rows(l);
        const size_t start = all[k].a;
        const auto fail = [&](const std::string &hint) {
            if (r.hint.empty()) r.hint = hint;
        };
        bool wrong = false;
        size_t row = 0;
        if (l.speed > 0) {
            const float v = m_past[start].speed;
            r.rows[0].value = number(v) + " m/s", r.rows[0].state = v < l.speed ? Row::Wrong : Row::Good, ++row;
            if (v < l.speed) wrong = true, fail("COME IN FASTER: " + number(std::floor(v)) + " M/S, YOU NEED " + number(l.speed, 1));
        }
        int way[3] = {};
        std::vector<Move> flown;
        float all_took = 0;  // from the start until the last step was far enough
        for (size_t i = 0; i < l.steps.size(); ++i, ++row) {
            const Step &s = l.steps[i];
            while (i > 0 && k < all.size() && !fits(s, all[k], way[s.axis]) && all[k].degrees < kMove) ++k;
            if (k >= all.size()) return j;  // not flown: nothing to say about it
            const Move &m = all[k];
            Row &show = r.rows[row];
            const auto say = [&](const std::string &hint, const std::string &value) {
                if (!wrong) show.state = Row::Wrong, show.value = value;
                wrong = true, fail(hint);
            };
            if (!fits(s, m, way[s.axis])) {
                say(s.axis && s.axis == m.axis ? verb(s.axis, false) + " BACK THE OTHER WAY" : verb(s) + ", DO NOT " + verb(m.axis, m.axis == 0 && m.way < 0), "");
                return j;
            }
            size_t next = k + 1;  // the move after this one, without the small ones
            while (next < all.size() && all[next].degrees < kMove) ++next;
            float missing = std::fabs(s.degrees) - m.degrees;  // negative: too far
            std::string got = number(m.degrees) + "\xC2\xB0", far_off = fives(missing) + " DEGREES ";
            // "level" for a fast drone is as it came: its nose may be as far down as at the start
            const float slack = s.to_level ? std::max(s.slack, 15 - std::atan2(m_past[start].ahead[2], m_past[start].up) * 57.29578f) : s.slack;
            const auto nose_at = [&](size_t n) { return std::atan2(m_past[n].ahead[2], m_past[n].up) * 57.29578f; };
            if (s.to_level) {
                const float nose = nose_at(m.b);
                missing = -nose * float(m.way);
                got = std::fabs(nose) > 90 ? "upside down" : "nose " + number(std::fabs(nose)) + (nose < 0 ? " down" : " up");
                far_off = std::fabs(nose) > 90 ? "YOU WERE STILL UPSIDE DOWN" : "THE NOSE WAS " + fives(nose) + (nose < 0 ? " DOWN" : " UP");
            }
            if (missing > slack && !s.to_level && i == 0) {  // a start so slow that it was no move yet
                for (size_t n = eased(m); n < m.a && missing > 0; ++n) missing -= m_past[n].turn[m.axis] * float(m.way);
                got = number(std::fabs(s.degrees) - missing) + "\xC2\xB0", far_off = fives(missing) + " DEGREES ";
            }
            if (missing > slack) {
                const bool soon = next < all.size() && m_past[all[next].a].at - m_past[m.b].at <= std::max(l.pause, 0.1f);
                if (next < all.size() && all[next].axis == m.axis && all[next].way == m.way) say(verb(s) + " IN ONE GO", got);
                else if (soon && i + 1 < l.steps.size() && fits(l.steps[i + 1], all[next], m.way)) say("FINISH THE " + verb(s.axis, s.axis == 0 && s.degrees < 0) + " BEFORE YOU " + verb(l.steps[i + 1]), got);
                else say(verb(s) + " FURTHER: " + far_off + (s.to_level ? "" : "WERE MISSING"), got);
                return j;
            }
            // the clock stops when it was far enough: a touch-up after it is no part of the turn
            size_t stop = m.a;
            for (float d = part(m_past[stop], m.axis, m.way); stop < m.b && (s.to_level ? d < 90 || -nose_at(stop) * float(m.way) > slack : d < std::fabs(s.degrees) - s.slack);) d += part(m_past[++stop], m.axis, m.way);
            all_took = float(m_past[stop].at - m_past[start ? start - 1 : 0].at);
            const float took = float(m_past[stop].at - m_past[m.a ? m.a - 1 : 0].at), waited = i ? float(m_past[m.a].at - m_past[flown.back().b].at) : 0;
            if (missing < -s.slack) say("STOP SOONER: " + far_off + (s.to_level ? "" : "TOO FAR"), got);
            else if (s.within > 0 && std::round(took * 10) > std::round(s.within * 10)) say(verb(s) + " FASTER: " + number(took, 1) + " S, TRY UNDER " + number(s.within, 1) + " S", number(took, 1) + " s");
            else if (i && waited > l.pause) say(verb(s) + " SOONER", "waited " + number(waited, 1) + " s");
            if (!wrong) show.state = Row::Good, show.value = got;
            way[s.axis] = m.way;
            flown.push_back(m), ++k;
        }
        j.done = true, j.end = m_past[flown.back().b].at;
        if (wrong) return j;

        static const char *const kNames[3] = {"PITCH", "ROLL", "YAW"};
        for (size_t i = 0; i < flown.size(); ++i) {
            const Move &m = flown[i];
            const bool whole = !l.steps[i].to_level && std::fmod(std::fabs(l.steps[i].degrees), 360.0f) == 0;
            const float *const was = m_past[m.a].ahead, *const is = m_past[m.b].ahead;
            if (whole && was[0] * is[0] + was[1] * is[1] + was[2] * is[2] > 0.643f) continue;  // the nose is back within 50 degrees
            for (int a = 0; a < 3; ++a)
                if (a != m.axis && std::fabs(sum(a, m.a, m.b)) > (whole ? kMove : kStray)) wrong = true, fail(std::string("KEEP THE ") + kNames[a] + " STILL");
        }
        // The fall counts from the highest point on, until the end. What was won, from the lowest point on, and what was lost,
        // from the start on: both only until the last step was over.
        const float base = m_past[start].height;
        float low = base, deep = 1e9f, rose = 0, top = -1e9f, fell = 0;
        for (size_t i = eased(flown.front()); i < m_past.size(); ++i) {
            const float h = m_past[i].height;
            if (i <= flown.back().b) low = std::min(low, i < start ? base : h), deep = std::min(deep, h), rose = std::max(rose, h - deep);
            top = std::max(top, h), fell = std::max(fell, top - h);
        }
        if (l.time > 0) {
            const bool slow = std::round(all_took * 10) > std::round(l.time * 10);
            r.rows[row].value = number(all_took, 1) + " s", r.rows[row].state = slow ? Row::Wrong : Row::Good, ++row;
            if (slow) wrong = true, fail("FLY IT FASTER: " + number(all_took, 1) + " S, TRY UNDER " + number(l.time, 1) + " S");
        }
        const auto check = [&](float want, float got, bool good, const std::string &hint) {
            if (want <= 0) return;
            r.rows[row].value = number(got, 1) + " m", r.rows[row].state = good ? Row::Good : Row::Wrong, ++row;
            if (!good) wrong = true, fail(hint);
        };
        const bool loop = std::any_of(l.steps.begin(), l.steps.end(), [](const Step &s) { return s.axis == 0 && std::fabs(s.degrees) >= 300; });
        check(l.climb, rose, rose >= l.climb, std::string(loop ? "MAKE THE LOOP BIGGER" : "CLIMB HIGHER") + ": MORE THROTTLE ON THE WAY UP");
        check(l.drop, fell, fell >= l.drop, "LET IT FALL: LESS THROTTLE WHEN YOU PULL");
        check(l.keep, base - low, base - low <= l.keep, l.steps[0].axis == 2 ? "HOLD THE THROTTLE WHILE YOU SPIN" : "MORE THROTTLE BEFORE YOU " + verb(l.steps[0]));
        if (!level_between(flown.back().b, m_past.size())) wrong = true, fail("LEVEL OUT AT THE END");  // step() waits as long as `after`
        r.clean = !wrong;
        return j;
    }

    Lesson m_lesson;
    std::deque<Sample> m_past;
    double m_now = 0;
    float m_level = 0, m_calm = 0, m_at[3] = {}, m_turned[4] = {};  // seconds level now, and not turning; where it was and how it lay
    bool m_have = false, m_wait = false;                // m_at is set; after a hit: wait for level flight
};

}  // namespace lesson
