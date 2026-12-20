#include "trainer.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <set>
#include <utility>

#include "log.h"
#include "look.h"
#include "race.h"
#include "toast.h"
#include "tricks.h"
#include "ui.h"

namespace fs = std::filesystem;

namespace trainer {
namespace {

constexpr uintmax_t kMostBytes = 8192;  // of a trick file

std::vector<Info> g_lessons;
bool g_read = false;

struct Shown {  // what the render thread draws
    std::string name, note;
    lesson::Result result;
    int in_a_row = 0;
    bool tried = false, here = false;
    std::chrono::steady_clock::time_point ended;  // the last try
};
std::mutex g_mutex;
Shown g_shown;
lesson::Lesson g_lesson;  // these two: the script fiber's
lesson::Coach g_coach;
bool g_ping = false;

fs::path data() { return fs::path(fpvlog::mod_dir()) / "fpv-data"; }
fs::path done_file() { return data() / "lessons-done.txt"; }

bool read_file(const fs::path &file, std::string &text) {
    std::error_code e;
    if (!fs::is_regular_file(file, e) || fs::file_size(file, e) > kMostBytes || e) return false;
    std::ifstream in(file, std::ios::binary);
    text.assign(std::istreambuf_iterator<char>(in), {});
    return in.good() || in.eof();
}

std::set<std::string> done() {
    std::set<std::string> names;
    std::ifstream in(done_file());
    for (std::string line; std::getline(in, line);)
        if (!line.empty()) names.insert(line);
    return names;
}

void read_lessons() {
    g_lessons.clear();
    const std::set<std::string> finished = done();
    for (const fs::path &folder : {fs::path(fpvlog::mod_dir()) / "tricks", data() / "tricks"}) {
        std::vector<fs::path> files;
        std::error_code e;
        for (fs::directory_iterator it(folder, e), end; !e && it != end; it.increment(e))
            if (it->path().extension() == ".txt") files.push_back(it->path());
        std::sort(files.begin(), files.end());
        for (const fs::path &file : files) {
            Info i{};
            std::string text, why = "it cannot be read, or it has more than 8 KB";
            if (!read_file(file, text) || !lesson::parse(text, i.lesson, why)) {
                fpvlog::write("lessons: %s is left out: %s", file.filename().string().c_str(), why.c_str());
                continue;
            }
            if (std::any_of(g_lessons.begin(), g_lessons.end(), [&](const Info &o) { return o.lesson.name == i.lesson.name; })) {
                fpvlog::write("lessons: %s is left out: there is a lesson with the name %s already", file.filename().string().c_str(), i.lesson.name.c_str());
                continue;
            }
            i.done = finished.count(i.lesson.name) > 0;
            g_lessons.push_back(std::move(i));
        }
    }
    std::stable_sort(g_lessons.begin(), g_lessons.end(), [](const Info &a, const Info &b) { return a.lesson.level < b.lesson.level; });
    g_read = true;
}

// Three clean ones in a row: kept in the file, and what comes next.
void finish() {
    std::string next;
    bool news = false;
    for (Info &i : g_lessons) {
        if (i.lesson.name == g_lesson.name) news = !std::exchange(i.done, true);
        else if (!i.done && next.empty()) next = i.lesson.name;
    }
    if (!news) return;
    std::error_code e;
    fs::create_directories(data(), e);
    std::ofstream out(done_file(), std::ios::app);
    out << g_lesson.name << "\n";
    if (!out.flush()) fpvlog::write("lessons: fpv-data\\lessons-done.txt cannot be written");
    toast::show("Lesson done: " + g_lesson.name + ". " + (next.empty() ? "That was the last one!" : "The next one is " + next + "."), toast::Good);
}

lesson::Hit hit_of(const fpv_frame &f) {
    float most = 3;  // m/s: a touch is no crash, as for the combos
    lesson::Hit hit = lesson::Hit::None;
    for (uint32_t i = 0; i < std::min<uint32_t>(f.impact_count, FPV_MAX_IMPACTS); ++i) {
        if (f.impacts[i].speed <= most) continue;
        most = f.impacts[i].speed, hit = f.impacts[i].normal[2] > 0.6f ? lesson::Hit::Ground : lesson::Hit::Other;
    }
    return hit;
}

int trick_of(const std::string &name) {
    for (int t = 1; t < tricks::TrickCount; ++t)
        if (name == tricks::name(t)) return t;
    return 0;
}

}  // namespace

std::vector<Info> lessons(bool again) {
    if (again || !g_read) read_lessons();
    return g_lessons;
}

std::string start(const std::string &name) {
    if (!g_read) read_lessons();
    const auto i = std::find_if(g_lessons.begin(), g_lessons.end(), [&](const Info &l) { return l.lesson.name == name; });
    if (i == g_lessons.end()) return "This lesson is not there any more.";
    if (!race::close_track()) return "Save your recording first. Then start the lesson.";
    g_lesson = i->lesson;
    g_coach.set(g_lesson);
    std::lock_guard<std::mutex> lock(g_mutex);
    g_shown = {}, g_shown.name = g_lesson.name, g_shown.result = g_coach.last;
    fpvlog::write("lesson: %s", name.c_str());
    return "";
}

void stop() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_shown = {};
}

