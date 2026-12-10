"""Turns art on a black background into a transparent PNG, glow included.

Usage: python -I tools/cutout.py <in> <out.png> [--crop]

Each pixel's alpha is its brightest channel, and its colour is divided by
that alpha (black removed, as a screen blend would show it), so neon glows
fade out smoothly instead of leaving a dark halo. JPEG noise in the black
(under 6% brightness) becomes fully transparent. --crop trims to the art.
"""
import sys

import numpy as np
from PIL import Image


def cutout(src, crop=False):
    rgb = np.asarray(Image.open(src).convert("RGB")).astype(np.float32) / 255.0
    a = rgb.max(axis=2)
    a = np.clip((a - 0.06) / 0.94, 0.0, 1.0)  # the black's JPEG noise goes
    colour = np.where(a[..., None] > 1e-3, np.clip(rgb / np.maximum(rgb.max(axis=2, keepdims=True), 1e-3), 0, 1), 0)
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
