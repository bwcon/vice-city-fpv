"""The badge of every trick, in the style of the art in combo.png, in rows at its bottom: green for a beginner's trick,
yellow for an intermediate one, pink for an advanced one. Names and levels come from src/trick_rules.h.

    python tools/make_badges.py    # rewrites assets/ui/combo.png and the rects in src/tricks.cpp

A slanted sticker with a bevel, white bold italic letters with a thick dark edge and a dark drop. A second run draws the
rows again.
"""
import os, re, sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
PNG = os.path.join(HERE, "..", "assets", "ui", "combo.png")
CODE = os.path.join(HERE, "..", "src", "tricks.cpp")
FONT = os.path.join(HERE, "..", "assets", "ui", "fonts", "Saira-ExtraBoldItalic.ttf")
H, S = 96, 4  # a badge's height; drawn this many times larger, then made small
# top, bottom, bevel, highlight
GREEN = ((92, 208, 112), (52, 176, 84), (26, 118, 56), (176, 246, 178))
YELLOW = ((255, 214, 72), (246, 184, 34), (190, 126, 12), (255, 240, 160))
PINK = ((246, 66, 130), (238, 44, 112), (196, 24, 84), (255, 140, 180))
TOP = 749  # the rows begin here; above them is LeonidaFPV's art


def tricks():
    """(name, level) for each trick, in the order of the enum."""
    rules = open(os.path.join(HERE, "..", "src", "trick_rules.h"), encoding="utf-8").read()
    names = re.findall(r'"([^"]*)"', re.search(r"names\[TrickCount\] = \{(.*?)\};", rules, re.S).group(1))
    levels = [int(n) for n in re.findall(r"\d+", re.search(r"levels\[TrickCount\] = \{(.*?)\};", rules, re.S).group(1))]
    assert len(names) == len(levels), (len(names), len(levels))
    return list(zip(names, levels))[1:]


def badge(text, colours):
    top, bottom, bevel, light = colours
    lines = text.split(" ")
    size = (39 if len(lines) > 1 else 54 if len(text) < 9 else 44) * S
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
    for sh in shapes:
        d.polygon([(x + edge, y + edge) for x, y in sh], fill=bevel)
    mask = Image.new("L", img.size, 0)
    md = ImageDraw.Draw(mask)
    for sh in shapes:
        md.polygon(sh, fill=255)
    grad = Image.new("RGBA", img.size)
    gd = ImageDraw.Draw(grad)
    for y in range(img.size[1]):  # lighter at the top
        t = min(max((y - y0) / (y1 - y0), 0), 1)
        gd.line([(0, y), (w, y)], fill=tuple(int(a + (b - a) * t) for a, b in zip(top, bottom)) + (255,))
    img.paste(grad, (0, 0), mask)
    d.line(shapes[0][:2], fill=light, width=2 * S)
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
    art = Image.open(PNG).convert("RGBA").crop((0, 0, 2048, TOP - 2))
    pics = [badge(name.upper(), (GREEN, YELLOW, PINK)[level]) for name, level in tricks()]
    places, x, y = [], 0, TOP
    for p in pics:
        if x + p.size[0] > art.size[0]:
            x, y = 0, y + H + 2
        places.append((x, y, p.size[0]))
        x += p.size[0] + 2
    out = Image.new("RGBA", (art.size[0], y + H + 2), (0, 0, 0, 0))
    out.paste(art, (0, 0))
    for p, (x, y, _) in zip(pics, places):
        out.alpha_composite(p, (x, y))
    out.save(PNG, optimize=True)
    rects = ["{}"] + ['{"", %d, %d, %d, %d}' % (x, y, w, H) for x, y, w in places]
    lines = ["constexpr Piece kTags[TrickCount] = {  // written by tools/make_badges.py"]
    lines += ["    " + ", ".join(rects[i:i + 5]) + "," for i in range(0, len(rects), 5)] + ["};"]
    src = open(CODE, "rb").read().decode()
    end = "\r\n" if "\r\n" in src else "\n"
    src, n = re.subn(r"constexpr Piece kTags\[TrickCount\] = \{.*?\};(?=\s*\n)", lambda m: end.join(lines), src, count=1, flags=re.S)
    assert n == 1
    open(CODE, "wb").write(src.encode())


if __name__ == "__main__":
    main()
