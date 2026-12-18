#pragma once

// Where the sticks are in the pictures of assets/ui/radio.png: 8 views of 640 x 480, 4 x 2. Pixels from a view's top
// left corner, down is +y. The radio is the one that LeonidaFPV's tools/pilot/boxer.py makes (GPL-3.0), drawn without
// its sticks. A stick goes from its middle to its tip, with x and y from -1 to 1:
//   tip + x * right + y * up
// In the close views the other gimbal can be outside of the picture: draw inside of the view only.
namespace radio_views {

constexpr int kWidth = 640, kHeight = 480, kColumns = 4, kRows = 2, kCount = 8;

struct Point {
    float x, y;
};
struct Stick {
    Point middle;     // where the stick comes out of the gimbal
    Point tip;        // at rest
    Point right, up;  // how far the tip moves for a full stick (25 degrees)
    float radius;     // the tip's
};

constexpr Stick kSticks[kCount][2] = {  // left, right
    {{{173.9f, 208.2f}, {149.5f, 187.6f}, {26.6f, -3.7f}, {5.0f, -20.5f}, 10.8f}, {{393.3f, 149.7f}, {373.5f, 125.7f}, {29.9f, -4.3f}, {2.0f, -21.2f}, 11.7f}},  // 0: hero, three-quarter
    {{{259.8f, 161.1f}, {284.7f, 144.0f}, {22.9f, 8.8f}, {-3.0f, -25.7f}, 12.1f}, {{471.1f, 211.3f}, {499.7f, 197.4f}, {17.7f, 7.2f}, {-5.1f, -23.8f}, 11.0f}},  // 1: the other three-quarter
    {{{190.0f, 202.3f}, {185.0f, 195.9f}, {30.8f, 0.9f}, {1.0f, -28.9f}, 11.9f}, {{450.0f, 202.3f}, {455.0f, 195.9f}, {29.4f, 0.9f}, {-1.0f, -28.9f}, 11.9f}},  // 2: front
    {{{303.4f, 227.3f}, {336.1f, 173.3f}, {62.4f, 17.7f}, {-4.8f, -52.3f}, 28.2f}, {{814.5f, 299.8f}, {879.1f, 257.0f}, {44.0f, 14.0f}, {-21.2f, -49.2f}, 25.0f}},  // 3: left gimbal
    {{{-174.5f, 299.8f}, {-239.1f, 257.0f}, {63.1f, -2.4f}, {21.2f, -49.2f}, 25.0f}, {{336.6f, 227.3f}, {303.9f, 173.3f}, {73.4f, -3.0f}, {4.8f, -52.3f}, 28.2f}},  // 4: right gimbal
    {{{443.3f, 105.6f}, {446.1f, 65.3f}, {-25.9f, 11.0f}, {13.0f, 18.9f}, 11.2f}, {{206.9f, 160.7f}, {204.2f, 119.1f}, {-28.6f, 12.0f}, {10.4f, 21.0f}, 12.0f}},  // 5: top edge, from behind
    {{{500.7f, 357.9f}, {552.5f, 272.4f}, {53.8f, -10.1f}, {-57.5f, -49.7f}, 34.5f}, {{918.2f, 194.6f}, {982.9f, 119.8f}, {26.7f, -2.6f}, {-57.6f, -33.3f}, 26.2f}},  // 6: left switches
    {{{-278.2f, 194.6f}, {-342.9f, 119.8f}, {46.4f, 23.7f}, {57.6f, -33.3f}, 26.2f}, {{139.3f, 357.9f}, {87.5f, 272.4f}, {72.6f, 35.4f}, {57.5f, -49.7f}, 34.5f}},  // 7: right switches
};

}  // namespace radio_views
