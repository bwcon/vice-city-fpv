"""The trick badges combo.png has no art for: drawn in its style and added in a new row at the bottom.

    python tools/make_badges.py    # rewrites assets/ui/combo.png, prints the rects for kTags in src/tricks.cpp

A slanted sticker with a bevel, white bold italic letters with a thick dark edge and a dark drop. Orange: rotations,
pink: the knife edge, the near miss and the slide, purple in gold: the skim kind. A second run draws the row again.
"""
import os, sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
PNG = os.path.join(HERE, "..", "assets", "ui", "combo.png")
FONT = os.path.join(HERE, "..", "assets", "ui", "fonts", "Saira-ExtraBoldItalic.ttf")
H, S = 96, 4  # a badge's height; drawn this many times larger, then made small
ORANGE = ((255, 178, 84), (249, 160, 70), (226, 118, 50), (255, 214, 128))  # top, bottom, bevel, highlight
PINK = ((246, 66, 130), (238, 44, 112), (196, 24, 84), (255, 140, 180))
PURPLE = ((112, 52, 160), (84, 34, 132), (52, 20, 84), (150, 90, 200))
GOLD = ((255, 236, 150), (206, 160, 78))
BADGES = [("KNIFE EDGE", PINK), ("SNAP ROLL", ORANGE), ("FRONT FLIP", ORANGE), ("BACK FLIP", ORANGE), ("LAWN MOWER", PURPLE), ("NEAR MISS", PINK), ("RUBIK'S CUBE", ORANGE), ("SLIDE", PINK)]


def badge(text, colours):
    top, bottom, bevel, light = colours
    lines = text.split(" ")
    size = (39 if len(lines) > 1 else 54) * S
    font = ImageFont.truetype(FONT, size)
    widths = [font.getlength(t) for t in lines]
    lean, pad, edge = 22 * S, 12 * S, 5 * S
    w = int(max(widths) + 2 * pad + lean + 16 * S)
    img = Image.new("RGBA", (w, H * S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    y0, y1 = 14 * S, 80 * S
    x0, x1 = 6 * S, w - 10 * S
    # the sticker: a parallelogram; two of them when the lower line is narrower
    slant = lambda y: lean * (y1 - y) / (y1 - y0)
    para = lambda l, r, ya, yb: [(l + slant(ya), ya), (r + slant(ya), ya), (r + slant(yb), yb), (l + slant(yb), yb)]
    shapes = [para(x0, x1 - lean, y0, y1)]
    if len(lines) > 1 and widths[1] < widths[0] * 0.9:
        mid = (y0 + y1) // 2 + 2 * S
        inset = (widths[0] - widths[1]) / 2
        shapes = [para(x0, x1 - lean, y0, mid + S), para(x0 + inset, x1 - lean - inset, mid, y1)]
    framed = colours is PURPLE
    for sh in shapes:
        d.polygon([(x + edge, y + edge) for x, y in sh], fill=(150, 104, 40) if framed else bevel)
    mask = Image.new("L", img.size, 0)
    md = ImageDraw.Draw(mask)
    if framed:  # the gold frame, the purple inside it
        for sh in shapes:
            d.polygon(sh, fill=GOLD[1])
        g = 4 * S
        for sh in shapes:
            md.polygon([(sh[0][0] + g, sh[0][1] + g), (sh[1][0] - g, sh[1][1] + g), (sh[2][0] - g, sh[2][1] - g), (sh[3][0] + g, sh[3][1] - g)], fill=255)
    else:
        for sh in shapes:
            md.polygon(sh, fill=255)
    grad = Image.new("RGBA", img.size)
    gd = ImageDraw.Draw(grad)
    for y in range(img.size[1]):  # lighter at the top
        t = min(max((y - y0) / (y1 - y0), 0), 1)
        gd.line([(0, y), (w, y)], fill=tuple(int(a + (b - a) * t) for a, b in zip(top, bottom)) + (255,))
    img.paste(grad, (0, 0), mask)
    d.line(shapes[0][:2], fill=GOLD[0] if framed else light, width=2 * S)
    # the letters: a dark drop, a thick dark edge, white
    letters = Image.new("RGBA", img.size, (0, 0, 0, 0))
    ld = ImageDraw.Draw(letters)
    line_h = size * 0.86
    ty = (y0 + y1) / 2 - line_h * len(lines) / 2 - size * 0.2
    for i, t in enumerate(lines):
        y = ty + i * line_h
        middle = (x0 + x1 - lean) / 2 + slant(y + size * 0.6)
        left = middle - widths[i] / 2
        ld.text((left + 3 * S, y + 4 * S), t, font=font, fill=(0, 0, 0, 255), stroke_width=4 * S, stroke_fill=(0, 0, 0, 255))
        ld.text((left, y), t, font=font, fill=(255, 255, 255, 255), stroke_width=4 * S, stroke_fill=(10, 8, 12, 255))
    img.alpha_composite(letters)
    img = img.rotate(3, resample=Image.BICUBIC, expand=False)
    img = img.resize((w // S, H), Image.LANCZOS)
    return img


def main():
    sheet = Image.open(PNG).convert("RGBA").crop((0, 0, 2048, 845))  # the art before this row: a second run redraws the row
    pics = [badge(t, c) for t, c in BADGES]
    y = sheet.size[1] + 2
    out = Image.new("RGBA", (sheet.size[0], y + H), (0, 0, 0, 0))
    out.paste(sheet, (0, 0))
    x = 0
    for (t, _), p in zip(BADGES, pics):
        out.alpha_composite(p, (x, y))
        print(f'{t}: {{"", {x}, {y}, {p.size[0]}, {H}}}')
        x += p.size[0] + 2
    if "--preview" in sys.argv:
        big = Image.new("RGBA", (x, H + 4), (90, 120, 90, 255))
        big.alpha_composite(out.crop((0, y - 2, x, y + H + 2)))
        big.resize((x * 2, (H + 4) * 2)).save(sys.argv[-1])
    else:
        out.save(PNG, optimize=True)


if __name__ == "__main__":
    main()
