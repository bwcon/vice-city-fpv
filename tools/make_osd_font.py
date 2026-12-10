# Builds the Vice City OSD font package for libfpv from an existing font:
#   python -I tools/make_osd_font.py <base font folder | betaflight .mcm> <out folder> [preview.png]
# Based on the OSD font builder of bwcon's earlier libfpv mods. Letters, digits and
# punctuation are Tilt Neon (SIL OFL 1.1), the logo (glyphs 160 to 255,
# 24 x 4 cells) is "Vice City FPV" in Yellowtail (Apache 2.0) with a neon
# glow, and the base font's icons are recoloured. With Betaflight's
# default.mcm (libfpv's assets/fonts/betaflight-default.mcm, GPL-3.0) as the
# base, every glyph can be shared.
# libfpv sheets: 256 glyphs stacked in one column, 2:3 cells (SD 36x54, HD 24x36,
# O3 26x39); only the first column is read.
import glob
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

TEXT = (255, 92, 184)    # neon pink
ICON = (72, 226, 255)    # neon cyan
LOGO = (255, 92, 184)    # the logo's script, with a cyan glow
OUTLINE = (20, 6, 28)
FONTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "osd", "fonts")
FONT = os.path.join(FONTS, "TiltNeon[XROT,YROT].ttf")
LOGO_FONT = os.path.join(FONTS, "Yellowtail-Regular.ttf")
LOGO_TEXT = "Vice City FPV"
# The boot logo as art (tools/cutout.py's transparent PNG); without it,
# LOGO_TEXT in LOGO_FONT.
LOGO_IMAGE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "osd", "boot-logo.png")
CHARS = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ !%'()*+,-./:;<=>?#\"&@[\\]^_"
SS = 4  # supersampling


FONT_WEIGHT = None  # a variable font's weight (--font PATH@WEIGHT)
FONT_CREDIT = ("Tilt Neon by Andy Clymer (SIL Open Font\n"
               "    License 1.1, TiltNeon-OFL.txt)")


def font(px):
    f = ImageFont.truetype(FONT, px)
    if FONT_WEIGHT:
        try:
            f.set_variation_by_axes([FONT_WEIGHT])
        except Exception:
            pass
    return f


def cap_band(h):
    """Top and height of the cap height in a cell of height h (FONT's H)."""
    f = font(int(h * SS * 0.78))
    _, t, _, b = ImageDraw.Draw(Image.new("L", (1, 1))).textbbox((0, 0), "H", font=f)
    cap = (b - t) / SS
    return (h - cap) / 2, cap


# Letters and digits as the game logo draws them: wide blocks with 45-degree
# chamfers, thin cuts, slashes and glitch drips, traced from bwcon's reference
# sheets as polygons on a grid where the cap line is y = 0 and the baseline
# y = 53 (most are 77 wide; spurs rise above, drips hang below). Each part is
# (fill, points): 255 adds ink, 0 cuts it, in order.
BLOCK_H = 53
COUNTER_TOP = [(12, 14), (58, 14)]  # counters have a chamfered notch top left


def notch(x, y):
    """The same chamfered notch where a bar meets the stem at (x, y)."""
    return (0, [(x - 10, y), (x, y), (x, y + 4)])


