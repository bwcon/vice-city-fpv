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
from scipy import ndimage
from PIL import Image, ImageDraw, ImageFilter


def cutout(src, crop=False):
    img = Image.open(src).convert("RGB")
    rgb = np.asarray(img).astype(np.float32) / 255.0
    bright = rgb.max(axis=2)
    # The background: dark pixels reached from the edges, plus enclosed areas
    # that are near-black and not tiny (a letter's counter, the gap between
    # two letters). What is left is the art itself, kept solid with its own
    # colours, dark parts included (a bee's black stripes are not that dark).
    labels, _ = ndimage.label(bright < 0.30)
    edge = np.unique(np.concatenate([labels[0], labels[-1], labels[:, 0], labels[:, -1]]))
    background = np.isin(labels, edge[edge > 0])
    holes, count = ndimage.label((bright < 0.08) & ~background)
    if count:
        sizes = ndimage.sum(np.ones_like(bright), holes, range(1, count + 1))
        big = np.nonzero(sizes > bright.size * 0.0005)[0] + 1
        hole = np.isin(holes, big)
        # its dark rim too, so no dark ring is left around it
        background |= ndimage.binary_dilation(hole, iterations=4) & (bright < 0.30)
    solid = np.asarray(Image.fromarray((~background * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.5))) / 255.0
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
