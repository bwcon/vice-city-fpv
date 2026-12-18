#include "racestate.h"

#include <windows.h>
#include <psapi.h>

#include <atomic>
#include <cstdint>
#include <thread>
#include <unordered_map>
#include <vector>

#include "log.h"
#include "shv.h"

namespace racestate {
namespace {

constexpr uint32_t kImageSize = 0xB06D000;  // build 1.0.2.1, the one the offsets are from
constexpr uint64_t kHeapPointers[2] = {0xABCE178, 0xABCE1E8};  // script heaps, young and old
constexpr uint64_t kHeaderMask = 0x00FFFFFFFFFFFFFFull;        // the top byte is the collector's
constexpr uint64_t kClass = 0x0FFC4C49525B977Aull;             // the race's state machine
constexpr uint32_t kProgram = 0x77F08DCA;                      // joaat("dronerace")
// The van's menu: each van's target times for route A, B and C in seconds, by
// the class of its race object.
const struct Van {
    uint64_t type;
    const char *name;
    int seconds[3];
} kVans[] = {
    {0x6C2188A05FA0A044ull, "Ambrosia", {123, 122, 115}},       {0xD5BE09F301A81AB1ull, "Balsero", {89, 87, 68}},
    {0xB93CDD5E1F0EC88Dull, "Buckskin Swamp", {84, 100, 108}},  {0x46B157D69AFABFD4ull, "Capri", {110, 111, 121}},
    {0x83D82C8ECAF3A03Bull, "Dalton Island", {113, 76, 102}},   {0x1C572D096876CBE6ull, "Downtown", {107, 121, 90}},
    {0x14E5C0C3D4B603D2ull, "Draper Island", {109, 104, 111}},  {0x1D737D095EB139ACull, "Hamlet", {91, 86, 124}},
    {0x57ADCA37790F4AC7ull, "Millport", {91, 128, 125}},        {0xDE991AE3530B49D1ull, "Moreau Sawmill", {63, 81, 59}},
    {0x376FE7E284AC2F16ull, "Port Gellhorn", {88, 72, 99}},     {0x4D310D3DC9D1FEFBull, "Vice Beach", {90, 101, 120}},
    {0x04B7F63EEB2908D9ull, "Waning Sands", {99, 117, 112}},    {0xE4431DEE7B3BD18Full, "Watson Bay", {87, 94, 77}},
};
const char *const kNames[] = {"setup", "waits for the camera", "prepares", "countdown", "racing", "reset", "finished", "results", "quit", "over"};

std::atomic<int> g_state{Unknown}, g_route{-1}, g_time{0}, g_target{0};
std::atomic<bool> g_quit{false};
std::thread g_thread;

bool read(uint64_t at, void *out, size_t size) {
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(at), out, size, &got) && got == size;
}
template <typename T>
T get(uint64_t at) {
    T v{};
    read(at, &v, sizeof v);
    return v;
}

struct Sample {
    uint64_t object = 0, record = 0;
    int state = -1, route = -1, time_ms = 0;
    uint64_t van = 0;  // the race object's class
};

// The object at `at`, if it is the race's state machine in a state that makes sense.
bool sample(uint64_t at, uint64_t record, Sample &s) {
    if ((get<uint64_t>(at) & kHeaderMask) != record) return false;
    const int state = get<int>(at + 0x10);
    const uint64_t race = get<uint64_t>(at + 0x08) & kHeaderMask;
    const int route = race ? get<int>(race + 0x238) : -1;
    if (state < Setup || state > Over || route < 0 || route > 3) return false;
    s = {at, record, state, route, get<int>(race + 0x29C),
         get<uint64_t>((get<uint64_t>(race) & kHeaderMask) + 0x10)};
    return true;
}

// Every such object in the script heaps. The collector moves objects and
// leaves old copies behind, so there can be more than one.
std::vector<Sample> search(uint64_t image) {
    std::vector<Sample> found;
    std::unordered_map<uint64_t, bool> records;
    std::vector<uint64_t> buf;
    uint64_t seen = 0;
    for (uint64_t offset : kHeapPointers) {
        const uint64_t heap = get<uint64_t>(image + offset);
        MEMORY_BASIC_INFORMATION mi{};
        if (!heap || !VirtualQuery(reinterpret_cast<void *>(heap), &mi, sizeof mi)) continue;
        void *const block = mi.AllocationBase;
        if (!block || seen == reinterpret_cast<uint64_t>(block)) continue;  // both heaps are in one block
        seen = reinterpret_cast<uint64_t>(block);
        uint64_t end = seen;  // type records are outside the block: most words point into it
        while (VirtualQuery(reinterpret_cast<void *>(end), &mi, sizeof mi) && mi.AllocationBase == block) end += mi.RegionSize;
        for (uint64_t at = seen; !g_quit && VirtualQuery(reinterpret_cast<void *>(at), &mi, sizeof mi) && mi.AllocationBase == block;
             at += mi.RegionSize) {
            if (mi.State != MEM_COMMIT || !(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) || mi.RegionSize > (1ull << 30)) continue;
            constexpr size_t kChunk = 1 << 20;
            for (uint64_t part = 0; part < mi.RegionSize && !g_quit; part += kChunk) {
                const size_t bytes = size_t(mi.RegionSize - part < kChunk ? mi.RegionSize - part : kChunk);
                buf.resize(bytes / 8);
                if (!read(at + part, buf.data(), buf.size() * 8)) continue;
                for (size_t i = 0; i < buf.size(); ++i) {
                    const uint64_t rec = buf[i] & kHeaderMask;
                    if (rec < 0x10000 || rec > 0x7FFFFFFFFFFF || rec % 8 || (rec >= seen && rec < end)) continue;
                    auto known = records.find(rec);
                    if (known == records.end())
                        known = records.emplace(rec, get<uint64_t>(rec + 0x10) == kClass &&
                                                         get<uint32_t>(get<uint64_t>(rec + 0x50) + 0x10) == kProgram).first;
                    Sample s;
                    if (known->second && sample(at + part + i * 8, rec, s)) found.push_back(s);
                }
            }
        }
    }
    return found;
}

void publish(const Sample &s) {
    g_time = s.time_ms;
    if (s.route != g_route || !g_target) {
        int seconds = 0;
        for (const Van &v : kVans)
            if (v.type == s.van && s.route > 0) {
                seconds = v.seconds[s.route - 1];
                fpvlog::write("race state: %s, route %c, target time %d s", v.name, 'A' + s.route - 1, seconds);
            }
        g_target = seconds * 1000;
    }
    if (s.state == g_state && s.route == g_route) return;
    fpvlog::write("race state: %s (%d), route %d%s, time %d ms, object %llX", kNames[s.state], s.state, s.route,
                  s.route == 0 ? " free flight" : "", s.time_ms, (unsigned long long)s.object);
    g_state = s.state;
    g_route = s.route;
}

void run(uint64_t image) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    Sample now;
    DWORD next_search = 0;
    size_t last_count = size_t(-1);
    while (!g_quit) {
        Sample s;
        const bool alive = now.object && sample(now.object, now.record, s);
        if (alive) publish(now = s);
        const DWORD t = GetTickCount();
        if (now.object && !alive) now = {}, next_search = t;  // it moved or ended: look again now
        if (t >= next_search) {
            const std::vector<Sample> all = search(image);
            if (all.size() != last_count) {
                fpvlog::write("race state: %d candidates, search took %lu ms", int(all.size()), GetTickCount() - t);
                for (const Sample &c : all)
                    fpvlog::write("race state:   %llX state %d route %d time %d", (unsigned long long)c.object, c.state, c.route, c.time_ms);
                last_count = all.size();
            }
            // a stale copy stops changing; the newest live one is past it in the heap
            bool still = false;
            for (const Sample &c : all) still |= c.object == now.object;
            if (!still || !alive) now = all.empty() ? Sample{} : all.back();
            if (now.object) publish(now);
            next_search = GetTickCount() + (now.object ? 5000 : 1000);
        }
        Sleep(30);
    }
}

uint64_t image() {
    void *base = getGameBase();
    MODULEINFO m{};
    if (!base || !GetModuleInformation(GetCurrentProcess(), static_cast<HMODULE>(base), &m, sizeof m)) return 0;
    if (m.SizeOfImage != kImageSize) {
        fpvlog::write("race state: another game build (image %lX), not read", m.SizeOfImage);
        return 0;
    }
    return reinterpret_cast<uint64_t>(base);
}

}  // namespace

void tick(bool seated) {
    static bool was = false;
    if (seated == was) return;
    was = seated;
    if (!seated) {
        stop();
        return;
    }
    if (const uint64_t base = image()) {
        g_quit = false;
        g_thread = std::thread(run, base);
    }
}

void stop() {
    g_quit = true;
    if (g_thread.joinable()) g_thread.join();
    g_state = Unknown;
    g_route = -1;
    g_time = g_target = 0;
}

State state() { return State(g_state.load()); }
int route() { return g_route; }
int time_ms() { return g_time; }
int target_ms() { return g_target; }

}  // namespace racestate
