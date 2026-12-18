// The "Vice City FPV" tile on the game's phone. Ported from LeonidaFPV's phone.rs by DeraFPV (GPL-3.0): which calls
// of the phone's script to watch, the event numbers and the way to close the phone are from there. The checks of the
// app list, and not trusting new objects after a garbage collection, follow ViceHook's phoneAppAdd by Ethan Aldrich
// (MIT).
//
// Two things are patched, both only after every byte was checked:
// - the script VM's "call native": six natives that the phone's script uses come to on_native() below;
// - the two calls of the text lookup that the UI makes: our label's number gives our name.
// What the game can reach lives in memory that is never freed, so the core can be unloaded at any time.
//
// Our own picture on the tile is a second stage that the tile does not need ([Phone] Icon=0 turns it off): a texture
// dictionary made from phone_icon.h by the game's texture manager (as Z-ROX's create_texture does), and three
// functions of the UI answered for its key (LeonidaFPV's picture hook, ready gate and size gate). Those stubs are
// plain code in the stub page that calls only the game; until the texture is there, and after remove(), they pass
// every call on. Any failure leaves the cloud.
#include "phone.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>

#include "log.h"
#include "phone_icon.h"
#include "shv.h"

namespace {

// ---- Places in the one build this is for ----------------------------------------------------------------------

constexpr uint32_t kTimestamp = 0x6AF783D4, kImageSize = 0xB06D000;

// lea rcx,[rsp+0xA8] / vzeroupper / call r15, with r15 = the native's handler
constexpr uint32_t kVmSite = 0x03DE7503, kVmCall = 0x03DE750B, kVmResume = 0x03DE7511;
constexpr uint8_t kVmBytes[] = {0x48, 0x8D, 0x8C, 0x24, 0xA8, 0, 0, 0, 0xC5, 0xF8, 0x77, 0x41, 0xFF, 0xD7};
// Just before it the VM reads its heap from [[rsp+0x90]]: 0x18 below the native's context. heap_collections() does too.
constexpr uint32_t kVmHeapRead = 0x03DE7499;
constexpr uint8_t kVmHeapBytes[] = {0x48, 0x8B, 0x84, 0x24, 0x90, 0, 0, 0, 0x48, 0x8B, 0x8C, 0x24, 0x88,
                                    0,    0,    0,    0x48, 0x8B, 0,    0x8B, 0x80, 0x88, 0x39, 0, 0};
// inc qword [heap+0x3978]: the game counts its garbage collections
constexpr uint32_t kCountSites[] = {0x03E1B20D, 0x03E1B347};
constexpr uint8_t kCountBytes[] = {0x48, 0xFF, 0x86, 0x78, 0x39, 0, 0};
constexpr uint32_t kCollections = 0x3978;

// A native's handler, and where in it its own 64-bit id stands (mov rcx, id / mov [rax], rcx).
struct Native {
    uint32_t rva, id_at;
    uint64_t id;
};
constexpr Native kRegister{0x044CCEE0, 0x9E, 0xA6F162820AC173A1};    // (name, object): an object for the UI
constexpr Native kUnregister{0x044CE460, 0x90, 0x74EC2C525D399F5C};  // (object)
constexpr Native kCleared{0x044CC860, 0x3A, 0xE8F92156D811AA3F};     // (field): its list was emptied
constexpr Native kAppended{0x044CC7C0, 0x3A, 0xBDA2D65CB47B15BE};    // (field): its list got one more
constexpr Native kLocalized{0x037589B0, 0x57, 0x2383CE86E9D52467};   // (.., label)
constexpr Native kPeek{0x044CCBA0, 0x47, 0x0D8086C86FDC8EFC};        // EVENTS_UI_PEEK_MESSAGE(channel, out)
constexpr Native kChanged{0x044CC9A0, 0x3A, 0x635B9DBEC306DF1D};     // (field): called by us, not watched
constexpr Native kWatched[] = {kRegister, kUnregister, kCleared, kAppended, kLocalized, kPeek};

constexpr uint32_t kNewObject = 0x007CD470;  // void (Object **out, Type *)
constexpr uint32_t kYoungSpace = 0x0ABCE178, kOldSpace = 0x0ABCE1E8, kCards = 0x0ABCE1F8;
constexpr uint64_t kYoungSize = 0x200000, kOldSize = 0x1000000;

constexpr uint32_t kTextFind = 0x037580D0;  // Entry *(table, hash, exact, table id *)
constexpr uint32_t kTextSites[] = {0x0375D28C, 0x00C3F5FB};
constexpr uint64_t kAnyTable = 0xFFFFFFFEA5B67FD4;

// The picture stage. Each function's first bytes are checked, and each place patched is a call of it. VISE has its
// own jumps at the start of kPicture, kReady and kSize; entry_ok() takes those.
struct Function {
    const char *name;
    uint32_t rva;
    uint8_t start[16];
};
// void *(context, data, u64 key, place *): the picture for a key (rcx+0x18: the renderer)
constexpr Function kPicture{"picture", 0x04037A10, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x58, 0x48, 0x89, 0xCF, 0x4C, 0x89, 0xC1, 0x4D}};
constexpr uint32_t kPictureSite = 0x023111B3;
// bool (reference): whether the picture is loaded (reference+8: its key)
constexpr Function kReady{"picture loaded", 0x013B8A20, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x4C}};
constexpr uint32_t kReadySites[] = {0x013B88D7, 0x022CAD03};
// void (float out[2], u64 key): its size; writes 0, 0 for a key it does not know
constexpr Function kSize{"picture size", 0x015BE960, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0xC7, 0x01, 0, 0, 0, 0, 0x48, 0x85, 0xD2, 0x74}};
constexpr uint32_t kSizeSite = 0x015BE764;
// void *(renderer, u32 kind, u64 dictionary, u32 texture, place *): what the game's own img:// path calls, kind 1
constexpr Function kTxdLookup{"texture lookup", 0x01A2FED0, {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x60, 0xC5, 0xF8, 0x29, 0x74, 0x24, 0x50}};
// The texture manager, with Z-ROX's places and bytes for this build (zrox-layout game.rs).
constexpr uint32_t kHash64 = 0x04F66800;  // u64 (u32 namespace, const char *)
constexpr uint8_t kHash64Bytes[] = {0x89, 0xC8, 0x48, 0x8B, 0x0D, 0x27, 0x85, 0xA9, 0x04, 0x48, 0x6B, 0xC0, 0x58, 0x48, 0x8B, 0x44, 0x01, 0x28};
constexpr uint32_t kTexRequest = 0x0274DD60;  // u32 (manager, i32 *id, request *): 4 when queued
constexpr uint8_t kTexRequestBytes[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x48, 0xC7, 0x02, 0xFF, 0xFF, 0xFF, 0xFF, 0x49, 0x83};
constexpr uint32_t kStringSet = 0x001BD1F0;  // void (string *, const char *, u64 length)
constexpr uint8_t kStringSetBytes[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28, 0xC5, 0xF8, 0x57, 0xC0, 0xC5, 0xF8, 0x11};
constexpr uint32_t kStringFree = 0x003C9020;  // void (string *)
constexpr uint8_t kStringFreeBytes[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0x80, 0x79, 0x0F, 0x00, 0x48, 0x89, 0xCE, 0x78, 0x0D, 0x48, 0x8B, 0x0E, 0x48, 0x85, 0xC9};
constexpr uint32_t kTexManager = 0x078D5450, kTexManagerRead = 0x02899805;  // read there with mov rcx,[rip+..]
constexpr uint32_t kRecordCount = 15260, kRecords = 15264, kRecordSize = 264, kReadyState = 9;
constexpr char kIconName[] = "vcfpv_icon";  // short: the game's string keeps it without the heap
constexpr char kIconEnv[] = "VICECITYFPV_PHONE_ICON";  // the request's id, for a core loaded later

