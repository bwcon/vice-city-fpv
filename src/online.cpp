#include "online.h"

#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <thread>

#include "log.h"
#include "race.h"

namespace online {
namespace {

// .github/workflows/tracks.yml and spots.yml put tracks/tracks.txt and spots/spots.txt there.
constexpr char kUrl[] = "https://bwcon.github.io/vice-city-fpv/tracks.txt";
constexpr char kSpotsUrl[] = "https://bwcon.github.io/vice-city-fpv/spots.txt";
constexpr size_t kMaxBytes = 4 << 20;  // about 10000 tracks
constexpr ULONGLONG kFreshMs = 10 * 60 * 1000, kRetryMs = 5 * 1000;

enum class State { Idle, Busy, Arrived, Failed };
std::atomic<bool> g_quit{false};

struct List {
    const char *key, *url, *noun;  // [Race] key: another address, for a test; "track" or "spot"
    std::atomic<State> state{State::Idle};
    std::thread *const thread = new std::thread;  // never destroyed: the game can end during a download
    std::string text{};                           // the thread's until state says Arrived
    ULONGLONG next = 0;
    bool failed = false;
    int news = -1;  // what the last list added, -1: no list yet
};
List g_tracks{"TracksUrl", kUrl, "track"}, g_spots{"SpotsUrl", kSpotsUrl, "spot"};

std::string ini() { return fpvlog::mod_dir() + "\\ViceCityFPV.ini"; }

bool enabled() {
    static const bool on = [] {
        const int v = GetPrivateProfileIntA("Race", "OnlineTracks", -1, ini().c_str());
        if (v < 0) WritePrivateProfileStringA("Race", "OnlineTracks", "1", ini().c_str());  // documents the key
        return v != 0;
    }();
    return on;
}

struct Handle {
    HINTERNET h;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    operator HINTERNET() const { return h; }
};

bool get(const std::string &address, std::string &text) {
    const std::wstring url(address.begin(), address.end());
    wchar_t host[256], path[1024];
    URL_COMPONENTS c{};
    c.dwStructSize = sizeof c;
    c.lpszHostName = host, c.dwHostNameLength = 256;
    c.lpszUrlPath = path, c.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &c)) return false;
    const bool https = c.nScheme == INTERNET_SCHEME_HTTPS;
    const Handle session{WinHttpOpen(L"ViceCityFPV", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session) return false;
    WinHttpSetTimeouts(session, 5000, 5000, 5000, 5000);
    DWORD unzip = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(session, WINHTTP_OPTION_DECOMPRESSION, &unzip, sizeof unzip);
    const Handle connection{WinHttpConnect(session, host, c.nPort, 0)};
    if (!connection) return false;
    const Handle request{WinHttpOpenRequest(connection, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, https ? WINHTTP_FLAG_SECURE : 0)};
    DWORD code = 0, size = sizeof code;
    if (!request || !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request, nullptr) ||
        !WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX) ||
        code != 200)
        return false;
    char buf[16384];
    for (DWORD got = 0;;) {
        if (g_quit || !WinHttpReadData(request, buf, sizeof buf, &got)) return false;
        if (!got) return true;
        text.append(buf, got);
        if (text.size() > kMaxBytes) return false;
    }
}

}  // namespace

bool (*fetch)(const std::string &, std::string &) = &get;

namespace {

void start(List &l) {
    if (!enabled() || l.state != State::Idle || GetTickCount64() < l.next) return;
    char url[512];
    GetPrivateProfileStringA("Race", l.key, l.url, url, sizeof url, ini().c_str());
    l.state = State::Busy;
    l.text.clear();
    *l.thread = std::thread([&l, address = std::string(url)] {
        l.state = fetch(address, l.text) ? State::Arrived : State::Failed;
    });
}

// True: a list came, and `take` has it.
bool finish(List &l, int (*take)(const std::string &)) {
    const State s = l.state;
    if (s != State::Arrived && s != State::Failed) return false;
    if (l.thread->joinable()) l.thread->join();
    const int added = s == State::Arrived ? take(l.text) : -1;
    l.failed = added < 0;
    if (!l.failed) l.news = added;
    l.next = GetTickCount64() + (l.failed ? kRetryMs : kFreshMs);
    l.state = State::Idle;
    fpvlog::write(l.failed ? "%ss: the list on the web page did not come" : "%ss: the list came, %d new", l.noun, added);
    return !l.failed;
}

std::string say(const List &l) {
    if (!enabled()) return "";
    const std::string noun = l.noun;
    if (l.state != State::Idle) return "Looking for new " + noun + "s...";
    if (l.failed) return "No connection to the " + noun + " list. These are the saved " + noun + "s.";
    return l.news > 0 ? std::to_string(l.news) + " new " + noun + (l.news == 1 ? "!" : "s!") : l.news == 0 ? "The list is up to date." : "";
}

}  // namespace

int (*take_spots)(const std::string &) = nullptr;

void refresh() { start(g_tracks); }

void refresh_spots() {
    if (take_spots) start(g_spots);
}

bool tick() {
    finish(g_spots, take_spots);  // only started with take_spots
    return finish(g_tracks, &race::take_list);
}

std::string status() { return say(g_tracks); }
std::string spots_status() { return say(g_spots); }

void stop() {
    g_quit = true;
    for (List *l : {&g_tracks, &g_spots})
        if (l->thread->joinable()) l->thread->join();
}

}  // namespace online
