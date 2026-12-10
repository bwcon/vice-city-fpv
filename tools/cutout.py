"""Turns art on a black background into a transparent PNG, glow included.

Usage: python -I tools/cutout.py <in> <out.png> [--crop] [--green]

--green: the art is on a green screen instead of black (see key_green).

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


def key_green(src, crop=False):
    """Art on a green screen: alpha from how much greener a pixel is than
    its red and blue, measured against the screen's own green (sampled from
    the corners). The screen's share is then taken out of each edge pixel's
    colour (unmixed), and any green spill left is clamped, so soft edges and
    glows keep their own colour with no green fringe. Cyan and mint art
    stays: its blue keeps it from reading as screen."""
    rgb = np.asarray(Image.open(src).convert("RGB")).astype(np.float32) / 255.0
    h, w, _ = rgb.shape
    k = max(4, min(h, w) // 50)
    corners = np.concatenate([rgb[:k, :k].reshape(-1, 3), rgb[:k, -k:].reshape(-1, 3),
                              rgb[-k:, :k].reshape(-1, 3), rgb[-k:, -k:].reshape(-1, 3)])
    screen = np.median(corners, axis=0)
    screen_excess = screen[1] - max(screen[0], screen[2])
    excess = rgb[..., 1] - np.maximum(rgb[..., 0], rgb[..., 2])
    t = np.clip(excess / max(screen_excess, 1e-3), 0.0, 1.0)  # 1 = all screen
    lo, hi = 0.12, 0.85  # JPEG noise below lo stays art; above hi is all screen
    a = 1.0 - np.clip((t - lo) / (hi - lo), 0.0, 1.0)
    colour = (rgb - (1.0 - a[..., None]) * screen) / np.maximum(a[..., None], 1e-3)
    colour = np.clip(colour, 0.0, 1.0)
    colour[..., 1] = np.minimum(colour[..., 1], np.maximum(colour[..., 0], colour[..., 2]) + 0.04 * a)
    out = Image.fromarray((np.dstack([colour, a]) * 255 + 0.5).astype(np.uint8), "RGBA")
    if crop:
        box = out.getchannel("A").point(lambda v: 255 if v > 8 else 0).getbbox()
        if box:
            out = out.crop(box)
    return out


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if a not in ("--crop", "--green")]
    if len(args) != 2:
        sys.exit(__doc__)
    fn = key_green if "--green" in sys.argv else cutout
    fn(args[0], "--crop" in sys.argv).save(args[1], optimize=True)