// ---- The phone script's numbers -------------------------------------------------------------------------------

constexpr uint32_t kCellphone = 0xC44A10D7;   // the event channel
constexpr uint32_t kHomeScreen = 0x5AF9E133;  // the name the home screen's object is registered under
constexpr uint32_t kGrid = 0x30, kPillA = 0x4C, kPillB = 0x50;  // in it: the tiles, the focused app's name (twice)
constexpr uint32_t kNotifCard = 0xA7853678;   // the first label the script asks for after the last tile
constexpr uint32_t kFocused = 0x984750E7, kSelected = 0xB841988C;
constexpr uint32_t kActOpen = 0xE15DE0A1, kActClose = 0xDE4D21CB;
constexpr uint32_t kSettings = 0xA4FEB6F7, kSettingsIndex = 13;

constexpr uint32_t joaat(const char *s) {
    uint32_t h = 0;
    for (; *s; ++s) h += uint8_t(*s), h += h << 10, h ^= h >> 6;
    h += h << 3, h ^= h >> 11;
    return h + (h << 15);
}
constexpr uint32_t kOurApp = joaat("vicecityfpv");
constexpr uint32_t kOurLabel = 0x56434650;  // any number that is no text of the game
constexpr char kOurName[] = "Vice City FPV";
// One of the game's own pictures (weather_icon_clouds), as LeonidaFPV shows until its own is there.
constexpr uint64_t kIcon = 0x359353AAD1C46E7D;

// ---- Stubs ----------------------------------------------------------------------------------------------------

struct Context {  // what the VM gives a native
    uint64_t *args, *results;
    int32_t argc, resultc;
};
using Handler = void (*)(Context *);

// Second page of the stub memory; the first one is code. Both stay when the core goes.
struct StubData {
    uint64_t handlers[std::size(kWatched)];
    void (*hook)(Context *, Handler);
    volatile LONG enabled;  // 0: the stub behaves like the game's own code
    volatile LONG inside;   // threads in hook() now
    void *entry;            // the text entry we answer with: an object, so its first field is the table
    void *table[8];
    char name[32];
    volatile LONG64 icon_key;  // our dictionary's key once its texture is there; 0: the picture stubs pass on
    uint32_t icon_texture;     // the hash of the texture in it
    uint32_t unwind[2];        // for the picture stub's frame
    RUNTIME_FUNCTION frame;
};
constexpr size_t kPage = 4096;

struct Stub {
    uint8_t *vm = nullptr, *text = nullptr, *picture = nullptr, *ready = nullptr, *size = nullptr;
    StubData *data = nullptr;
};

struct Code {
    uint8_t *p;
    void put(std::initializer_list<uint8_t> bytes) {
        for (uint8_t b : bytes) *p++ = b;
    }
    template <class T>
    void value(T v) {
        std::memcpy(p, &v, sizeof v);
        p += sizeof v;
    }
    // A distance from the end of the instruction, `after` bytes behind the distance itself.
    void rel(const volatile void *to, int after = 0) {
        value(int32_t(reinterpret_cast<intptr_t>(to) - reinterpret_cast<intptr_t>(p) - 4 - after));
    }
    void jump(const void *to) { put({0xE9}), rel(to); }
};

