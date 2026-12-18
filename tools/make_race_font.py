"""Make src/race_font.h: the race display's letters as one small texture.

ReShade's ImGui only has its own font. The race clock, the countdown and the
results use Oswald Bold (OFL, assets/osd/fonts), close to the game's own race
display. The header holds a 4-bit alpha image and each letter's place in it.

Usage: python make_race_font.py "assets/osd/fonts/Oswald[wght].ttf" src/race_font.h
"""
import sys

from PIL import Image, ImageDraw, ImageFont

from race_font_big import SHAPES

CHARS = "0123456789:.,-+/ABCDEFGHIJKLMNOPQRSTUVWXYZ! "
SIZE, WIDTH = 64, 512


def main(src, dst):
    font = ImageFont.truetype(src, SIZE)
    font.set_variation_by_axes([700])
    ascent, descent = font.getmetrics()
    row = ascent + descent + 2
    x = y = 0
    glyphs, places = [], []
    for c in CHARS:
        left, _, right, _ = font.getbbox(c)
        w = max(right, 1) - min(left, 0) + 4
        if x + w > WIDTH:
            x, y = 0, y + row
        places.append((c, x, y, w, font.getlength(c)))
        glyphs.append((c, x + 2 - min(left, 0), y))
        x += w
    # the countdown's shapes under the letters
    bx, by, tall, big = 0, y + row, 0, []
    for c, shape in SHAPES.items():
        if bx + shape.width > WIDTH:
            bx, by, tall = 0, by + tall, 0
        big.append((c, bx, by, shape))
        bx, tall = bx + shape.width, max(tall, shape.height)
    height = by + tall
    image = Image.new("L", (WIDTH, height))
    draw = ImageDraw.Draw(image)
    for c, gx, gy in glyphs:
        draw.text((gx, gy), c, font=font, fill=255)
    for _, gx, gy, shape in big:
        image.paste(shape, (gx, gy))
    a = [v * 15 // 255 for v in image.tobytes()]
    packed = bytes(a[i] << 4 | a[i + 1] for i in range(0, len(a), 2))
    with open(dst, "w", encoding="ascii", newline="\n") as f:
        f.write("// Made by tools/make_race_font.py from Oswald Bold (OFL). Do not edit.\n#pragma once\n\nnamespace race_font {\n\n")
        f.write(f"constexpr int kWidth = {WIDTH}, kHeight = {height}, kRow = {row}, kAscent = {ascent};\n")
        f.write("struct Glyph {\n    char c;\n    short x, y, w;\n    float advance;\n};\n")
        f.write("constexpr Glyph kGlyphs[] = {\n")
        for c, gx, gy, w, adv in places:
            f.write(f"    {{'{c}', {gx}, {gy}, {w}, {adv:.1f}f}},\n")
        f.write("};\n// The countdown: '3', '2', '1' and 'G' for go! (tools/race_font_big.py).\nstruct Big {\n    char c;\n    short x, y, w, h;\n};\n")
        f.write("constexpr Big kBig[] = {\n")
        for c, gx, gy, shape in big:
            f.write(f"    {{'{c}', {gx}, {gy}, {shape.width}, {shape.height}}},\n")
        f.write("};\n// Two pixels a byte, the left one in the high half.\nconstexpr unsigned char kAlpha[] = {\n")
        for i in range(0, len(packed), 32):
            f.write("    " + ",".join(str(b) for b in packed[i:i + 32]) + ",\n")
        f.write("};\n\n}  // namespace race_font\n")
    print(f"{dst}: {WIDTH}x{height}, {len(CHARS)} letters")


if __name__ == "__main__":
    main(*sys.argv[1:3])
