"""Puts assets/bezel/sticker.png on the goggles frame.

Usage: python tools/place_sticker.py <frame in> <frame out> [--over]
  --over    sticks it over the old sticker, a little lower and to the right, so the old one peeks out (the release's frame)

Works on the green-screen photo and on the keyed PNG: the place is stored as
fractions of the picture. Run it one time on a frame. Only the colors near the
sticker change. With --over the sticker hangs a little into the picture; BezelRect is a setting and stays the same.
"""
import os
import sys

import cv2
import numpy as np
from PIL import Image

STICKER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "bezel", "sticker.png")
BASE = (2720, 1530)  # the photo's size; the numbers below are its pixels
CENTER, WIDTH, ANGLE = (824, 95), 166, -5.0
OLD = [(744, 66), (795, 58), (876, 48), (892, 58), (904, 132), (848, 138), (816, 144), (800, 138)]  # the sticker that was there


OVER = (34, 41)  # how far --over moves it


def main(src, dst, over=False):
    im = Image.open(src)
    px = np.asarray(im.convert("RGBA")).copy()
    h, w = px.shape[:2]
    k = np.array([w / BASE[0], h / BASE[1]])

    # 1. Paint the old sticker over with the frame around it.
    mask = np.zeros((h, w), np.uint8)
    cv2.fillPoly(mask, [np.int32(np.array(OLD) * k)], 255)
    mask[px[..., 3] < 255] = 0
    # The photo's green screen must not bleed in, so it is dark during the fill.
    # It is never copied to the result (see `touched`).
    screen = px[..., 1].astype(int) - px[..., [0, 2]].max(-1) >= 60
    frame = px[..., :3].copy()
    frame[cv2.dilate(screen.astype(np.uint8), np.ones((7, 7), np.uint8)) > 0] = (22, 30, 28)
    if over:
        mask[:] = 0
    rgb = (px[..., :3] if over else cv2.inpaint(frame, mask, 5, cv2.INPAINT_TELEA)).astype(np.float32)

    # 2. Scale, turn and place the new one (4x oversampled, then averaged).
    art = np.asarray(Image.open(STICKER).convert("RGBA")).astype(np.float32) / 255.0
    art[..., :3] *= art[..., 3:]
    n, (ah, aw) = 4, art.shape[:2]
    a, s = np.deg2rad(ANGLE), WIDTH / aw
    m = np.array([[np.cos(a) * s, -np.sin(a) * s], [np.sin(a) * s, np.cos(a) * s]])
    m = np.hstack([m, (np.array(CENTER) + (OVER if over else (0, 0)) - m @ [aw / 2, ah / 2])[:, None]]) * k[:, None] * n
    art = cv2.GaussianBlur(art, (0, 0), 0.5 / (s * n))
    big = cv2.warpAffine(art, m, (w * n, int(h * 0.12) * n), flags=cv2.INTER_LINEAR)
    lay = np.zeros((h, w, 4), np.float32)
    lay[: big.shape[0] // n] = cv2.resize(big, (w, big.shape[0] // n), interpolation=cv2.INTER_AREA)

    # 3. A soft shadow, the dim light inside the goggles, and print grain.
    shadow = cv2.GaussianBlur(np.roll(lay[..., 3], 2, axis=0), (0, 0), 2.5) * 0.45
    rgb *= 1.0 - shadow[..., None]
    grain = np.random.default_rng(1).normal(1.0, 0.03, (h, w, 1)).astype(np.float32)
    rgb = rgb * (1.0 - lay[..., 3:]) + lay[..., :3] * 255.0 * 0.80 * grain

    out = px.copy()
    touched = ((lay[..., 3] > 0) | (shadow > 0.004) | (mask > 0)) & (px[..., 3] == 255)
    touched &= ~screen
    out[touched, :3] = np.clip(rgb[touched] + 0.5, 0, 255)
    if over:  # past the frame's edge: the sticker alone, over the picture
        past = (lay[..., 3] > 0) & (px[..., 3] < 255)
        a = lay[..., 3:] + px[..., 3:] / 255.0 * (1 - lay[..., 3:])
        mix = (lay[..., :3] * 255.0 * 0.80 * grain + px[..., :3] * (px[..., 3:] / 255.0) * (1 - lay[..., 3:])) / np.maximum(a, 1e-3)
        out[past, :3], out[past, 3] = np.clip(mix[past] + 0.5, 0, 255), np.round(a[past, 0] * 255)
    else:
        assert (out[..., 3] == px[..., 3]).all()
    if dst.lower().endswith(".png"):
        Image.fromarray(out).save(dst, optimize=True)
    else:
        Image.fromarray(out[..., :3]).save(dst, quality=95, subsampling=0)


if __name__ == "__main__":
    args = [v for v in sys.argv[1:] if v != "--over"]
    if len(args) != 2:
        sys.exit(__doc__)
    main(*args, over="--over" in sys.argv)