// `page`: two writable pages within 2 GB of the image at `base`.
Stub build_stub(uint8_t *page, uint8_t *base, void (*hook)(Context *, Handler)) {
    Stub s;
    s.data = reinterpret_cast<StubData *>(page + kPage);
    StubData &d = *s.data;
    for (size_t i = 0; i < std::size(kWatched); ++i) d.handlers[i] = reinterpret_cast<uint64_t>(base + kWatched[i].rva);
    d.hook = hook;
    std::memcpy(d.name, kOurName, sizeof kOurName);
    std::memset(page, 0xCC, kPage);
    Code c{page};

    // Other natives go on in the game's own code, so no return address of theirs ever points here.
    s.vm = c.p;
    uint8_t *to_ours[std::size(kWatched)];
    c.put({0x48, 0x8D, 0x8C, 0x24, 0xA8, 0, 0, 0});  // lea rcx,[rsp+0xA8]
    for (size_t i = 0; i < std::size(kWatched); ++i) {
        c.put({0x4C, 0x3B, 0x3D}), c.rel(&d.handlers[i]);  // cmp r15,[handler]
        c.put({0x74, 0});                                  // je ours
        to_ours[i] = c.p;
    }
    c.jump(base + kVmCall);
    for (uint8_t *from : to_ours) from[-1] = uint8_t(c.p - from);
    // Counted first, then asked: remove() clears `enabled` first, then waits for the count.
    c.put({0xF0, 0xFF, 0x05}), c.rel(&d.inside);                 // lock inc [inside]
    c.put({0x83, 0x3D}), c.rel(&d.enabled, 1), c.put({0});       // cmp [enabled],0
    c.put({0x74, 0});                                            // je off
    uint8_t *const to_off = c.p;
    c.put({0xC5, 0xF8, 0x77});                                   // vzeroupper
    c.put({0x4C, 0x89, 0xFA});                                   // mov rdx,r15
    c.put({0xFF, 0x15}), c.rel(&d.hook);                         // call [hook], in the frame made for call r15
    c.put({0xF0, 0xFF, 0x0D}), c.rel(&d.inside);                 // lock dec [inside]
    c.jump(base + kVmResume);
    to_off[-1] = uint8_t(c.p - to_off);
    c.put({0xF0, 0xFF, 0x0D}), c.rel(&d.inside);
    c.jump(base + kVmCall);

    // The text lookup: all in here, as the UI may keep the entry and the text after the core is gone.
    s.text = c.p;
    c.put({0x81, 0xFA}), c.value(kOurLabel);     // cmp edx,label
    c.put({0x74, 5});                            // je ours
    c.jump(base + kTextFind);
    c.put({0x4D, 0x85, 0xC9, 0x74, 13});         // test r9,r9 / je +13
    c.put({0x48, 0xB8}), c.value(kAnyTable);     // mov rax,table id
    c.put({0x49, 0x89, 0x01});                   // mov [r9],rax
    c.put({0x48, 0x8D, 0x05}), c.rel(&d.entry);  // lea rax,[entry]
    c.put({0xC3});
    uint8_t *const nothing = c.p;
    c.put({0x31, 0xC0, 0xC3});                      // xor eax,eax / ret
    uint8_t *const record = c.p;                    // bool (entry, flag, record *)
    c.put({0x4D, 0x85, 0xC0, 0x74, 11});            // test r8,r8 / je +11
    c.put({0x48, 0x8D, 0x05}), c.rel(d.name);       // lea rax,[name]
    c.put({0x49, 0x89, 0x40, 0x18});                // mov [r8+0x18],rax
    c.put({0xB0, 0x01, 0xC3});                      // mov al,1 / ret
    for (void *&f : d.table) f = nothing;
    d.table[1] = record;
    d.entry = d.table;

    // The picture stage: each stub is the function it stands for, unless the key is ours.
    uint8_t *to_game[9];
    size_t n = 0;
    const auto skip = [&](uint8_t jcc) { c.put({jcc, 0}), to_game[n++] = c.p; };
    const auto game = [&](uint32_t rva) {
        for (; n; --n) to_game[n - 1][-1] = uint8_t(c.p - to_game[n - 1]);
        c.jump(base + rva);
    };
    const auto our_key = [&] {
        c.put({0x48, 0x8B, 0x05}), c.rel(&d.icon_key);  // mov rax,[icon_key]
        c.put({0x48, 0x85, 0xC0}), skip(0x74);          // test rax,rax / je game
    };
    // The texture by the game's own img:// lookup. 0x38 of stack: the fifth argument, aligned.
    s.picture = c.p;
    our_key();
    c.put({0x4C, 0x39, 0xC0}), skip(0x75);        // cmp rax,r8 / jne
    c.put({0x48, 0x85, 0xC9}), skip(0x74);        // test rcx,rcx / je
    c.put({0x4C, 0x8B, 0x51, 0x18});              // mov r10,[rcx+0x18]: the renderer
    c.put({0x4D, 0x85, 0xD2}), skip(0x74);        // test r10,r10 / je
    uint8_t *const frame = c.p;
    c.put({0x48, 0x83, 0xEC, 0x38});              // sub rsp,0x38
    c.put({0x4C, 0x89, 0x4C, 0x24, 0x20});        // mov [rsp+0x20],r9: the place
    c.put({0x4C, 0x89, 0xD1});                    // mov rcx,r10
    c.put({0xBA, 1, 0, 0, 0});                    // mov edx,1
    c.put({0x44, 0x8B, 0x0D}), c.rel(&d.icon_texture);  // mov r9d,[texture]; r8 is the key
    c.put({0xE8}), c.rel(base + kTxdLookup.rva);
    c.put({0x48, 0x83, 0xC4, 0x38, 0xC3});        // add rsp,0x38 / ret
    d.frame = {DWORD(frame - page), DWORD(c.p - page), DWORD(reinterpret_cast<uint8_t *>(d.unwind) - page)};
    d.unwind[0] = 0x00010401;  // version 1, a prologue of 4 bytes, one code:
    d.unwind[1] = 0x6204;      // at 4, rsp lowered by 0x38
    game(kPicture.rva);
    // Ours is always loaded.
    s.ready = c.p;
    our_key();
    c.put({0x48, 0x85, 0xC9}), skip(0x74);        // test rcx,rcx / je
    c.put({0x48, 0x3B, 0x41, 0x08}), skip(0x75);  // cmp rax,[rcx+8] / jne
    c.put({0xB0, 0x01, 0xC3});                    // mov al,1 / ret
    game(kReady.rva);
    // 128 x 128, as floats.
    s.size = c.p;
    our_key();
    c.put({0x48, 0x39, 0xD0}), skip(0x75);        // cmp rax,rdx / jne
    c.put({0x48, 0x85, 0xC9}), skip(0x74);        // test rcx,rcx / je
    const float side = kPhoneIconSize;
    uint32_t bits;
    std::memcpy(&bits, &side, 4);
    c.put({0x48, 0xB8}), c.value(uint64_t(bits) << 32 | bits);  // mov rax,{side, side}
    c.put({0x48, 0x89, 0x01, 0xC3});              // mov [rcx],rax / ret
    game(kSize.rva);
    return s;
}

