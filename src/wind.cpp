#include "wind.h"

#include <windows.h>

#include <cmath>
#include <string>

#include "drone.h"
#include "fpvapi.h"
#include "log.h"
#include "shv.h"

namespace wind {
namespace {

using fpvapi::fpv;

constexpr uint64_t kGetWindSpeed = 0xFBEEAF5B004818B1ull;
// GET_WIND_DIRECTION as GTA V names it (-> Vector3); not in natives.h, so
// only if the game has it.
constexpr uint64_t kGetWindDirection = 0x1F400FEF721170DAull;
constexpr float kPi = 3.14159265f;

int g_on = -1;       // [Drone] Wind
int g_shelter = -1;  // [Drone] WindShelter: 0 = libfpv's probes off (FPV_WIND_NO_SHELTER)
ULONGLONG g_last = 0, g_last_log = 0;
float g_vel[2] = {0, 0};  // the wind sent, m/s east and north, low-passed
bool g_calm = false;      // calm air sent

std::string ini_path() { return fpvlog::mod_dir() + "\\ViceCityFPV.ini"; }

// Writes a missing key with its default, so the ini documents itself.
int ini_flag(const char *key, int fallback) {
    const std::string ini = ini_path();
    const int v = GetPrivateProfileIntA("Drone", key, -1, ini.c_str());
    if (v >= 0) return v != 0;
    WritePrivateProfileStringA("Drone", key, fallback ? "1" : "0", ini.c_str());
    return fallback;
}

// Without the game's direction: a slow wander around a heading picked once
// per session (two slow sines, a full swing takes minutes).
float wander(ULONGLONG now) {
    static const float seed = float(GetTickCount64() % 6283) / 1000.0f;
    const float t = float(now) / 1000.0f;
    return seed + 0.8f * std::sin(t / 173.0f) + 0.5f * std::sin(t / 61.0f);
}

}  // namespace

bool on() {
    if (g_on < 0) g_on = ini_flag("Wind", 1);
    return g_on != 0;
}

void set_on(bool on) {
    g_on = on;
    WritePrivateProfileStringA("Drone", "Wind", on ? "1" : "0", ini_path().c_str());
    g_last = 0;  // now, not in a second
}

bool shelter() {
    if (g_shelter < 0) g_shelter = ini_flag("WindShelter", 1);
    return g_shelter != 0;
}

void set_shelter(bool on) {
    g_shelter = on;
    WritePrivateProfileStringA("Drone", "WindShelter", on ? "1" : "0", ini_path().c_str());
    g_last = 0;
}

void tick() {
    const ULONGLONG now = GetTickCount64();
    if (g_last && now - g_last < 1000) return;
    const float dt = g_last ? float(now - g_last) / 1000.0f : 0;
    g_last = now;
    if (!fpv.fpv_wind_set || !fpv.fpv_wind_defaults) return;  // upstream libfpv.dll: no wind

    if (!on() || drone::in_race()) {
        if (!g_calm) {
            fpv.fpv_wind_set(nullptr);
            g_vel[0] = g_vel[1] = 0;
            g_calm = true;
            fpvlog::write("wind: calm (%s)", on() ? "the game's race" : "[Drone] Wind=0");
        }
        return;
    }
    if (g_calm) g_last_log = 0;  // log the first wind again
    g_calm = false;

    static const bool has_speed = nativeExists(kGetWindSpeed), has_dir = nativeExists(kGetWindDirection);
    static const bool told = (fpvlog::write("wind: GET_WIND_SPEED %s, GET_WIND_DIRECTION %s",
                                            has_speed ? "found" : "missing",
                                            has_dir ? "found" : "missing (a wandering direction instead)"),
                              true);
    (void)told;
    const float speed = has_speed ? vh::invoke<float>(kGetWindSpeed) : 0;
    Vector3 dir;
    if (has_dir) dir = vh::invoke<Vector3>(kGetWindDirection);
    float target[2];
    to_velocity(speed, dir.x, dir.y, wander(now), target);

    // libfpv wants the mean wind and makes its own gusts: low-pass the
    // game's over about 4 s so its wobble does not pile on top.
    const float a = dt > 0 ? 1.0f - std::exp(-dt / 4.0f) : 1.0f;
    for (int i = 0; i < 2; ++i) g_vel[i] += a * (target[i] - g_vel[i]);

    if (g_shelter < 0) g_shelter = ini_flag("WindShelter", 1);
    fpv_wind w;
    fpv.fpv_wind_defaults(&w);  // 10 m reference height, automatic gusts
    w.velocity[0] = g_vel[0];   // host units are metres: m/s as they are
    w.velocity[1] = g_vel[1];
    w.velocity[2] = 0;
    w.flags = g_shelter ? 0 : FPV_WIND_NO_SHELTER;
    const fpv_result r = fpv.fpv_wind_set(&w);

    if (!g_last_log || now - g_last_log >= 60000) {
        g_last_log = now;
        const float sent = std::sqrt(g_vel[0] * g_vel[0] + g_vel[1] * g_vel[1]);
        float from = std::atan2(-g_vel[0], -g_vel[1]) * 180.0f / kPi;  // compass, where it blows from
        if (from < 0) from += 360.0f;
        fpvlog::write("wind: game speed %.2f dir (%.2f, %.2f, %.2f)%s -> %.1f m/s from %03.0f deg (E %.2f, N %.2f)%s%s",
                      speed, dir.x, dir.y, dir.z, has_dir ? "" : " wander", sent, from, g_vel[0], g_vel[1],
                      g_shelter ? "" : " no shelter", r == FPV_OK ? "" : " REFUSED");
    }
}

}  // namespace wind
