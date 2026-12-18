// Bridge to ViceHook, the script hook that LarpCity hosts .asi plugins
// with. The natives come from its SDK (third_party/vicehook/inc/natives.h,
// typed wrappers by namespace: ENTITY::, CAM::, ...); this file adds what the
// SDK leaves out: the script fiber helpers under their old names, and Vice City's
// 64-bit model keys, which the SDK's wrappers would cut to 32 bits.
#pragma once
#include <windows.h>

#include <cstdint>

#include "natives.h"

namespace shv {

using ScriptFn = void (*)();
using Vec3 = Vector3;

// Registers `main` as a script fiber of `module`. `main` loops forever and
// calls wait() to yield.
void register_script(HMODULE module, ScriptFn main);
void unregister_script(HMODULE module);

// Yields the script fiber for at least `ms` milliseconds (0 = next frame).
inline void wait(DWORD ms) { scriptWait(ms); }

inline Vector3 vec(float x, float y, float z) {
    Vector3 v;
    v.x = x;
    v.y = y;
    v.z = z;
    return v;
}
inline Vector3 vec(const float p[3]) { return vec(p[0], p[1], p[2]); }

// Vice City model keys: the low 64 bits of MurmurHash3_x64_128 (seed 0) of the
// lower-case model name ("dzy200" = 0xA63BAA8E11CBBCFF).
uint64_t model_key(const char *name);
bool model_valid(uint64_t key);
// Requests the model and waits up to `frames` frames for it.
bool load_model(uint64_t key, int frames = 200);
void release_model(uint64_t key);
// The two halves of load_model, for who cannot wait.
void request_model(uint64_t key);
bool model_loaded(uint64_t key);
uint64_t entity_model(Entity e);
bool model_is_vehicle(uint64_t key);
void model_dimensions(uint64_t key, Vector3 &min, Vector3 &max);

// Creates an object of a loaded model at `pos` (ViceHook's spawnObject, which
// waits a few frames for the game). A none entity when the game refused it.
Entity spawn_object(uint64_t key, Vector3 pos);
// A vehicle model as a vehicle (spawnVehicle), anything else as an object.
Entity spawn_model(uint64_t key, Vector3 pos);

// Vice City's rotation order 2 Euler angles, radians (pitch, roll, heading),
// of a camera or entity whose axes are right, forward and up, world X east,
// Y north, Z up. Vice City takes radians, not degrees.
void basis_to_euler(const float forward[3], const float up[3], const float right[3], float *pitch, float *roll,
                    float *heading);
// Turns an entity to the {x, y, z, w} quaternion q (Vice City has no
// SET_ENTITY_QUATERNION).
void set_entity_quaternion(Entity e, const float q[4]);
// Deletes an entity this mod created, and clears the handle.
void delete_entity(Entity &e);

}  // namespace shv