// Two pages that a rel32 anywhere in the image reaches.
uint8_t *alloc_near(uint8_t *base) {
    constexpr intptr_t kStep = 0x10000, kReach = 0x7FF00000;
    const intptr_t low = reinterpret_cast<intptr_t>(base), high = low + kImageSize;
    for (intptr_t d = kStep; d < kReach - intptr_t(kImageSize); d += kStep)
        for (const intptr_t at : {((high + kStep - 1) & -kStep) + d - kStep, (low & -kStep) - d})
            if (at > kStep)
                if (void *p = VirtualAlloc(reinterpret_cast<void *>(at), 2 * kPage, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))
                    return static_cast<uint8_t *>(p);
    return nullptr;
}

// ---- Patches --------------------------------------------------------------------------------------------------

struct Patch {
    uint8_t *site = nullptr;
    uint8_t before[5], after[5];
};

// Five bytes in one step: the game's other threads run this code meanwhile and must see the old or the new
// instruction. So all eight bytes swapped lie in one cache line, and only if they are still as expected.
bool swap_bytes(uint8_t *site, const uint8_t (&from)[5], const uint8_t (&to)[5]) {
    const uintptr_t at = reinterpret_cast<uintptr_t>(site), word = std::min(at, (at | 63) - 7);
    if (at + 5 > word + 8) return false;
    auto *const target = reinterpret_cast<volatile LONG64 *>(word);
    LONG64 old, changed;
    std::memcpy(&old, reinterpret_cast<const void *>(word), 8);
    changed = old;
    if (std::memcmp(reinterpret_cast<uint8_t *>(&old) + (at - word), from, 5) != 0) return false;
    std::memcpy(reinterpret_cast<uint8_t *>(&changed) + (at - word), to, 5);
    DWORD protect, unused;
    if (!VirtualProtect(reinterpret_cast<void *>(word), 8, PAGE_EXECUTE_READWRITE, &protect)) return false;
    const bool done = InterlockedCompareExchange64(target, changed, old) == old;
    VirtualProtect(reinterpret_cast<void *>(word), 8, protect, &unused);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(word), 8);
    return done;
}

Patch make_patch(uint8_t *site, uint8_t opcode, const uint8_t *to) {
    Patch p;
    p.site = site;
    std::memcpy(p.before, site, 5);
    const int32_t rel = int32_t(to - (site + 5));
    p.after[0] = opcode;
    std::memcpy(p.after + 1, &rel, 4);
    return p;
}

// ---- State ----------------------------------------------------------------------------------------------------

std::atomic<const char *> g_state{"off: not started"};
uint8_t *g_base = nullptr;
StubData *g_data = nullptr;
Stub g_stub;
Patch g_patches[1 + std::size(kTextSites)];
Patch g_icon_patches[2 + std::size(kReadySites)];
std::atomic<int32_t> g_icon_request{-1};  // the texture manager's id for ours, -1: the cloud
uint64_t g_icon_key = 0;
std::atomic<bool> g_launch{false};

// The game runs its scripts on several threads, so these are atomic. No lock: a script that waited for one inside a
// native could stop the garbage collection that the lock's owner waits for.
enum Focus { Elsewhere, Ours, Chosen };
std::atomic<uint64_t> g_home{0};       // the home screen's object, 0 while the phone is away
std::atomic<uint64_t> g_home_type{0};
std::atomic<bool> g_filling{false};
std::atomic<int> g_tiles{0};
std::atomic<int> g_focus{Elsewhere};
std::atomic<uint64_t> g_field{0};      // while the home screen is not known: the list that is being filled now

template <class T>
T *at(uint32_t rva) {
    return reinterpret_cast<T *>(g_base + rva);
}

// A copy that fails, not faults, on a bad address.
bool read(uint64_t from, void *to, size_t n) {
    SIZE_T got = 0;
    return from > 0xFFFF && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(from), to, n, &got) && got == n;
}

bool is_object(uint64_t p) { return p > 0xFFFF && !(p & 7) && !(p >> 47); }

constexpr uint64_t kTypeMask = 0x00FFFFFFFFFFFFFF;  // an object's first field: its type, and the collector's bits

// Objects of the script VM as the phone's script makes them:
//   list  {type, storage, u32 count, u32 version}
//   storage  {type, u32 ?, u32 room, .., boxes from +0x28}
//   box   {type, tile}
//   tile  {type, u32 app, u32 label, u64 picture, u8 flag, ..}
struct AppList {
    uint64_t list, storage, box_type, tile_type, last_tile;
    uint32_t count, room, version;
    bool ours, settings;
};

// Whether the home screen still is the object it was and holds a list of apps that reads as one.
bool read_apps(uint64_t home, AppList &a) {
    uint64_t type = 0, list = 0, l[3], s[2];
    if (!is_object(home) || !read(home, &type, 8) || (type & kTypeMask) != g_home_type) return false;
    if (!read(home + kGrid, &list, 8) || !is_object(list) || !read(list, l, sizeof l)) return false;
    if (!is_object(l[1]) || !read(l[1], s, sizeof s)) return false;
    a = {list, l[1], 0, 0, 0, uint32_t(l[2]), uint32_t(s[1] >> 32), uint32_t(l[2] >> 32), false, false};
    if (a.count < 1 || a.room > 64 || a.count > a.room) return false;
    for (uint32_t i = 0; i < a.count; ++i) {
        uint64_t at_box = 0, box[2], tile[2];
        if (!read(a.storage + 0x28 + 8 * i, &at_box, 8) || !is_object(at_box) || !read(at_box, box, sizeof box)) return false;
        if (!is_object(box[1]) || !read(box[1], tile, sizeof tile)) return false;
        const uint64_t box_type = box[0] & kTypeMask, tile_type = tile[0] & kTypeMask;
        if (!is_object(box_type) || !is_object(tile_type)) return false;
        if (i && (box_type != a.box_type || tile_type != a.tile_type)) return false;
        a.box_type = box_type, a.tile_type = tile_type, a.last_tile = box[1];
        a.ours |= uint32_t(tile[1]) == kOurApp;
        a.settings |= uint32_t(tile[1]) == kSettings;
    }
    return true;
}