std::string current() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_shown.name;
}

void tick(const fpv_frame &f, float dt, bool here) {
    if (current().empty() || f.flags & FPV_DRONE_PAUSED) return;
    if (race::recording() || race::track().loaded) {  // the pilot wants to race
        toast::show("The lesson " + g_lesson.name + " is over.");
        return stop();
    }
    const bool ended = here && g_coach.step(dt, tricks::pose_of(f), hit_of(f));
    if (!here) g_coach.clear();
    std::string note;
    if (f.flags & FPV_DRONE_MODE_ANGLE) note = "TURN ANGLE MODE OFF: IT STOPS EACH TRICK";
    else if (f.flags & FPV_DRONE_ARMED && f.altitude >= 0 && f.altitude < g_lesson.height)
        note = "START AT " + lesson::number(g_lesson.height) + " M OR HIGHER: NOW " + lesson::number(std::floor(f.altitude)) + " M";
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_shown.here = here, g_shown.note = note;
        if (ended) g_shown.result = g_coach.last, g_shown.in_a_row = g_coach.in_a_row, g_shown.tried = true, g_shown.ended = std::chrono::steady_clock::now();
    }
    if (!ended) return;
    const lesson::Result &r = g_coach.last;
    std::string line;
    for (const lesson::Row &row : r.rows) line += " | " + row.label + (row.value.empty() ? "" : ": " + row.value) + (row.state == lesson::Row::Wrong ? " (!)" : "");
    fpvlog::write("lesson: %s: %s%s", g_lesson.name.c_str(), r.clean ? "clean" : r.hint.c_str(), line.c_str());
    if (!r.clean) return;
    g_ping = true;
    if (g_coach.in_a_row == lesson::kCleanTries) finish();
}

bool take_ping() { return std::exchange(g_ping, false); }

