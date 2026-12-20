// Letters and pictures for the mod's own screens (the menu, the O4 style OSD, the combo display), drawn with ReShade's
// ImGui. Render thread only. The fonts are Saira, Open Sans, Goldman and Chakra Petch (SIL OFL 1.1), baked by tools/make_ui_font.py.
#pragma once

#include "render.h"

namespace ui {

enum Font { ExtraBold, BoldItalic, ExtraBoldItalic, OpenSans, Title, Strong, Value, Plain, FontCount };
// The first three are Saira (the combo, the O4 style OSD). Title is Goldman, slanted; Strong, Value and Plain are Chakra Petch
// Bold Italic, Medium Italic and Medium: the menu, the cards, the lessons (look.h).

// `x`: the left edge, the middle or the right edge for `align` 0, 0.5 or 1; `y`: the top of the line; `size`: the line's
// height in pixels (capitals are about 0.7 of it). ASCII and the signs ° × · – — ' ". `shadow`: 0 none, 1 a dark soft edge.
void text(ImDrawList *dl, render::api_runtime *runtime, Font font, float x, float y, float size, float align, ImU32 colour,
          const char *text, float shadow = 0);
float width(Font font, float size, const char *text);

// mods\ViceCityFPV\ui\<name>.png. The part (sx, sy, sw, sh), in the picture's pixels, goes to (x, y, w, h) on the screen,
// turned by `degrees` around its middle and multiplied by `tint`. sw 0: the whole picture. False: there is no such picture.
bool picture(ImDrawList *dl, render::api_runtime *runtime, const char *name, float sx, float sy, float sw, float sh, float x,
             float y, float w, float h, ImU32 tint = IM_COL32_WHITE, float degrees = 0);

// Render thread: frees the textures if they live on this device.
void release_device(reshade::api::device *device);
// Core unload: frees the textures after the GPU finished with them.
void release_all();

}  // namespace ui