// Where the VM counts its garbage collections, from the frame `ctx` is in. 0 when it cannot be read.
uint64_t heap_collections(const Context *ctx) {
    uint64_t p = 0, heap = 0, n = 0;
    if (!read(reinterpret_cast<uint64_t>(ctx) - 0x18, &p, 8) || !read(p, &heap, 8) || !read(heap + kCollections, &n, 8)) return 0;
    return heap + kCollections;
}

// A reference in a script object, and the mark the collector needs when an old object points to a young one.
void store(uint64_t slot, uint64_t object) {
    *reinterpret_cast<volatile uint64_t *>(slot) = object;
    const uint64_t young = *at<uint64_t>(kYoungSpace), old = *at<uint64_t>(kOldSpace), cards = *at<uint64_t>(kCards);
    if (object - young < kYoungSize && slot - old < kOldSize) *reinterpret_cast<volatile uint8_t *>(cards + ((slot - old) >> 9)) = 1;
}

void call_native(const Native &n, uint64_t arg) {
    uint64_t args[2] = {arg, 0}, results[4] = {};
    Context c{args, results, 1, 0};
    reinterpret_cast<Handler>(g_base + n.rva)(&c);
}

// Our dictionary's key once the texture manager has made it, and from then on the picture stubs answer for it.
// 0 for the cloud.
uint64_t icon_key() {
    const int32_t id = g_icon_request;
    if (id < 0 || !g_data) return 0;
    if (g_data->icon_key) return uint64_t(g_data->icon_key);
    uint64_t manager = 0, records = 0;
    uint32_t count = 0, state = 0;
    if (!read(uint64_t(g_base + kTexManager), &manager, 8) || !read(manager + kRecordCount, &count, 4) || uint32_t(id) >= count ||
        !read(manager + kRecords, &records, 8) || !read(records + uint64_t(kRecordSize) * uint32_t(id), &state, 4) || state != kReadyState)
        return 0;
    InterlockedExchange64(&g_data->icon_key, LONG64(g_icon_key));
    fpvlog::write("phone: our picture is there");
    return g_icon_key;
}

void add_tile(const Context *ctx) {
    static std::atomic<bool> told{false};
    auto give_up = [](const char *why) {
        if (!told.exchange(true)) fpvlog::write("phone: no tile this time: %s (said once)", why);
    };
    const uint64_t home = g_home;
    AppList a, b;
    if (!read_apps(home, a)) return give_up("the list of apps is not as expected");
    if (a.ours) return;
    if (a.count >= a.room) return give_up("the home screen is full");
    const uint64_t collections = heap_collections(ctx);
    if (!collections) return give_up("the script heap cannot be read");

    // Nothing points to the two new objects yet, so a collection would free or move them.
    const auto count = [&] { return *reinterpret_cast<volatile uint64_t *>(collections); };
    const auto make = [](uint64_t type) {
        uint64_t made = 0;
        reinterpret_cast<void (*)(uint64_t *, uint64_t)>(g_base + kNewObject)(&made, type);
        return made;
    };
    const uint64_t before = count(), tile = make(a.tile_type), box = tile ? make(a.box_type) : 0;
    if (!tile || !box) return give_up("the game made no object");
    if (count() != before) return give_up("the script heap was cleaned up meanwhile");
    if (!read_apps(home, b) || b.list != a.list || b.storage != a.storage || b.count != a.count) return give_up("the list changed meanwhile");
    uint64_t fields[3];  // a tile is 0x20 long with its type
    if (!read(b.last_tile + 8, fields, sizeof fields)) return give_up("the last tile cannot be read");

    fields[0] = kOurApp | uint64_t(kOurLabel) << 32;
    const uint64_t icon = icon_key();
    fields[1] = icon ? icon : kIcon;
    fields[2] = (fields[2] & ~0xFFull) | (icon ? 0 : 1);  // 1: a picture of the game's, 0: a dictionary's
    std::memcpy(reinterpret_cast<void *>(tile + 8), fields, sizeof fields);
    store(box + 8, tile);
    store(b.storage + 0x28 + 8 * b.count, box);
    for (const uint32_t field : {0x08, 0x10, 0x18, 0x0C}) call_native(kChanged, tile + field);
    *reinterpret_cast<volatile uint32_t *>(b.list + 0x10) = b.count + 1;
    *reinterpret_cast<volatile uint32_t *>(b.list + 0x14) = b.version + 1;
    call_native(kAppended, home + kGrid);
    static std::atomic<bool> first{true};
    if (first.exchange(false)) fpvlog::write("phone: tile added in place %u of %u", b.count + 1, b.room);
}

void set_home(uint64_t home) {
    uint64_t type = 0;
    if (home && (!is_object(home) || !read(home, &type, 8))) home = 0;
    g_filling = false, g_tiles = 0, g_focus = Elsewhere;
    g_home_type = type & kTypeMask;
    g_home = home;
}

// The home screen is registered once, early: a core that was loaded later has missed it. Then a list of ten or more
// that reads as apps, with Settings among them, is the one.
void find_home() {
    AppList a;
    set_home(g_field.exchange(0) - kGrid);
    if (!g_home || !read_apps(g_home, a) || !a.settings) return set_home(0);
    g_tiles = int(a.count), g_filling = true;
    fpvlog::write("phone: the home screen was there before this core, found by its apps");
}

