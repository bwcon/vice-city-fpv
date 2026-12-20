"""Make src/ui_font.h: the letters of the mod's own screens as one texture.

The fonts (Saira, Open Sans, Goldman, Chakra Petch, all OFL) are in assets/ui/fonts. The header holds a 4-bit alpha image in
base64, three pixels in two characters, and each letter's place in it.

Usage: python tools/make_ui_font.py assets/ui/fonts src/ui_font.h
"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

# in the order of ui::Font
FONTS = ["Saira-ExtraBold", "Saira-BoldItalic", "Saira-ExtraBoldItalic", "OpenSans-Regular",
         "GoldmanSlanted-Bold", "ChakraPetch-BoldItalic", "ChakraPetch-MediumItalic", "ChakraPetch-Medium"]
CHARS = [chr(c) for c in range(32, 127)] + list("°×·–—")
EM, WIDTH = 64, 1024
GRID = 4  # letters start on whole pixels of the quarter size image too, with a gap there (ui.cpp makes the smaller ones)
BASE64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"


def up(v):
    return (v + GRID - 1) // GRID * GRID


def main(fonts, dst):
    glyphs = []  # font, letter, image, offset from the pen on the baseline, advance
    for f, name in enumerate(FONTS):
        path = os.path.join(fonts, name + ".ttf")
        font, exact = ImageFont.truetype(path, EM), ImageFont.truetype(path, 2048)  # exact: advances without rounding
        for i, c in enumerate(CHARS):
            x0, y0, x1, y1 = font.getbbox(c, anchor="ls")
            image = None
            if c != " ":
                x0, y0, x1, y1 = x0 - 1, y0 - 1, x1 + 1, y1 + 1
                image = Image.new("L", (x1 - x0, y1 - y0))
                ImageDraw.Draw(image).text((-x0, -y0), c, font=font, fill=255, anchor="ls")
                box = image.getbbox()
                image = image.crop(box)
                x0, y0 = x0 + box[0], y0 + box[1]
            glyphs.append((f, i, image, x0, y0, exact.getlength(c) * EM / 2048))
    x = y = GRID
    row = 0
    places = {}
    for g in sorted((g for g in glyphs if g[2]), key=lambda g: -g[2].height):
        w, h = g[2].size
        if x + w + GRID > WIDTH:
            x, y, row = GRID, y + row, 0
        places[g[0], g[1]] = (x, y)
        x, row = x + up(w + GRID), max(row, up(h + GRID))
    height = y + row
    atlas = Image.new("L", (WIDTH, height))
    for g in glyphs:
        if g[2]:
            atlas.paste(g[2], places[g[0], g[1]])
    a = [(v * 15 + 127) // 255 for v in atlas.tobytes()]
    a += [0] * (-len(a) % 3)
    text = []
    for i in range(0, len(a), 3):
        v = a[i] << 8 | a[i + 1] << 4 | a[i + 2]
        text.append(BASE64[v >> 6] + BASE64[v & 63])
    text = "".join(text)
    with open(dst, "w", encoding="ascii", newline="\n") as f:
        f.write("// Made by tools/make_ui_font.py from Saira, Open Sans, Goldman and Chakra Petch (OFL). Do not edit.\n#pragma once\n\nnamespace ui_font {\n\n")
        f.write(f"constexpr int kWidth = {WIDTH}, kHeight = {height}, kEm = {EM}, kLetters = {len(CHARS)};\n")
        f.write("constexpr unsigned short kMore[] = {" + ", ".join(hex(ord(c)) for c in CHARS[95:]) + "};  // after ASCII 32 to 126\n")
        f.write("struct Glyph {\n    short x, y, w, h;  // in the image\n    short left, top;   // from the pen on the baseline\n    float advance;\n};\n")
        f.write(f"constexpr Glyph kGlyphs[{len(FONTS)}][kLetters] = {{\n")
        for n, name in enumerate(FONTS):
            f.write(f"    {{  // {name}\n")
            line = "       "
            for g in glyphs[n * len(CHARS):(n + 1) * len(CHARS)]:
                gx, gy = places.get((g[0], g[1]), (0, 0))
                w, h = g[2].size if g[2] else (0, 0)
                one = f" {{{gx}, {gy}, {w}, {h}, {g[3]}, {g[4]}, {g[5]:.2f}f}},"
                if len(line) + len(one) > 128:
                    f.write(line + "\n")
                    line = "       "
                line += one
            f.write(line + "\n    },\n")
        f.write("};\n// Base64: two characters are three pixels of 4 bits.\nconstexpr char kAlpha[] =\n")
        f.write("\n".join(f'    "{text[i:i + 240]}"' for i in range(0, len(text), 240)))
        f.write(";\n\n}  // namespace ui_font\n")
    print(f"{dst}: {WIDTH}x{height}, {len(glyphs)} letters, {os.path.getsize(dst)} bytes")


if __name__ == "__main__":
    main(*sys.argv[1:3])
