#include "modelpack.h"

#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00  // BCryptHash
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>

#include <cstring>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;

namespace modelpack {
namespace {

constexpr char kMagic[8] = {'V', 'C', 'F', 'P', 'V', 'M', '2', 0};
constexpr uint32_t kOurs = 255;  // an op's source: from 0 the game's files

struct Head {
    char magic[8];
    uint32_t sources;
    struct {
        char path[160];
        uint8_t sha[32];
    } source[kSources];
    uint32_t count;
};
struct Entry {
    char name[48];
    uint8_t sha[32];
    uint32_t size, ops, ours;  // the ops follow, then our bytes
};
struct Op {
    uint32_t source, at, size;
};

bool read(const fs::path &path, Bytes &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), {});
    return !in.bad();
}

// Complete or not there: the game must never see half a file.
bool write(const fs::path &path, const void *data, size_t size) {
    fs::path part = path;
    part += L".tmp";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out.write(static_cast<const char *>(data), std::streamsize(size));
        if (!out.flush()) return false;
    }
    return MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

std::wstring wide(const std::string &s) {
    std::wstring out(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), int(out.size()));
    return out;
}

std::string utf8(const std::wstring &s) {
    std::string out(size_t(WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr)), 0);
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), int(out.size()), nullptr, nullptr);
    return out;
}

std::string text_of(const fs::path &path) {
    Bytes b;
    read(path, b);
    std::string s(b.begin(), b.end());
    return s.rfind("\xEF\xBB\xBF", 0) == 0 ? s.substr(3) : s;
}