// The script writes Settings' name under our tile, some time after the focus event. So this looks at every peek while
// our tile has the focus, and writes only when the name is not ours.
void name_pill(uint64_t home) {
    uint32_t label[2];
    AppList a;
    if (!read(home + kPillA, label, sizeof label) || (label[0] == kOurLabel && label[1] == kOurLabel)) return;
    if (!read_apps(home, a) || !a.ours) return;
    for (const uint32_t field : {kPillA, kPillB}) *reinterpret_cast<volatile uint32_t *>(home + field) = kOurLabel;
    for (const uint32_t field : {kPillA, kPillB}) call_native(kChanged, home + field);
}

// The script knows no app of ours, so it is told that Settings has the focus; selecting our tile then becomes the
// phone's own "close".
void on_event(uint32_t *event) {
    if (event[0] == kFocused) {
        const bool ours = event[2] == kOurApp;
        g_focus = ours ? Ours : Elsewhere;
        if (ours) event[1] = kSettingsIndex, event[2] = kSettings;
    } else if (event[0] == kSelected && g_focus != Elsewhere) {
        if (event[1] == 0 && event[2] == kActOpen) {
            event[2] = kActClose;
            // A second look at the same message must not open Settings, nor launch twice.
            if (g_focus.exchange(Chosen) == Ours) {
                g_launch = true;
                fpvlog::write("phone: the tile was chosen");
            }
        } else if (event[2] == kActClose) {
            g_focus = Elsewhere;
        }
    }
}

// In place of the six watched natives, on whichever thread the script runs. Calls the native itself.
void on_native(Context *ctx, Handler native) {
    const uint32_t rva = uint32_t(reinterpret_cast<uint8_t *>(native) - g_base);
    const int argc = ctx->args ? ctx->argc : 0;  // below 0: the VM asks for the id only
    // Copied: a native may write over its arguments.
    const uint64_t arg0 = argc > 0 ? ctx->args[0] : 0, arg1 = argc > 1 ? ctx->args[1] : 0;
    const uint64_t home = g_home;

    if (rva == kUnregister.rva) {
        if (home && arg0 == home) set_home(0);
    } else if (rva == kLocalized.rva) {
        if (uint32_t(arg1) == kNotifCard && g_tiles >= 10) {
            if (!home) find_home();
            if (g_home && g_filling.exchange(false)) add_tile(ctx);
        }
    } else if (rva == kPeek.rva && home && uint32_t(arg0) == kCellphone && g_focus == Ours) {
        name_pill(home);
    }

    native(ctx);

    if (rva == kRegister.rva) {
        if (argc >= 2 && uint32_t(arg0) == kHomeScreen) set_home(arg1);
    } else if (rva == kCleared.rva) {
        if (home && arg0 == home + kGrid) g_tiles = 0, g_focus = Elsewhere, g_filling = true;
    } else if (rva == kAppended.rva) {
        if (home ? g_filling && arg0 == home + kGrid : arg0 == g_field) ++g_tiles;
        else if (!home && g_tiles < 10) g_field = arg0, g_tiles = 1;
    } else if (rva == kPeek.rva) {
        if (argc >= 2 && uint32_t(arg0) == kCellphone && arg1 && ctx->results && ctx->resultc >= 1 && uint32_t(ctx->results[0]))
            on_event(reinterpret_cast<uint32_t *>(arg1));
    }
}

// ---- Checks ---------------------------------------------------------------------------------------------------

bool right_build(const uint8_t *base) {
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew > 0xF00) return false;
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + dos->e_lfanew);
    return nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.TimeDateStamp == kTimestamp && nt->OptionalHeader.SizeOfImage == kImageSize;
}

template <size_t N>
bool same(const uint8_t *base, uint32_t rva, const uint8_t (&bytes)[N]) {
    return std::memcmp(base + rva, bytes, N) == 0;
}

// Whether the instruction at `rva` starts with `opcode` and its rel32 leads to `target`.
bool leads_to(const uint8_t *base, uint32_t rva, std::initializer_list<uint8_t> opcode, uint32_t target) {
    int32_t rel;
    std::memcpy(&rel, base + rva + opcode.size(), 4);
    return std::equal(opcode.begin(), opcode.end(), base + rva) && rva + uint32_t(opcode.size()) + 4 + uint32_t(rel) == target;
}

// Null when the image is as expected at every place used or patched, or why not.
const char *problem(const uint8_t *base) {
    if (!right_build(base)) return "off: another game build";
    if (!same(base, kVmSite, kVmBytes)) return "off: another mod already hooks the game's scripts (LeonidaFPV?)";
    if (!same(base, kVmHeapRead, kVmHeapBytes)) return "off: the script VM is not as expected";
    for (const uint32_t site : kCountSites)
        if (!same(base, site, kCountBytes)) return "off: the script heap is not as expected";
    for (const uint32_t site : kTextSites)
        if (!leads_to(base, site, {0xE8}, kTextFind)) return "off: another mod already hooks the game's texts (LeonidaFPV?)";
    // A native's first bytes may be ViceHook's: it hooks handlers there, which does not disturb us, nor we it.
    for (const Native &n : {kRegister, kUnregister, kCleared, kAppended, kLocalized, kPeek, kChanged}) {
        uint8_t want[13] = {0x48, 0xB9, 0, 0, 0, 0, 0, 0, 0, 0, 0x48, 0x89, 0x08};
        std::memcpy(want + 2, &n.id, 8);
        if (!same(base, n.rva + n.id_at, want)) return "off: a native is not where expected";
    }
    if (!leads_to(base, kNewObject + 0x40, {0x48, 0x8B, 0x05}, kYoungSpace) ||
        !leads_to(base, kNewObject + 0x64, {0x48, 0x2B, 0x35}, kOldSpace) || !leads_to(base, kNewObject + 0x7C, {0x48, 0x8B, 0x05}, kCards))
        return "off: the game's object maker is not as expected";
    return nullptr;
}

