"""Makes docs/media/banner.jpg (1600x686) and cover.jpg (1280x720) from the promo picture.

python tools/make_promo.py <picture>      needs Pillow, NumPy and OpenCV

The cover keeps all text in its middle 1280x568, because some sites cut the top and the bottom. The strip at the
bottom right is replaced with road, because it ends at the edge of the picture.
"""
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

OUT = Path(__file__).resolve().parent.parent / "docs" / "media"
src = Image.open(sys.argv[1]).convert("RGB")
q = src.width / 2576  # the places below are for a picture 2576 wide
OUT.mkdir(parents=True, exist_ok=True)
src.resize((1600, round(1600 * src.height / src.width)), Image.LANCZOS).save(OUT / "banner.jpg", quality=88, optimize=True, progressive=True)


def streaks(rows, n):  # the rows' mean, stretched to n rows
    line = rows.astype(np.float32).mean(0, keepdims=True)
    return np.repeat(cv2.GaussianBlur(line, (0, 0), 7), n, 0)


b = np.array(src).astype(np.float32)
x0, y0, r = int(1796 * q), int(1034 * q), int(26 * q)
mask = np.ones((b.shape[0] - y0, b.shape[1] - x0, 1), np.float32)
mask[:, :r, 0] *= np.linspace(0, 1, r)
mask[:8, :, 0] *= np.linspace(0, 1, 8)[:, None]
b[y0:, x0:] = b[y0:, x0:] * (1 - mask) + streaks(b[y0 - 8 : y0, x0:], len(mask)) * mask

W, H = 2560, 1440  # twice the size, for the last resize
pic = cv2.resize(b, (W, round(b.shape[0] * W / b.shape[1])), interpolation=cv2.INTER_AREA)
h = len(pic)
top, f = (H - h) // 2, 40
down = H - h - top
out = np.zeros((H, W, 3), np.float32)
out[top : top + h] = pic
sky, road = streaks(pic[:48], top + f), streaks(pic[-16:], down + 16)
w = np.linspace(1, 0, f)[:, None, None]
out[:top] = sky[:top]
out[top : top + f] = out[top : top + f] * (1 - w) + sky[top:] * w
w = np.linspace(0, 1, 16)[:, None, None]
out[top + h - 16 : top + h] = out[top + h - 16 : top + h] * (1 - w) + road[:16] * w
out[top + h :] = road[16:]
shade = np.ones(H, np.float32)
shade[:top], shade[H - down :] = np.linspace(0.6, 1, top), np.linspace(1, 0.5, down)
img = Image.fromarray(np.clip(out * shade[:, None, None], 0, 255).astype(np.uint8))
img.resize((1280, 720), Image.LANCZOS).save(OUT / "cover.jpg", quality=90, optimize=True, progressive=True)