BLOCKS = {
    "A": [(255, [(0, 0), (66, 0), (77, 10), (77, 53), (58, 53), (58, 41), (20, 41), (20, 53), (0, 53)]),
          (0, COUNTER_TOP + [(58, 28), (20, 28), (20, 18)])],
    "B": [(255, [(0, 0), (77, 0), (77, 22), (70, 27), (77, 32), (77, 42), (66, 53), (0, 53)]),
          (0, COUNTER_TOP + [(58, 22), (20, 22), (20, 18)]),
          (0, [(20, 32), (58, 32), (58, 41), (20, 41)]),
          (0, [(56, 44), (58, 44), (58, 53), (56, 53)]),
          (255, [(57, 53), (62, 53), (60, 59), (60, 69), (58, 69), (58, 59)])],
    "C": [(255, [(10, 0), (76, 0), (76, 2), (67, 2), (57, 14), (20, 14), (20, 40), (77, 40), (77, 53),
                 (0, 53), (0, 10)]),
          (0, [(3, 42), (5, 42), (13, 53), (3, 53)]),
          (0, [(20, 44), (22, 44), (22, 53), (20, 53)]),
          (255, [(0, 53), (2, 53), (2, 58), (1, 58)])],
    "D": [(255, [(0, 0), (77, 0), (77, 42), (66, 53), (0, 53)]),
          (0, COUNTER_TOP + [(58, 41), (20, 41), (20, 18)])],
    "E": [(255, [(0, 0), (77, 0), (58, 13), (20, 13), (20, 20), (77, 20), (62, 31), (34, 31), (34, 33),
                 (20, 33), (20, 40), (77, 40), (77, 53), (12, 53), (0, 41)]),
          notch(20, 13), notch(20, 33)],
    "F": [(255, [(0, 0), (77, 0), (77, 13), (20, 13), (20, 20), (77, 20), (64, 33), (20, 33), (20, 47),
                 (19, 60), (14, 60), (0, 42)]),
          notch(20, 13),
          (0, [(15, 48), (16.5, 48), (16.5, 60), (15, 60)]),
          (255, [(18, 60), (19.5, 60), (19.5, 76), (18, 76)])],
    "G": [(255, [(0, 0), (77, 0), (58, 13), (20, 13), (20, 40), (62, 40), (46, 20), (77, 20), (77, 53),
                 (12, 53), (0, 41)]),
          notch(20, 13)],
    "H": [(255, [(0, 0), (20, 0), (20, 20), (57, 20), (57, 0), (77, 0), (77, 53), (57, 53), (57, 33), (20, 33),
                 (20, 58), (19, 64), (18, 64), (12, 54), (2, 54), (2, 57), (0, 57)]),
          (0, [(2, 44), (4, 44), (12, 54), (2, 54)]),
          (0, [(57, 16), (65, 20), (57, 20)]), notch(20, 33)],
    "I": [(255, [(0, 0), (20, 0), (20, 62), (18, 64), (16, 62), (0, 44)]),
          (255, [(18, 62), (19.5, 62), (19.5, 94), (18, 94)])],
    "J": [(255, [(48, 0), (77, 0), (77, 45), (68, 53), (30, 53), (12, 48), (0, 41), (0, 40), (58, 40), (58, 12)])],
    "K": [(255, [(0, 0), (20, 0), (20, 58), (18, 60), (16, 58), (0, 42)]),
          (255, [(34, 17), (50, 0), (64, -4), (83, -11), (76, 0), (58, 15), (44, 17)]),
          (255, [(32, 18), (62, 18), (77, 31), (77, 53), (57, 53), (57, 34), (20, 34), (20, 30)])],
    "L": [(255, [(0, 0), (20, 0), (20, 40), (77, 40), (77, 53), (10, 53), (0, 44)]),
          (0, [(20, 47), (22, 47), (22, 53), (20, 53)]),
          (255, [(18, 53), (19.5, 53), (19.5, 80), (18, 80)])],
    "M": [(255, [(0, 0), (26, 0), (51, 25), (76, 0), (102, 0), (102, 54), (94, 54), (82, 42), (82, 22), (57, 51),
                 (53, 51), (20, 18), (20, 42), (2, 59), (0, 59)]),
          (0, [(9, 12), (11, 12), (21, 22), (19, 22)]),
          (0, [(91, 12), (93, 12), (83, 22), (81, 22)]),
          (0, [(50.5, 24), (51.5, 24), (52, 29), (51, 29)]),
          (255, [(101, 54), (102.5, 54), (102.5, 70), (101, 70)])],
    "N": [(255, [(0, 0), (28, 0), (60, 32), (62, 32), (62, 10), (72, 0), (79, -5), (78, 53), (56, 53), (20, 17),
                 (20, 42), (5, 56), (4, 56), (4, 44), (2, 44), (2, 72), (0, 72)]),
          (0, [(11, 14), (13, 14), (21, 23), (19, 23)]),
          (0, [(60, 32), (62, 32), (66, 38), (64, 38)])],
    "O": [(255, [(12, 0), (77, 0), (77, 42), (66, 53), (0, 53), (0, 12)]),
          (0, [(8, 13), (58, 13), (58, 40), (20, 40), (20, 19)])],
    "P": [(255, [(0, 0), (77, 0), (77, 28), (64, 41), (17, 41), (14, 48), (9, 55), (4, 60), (0, 60)]),
          (0, COUNTER_TOP + [(58, 28), (20, 28), (20, 18)]),
          (255, [(1, 60), (4, 60), (3, 75), (3, 89), (2, 89), (1, 75)])],
    "Q": [(255, [(10, 0), (77, 0), (77, 41), (68, 45), (77, 53), (0, 53), (0, 10)]),
          (0, [(20, 14), (58, 14), (58, 34), (36, 34), (44, 41), (20, 41)]),
          (0, [(43, 41), (46, 41), (69, 45), (66, 46)])],
    "R": [(255, [(0, 0), (62, 0), (77, 13), (77, 16), (0, 16)]),
          (255, [(0, 0), (20, 0), (20, 42), (1, 60), (0, 60)]),
          (255, [(58, 16), (77, 16), (77, 28), (58, 28)]),
          (255, [(26, 28), (77, 28), (77, 39), (72, 44), (65, 38), (36, 38)]),
          (255, [(26, 28), (50, 28), (77, 53), (82, 62), (77, 62), (70, 54), (52, 53)]),
          (0, [(6, 16), (20, 16), (20, 19)])],
    "S": [(255, [(12, 0), (70, 0), (64, 5), (54, 5), (48, 13), (20, 13), (20, 20), (77, 20), (77, 43), (66, 53),
                 (18, 53), (1, 40), (58, 40), (58, 33), (0, 33), (0, 12)]),
          notch(20, 13), (0, [(58, 33), (66, 33), (58, 35)]),
          (0, [(29, 46), (31, 46), (31, 53), (29, 53)]),
          (255, [(22, 53), (29, 53), (29, 66), (28, 66)])],
    "T": [(255, [(0, 0), (91, 0), (86, 5), (78, 5), (74, 13), (0, 13)]),
          (255, [(38, 13), (46, 13), (56, 18), (56, 51), (51, 51), (51, 60), (48, 60), (38, 46)]),
          (255, [(53, 51), (56, 51), (55.5, 60), (55.5, 76), (54, 76), (53.5, 60)])],
    "U": [(255, [(0, 0), (20, 0), (20, 40), (58, 40), (58, 0), (77, 0), (77, 41), (65, 53), (12, 53), (0, 41)]),
          (0, [(58, 36), (60, 36), (66, 40), (58, 40)])],
    "V": [(255, [(0, 0), (22, 0), (52, 53), (28, 53)]),
          (255, [(68, 0), (77, 0), (49, 53), (32, 53), (54, 11)]),
          (0, [(40, 33), (42, 33), (36, 47), (34, 47)]),
          (255, [(78, 8), (82, -4), (83, -4), (79, 8)])],
    "W": [(255, [(0, -7), (20, 11), (20, 33), (52, 1), (84, 33), (84, 10), (94, -2), (101, -2), (102, 53),
                 (78, 53), (56, 31), (34, 53), (0, 53)]),
          (0, [(20, 31), (22, 31), (10, 45), (8, 45)]),
          (0, [(54, 25), (55.5, 25), (57, 31), (55, 31)]),
          (255, [(19, 53), (21, 53), (2, 75), (0, 75)])],
    "X": [(255, [(0, 0), (14, 0), (68, 52), (68, 53), (44, 53), (0, 9)]),
          (255, [(44, 0), (62, 0), (62, 8), (16, 53), (0, 53), (0, 44)]),
          (255, [(54, 0), (62, 0), (61, -13), (59.5, -13)]),
          (0, [(29, 39), (31, 39), (31, 42), (29, 42)]),
          (255, [(6, 53), (14, 53), (-2, 74), (-6, 74)])],
    "Y": [(255, [(0, 0), (20, 0), (20, 39), (58, 39), (58, 0), (77, 0), (77, 77), (70, 77), (58, 61),
                 (58, 53), (12, 53), (0, 41)]),
          (0, [(10, 38), (20, 38), (20, 40), (10, 40)]),
          (0, [(56, 44), (58, 44), (58, 53), (56, 53)]),
          (255, [(74, 77), (76, 77), (76, 93), (75, 93)])],
    "Z": [(255, [(0, 0), (77, 0), (77, 16), (74, 16), (36, 39), (75, 39), (75, 51), (78, 51), (78, 53), (14, 53),
                 (1, 39), (2, 38), (42, 16), (0, 16)]),
          (0, [(56, 6), (58, 6), (44, 15), (41, 15)]),
          (0, [(34, 39), (39, 39), (30, 45), (28, 45)])],
    # Digits: 0 is slashed, 1 flagged and 8 pinched on both sides, so they
    # stay apart from O, I and B at OSD size.
    "0": [(255, [(12, 0), (62, 0), (75, 12), (75, 42), (63, 53), (12, 53), (0, 42), (0, 12)]),
          (0, [(20, 15), (44, 15), (20, 31)]), (0, [(56, 23), (56, 39), (32, 39)]),
          (0, [(48, 9), (50, 9), (43, 15), (40, 15)]), (0, [(31, 39), (34, 39), (28, 44), (26, 44)])],
    "1": [(255, [(14, 0), (25, 0), (25, 53), (8, 53), (8, 14), (0, 14), (0, 12)])],
    "2": [(255, [(28, 0), (64, 0), (75, 11), (75, 24), (66, 33), (20, 33), (20, 40), (54, 40), (81, 51), (81, 53),
                 (0, 53), (0, 32), (12, 20), (58, 20), (58, 16), (0, 16), (0, 14), (4, 10), (20, 10), (20, 6)]),
          notch(20, 33)],
    "3": [(255, [(0, 0), (75, 0), (75, 22), (69, 27), (75, 30), (75, 43), (63, 53), (14, 53), (4, 44), (4, 42),
                 (6, 40), (57, 40), (57, 33), (32, 33), (20, 20), (57, 20), (57, 16), (28, 16), (20, 10), (30, 9),
                 (30, 7), (10, 7), (10, 4), (2, 2)])],
    "4": [(255, [(0, 18), (20, 0), (30, -2), (52, -13), (57, -13), (44, 0), (22, 24), (58, 24), (58, 0), (75, 0),
                 (75, 53), (58, 53), (58, 38), (0, 38)]),
          (0, [(22, 24), (25, 24), (21, 28), (19, 28)]), (0, [(58, 37), (66, 37), (58, 40)])],
    "5": [(255, [(4, 0), (78, 0), (78, 6), (66, 6), (60, 16), (22, 16), (22, 20), (78, 20), (78, 42), (72, 53),
                 (20, 53), (14, 42), (0, 42), (0, 40), (60, 40), (60, 34), (4, 34)]),
          (0, [(14, 16), (22, 16), (22, 18)])],
    "6": [(255, [(12, 0), (75, 0), (75, 5), (68, 6), (48, 15), (20, 15), (20, 20), (75, 20), (75, 42), (63, 53),
                 (12, 53), (0, 42), (0, 12)]),
          (0, [(20, 34), (68, 34), (57, 36), (57, 40), (20, 40)])],
    "7": [(255, [(0, 0), (75, 0), (75, 25), (51, 50), (27, 50), (56, 16), (16, 16), (20, 8), (8, 7)]),
          (255, [(40, 50), (44, 50), (42, 56), (40, 56)]),
          (255, [(24, 50), (28, 50), (12, 63), (9, 63)])],
    "8": [(255, [(12, 0), (75, 0), (75, 17), (68, 23), (75, 29), (75, 42), (64, 53), (10, 53), (0, 43), (0, 29),
                 (7, 23), (0, 17), (0, 12)]),
          (0, [(20, 15), (56, 15), (56, 20), (20, 20)]), (0, [(20, 34), (56, 34), (56, 40), (20, 40)])],
    "9": [(255, [(14, 0), (64, 0), (75, 11), (75, 43), (64, 53), (16, 53), (16, 46), (2, 41), (2, 40), (58, 40),
                 (58, 34), (10, 34), (0, 22), (0, 12)]),
          (0, [(20, 16), (56, 16), (56, 20), (20, 20)]), (0, [(58, 33), (68, 33), (58, 36)])],
}
BLOCK_LEAN = 0.2  # px right per px up


