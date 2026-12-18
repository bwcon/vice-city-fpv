#undef NDEBUG
#include "../src/led_color.h"

#include <cassert>
#include <cstring>

int main() {
    fpv_frame f{};
    leds::paint(f, 0);  // no strip in Betaflight: the default one, pink
    assert(f.led_count == 8 && f.led_rgb[7][0] == 255 && f.led_rgb[7][2] == 127);
    assert(f.led_grid[0][0] == 0 && f.led_grid[1][0] == 0 && f.led_grid[4][0] == 15 && f.led_grid[4][1] == 15);
    fpv_frame own{};
    own.led_count = 3;
    const unsigned char rgb[3][3] = {{10, 20, 30}, {0, 0, 0}, {0, 255, 0}};
    std::memcpy(own.led_rgb, rgb, sizeof rgb);
    f = own;
    leds::paint(f, 0);  // Betaflight's own colors stay
    assert(!std::memcmp(&f, &own, sizeof f));
    leds::paint(f, 6);  // red: as bright as before, and dark ones stay dark
    assert(f.led_count == 3 && f.led_rgb[0][0] == 30 && f.led_rgb[0][1] == 0 && f.led_rgb[1][0] == 0 && f.led_rgb[2][0] == 255 && f.led_rgb[2][1] == 0);
    leds::paint(f, 99), leds::paint(f, -5);  // a wrong number in the ini
}