// Where the jump at `from` leads, and its length: the three kinds that mods write over a function's start. 0: no jump.
uint64_t jump_target(uint64_t from, size_t &length) {
    uint8_t code[14];
    uint64_t to = 0;
    int32_t rel;
    if (!read(from, code, sizeof code)) return 0;
    if (code[0] == 0xE9) {  // jmp rel32
        std::memcpy(&rel, code + 1, 4);
        length = 5;
        return from + 5 + int64_t(rel);
    }
    if (code[0] == 0xFF && code[1] == 0x25) {  // jmp [rip+rel32], the address often right behind it
        std::memcpy(&rel, code + 2, 4);
        length = rel ? 6 : 14;
        return read(from + 6 + int64_t(rel), &to, 8) ? to : 0;
    }
    if (code[0] == 0x48 && code[1] == 0xB8 && code[10] == 0xFF && code[11] == 0xE0) {  // mov rax, imm64 / jmp rax
        std::memcpy(&to, code + 2, 8);
        length = 12;
    }
    return to;
}

bool is_code(uint64_t p) {
    MEMORY_BASIC_INFORMATION m;
    return VirtualQuery(reinterpret_cast<const void *>(p), &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & PAGE_GUARD) &&
           (m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

// The file name of the module that `p` is in, also when jumps outside of any module lead there.
std::string owner(uint64_t p) {
    size_t length;
    for (int hops = 0; p && hops < 4; ++hops, p = jump_target(p, length)) {
        HMODULE module = nullptr;
        char path[MAX_PATH];
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(p), &module))
            continue;
        const DWORD n = GetModuleFileNameA(module, path, sizeof path);
        const std::string name(path, std::min<DWORD>(n, sizeof path));
        return name.substr(name.find_last_of('\\') + 1);
    }
    return "an unknown module";
}

void tell_bytes(const uint8_t *base, const char *what, uint32_t rva) {
    char hex[16 * 3 + 1] = {};
    for (int i = 0; i < 16; ++i) std::snprintf(hex + 3 * i, 4, "%02X ", base[rva + i]);
    fpvlog::write("phone: not as expected: %s at game+%X: %s", what, unsigned(rva), hex);
}

// Whether a function starts with its own bytes, or with another mod's jump to code and then its own bytes or padding.
// We only call the function or jump to its start, so such a hook goes on working, and so do we.
template <size_t N>
bool entry_ok(const uint8_t *base, const char *name, uint32_t rva, const uint8_t (&bytes)[N]) {
    if (same(base, rva, bytes)) return true;
    size_t length = 0;
    const uint64_t to = jump_target(reinterpret_cast<uint64_t>(base + rva), length);
    bool ok = to && is_code(to);
    for (size_t i = length; ok && i < N; ++i) ok = base[rva + i] == bytes[i] || base[rva + i] == 0x90 || base[rva + i] == 0xCC;
    if (ok) fpvlog::write("phone: %s at game+%X is hooked by %s, which is fine", name, unsigned(rva), owner(to).c_str());
    else tell_bytes(base, name, rva);
    return ok;
}

// The same for the picture stage. Goes through all of it, so that one log names everything that is in the way.
const char *icon_problem(const uint8_t *base) {
    const char *why = nullptr;
    const auto call = [&](const char *what, uint32_t site, const Function &f) {
        if (leads_to(base, site, {0xE8}, f.rva)) return;
        tell_bytes(base, what, site);
        why = "a call of the UI's pictures is not as expected (another mod?)";
    };
    call("the call of picture", kPictureSite, kPicture);
    call("the call of picture size", kSizeSite, kSize);
    for (const uint32_t site : kReadySites) call("a call of picture loaded", site, kReady);
    for (const Function &f : {kPicture, kReady, kSize, kTxdLookup})
        if (!entry_ok(base, f.name, f.rva, f.start)) why = "a function of the UI's pictures is not as expected";
    bool manager = entry_ok(base, "name hash", kHash64, kHash64Bytes);
    manager &= entry_ok(base, "texture request", kTexRequest, kTexRequestBytes);
    manager &= entry_ok(base, "string set", kStringSet, kStringSetBytes);
    manager &= entry_ok(base, "string free", kStringFree, kStringFreeBytes);
    if (!leads_to(base, kTexManagerRead, {0x48, 0x8B, 0x0D}, kTexManager)) {
        tell_bytes(base, "the read of the texture manager", kTexManagerRead);
        manager = false;
    }
    return manager ? why : "the texture manager is not as expected";
}

