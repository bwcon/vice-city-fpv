// The recipe for the model files, with made-up sources. To run the real one:
//   models_check <folder with drone.pack> <vicerpf.exe> [game folder]
#undef NDEBUG
#include "../src/modelpack.h"

#include <cassert>
#include <cstdio>
#include <cstring>

using namespace modelpack;

static void put(Bytes &b, const void *p, size_t n) { b.insert(b.end(), static_cast<const uint8_t *>(p), static_cast<const uint8_t *>(p) + n); }
static void put32(Bytes &b, uint32_t v) { put(b, &v, 4); }
static void put_text(Bytes &b, const char *s, size_t n) {
    Bytes t(n);
    std::memcpy(t.data(), s, std::strlen(s));
    put(b, t.data(), n);
}

static Bytes make(const Bytes source[kSources], uint32_t bad_at = 0, const char *name = "a.zdr") {
    Bytes b;
    put_text(b, "VCFPVM2", 8);
    put32(b, kSources);
    uint8_t sha[32];
    for (int i = 0; i < kSources; ++i) put_text(b, "one.rpf/a", 160), sha256(source[i], sha), put(b, sha, 32);
    put32(b, 1);
    const char want[] = "cdXYfg";
    sha256(Bytes(want, want + 6), sha);
    put_text(b, name, 48), put(b, sha, 32);
    put32(b, 6), put32(b, 3), put32(b, 2);
    for (uint32_t v : {0u, 2u + bad_at, 2u, 255u, 0u, 2u, 1u, 0u, 2u}) put32(b, v);
    put(b, "XY", 2);
    return b;
}

int main(int argc, char **argv) {
    const Bytes source[kSources] = {{'a', 'b', 'c', 'd'}, {'f', 'g'}};
    const auto works = [&](const Bytes &b) {
        Pack p;
        std::vector<File> out;
        return open(b, p) && apply(p, source, out) && out.size() == 1 && out[0].name == "a.zdr" && std::memcmp(out[0].data.data(), "cdXYfg", 6) == 0;
    };
    const Bytes good = make(source);
    assert(works(good));
    for (size_t n = 0; n < good.size(); ++n) assert(!works(Bytes(good.begin(), good.begin() + n)));  // cut short
    assert(!works(make(source, 1)) && !works(make(source, 0xFFFFFFF0)));                              // outside the source
    assert(!works(make(source, 0, "..\\a.zdr")));
    Bytes changed = good;
    changed.back() ^= 1;
    assert(!works(changed));

    if (argc > 2) {
        std::atomic<bool> quit{false};
        std::string text;
        const std::filesystem::path game = argc > 3 ? argv[3] : "";
        const Result r = build(argv[1], argv[2], game.wstring(), quit, text);
        std::printf("result %d: %s\n", int(r), text.c_str());
        return r == Result::Failed;
    }
    std::puts("models_check: ok");
}