std::wstring environment(const wchar_t *name) {
    wchar_t buf[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(name, buf, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(buf, n) : L"";
}

// `vicerpf cat <path>`, what it prints into `out`.
// ponytail: the child also inherits the game's other inheritable handles, for the second that it lives
bool cat(const fs::path &vicerpf, const std::wstring &path, const fs::path &scratch, const std::atomic<bool> &quit, Bytes &out) {
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    const HANDLE file = CreateFileW(scratch.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = file;
    PROCESS_INFORMATION pi{};
    std::wstring line = L"\"" + vicerpf.wstring() + L"\" cat \"" + path + L"\"";
    DWORD code = 1;
    if (CreateProcessW(vicerpf.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        int left = 600;  // a minute
        while (WaitForSingleObject(pi.hProcess, 100) == WAIT_TIMEOUT)
            if (quit || !--left) {
                TerminateProcess(pi.hProcess, 1);
                WaitForSingleObject(pi.hProcess, 1000);
                break;
            }
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    CloseHandle(file);
    const bool ok = code == 0 && read(scratch, out);
    DeleteFileW(scratch.c_str());
    return ok;
}

}  // namespace

void sha256(const Bytes &data, uint8_t out[32]) {
    std::memset(out, 0, 32);
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<uint8_t *>(data.data()), ULONG(data.size()), out, 32);
}

bool open(const Bytes &bytes, Pack &pack) {
    Head h;
    if (bytes.size() < sizeof h) return false;
    std::memcpy(&h, bytes.data(), sizeof h);
    if (std::memcmp(h.magic, kMagic, sizeof kMagic) || h.sources != kSources || h.count > 64) return false;
    for (int i = 0; i < kSources; ++i) {
        h.source[i].path[sizeof h.source[i].path - 1] = 0;
        pack.path[i] = h.source[i].path;
        std::memcpy(pack.sha[i], h.source[i].sha, 32);
    }
    pack.files = bytes.data() + sizeof h;
    pack.end = bytes.data() + bytes.size();
    pack.count = h.count;
    return true;
}

bool apply(const Pack &pack, const Bytes source[kSources], std::vector<File> &out) {
    const uint8_t *p = pack.files;
    const auto left = [&] { return size_t(pack.end - p); };
    for (uint32_t i = 0; i < pack.count; ++i) {
        Entry e;
        if (left() < sizeof e) return false;
        std::memcpy(&e, p, sizeof e), p += sizeof e;
        e.name[sizeof e.name - 1] = 0;
        if (e.ops > left() / sizeof(Op)) return false;
        const uint8_t *ops = p;
        p += e.ops * sizeof(Op);
        if (e.ours > left() || std::strpbrk(e.name, "/\\:")) return false;
        const uint8_t *const ours = p;
        p += e.ours;
        File f{e.name, {}};
        for (uint32_t k = 0; k < e.ops; ++k, ops += sizeof(Op)) {
            Op op;
            std::memcpy(&op, ops, sizeof op);
            if (op.source >= kSources && op.source != kOurs) return false;
            const uint8_t *const from = op.source == kOurs ? ours : source[op.source].data();
            const size_t size = op.source == kOurs ? e.ours : source[op.source].size();
            if (op.at > size || op.size > size - op.at || op.size > e.size - f.data.size()) return false;
            f.data.insert(f.data.end(), from + op.at, from + op.at + op.size);
        }
        uint8_t sha[32];
        sha256(f.data, sha);
        if (f.data.size() != e.size || std::memcmp(sha, e.sha, 32)) return false;
        out.push_back(std::move(f));
    }
    return p == pack.end;
}

fs::path find_game(const std::wstring &first) {
    std::vector<fs::path> places;
    if (!first.empty()) places.push_back(first);
    int count = 0;
    if (wchar_t **args = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 1; i < count; ++i) {
            const std::wstring arg = args[i];
            places.push_back(arg);
            if (const size_t eq = arg.find(L'='); eq != arg.npos) places.push_back(arg.substr(eq + 1));
        }
        LocalFree(args);
    }
    wchar_t exe[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const fs::path home = fs::path(exe).parent_path();
    for (const fs::path &at : {home, home.parent_path()}) {  // LarpCity
        const std::string line = text_of(at / L"game-dir.txt");
        if (const std::string s = line.substr(0, line.find_first_of("\r\n")); !s.empty()) places.push_back(wide(s));
    }
    const std::string json = text_of(fs::path(environment(L"APPDATA")) / L"app.skuza.vodka" / L"launcher-config.json");
    if (size_t at = json.find("\"gameDir\""); at != json.npos) {  // Vodka
        at = json.find('"', json.find(':', at));
        std::string s;
        for (size_t k = at + 1; at != json.npos && k < json.size() && json[k] != '"'; ++k) {
            if (json[k] == '\\' && k + 1 < json.size()) ++k;
            s += json[k];
        }
        places.push_back(wide(s));
    }
    std::error_code none;
    places.push_back(fs::current_path(none));
    for (const fs::path &p : places)
        for (const fs::path &at : {p, p / L"game", p.parent_path()})
            if (!at.empty() && fs::is_regular_file(at / L"levels.rpf", none)) return at;
    return {};
}

Result build(const fs::path &folder, const fs::path &vicerpf, const std::wstring &game, const std::atomic<bool> &quit, std::string &text) {
    Bytes bytes;
    if (!read(folder / L"drone.pack", bytes)) return Result::Nothing;
    const auto fail = [&](const char *why) {
        text = why;
        return Result::Failed;
    };
    Pack pack;
    if (!open(bytes, pack)) return fail("drone.pack is damaged");
    uint8_t id[32];
    sha256(bytes, id);
    const std::string stamp(reinterpret_cast<const char *>(id), sizeof id);
    if (text_of(folder / L"built.bin") == stamp) return Result::Current;  // the last thing written

    const fs::path at = find_game(game);
    if (at.empty()) return fail("the game folder was not found. Write it in ViceCityFPV.ini: [Models] GameFolder=");
    Bytes source[kSources];
    for (int i = 0; i < kSources; ++i) {
        if (!cat(vicerpf, at.wstring() + L"/" + wide(pack.path[i]), folder / L"part.tmp", quit, source[i]))
            return fail("vicerpf.exe did not read the game files");
        uint8_t sha[32];
        sha256(source[i], sha);
        if (std::memcmp(sha, pack.sha[i], 32)) return fail("another version of the game");
    }
    std::vector<File> files;
    if (!apply(pack, source, files)) return fail("drone.pack is damaged");
    for (const File &f : files)
        if (quit || !write(folder / wide(f.name), f.data.data(), f.data.size())) return fail("a model file could not be written");
    if (!write(folder / L"built.bin", stamp.data(), stamp.size())) return fail("a model file could not be written");
    text = utf8(at.wstring());
    return Result::Built;
}

}  // namespace modelpack
