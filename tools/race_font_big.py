"""The countdown's shapes for make_race_font.py: 3, 2, 1 and go!, drawn here in
the blocky style of the game's own countdown. Upright; the mod slants them."""
from PIL import Image, ImageDraw, ImageFilter

S = 4  # drawn this much larger


def shape(w, h, *parts):
    """`parts`: (filled, polygon) in order; the corners get round afterwards."""
    im = Image.new("L", ((w + 16) * S, (h + 16) * S))
    d = ImageDraw.Draw(im)
    for filled, pts in parts:
        if len(pts) == 2:
            (a, b), (c, e) = pts
            pts = [(a, b), (c, b), (c, e), (a, e)]
        d.polygon([((x + 8) * S, (y + 8) * S) for x, y in pts], fill=255 if filled else 0)
    im = im.filter(ImageFilter.GaussianBlur(2.5 * S)).point(lambda v: 255 if v > 127 else 0)
    return im.resize((w + 16, h + 16), Image.LANCZOS)


def block(x0, y0, x1, y1, c=12):
    """A box with its corners cut off."""
    return [(x0 + c, y0), (x1 - c, y0), (x1, y0 + c), (x1, y1 - c), (x1 - c, y1), (x0 + c, y1), (x0, y1 - c), (x0, y0 + c)]


THREE = shape(106, 150, (1, block(0, 0, 106, 150)), (0, [(-9, 52), (36, 98)]), (0, [(36, 38), (64, 56)]), (0, [(30, 50), (40, 60)]),
              (0, [(36, 94), (64, 112)]), (0, [(30, 90), (40, 100)]), (0, [(107, 66), (96, 75), (107, 84)]))
TWO = shape(106, 150, (1, block(0, 0, 106, 92)), (1, [(0, 70), (106, 150)]), (0, [(-9, 52), (42, 60)]), (0, [(40, 38), (64, 60)]),
            (0, [(-9, 59), (14, 59), (-9, 82)]), (0, [(44, 92), (64, 112)]), (0, [(60, 92), (115, 108)]))
ONE = shape(96, 150, (1, [(0, 112), (96, 150)]), (1, [(30, 0), (72, 0), (72, 120), (30, 120)]), (1, [(30, 0), (4, 28), (4, 54), (32, 54)]))
GO = shape(264, 178,
           (1, block(0, 0, 100, 120)), (1, [(58, 40), (100, 40), (100, 164), (86, 178), (0, 178), (0, 134), (58, 134)]),
           (0, [(42, 32), (58, 88)]), (0, [(-9, 120), (58, 134)]),
           (1, block(108, 0, 208, 132)), (0, [(150, 32), (166, 98)]),
           (1, [(218, 0), (262, 0), (260, 84), (220, 84)]), (1, [(219, 94), (261, 132)]))
SHAPES = {"3": THREE, "2": TWO, "1": ONE, "G": GO}
