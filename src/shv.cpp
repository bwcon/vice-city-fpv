#include "shv.h"

#include <cctype>
#include <cmath>
#include <cstring>
#include <string>

#include "log.h"

namespace shv {
namespace {

// The natives these wrap take or give a 64-bit model key, which natives.h's
// Hash (32-bit) parameters would cut short: their ids, called directly.
constexpr uint64_t kIsModelValid = 0xF848F103C6D37271ull;
constexpr uint64_t kRequestModel = 0x9DB903CF05D701C5ull;
constexpr uint64_t kHasModelLoaded = 0x622A2E49ED7C4747ull;
constexpr uint64_t kSetModelAsNoLongerNeeded = 0xD742B065B5269106ull;
constexpr uint64_t kGetEntityModel = 0x6DEF2C9A2589560Cull;
constexpr uint64_t kGetModelDimensions = 0x2FAB58182347222Aull;
constexpr uint64_t kIsModelAVehicle = 0xD21824F5CAB09D98ull;

uint64_t rotl(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }

uint64_t fmix(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdull;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ull;
    k ^= k >> 33;
    return k;
}

// MurmurHash3_x64_128, seed 0: the low 64 bits.
uint64_t murmur3_low64(const uint8_t *data, size_t len) {
    const uint64_t c1 = 0x87c37b91114253d5ull, c2 = 0x4cf5ad432745937full;
    uint64_t h1 = 0, h2 = 0;
    const size_t blocks = len / 16;
    for (size_t i = 0; i < blocks; i++) {
        uint64_t k1, k2;
        std::memcpy(&k1, data + i * 16, 8);
        std::memcpy(&k2, data + i * 16 + 8, 8);
        k1 *= c1, k1 = rotl(k1, 31), k1 *= c2, h1 ^= k1;
        h1 = rotl(h1, 27), h1 += h2, h1 = h1 * 5 + 0x52dce729;
        k2 *= c2, k2 = rotl(k2, 33), k2 *= c1, h2 ^= k2;
        h2 = rotl(h2, 31), h2 += h1, h2 = h2 * 5 + 0x38495ab5;
    }
    const uint8_t *tail = data + blocks * 16;
    const size_t rest = len & 15;
    uint64_t k1 = 0, k2 = 0;
    for (size_t i = rest; i > 8; i--) k2 ^= (uint64_t)tail[i - 1] << ((i - 9) * 8);
    if (rest > 8) k2 *= c2, k2 = rotl(k2, 33), k2 *= c1, h2 ^= k2;
    for (size_t i = rest < 8 ? rest : 8; i > 0; i--) k1 ^= (uint64_t)tail[i - 1] << ((i - 1) * 8);
    if (rest > 0) k1 *= c1, k1 = rotl(k1, 31), k1 *= c2, h1 ^= k1;
    h1 ^= len, h2 ^= len;
    h1 += h2, h2 += h1;
    h1 = fmix(h1), h2 = fmix(h2);
    h1 += h2;
    return h1;
}

}  // namespace

void register_script(HMODULE module, ScriptFn main) {
    // the model key function, against keys the game itself uses
    if (model_key("dzy200") != 0xA63BAA8E11CBBCFFull || model_key("Banshee") != 0x4892BE1F9E76DE37ull)
        fpvlog::write("model_key is wrong: models will not load");
    scriptRegister(module, main);
    fpvlog::write("script registered with ViceHook %06X (game %u)", getHookVersion(), getGameVersion());
}

void unregister_script(HMODULE module) { scriptUnregister(module); }

uint64_t model_key(const char *name) {
    std::string s(name ? name : "");
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return murmur3_low64((const uint8_t *)s.data(), s.size());
}

bool model_valid(uint64_t key) { return vh::invoke<bool>(kIsModelValid, key); }

void request_model(uint64_t key) { vh::invoke<void>(kRequestModel, key, false); }

bool model_loaded(uint64_t key) { return vh::invoke<bool>(kHasModelLoaded, key); }

bool load_model(uint64_t key, int frames) {
    request_model(key);
    for (int i = 0; i < frames && !model_loaded(key); ++i) wait(0);
    return model_loaded(key);
}

void release_model(uint64_t key) { vh::invoke<void>(kSetModelAsNoLongerNeeded, key); }

bool model_is_vehicle(uint64_t key) { return vh::invoke<bool>(kIsModelAVehicle, key); }

uint64_t entity_model(Entity e) { return vh::invoke<uint64_t>(kGetEntityModel, e); }

void model_dimensions(uint64_t key, Vector3 &min, Vector3 &max) {
    vh::invoke<void>(kGetModelDimensions, key, &min, &max);
}

Entity spawn_object(uint64_t key, Vector3 pos) {
    Entity out;
    if (!spawnObject(key, pos, &out)) {
        fpvlog::write("spawnObject %016llX refused (see ViceHook.log)", (unsigned long long)key);
        return Entity{};
    }
    return out;
}

Entity spawn_model(uint64_t key, Vector3 pos) {
    if (!model_is_vehicle(key)) return spawn_object(key, pos);
    Entity out;
    if (!spawnVehicle(key, pos, 0.0f, &out)) {
        fpvlog::write("spawnVehicle %016llX refused (see ViceHook.log)", (unsigned long long)key);
        return Entity{};
    }
    return out;
}

// ponytail: derived, not measured. If a banked drone tilts the horizon the
// wrong way in game, swap the roll sign or try order 5.
void basis_to_euler(const float f[3], const float u[3], const float r[3], float *pitch, float *roll,
                    float *heading) {
    float fz = f[2] < -1 ? -1 : f[2] > 1 ? 1 : f[2];
    *pitch = std::asin(fz);
    if (std::fabs(fz) < 0.9999f) {
        *roll = std::atan2(-r[2], u[2]);
        *heading = std::atan2(-f[0], f[1]);
    } else {  // straight up or down: heading and roll share an axis, put it all in heading
        *roll = 0;
        *heading = std::atan2(r[1], r[0]);
    }
}

void set_entity_quaternion(Entity e, const float q[4]) {
    auto rotate = [&](const float v[3], float out[3]) {
        const float t[3] = {2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]),
                            2 * (q[0] * v[1] - q[1] * v[0])};
        out[0] = v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1];
        out[1] = v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2];
        out[2] = v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0];
    };
    const float x[3] = {1, 0, 0}, y[3] = {0, 1, 0}, z[3] = {0, 0, 1};
    float right[3], forward[3], up[3], pitch, roll, heading;
    rotate(x, right);
    rotate(y, forward);
    rotate(z, up);
    basis_to_euler(forward, up, right, &pitch, &roll, &heading);
    ENTITY::SET_ENTITY_ROTATION(e, vec(pitch, roll, heading), 2, false);
}

void delete_entity(Entity &e) {
    if (e.valid() && ENTITY::DOES_ENTITY_EXIST(e)) {
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, true, true);
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
    }
    e = Entity{};
}

}  // namespace shv