// Asks the texture manager for our dictionary, once per game: a core loaded later finds the id in the environment.
// Then the picture calls go to the stubs, which pass every call on until icon_key() has seen the texture.
const char *start_icon(const Stub &stub) {
    char text[16] = {};
    int32_t id = -1;
    if (GetEnvironmentVariableA(kIconEnv, text, sizeof text) - 1 < sizeof text - 1) id = std::atoi(text);
    const uint64_t manager = *at<volatile uint64_t>(kTexManager);
    if (!is_object(manager)) return "no texture manager yet";
    g_icon_key = reinterpret_cast<uint64_t (*)(uint32_t, const char *)>(g_base + kHash64)(2, kIconName);
    stub.data->icon_texture = joaat(kIconName);
    if (id < 0) {
        // The file stays: the manager reads it in the background, and the dictionary may outlive the core.
        constexpr uint32_t kFile = 128 + sizeof kPhoneIcon;
        auto *const file = static_cast<uint8_t *>(VirtualAlloc(nullptr, kFile, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!file) return "no memory for the picture";
        const uint32_t header[32] = {0x20534444, 124, 0x100F, kPhoneIconSize, kPhoneIconSize, kPhoneIconSize * 4, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                     32, 0x41, 0, 32, 0xFF, 0xFF00, 0xFF0000, 0xFF000000, 0x1000};  // DDS, R8G8B8A8, as Z-ROX's dds_rgba
        std::memcpy(file, header, sizeof header);
        std::memcpy(file + 128, kPhoneIcon, sizeof kPhoneIcon);
        alignas(16) uint8_t request[64] = {};
        std::memcpy(request, &g_icon_key, 8);
        reinterpret_cast<void (*)(uint8_t *, const char *, uint64_t)>(g_base + kStringSet)(request + 8, kIconName, sizeof kIconName - 1);
        std::memcpy(request + 24, &file, 8);
        std::memcpy(request + 32, &kFile, 4);
        request[36] = 1, request[40] = 1;  // no down-scaling, as Z-ROX
        const uint32_t queued = reinterpret_cast<uint32_t (*)(uint64_t, int32_t *, uint8_t *)>(g_base + kTexRequest)(manager, &id, request);
        reinterpret_cast<void (*)(uint8_t *)>(g_base + kStringFree)(request + 8);
        if (queued != 4 || id < 0) return "the texture manager did not take the picture";
        std::snprintf(text, sizeof text, "%d", int(id));
        SetEnvironmentVariableA(kIconEnv, text);
    }
    if (!RtlAddFunctionTable(&stub.data->frame, 1, reinterpret_cast<DWORD64>(stub.data) - kPage)) return "the stub's frame cannot be told";
    const uint32_t sites[] = {kPictureSite, kSizeSite, kReadySites[0], kReadySites[1]};
    uint8_t *const to[] = {stub.picture, stub.size, stub.ready, stub.ready};
    for (size_t i = 0; i < std::size(sites); ++i) {
        const Patch p = make_patch(g_base + sites[i], 0xE8, to[i]);
        if (!swap_bytes(p.site, p.before, p.after)) return "a call of the UI's pictures could not be patched";
        g_icon_patches[i] = p;
    }
    g_icon_request = id;
    return nullptr;
}

void set_state(const char *s) {
    g_state = s;
    fpvlog::write("phone: %s", s);
}

// The picture stubs pass on from here, then the calls go to the game again.
void remove_icon() {
    g_icon_request = -1;
    if (g_data) InterlockedExchange64(&g_data->icon_key, 0);
    for (size_t i = std::size(g_icon_patches); i-- > 0;) {
        Patch &p = g_icon_patches[i];
        if (p.site && !swap_bytes(p.site, p.after, p.before)) fpvlog::write("phone: picture place %u is not ours any more, left as it is", unsigned(i));
        p.site = nullptr;
    }
}

}  // namespace

namespace phone {

void install() {
    if (g_data) return;
    const std::string ini = fpvlog::mod_dir() + "\\ViceCityFPV.ini";
    const int on = GetPrivateProfileIntA("Phone", "App", -1, ini.c_str());
    if (on == -1) WritePrivateProfileStringA("Phone", "App", "0", ini.c_str());
    if (on != 1) return set_state("off: [Phone] App=0");

    g_base = static_cast<uint8_t *>(getGameBase());
    if (!g_base) return set_state("off: no game image");
    if (const char *why = problem(g_base)) return set_state(why);
    fpvlog::write("phone: every place checked");

    uint8_t *const page = alloc_near(g_base);
    if (!page) return set_state("off: no memory near the game");
    const Stub stub = build_stub(page, g_base, &on_native);
    DWORD unused;
    if (!VirtualProtect(page, kPage, PAGE_EXECUTE_READ, &unused)) return set_state("off: the stub cannot be made executable");
    FlushInstructionCache(GetCurrentProcess(), page, kPage);
    g_data = stub.data, g_stub = stub;
    InterlockedExchange(&g_data->enabled, 1);

    // The VM's last: no tile before its name is there.
    Patch patches[std::size(g_patches)];
    size_t n = 0;
    for (const uint32_t site : kTextSites) patches[n++] = make_patch(g_base + site, 0xE8, stub.text);
    patches[n++] = make_patch(g_base + kVmSite, 0xE9, stub.vm);
    for (size_t i = 0; i < n; ++i) {
        if (!swap_bytes(patches[i].site, patches[i].before, patches[i].after)) {
            remove();
            return set_state("off: a place could not be patched");
        }
        g_patches[i] = patches[i];
    }
    fpvlog::write("phone: stub at %p, %u places patched", static_cast<void *>(page), unsigned(n));
    set_state("on");

    // Our picture: whatever happens here, the tile stays, with the cloud.
    const int icon = GetPrivateProfileIntA("Phone", "Icon", -1, ini.c_str());
    if (icon == -1) WritePrivateProfileStringA("Phone", "Icon", "1", ini.c_str());
    const char *why = icon == 0 ? "[Phone] Icon=0" : icon_problem(g_base);
    if (!why && (why = start_icon(stub)) != nullptr) remove_icon();
    if (why) fpvlog::write("phone: the cloud as the picture: %s", why);
    else fpvlog::write("phone: our picture asked for (request %d, dictionary %llx)", int(g_icon_request), (unsigned long long)g_icon_key);
}

bool take_launch() { return g_launch.exchange(false); }

void remove() {
    if (!g_data) return;
    remove_icon();
    InterlockedExchange(&g_data->enabled, 0);
    for (size_t i = std::size(g_patches); i-- > 0;) {  // the VM's first
        Patch &p = g_patches[i];
        if (p.site && !swap_bytes(p.site, p.after, p.before)) fpvlog::write("phone: place %u is not ours any more, left as it is", unsigned(i));
        p.site = nullptr;
    }
    for (int ms = 0; g_data->inside && ms < 1000; ++ms) Sleep(1);
    if (g_data->inside) {
        // Better a core that cannot be replaced than a thread that comes back to nothing.
        HMODULE self;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCSTR>(&on_native), &self);
        fpvlog::write("phone: a script is still in here, the core stays loaded");
    }
    g_data = nullptr;
    set_home(0);
    g_launch = false;
    set_state("off: removed");
}

const char *state() { return g_state; }

}  // namespace phone