BLOCKS = {}  # Vice City: every letter comes from FONT


def block_glyph(ch, px, below):
    """One of BLOCKS at cap height px, cut off `below` px under the baseline:
    the image and its cap line and baseline rows."""
    k = px / BLOCK_H
    top = 14 * k   # room for the spurs above the cap line
    img = Image.new("L", (round(140 * k), round(top + px + below)), 0)
    d = ImageDraw.Draw(img)
    for fill, pts in BLOCKS[ch]:
        d.polygon([((x + 10 + (BLOCK_H - y) * BLOCK_LEAN) * k, top + y * k) for x, y in pts], fill=fill)
    x0, _, x1, _ = img.getbbox()
    return img.crop((x0, 0, x1, img.height)), top, top + px


def block_text(text, px):
    """A line of BLOCKS at cap height px, drips included: an "L" mask and the
    row of its cap line."""
    gap, space = px * 0.2, px * 0.7
    glyphs = [None if ch == " " else block_glyph(ch, px, px * 0.3)[0] for ch in text]
    width = sum(space if g is None else g.width + gap for g in glyphs) - gap
    mask = Image.new("L", (round(width), glyphs[0].height), 0)
    x = 0
    for g in glyphs:
        if g is None:
            x += space
            continue
        mask.paste(g, (round(x), 0), g)
        x += g.width + gap
    return mask, 14 * px / BLOCK_H  # block_glyph's room above the cap line


