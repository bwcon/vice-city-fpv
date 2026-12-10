"""Turns art on a black background into a transparent PNG, glow included.

Usage: python -I tools/cutout.py <in> <out.png> [--crop]

The background is the near-black area reached from the image's edges. The
art inside it keeps its own colours and stays solid, dark parts included.
In the background, a glow keeps its light: its alpha is its brightness and
black is divided out, so it fades smoothly with no dark halo. JPEG noise in
the black (under 6% brightness) becomes fully transparent. --crop trims to
the art.
"""
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter


def cutout(src, crop=False):
    img = Image.open(src).convert("RGB")
    rgb = np.asarray(img).astype(np.float32) / 255.0
    bright = rgb.max(axis=2)
    # The background: near-black pixels reached from the edges. What it does
    # not reach is the art itself, kept solid with its own colours (dark parts
    # included: a bee's black stripes are not background).
    dark = Image.fromarray(((bright < 0.30) * 255).astype(np.uint8), "L").copy()  # writable
    for x, y in ((0, 0), (dark.width - 1, 0), (0, dark.height - 1), (dark.width - 1, dark.height - 1)):
        if dark.getpixel((x, y)) == 255:
            ImageDraw.floodfill(dark, (x, y), 128)
    solid = np.asarray(dark) != 128
    solid = np.asarray(Image.fromarray((solid * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.5))) / 255.0
    # In the background, a glow keeps its light: alpha from its brightness,
    # black divided out, as a screen blend would show it. JPEG noise in the
    # black (under 6%) goes.
    glow = np.clip((bright - 0.06) / 0.94, 0.0, 1.0)
    glow_rgb = np.clip(rgb / np.maximum(bright[..., None], 1e-3), 0, 1)
    a = np.maximum(solid, glow)
    w = np.where(a > 1e-3, solid / np.maximum(a, 1e-3), 0)[..., None]  # how much of the pixel is art
    colour = rgb * w + glow_rgb * (1 - w)
    out = Image.fromarray((np.dstack([colour, a]) * 255 + 0.5).astype(np.uint8), "RGBA")
    if crop:
        box = out.getchannel("A").point(lambda v: 255 if v > 8 else 0).getbbox()
        if box:
            out = out.crop(box)
    return out


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if a != "--crop"]
    if len(args) != 2:
        sys.exit(__doc__)
    cutout(args[0], "--crop" in sys.argv).save(args[1], optimize=True)
