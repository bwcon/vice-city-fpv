// The LED color of the F1 menu. It only changes what the game shows: the
// drone's Betaflight setup stays as it is, so "Betaflight" brings it back.
#pragma once

#include <libfpv.h>

#include <algorithm>

namespace leds {

struct Color {
    const char *name;
    unsigned char rgb[3];
};
// [Drone] LedColor is the number in this list: new ones go at the end.
inline constexpr Color kColors[] = {{"Betaflight", {255, 0, 127}}, {"Pink", {255, 0, 127}}, {"Cyan", {0, 255, 255}}, {"Blue", {0, 0, 255}},
                                    {"Orange", {255, 127, 0}},     {"Green", {0, 255, 0}},  {"Red", {255, 0, 0}},    {"Purple", {127, 0, 255}}};
inline constexpr int kColorCount = int(sizeof(kColors) / sizeof(kColors[0]));

// Color 0 keeps Betaflight's colors. A drone with no LED strip in Betaflight
// gets the default one: two LEDs on each arm. Blinking and dark LEDs stay so.
inline void paint(fpv_frame &f, int color) {
    color = std::clamp(color, 0, kColorCount - 1);
    const unsigned char *c = kColors[color].rgb;
    if (f.led_count == 0) {
        static constexpr unsigned char arms[4][2] = {{0, 0}, {15, 0}, {15, 15}, {0, 15}};
        f.led_count = 8;
        for (int i = 0; i < 8; ++i) {
            for (int k = 0; k < 2; ++k) f.led_grid[i][k] = arms[i / 2][k];
            for (int k = 0; k < 3; ++k) f.led_rgb[i][k] = c[k];
        }
    } else if (color > 0) {
        for (uint32_t i = 0; i < f.led_count && i < FPV_MAX_LEDS; ++i) {
            unsigned char *led = f.led_rgb[i];
            const int bright = std::max({led[0], led[1], led[2]});
            for (int k = 0; k < 3; ++k) led[k] = (unsigned char)(c[k] * bright / 255);
        }
    }
}

}  // namespace leds