// The panel at the right, where the combo's wheel is in free flight; the hint of the last try for a while in the middle too,
// where the pilot looks. In the menu's look.
void draw(ImDrawList *dl, render::api_runtime *runtime, const render::Rect &r) {
    Shown s;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_shown.name.empty() || !g_shown.here) return;
        s = g_shown;
    }
    look::Pen p{};
    p.dl = dl, p.runtime = runtime, p.alpha = 1, p.s = std::min(r.h() / 1080, r.w() / 1920), p.ox = r.x1 - 1920 * p.s, p.oy = r.y0;
    const float high = r.h() / p.s;  // of the picture, in points
    const float since = s.tried ? std::chrono::duration<float>(std::chrono::steady_clock::now() - s.ended).count() : 1e9f;
    constexpr float kW = 440, kPad = 24, kRow = 38, kX = 1920 - 70 - kW, kText = kW - 2 * kPad;
    const std::string hint = !s.tried ? "" : s.result.clean ? "Clean!" : s.result.hint.empty() ? "TRY AGAIN" : s.result.hint;
    const std::vector<std::string> below = p.wrap(ui::Strong, 25, kText, hint), note = p.wrap(ui::Value, 22, kText, s.note);
    const float h = 112 + kRow * float(s.result.rows.size()) + (below.empty() ? 0 : 12 + 31 * float(below.size())) + (note.empty() ? 0 : 8 + 28 * float(note.size())) + 12;
    float y = high * 0.27f;
    p.mid = y + h / 2;
    p.window(kX, y, kW, h), p.glow(kX, y, kW, 5);
    const float x = kX + kPad, right = kX + kW - kPad;
    const std::string title = look::upper(s.name);
    p.write(ui::Title, x, y + 46, 32, 0, p.ink(look::kWhite), title, kText);
    y += 62;
    const int clean = std::min(s.in_a_row, lesson::kCleanTries);
    for (int i = 0; i < lesson::kCleanTries; ++i) {  // three blocks: the clean tries
        if (i < clean) p.slab(x + 30 * float(i), y, 24, 18, p.ink(look::kSun));
        else p.slab(x + 30 * float(i), y, 24, 18, p.ink(look::kWhite, 0.22f));
    }
    p.write(ui::Value, x + 102, y + 17, 22, 0, p.ink(look::kWhite, 0.9f),
            clean == lesson::kCleanTries ? "LESSON DONE" : "CLEAN IN A ROW: " + std::to_string(clean) + " OF " + std::to_string(lesson::kCleanTries), kText - 102);
    y += 36;
    for (const lesson::Row &i : s.result.rows) {
        const bool wrong = i.state == lesson::Row::Wrong, good = i.state == lesson::Row::Good;
        const float mid = y + kRow / 2, base = mid + 9, mx = p.lean(x + 9, mid);
        if (good) {
            p.dl->AddLine(p.at(mx - 8, mid), p.at(mx - 2, mid + 7), p.ink(look::kFoam), 3.5f * p.s);
            p.dl->AddLine(p.at(mx - 2, mid + 7), p.at(mx + 9, mid - 7), p.ink(look::kFoam), 3.5f * p.s);
        } else if (wrong) {
            p.dl->AddLine(p.at(mx - 7, mid - 7), p.at(mx + 7, mid + 7), p.ink(look::kCoral), 3.5f * p.s);
            p.dl->AddLine(p.at(mx - 7, mid + 7), p.at(mx + 7, mid - 7), p.ink(look::kCoral), 3.5f * p.s);
        } else {
            p.slab(x + 2, mid - 2, 14, 4, p.ink(look::kWhite, 0.45f));
        }
        const float wide = i.value.empty() ? 0 : p.write(ui::Value, right, base, 25, 1, p.ink(wrong ? look::kCoral : look::kSun), i.value, 190);
        p.write(ui::Strong, x + 32, base, 25, 0, p.ink(look::kWhite, s.tried && !good && !wrong ? 0.55f : 1), i.label, kText - wide - 44);
        y += kRow;
    }
    if (!below.empty()) y += 12;
    for (const std::string &line : below) p.write(ui::Strong, x, y + 24, 25, 0, p.ink(s.result.clean ? look::kFoam : look::kCoral), line), y += 31;
    if (!note.empty()) y += 8;
    for (const std::string &line : note) p.write(ui::Value, x, y + 21, 22, 0, p.ink(look::kAmber), line), y += 28;

    constexpr float kBadge = 2.2f, kHint = 5;  // seconds in the middle
    p.ox = (r.x0 + r.x1) / 2 - 960 * p.s;
    const float top = high * 0.2f;
    if (s.result.clean && since < kBadge) {
        const float a = std::min((kBadge - since) / 0.3f, 1.0f), pop = 1 + 0.35f * std::max(1 - since / 0.2f, 0.0f);
        p.alpha = a;
        if (const int t = trick_of(s.name)) {
            const ImVec2 at = p.at(960, top);
            const float bh = 96 * p.s * pop, bw = tricks::tag(dl, runtime, t, 1, r.x0 - r.w() * 4, at.y, bh, 0);  // only its width
            tricks::tag(dl, runtime, t, 1, at.x - bw / 2, at.y, bh, a);
        } else {
            p.mid = top + 20, p.write(ui::Title, 960, top + 20, 60 * pop, 0.5f, p.ink(look::kWhite), title, 0, 1);
        }
        p.mid = top + 100, p.write(ui::Title, 960, top + 100, 32, 0.5f, p.ink(look::kSun), "CLEAN: " + std::to_string(clean) + " OF " + std::to_string(lesson::kCleanTries), 0, 1);
    } else if (!s.result.clean && since < kHint) {
        p.alpha = std::min((kHint - since) / 0.4f, 1.0f), p.mid = top + 16;
        float size = 44;
        if (const float wide = p.wide(ui::Title, size, hint); wide > 1000) size *= 1000 / wide;
        p.write(ui::Title, 960, top + 16, size, 0.5f, p.ink(look::kWhite), hint, 0, 1);
    }
}

}  // namespace trainer