def draw_block(ch, w, h):
    """A block glyph squeezed into the 2:3 cell, its cap line and baseline on
    the cap band; drips are cut short so they stay inside the cell."""
    top, cap = cap_band(h)
    px = h * SS * 2
    sy = cap / px
    edge = max(1, w // 18)  # outline width
    big, c0, c1 = block_glyph(ch, px, max(0, h - top - cap - edge - 1) / sy)
    sx = min(sy, w * 0.94 / big.width)  # squeeze the wide glyphs, never stretch
    glyph = big.resize((max(1, round(big.width * sx)), max(1, round(big.height * sy))), Image.LANCZOS)
    alpha = Image.new("L", (w, h), 0)
    alpha.paste(glyph, (round((w - glyph.width) / 2), round(top - c0 * sy)))
    cell = Image.new("RGBA", (w, h), (255, 255, 255, 0))
    cell.putalpha(alpha)
    return outlined(cell, TEXT, edge)


def outlined(img, rgb, width):
    """Colours an alpha mask and puts a dark outline round it."""
    a = img.split()[-1]
    halo = a.filter(ImageFilter.MaxFilter(2 * width + 1))
    out = Image.new("RGBA", img.size, OUTLINE + (0,))
    out.putalpha(halo)
    fill = Image.new("RGBA", img.size, rgb + (255,))
    fill.putalpha(a)
    return Image.alpha_composite(out, fill)


def draw_char(ch, w, h):
    """FONT's glyph on the cap band; one wider than the cell is squeezed sideways."""
    f = font(int(h * SS * 0.78))
    probe = ImageDraw.Draw(Image.new("L", (1, 1)))
    _, t, _, b = probe.textbbox((0, 0), "H", font=f)  # cap height decides the baseline
    x0, _, x1, _ = probe.textbbox((0, 0), ch, font=f)
    big = Image.new("L", (max(1, x1 - x0) + 2 * SS, h * SS), 0)
    ImageDraw.Draw(big).text((SS - x0, (h * SS - (b - t)) / 2 - t), ch, font=f, fill=255)
    room = round(w * SS * 0.92)
    if big.width > room:
        big = big.resize((room, big.height), Image.LANCZOS)
    alpha = Image.new("L", (w * SS, h * SS), 0)
    alpha.paste(big, ((w * SS - big.width) // 2, 0))
    cell = Image.new("RGBA", (w, h), (255, 255, 255, 0))
    cell.putalpha(alpha.resize((w, h), Image.LANCZOS))
    return outlined(cell, TEXT, max(1, w // 18))


# A Betaflight .mcm base: its 12 x 18 pixel art scaled up shows every pixel
# step. smooth() rounds those steps off (set when the base is an .mcm).
SMOOTH_BASE = False


def smooth(mask):
    """Blur the pixel art at 4x and cut it at half, then scale back: the
    steps of the 12 x 18 original become rounded, antialiased edges."""
    w, h = mask.size
    big = mask.resize((w * 4, h * 4), Image.NEAREST)
    pixel = w * 4 / 12  # one .mcm pixel at 4x
    big = big.filter(ImageFilter.GaussianBlur(pixel * 0.45)).point(lambda v: 255 if v >= 110 else 0)
    return big.resize((w, h), Image.LANCZOS)


# Betaflight's unit and compass glyphs, drawn in FONT (one or two lines per
# cell, as Betaflight stacks them): the base font's pixel letters look out of
# place next to smooth text.
UNITS = {0x06: ["V"], 0x07: ["mA", "h"], 0x0C: ["M"], 0x0D: ["\u00b0F"], 0x0E: ["\u00b0C"],
         0x0F: ["FT"], 0x7D: ["KM"], 0x7E: ["MI"], 0x99: ["FT", "S"], 0x9A: ["A"],
         0x9D: ["MP", "H"], 0x9E: ["KM", "H"], 0x9F: ["M", "S"],
         0x18: ["N"], 0x19: ["S"], 0x1A: ["E"], 0x1B: ["W"]}


def text_mask(text, box_w, box_h):
    """text in FONT, cropped to its ink and fitted inside box_w x box_h
    (supersampled pixels), keeping its shape unless it is too wide."""
    f = font(box_h * 3)
    d = ImageDraw.Draw(Image.new("L", (1, 1)))
    l, t, r, b = d.textbbox((0, 0), text, font=f)
    img = Image.new("L", (r - l + 4, b - t + 4), 0)
    ImageDraw.Draw(img).text((2 - l, 2 - t), text, font=f, fill=255)
    img = img.crop(img.getbbox() or (0, 0, 1, 1))
    k = min(box_w / img.width, box_h / img.height)
    return img.resize((max(1, round(img.width * k)), max(1, round(img.height * k))), Image.LANCZOS)


def draw_unit(lines, w, h, bold=False, letter=False):
    """A unit's text in the icon colour, as Betaflight lays units out: one
    line sits low in the cell like a small capital, two lines stack over and
    under a rule. letter: a compass letter, as tall as the font's capitals."""
    W, H = w * SS, h * SS
    big = Image.new("L", (W, H), 0)
    if letter:
        top, cap = cap_band(h)
        boxes = [(top * SS, cap * SS)]
    elif len(lines) == 1:
        boxes = [(H * 0.42, H * 0.40)]
    else:
        boxes = [(H * 0.10, H * 0.34), (H * 0.56, H * 0.34)]
        ImageDraw.Draw(big).rectangle([W * 0.15, H * 0.485, W * 0.85, H * 0.485 + SS * 1.2], fill=255)
    for text, (y, bh) in zip(lines, boxes):
        m = text_mask(text, int(W * 0.9), int(bh))
        big.paste(m, ((W - m.width) // 2, int(y + (bh - m.height) / 2 if letter else y + bh - m.height)), m)
    if bold:
        big = big.filter(ImageFilter.MaxFilter(3))
    cell = Image.new("RGBA", (w, h), (255, 255, 255, 0))
    cell.putalpha(big.resize((w, h), Image.LANCZOS))
    return outlined(cell, ICON, max(1, w // 18))


def recolour(cell, bold=False):
    """Base icon: keep its shape (bright pixels), new colour, dark outline.
    Brightness is the brightest channel, so a red glyph (SNEAKY's N) is not dimmed."""
    px = np.asarray(cell, dtype=np.float32)
    lum = px[..., :3].max(axis=2) / 255 * (px[..., 3] / 255)
    mask = Image.fromarray(np.clip(lum * 1.4 * 255, 0, 255).astype(np.uint8))
    if SMOOTH_BASE:
        mask = smooth(mask)
    if bold:
        mask = mask.filter(ImageFilter.MaxFilter(3))
    rgba = Image.new("RGBA", cell.size, (255, 255, 255, 0))
    rgba.putalpha(mask)
    return outlined(rgba, ICON, max(1, cell.size[0] // 18))


# tools/osd_icons_prompt.txt asks for a 4 x 4 sheet in this order (row by row);
# each icon replaces the base font's glyph in that Betaflight slot.
ICON_SLOTS = [0x01, 0x04, 0x05, 0x10,   # RSSI, throttle, over home, blackbox log
              0x11, 0x12, 0x70, 0x7A,   # home, RPM, speed, temperature
              0x7B, 0x7F, 0x97, 0x89,   # link quality, altitude, main battery, latitude
              0x98, 0x9C, 0x9B, 0x79]   # longitude, fly time, on time, previous lap


def icon_mask(cell):
    """One cell as an ink mask (255 = icon). Handles the three styles image
    models draw: light icon on dark, dark icon on light, and a light icon on a
    dark square plate that sits on a light background."""
    px = np.asarray(cell, dtype=np.float32)
    border = np.concatenate([px[0], px[-1], px[:, 0], px[:, -1]])
    light_bg = np.median(border) > 128
    ink = px < 128 if light_bg else px > 128
    if light_bg:
        rows, cols = np.nonzero(ink)
        if len(rows):
            r0, r1, k0, k1 = rows.min(), rows.max() + 1, cols.min(), cols.max() + 1
            box = ink[r0:r1, k0:k1]
            if box.mean() > 0.55 and box.size > 0.3 * ink.size:  # a plate: the icon is its light inside
                inner = np.zeros_like(ink)
                m = max(2, (r1 - r0) // 40)
                inner[r0 + m:r1 - m, k0 + m:k1 - m] = px[r0 + m:r1 - m, k0 + m:k1 - m] > 128
                ink = inner
    return Image.fromarray((ink * 255).astype(np.uint8))


def icon_cells(path, grid=4, colour=False):
    """Cuts a grid x grid icon sheet into trimmed icons, row by row: an "L" mask,
    or with colour=True an "RGBA" image keeping the sheet's own colours."""
    rgb = Image.open(path).convert("RGB")
    # brightness as the brightest channel: luminance makes red and blue ink too dark
    sheet = Image.fromarray(np.asarray(rgb).max(axis=2))
    cw, ch = sheet.width // grid, sheet.height // grid
    icons = []
    for i in range(grid * grid):
        box = ((i % grid) * cw, (i // grid) * ch, (i % grid + 1) * cw, (i // grid + 1) * ch)
        mask = icon_mask(sheet.crop(box))
        trim = mask.getbbox()
        if not trim:
            icons.append(None)
            continue
        icon = mask.crop(trim)
        if colour:
            c = rgb.crop(box).crop(trim).convert("RGBA")
            c.putalpha(icon)
            icon = c
        icons.append(icon)
    return icons


def draw_icon(icon, w, h, cell_w=None):
    """cell_w: the width of one glyph cell when the icon spans several, so the
    outline stays as thin as on one-cell icons."""
    edge = max(1, (cell_w or w) // 18)
    s = min(w * 0.9 / icon.width, h * 0.62 / icon.height)
    small = icon.resize((max(1, round(icon.width * s)), max(1, round(icon.height * s))), Image.LANCZOS)
    at = ((w - small.width) // 2, (h - small.height) // 2)
    alpha = Image.new("L", (w, h), 0)
    alpha.paste(small.split()[-1], at)
    cell = Image.new("RGBA", (w, h), (255, 255, 255, 0))
    cell.putalpha(alpha)
    out = outlined(cell, ICON, edge)
    if icon.mode == "RGBA":  # keep the icon's own colours over the outline
        layer = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        layer.paste(small, at)
        out = Image.alpha_composite(outlined(cell, OUTLINE, edge), layer)
    return out


def arrow_frames(folder):
    """tools/render_arrows.py output: the 16 home arrows, cropped to one shared
    box so every direction keeps the same scale and centre."""
    ims = [Image.open(os.path.join(folder, f"arrow_{i:02d}.png")).convert("RGBA") for i in range(16)]
    boxes = [im.getbbox() for im in ims]
    box = tuple(f(b[k] for b in boxes) for k, f in enumerate((min, min, max, max)))
    return [im.crop(box) for im in ims]


def draw_arrow(arrow, w, h):
    """A rendered arrow in its own colours, with a thin cyan outline: half the
    icons' outline width, so it is drawn supersampled (half a pixel in HD)."""
    edge = max(1, w // 18)
    W, H = w * SS, h * SS
    s = min((W - 2 * edge * SS) / arrow.width, (H - 2 * edge * SS) / arrow.height)
    big = arrow.resize((max(1, round(arrow.width * s)), max(1, round(arrow.height * s))), Image.LANCZOS)
    layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    layer.paste(big, ((W - big.width) // 2, (H - big.height) // 2))
    halo = layer.split()[-1].filter(ImageFilter.MaxFilter(2 * round(edge * SS / 2) + 1))
    out = Image.new("RGBA", (W, H), ICON + (0,))
    out.putalpha(halo)
    return Image.alpha_composite(out, layer).resize((w, h), Image.LANCZOS)


def draw_logo(w, h):
    """24 x 4 cells: LOGO_IMAGE fitted in, or LOGO_TEXT in the script font,
    pink, with a cyan neon glow."""
    W, H = w * 24 * SS, h * 4 * SS
    if os.path.exists(LOGO_IMAGE):
        art = Image.open(LOGO_IMAGE).convert("RGBA")
        scale = min(W / art.width, H / art.height)
        art = art.resize((max(1, round(art.width * scale)), max(1, round(art.height * scale))), Image.LANCZOS)
        img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        img.alpha_composite(art, ((W - art.width) // 2, (H - art.height) // 2))
        return img.resize((w * 24, h * 4), Image.LANCZOS)
    probe = ImageDraw.Draw(Image.new("L", (1, 1)))
    size = H
    while True:  # largest size that fits with room for the glow
        f = ImageFont.truetype(LOGO_FONT, size)
        l, t, r, b = probe.textbbox((0, 0), LOGO_TEXT, font=f)
        if r - l <= W * 0.9 and b - t <= H * 0.8:
            break
        size = int(size * 0.95)
    mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(mask).text(((W - (r - l)) / 2 - l, (H - (b - t)) / 2 - t), LOGO_TEXT, font=f, fill=255)
    glow = mask.filter(ImageFilter.MaxFilter(2 * (SS * 2) + 1)).filter(ImageFilter.GaussianBlur(SS * 3))
    img = Image.new("RGBA", (W, H), ICON + (0,))
    img.putalpha(glow)
    edge = mask.filter(ImageFilter.MaxFilter(2 * SS + 1))
    img.paste(OUTLINE + (255,), (0, 0), edge)
    img.paste(LOGO + (255,), (0, 0), mask)
    return img.resize((w * 24, h * 4), Image.LANCZOS)


def mcm_sheet(path, gw, gh):
    """Betaflight Configurator's MAX7456 font (.mcm, 12 x 18, GPL-3) as a libfpv
    sheet: white glyphs with black edges, scaled to gw x gh without smoothing."""
    lines = open(path).read().split()[1:]  # "MAX7456", then 64 lines of 8 bits per glyph
    shade = {"00": (0, 0, 0, 255), "10": (255, 255, 255, 255)}  # 01 and 11 are transparent
    sheet = Image.new("RGBA", (gw, gh * 256), (0, 0, 0, 0))
    for g in range(256):
        bits = "".join(lines[g * 64:g * 64 + 54])
        cell = Image.new("RGBA", (12, 18), (0, 0, 0, 0))
        cell.putdata([shade.get(bits[i:i + 2], (0, 0, 0, 0)) for i in range(0, 432, 2)])
        sheet.paste(cell.resize((gw, gh), Image.NEAREST), (0, g * gh))
    return sheet


def build(sheet_path, out_path, new_icons=None, arrows=None):
    """new_icons: {glyph slot: (mask, part, parts)}. arrows: 16 rendered home arrows for
    0x60 to 0x6F. sheet_path: a libfpv sheet, or an Image."""
    base = (sheet_path if isinstance(sheet_path, Image.Image) else Image.open(sheet_path)).convert("RGBA")
    gh = base.height // 256
    gw = gh * 2 // 3
    out = Image.new("RGBA", (gw, gh * 256), (0, 0, 0, 0))
    new_icons = new_icons or {}
    for g in range(256):
        cell = base.crop((0, g * gh, gw, (g + 1) * gh))
        ch = chr(g)
        if arrows and 0x60 <= g <= 0x6F:
            glyph = draw_arrow(arrows[g - 0x60], gw, gh)
        elif g in new_icons:
            icon, part, parts = new_icons[g]  # drawn across `parts` cells, this is cell `part`
            glyph = draw_icon(icon, gw * parts, gh, gw).crop((part * gw, 0, (part + 1) * gw, gh))
        elif g in UNITS:
            glyph = draw_unit(UNITS[g], gw, gh, bold=g == 0x18, letter=0x18 <= g <= 0x1B)
        elif ch in CHARS and ch != " ":
            glyph = draw_char(ch, gw, gh)
        else:
            glyph = recolour(cell, bold=g == 0x18)  # the compass N, bolder than S, E and W
        out.paste(glyph, (0, g * gh))
    logo = draw_logo(gw, gh)
    for i in range(96):
        col, row = i % 24, i // 24
        out.paste(logo.crop((col * gw, row * gh, (col + 1) * gw, (row + 1) * gh)), (0, (160 + i) * gh))
    out.save(out_path)
    return out


def preview(sheet, path):
    gh = sheet.height // 256
    gw = sheet.width
    cols = 32
    grid = Image.new("RGBA", (cols * gw, 10 * gh), (70, 74, 84, 255))
    for g in range(160):
        grid.alpha_composite(sheet.crop((0, g * gh, gw, (g + 1) * gh)), ((g % cols) * gw, (g // cols) * gh))
    for i in range(96):  # the logo as Betaflight draws it: 24 x 4 cells
        g = 160 + i
        grid.alpha_composite(sheet.crop((0, g * gh, gw, (g + 1) * gh)), ((4 + i % 24) * gw, (5 + i // 24) * gh))
    # An OSD line at the size it is drawn, to judge readability.
    sample = "BAT 16.4V 87% FLY 3:12 ALT 42M"
    for i, ch in enumerate(sample):
        g = ord(ch)
        grid.alpha_composite(sheet.crop((0, g * gh, gw, (g + 1) * gh)), (i * gw, 9 * gh))
    grid.convert("RGB").save(path)


# WTFOS msp-osd fonts, as the community .bin packages in %APPDATA%\libfpv\fonts
# lay them out: per file 256 glyphs, each one row-major R G B A bytes, SD
# glyphs 36 x 54 and HD 24 x 36 (the libfpv SD and HD cells). Page 2 (glyphs
# 256 to 511) holds INAV / ArduPilot extras; Betaflight packages leave it empty.
# Their template.png puts both pages in a 16 x 32 grid of glyphs.
MSP_OSD = {"SD": "font_bf", "HD": "font_bf_hd"}

README = """{name}: a Betaflight OSD font in a neon Vice City style (fan-made).

DJI goggles with WTFOS msp-osd 0.12 or newer: copy font_btfl.png and
font_btfl_hd.png to the root of the goggles' SD card, then restart the
goggles. SD mode uses font_btfl.png (36 x 54 glyphs), HD mode
font_btfl_hd.png (24 x 36). Older msp-osd versions read font_bf.bin,
font_bf_2.bin, font_bf_hd.bin and font_bf_hd_2.bin instead.
Walksnail: the same two PNG files, renamed as your goggles expect.

Other files:
  {name}_SD.png, _HD.png, _O3.png
      one-column glyph sheets (libfpv; the DJI O3 style)
  msp-osd_SD.png, msp-osd_HD.png
      the .bin glyphs as a 16 x 32 sheet in the msp-osd template layout, for editing
  preview.png
      glyphs, logo and a sample OSD line

Credits and sources:
  Letters, digits and punctuation: {font_credit}.
  Logo lettering (glyphs 160 to 255): Yellowtail by Astigmatic (Apache
    License 2.0, Yellowtail-LICENSE.txt).
  Icons and symbols: {base}, recoloured; {icons}.
Made with tools/make_osd_font.py from the vice-city-fpv project.
{licence}"""

# A package built on a SNEAKY FPV font: his terms (2026-11-14, by email to bwcon).
SNEAKY_LICENCE = """
Licence:
  The symbols come from SNEAKY FPV's fonts and are used with his permission.
  You may use and share this package free of charge, with credit to SNEAKY
  FPV. Do not sell it, or anything that includes it or is made from it.
  It is not covered by the GPL of this project's code.
"""


def msp_osd_sheet(sheet):
    """Glyphs 0 to 511 as a 16 x 32 grid (msp-osd template layout); page 2 stays empty."""
    gw, gh = sheet.width, sheet.height // 256
    grid = Image.new("RGBA", (16 * gw, 32 * gh), (0, 0, 0, 0))
    for g in range(256):
        grid.paste(sheet.crop((0, g * gh, gw, (g + 1) * gh)), ((g % 16) * gw, (g // 16) * gh))
    return grid


MSP_PNG = {"SD": "font_btfl.png", "HD": "font_btfl_hd.png"}


def write_package(sheets, pkg_dir, name, icons_path, base, extra=""):
    os.makedirs(pkg_dir, exist_ok=True)
    for kind, sheet in sheets.items():
        sheet.save(os.path.join(pkg_dir, f"{name}_{kind}.png"))
        if kind in MSP_PNG:  # msp-osd 0.12+: one page, glyphs in one column
            sheet.save(os.path.join(pkg_dir, MSP_PNG[kind]))
    for kind, stem in MSP_OSD.items():
        sheet = sheets[kind].convert("RGBA")
        raw = np.asarray(sheet).tobytes()  # the column of glyphs is already glyph after glyph
        with open(os.path.join(pkg_dir, stem + ".bin"), "wb") as f:
            f.write(raw)
        with open(os.path.join(pkg_dir, stem + "_2.bin"), "wb") as f:
            f.write(bytes(len(raw)))
        # Round trip: the file read back glyph by glyph must give the sheet again.
        gw, gh = sheet.width, sheet.height // 256
        back = np.fromfile(os.path.join(pkg_dir, stem + ".bin"), np.uint8).reshape(256, gh, gw, 4)
        assert (back.reshape(256 * gh, gw, 4) == np.asarray(sheet)).all(), stem
        assert len(raw) == 256 * gw * gh * 4
        msp_osd_sheet(sheet).save(os.path.join(pkg_dir, f"msp-osd_{kind}.png"))
    preview(sheets["SD"], os.path.join(pkg_dir, "preview.png"))
    icons = (f"16 icons from the AI-generated sheet {os.path.basename(icons_path)} (bwcon)" if icons_path
             else "no icons replaced") + extra
    with open(os.path.join(pkg_dir, "README.txt"), "w", encoding="utf-8") as f:
        f.write(README.format(name=name, font_credit=FONT_CREDIT, icons=icons, base=base,
                              licence=SNEAKY_LICENCE if "SNEAKY" in base.upper() else ""))
    print("PACKAGE", pkg_dir)


if __name__ == "__main__":
    # make_osd_font.py <base folder> <out folder> [preview.png] [icons.png [cell=slot,...|-]] [--colour]
    # Without a map (or "-") the sheet follows tools/osd_icons_prompt.txt (ICON_SLOTS).
    # With one, cells (1 to 16, row by row) go to glyph slots, e.g. 6=0x01,2=0x10.
    # --colour keeps the icons' own colours instead of the HUD cyan.
    # --arrows <dir> puts tools/render_arrows.py's 16 home arrows in 0x60 to 0x6F.
    # --more <sheet> <cell=slot,...> adds icons from another sheet (repeatable).
    # In a map, cell@90=slot turns the icon 90 degrees counterclockwise first, cell!=slot
    # draws it in HUD cyan even with --colour, and cell=slot+slot spreads it over two cells.
    # --package <dir> also writes a shareable package (msp-osd .bin, sheets, README) to <dir>/<name>.
    # --font PATH[@WEIGHT] "CREDIT": the letters' font (and a variable font's
    # weight), and its line in the package's README
    if "--font" in sys.argv:
        i = sys.argv.index("--font")
        path, _, weight = sys.argv[i + 1].partition("@")
        FONT, FONT_WEIGHT, FONT_CREDIT = path, (int(weight) if weight else None), sys.argv[i + 2]
        del sys.argv[i:i + 3]
    colour = "--colour" in sys.argv
    sys.argv = [a for a in sys.argv if a != "--colour"]
    pkg_root = arrows = None
    more = []  # --more <sheet> <cell=slot,...>: icons from another sheet, over the first one's
    while "--more" in sys.argv:
        i = sys.argv.index("--more")
        more.append(sys.argv[i + 1:i + 3])
        del sys.argv[i:i + 3]
    if "--arrows" in sys.argv:
        i = sys.argv.index("--arrows")
        arrows = arrow_frames(sys.argv[i + 1])
        del sys.argv[i:i + 2]
    if "--package" in sys.argv:
        i = sys.argv.index("--package")
        pkg_root = sys.argv[i + 1]
        del sys.argv[i:i + 2]
    base_dir, out_dir = sys.argv[1], sys.argv[2]
    def icon_map(sheet, mapping):
        cells = icon_cells(sheet, colour=colour)
        if mapping and mapping != "-":
            # cell=slot; cell@90=slot turns it counterclockwise first; cell!=slot draws
            # it in HUD cyan even with --colour; slot+slot spreads it over two cells
            out = {}
            for cell, slots in (p.split("=") for p in mapping.split(",")):
                cell, _, turn = cell.partition("@")
                cyan = "!" in cell + turn
                cell, turn = cell.strip("!"), turn.strip("!")
                icon = cells[int(cell) - 1]
                if icon and turn:
                    icon = icon.rotate(int(turn), expand=True)
                if icon and cyan and icon.mode == "RGBA":
                    icon = icon.split()[-1]
                slots = slots.split("+")
                for part, slot in enumerate(slots):
                    out[int(slot, 0)] = (icon, part, len(slots)) if icon else None
            return out
        return {slot: (icon, 0, 1) if icon else None for slot, icon in zip(ICON_SLOTS, cells)}

    icons = {}
    if len(sys.argv) > 4:
        icons = icon_map(sys.argv[4], sys.argv[5] if len(sys.argv) > 5 else None)
    for sheet, mapping in more:
        icons.update(icon_map(sheet, mapping))
    icons = {s: m for s, m in icons.items() if m is not None}
    if icons:
        print("ICONS", len(icons), "slots replaced")
    os.makedirs(out_dir, exist_ok=True)
    name = os.path.basename(os.path.normpath(out_dir))
    sheets = {}
    for kind, (gw, gh) in {"SD": (36, 54), "HD": (24, 36), "O3": (26, 39)}.items():
        # A Betaflight .mcm base (GPL, from Betaflight Configurator) is shared freely;
        # a community font folder's own licence decides whether the result can be.
        SMOOTH_BASE = base_dir.endswith(".mcm")
        src = [mcm_sheet(base_dir, gw, gh)] if base_dir.endswith(".mcm") else             glob.glob(os.path.join(base_dir, f"*_{kind}.png"))
        if src:
            sheets[kind] = build(src[0], os.path.join(out_dir, f"{name}_{kind}.png"), icons, arrows)
            print("FONT", kind, sheets[kind].size)
    if len(sys.argv) > 3:
        preview(sheets["SD"], sys.argv[3])
    if pkg_root:
        base = ("Betaflight Configurator's default font (default.mcm, GPL-3.0)" if base_dir.endswith(".mcm")
                else f"the base font {os.path.basename(os.path.normpath(base_dir))}")
        write_package(sheets, os.path.join(pkg_root, name), name, sys.argv[4] if len(sys.argv) > 4 else None, base,
                      "".join(f"; icons from the AI-generated sheet {os.path.basename(m[0])} (bwcon)" for m in more)
                      + ("; home arrows rendered from a 3D arrow model by bwcon" if arrows else ""))
