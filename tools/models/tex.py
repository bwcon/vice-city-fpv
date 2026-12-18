"""BC1 textures the way the game stores them in a resource: Gfx10 4 KiB tiles (tile mode 5), all levels, tail first.

The layout is the one in vicerpf's docs/FORMAT.md ("Texture dictionaries"). `python tex.py` runs the self-check.
"""
import numpy as np

BC1_SRGB = 72
# Inside a 4 KiB tile of 8-byte blocks, the block number's bits (lowest first) go to x or y.
PATTERN = "xyyxxyxyx"
TILE_W, TILE_H, BLOCK = 32, 16, 8
TILE_BLOCKS = TILE_W * TILE_H


def _tile_order():
    x = np.zeros(TILE_BLOCKS, int)
    y = np.zeros(TILE_BLOCKS, int)
    bx = by = 0
    n = np.arange(TILE_BLOCKS)
    for bit, axis in enumerate(PATTERN):
        v = (n >> bit) & 1
        if axis == "x":
            x |= v << bx
            bx += 1
        else:
            y |= v << by
            by += 1
    return x, y


TX, TY = _tile_order()


def _tail_place(slot):
    """Where in the tail tile (x, y, in blocks) the level in this slot starts."""
    n = ((slot << 8) if slot < 7 else (16 << 7)) >> 8
    x = y = 0
    for k in range(8):
        y |= ((n >> 2 * k) & 1) << k
        x |= ((n >> (2 * k + 1)) & 1) << k
    return x * 8, y * 4  # a micro block of 8-byte blocks is 8 x 4


def levels_of(w, h, levels):
    return [(max(1, (w >> k) + 3 >> 2) if w >> k else 1, max(1, (h >> k) + 3 >> 2) if h >> k else 1) for k in range(levels)]


def _tail_start(sizes):
    n = len(sizes)
    if n == 1:
        return 1
    for k, (w, h) in enumerate(sizes):
        if w <= TILE_W // 2 and h <= TILE_H and n - k <= 8:
            return k
    return n


def layout(w, h, levels):
    """(number of bytes, [for each level the block numbers of its blocks, as an array h x w])."""
    sizes = levels_of(w, h, levels)
    tail = _tail_start(sizes)
    inv = np.zeros((TILE_H, TILE_W), int)
    inv[TY, TX] = np.arange(TILE_BLOCKS)
    out = [None] * levels
    at = 0
    if tail < levels:
        for k in range(tail, levels):
            x, y = _tail_place(7 - (k - tail))
            bw, bh = sizes[k]
            out[k] = inv[y:y + bh, x:x + bw]
        at = TILE_BLOCKS
    for k in range(tail - 1, -1, -1):
        bw, bh = sizes[k]
        tw, th = -(-bw // TILE_W), -(-bh // TILE_H)
        yy, xx = np.mgrid[0:bh, 0:bw]
        tile = (yy // TILE_H) * tw + xx // TILE_W
        out[k] = at + tile * TILE_BLOCKS + inv[yy % TILE_H, xx % TILE_W]
        at += tw * th * TILE_BLOCKS
    return at * BLOCK, out


def bc1(img):
    """An RGB uint8 image (sides a multiple of 4, or under 4) as BC1 blocks, an array h/4 x w/4 of u64."""
    h, w, _ = img.shape
    img = np.pad(img, ((0, -h % 4), (0, -w % 4), (0, 0)), "edge")
    h, w, _ = img.shape
    b = img.reshape(h // 4, 4, w // 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 3).astype(np.float32)
    mean = b.mean(1, keepdims=True)
    d = b - mean
    cov = np.einsum("nij,nik->njk", d, d)
    axis = np.linalg.eigh(cov)[1][:, :, 2]
    t = np.einsum("nij,nj->ni", d, axis)
    lo = mean[:, 0] + axis * t.min(1, keepdims=True)
    hi = mean[:, 0] + axis * t.max(1, keepdims=True)

    def to565(c):
        c = np.clip(c, 0, 255)
        r, g, bl = np.rint(c[:, 0] * 31 / 255).astype(int), np.rint(c[:, 1] * 63 / 255).astype(int), np.rint(c[:, 2] * 31 / 255).astype(int)
        return r << 11 | g << 5 | bl

    def from565(v):
        r, g, bl = v >> 11, v >> 5 & 63, v & 31
        return np.stack([r << 3 | r >> 2, g << 2 | g >> 4, bl << 3 | bl >> 2], 1).astype(np.float32)

    best = None
    for _ in range(3):  # ends, then two least-squares refinements
        a, c = to565(hi), to565(lo)
        a, c = np.maximum(a, c), np.minimum(a, c)
        pa, pc = from565(a), from565(c)
        pal = np.stack([pa, pc, (2 * pa + pc) / 3, (pa + 2 * pc) / 3], 1)
        e = ((b[:, :, None] - pal[:, None]) ** 2).sum(3)
        ix = e.argmin(2)
        err = e.min(2).sum(1)
        ix[a == c] = 0
        if best is None:
            best = [a, c, ix, err]
        else:
            m = err < best[3]
            for k, v in enumerate((a, c, ix, err)):
                best[k] = np.where(m.reshape(-1, *[1] * (v.ndim - 1)), v, best[k])
        u = np.array([1, 0, 2 / 3, 1 / 3], np.float32)[ix]
        aa, bb, ab = (u * u).sum(1), ((1 - u) ** 2).sum(1), (u * (1 - u)).sum(1)
        det = aa * bb - ab * ab
        ok = det > 1e-3
        p, q = np.einsum("ni,nij->nj", u, b), np.einsum("ni,nij->nj", 1 - u, b)
        det = np.where(ok, det, 1)[:, None]
        hi = np.where(ok[:, None], (p * bb[:, None] - q * ab[:, None]) / det, pa)
        lo = np.where(ok[:, None], (q * aa[:, None] - p * ab[:, None]) / det, pc)
    a, c, ix, _ = best
    bits = (ix.astype(np.uint64) << (2 * np.arange(16, dtype=np.uint64))).sum(1)
    return (a.astype(np.uint64) | c.astype(np.uint64) << np.uint64(16) | bits << np.uint64(32)).reshape(h // 4, w // 4)


def encode(img, levels=None):
    """All levels of a square power-of-two sRGB image, as the resource stores them: (bytes, levels)."""
    h, w, _ = img.shape
    levels = levels or w.bit_length()
    size, where = layout(w, h, levels)
    out = np.zeros(size // BLOCK, np.uint64)
    lin = (img / 255.0) ** 2.2
    for k in range(levels):
        rgb = np.rint(np.clip(lin, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)
        out[where[k]] = bc1(rgb)
        if lin.shape[0] > 1:
            lin = lin.reshape(lin.shape[0] // 2, 2, lin.shape[1] // 2, 2, 3).mean((1, 3))
    return out.tobytes(), levels


def decode_bc1(blocks):
    h, w = blocks.shape
    v = blocks.reshape(-1)
    a, c = (v & np.uint64(0xFFFF)).astype(int), (v >> np.uint64(16) & np.uint64(0xFFFF)).astype(int)

    def rgb(x):
        r, g, b = x >> 11, x >> 5 & 63, x & 31
        return np.stack([r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2], 1).astype(float)
    pa, pc = rgb(a), rgb(c)
    four = (a > c)[:, None]
    pal = np.stack([pa, pc, np.where(four, (2 * pa + pc) / 3, (pa + pc) / 2), np.where(four, (pa + 2 * pc) / 3, 0)], 1)
    ix = (v[:, None] >> (np.uint64(32) + 2 * np.arange(16, dtype=np.uint64)) & np.uint64(3)).astype(int)
    px = np.take_along_axis(pal, ix[:, :, None], 1)
    return np.rint(px).astype(np.uint8).reshape(h, w, 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(h * 4, w * 4, 3)


def decode(data, w, h, levels, level=0):
    _, where = layout(w, h, levels)
    return decode_bc1(np.frombuffer(data, np.uint64)[where[level]])[:max(1, h >> level), :max(1, w >> level)]


if __name__ == "__main__":
    y, x = np.mgrid[0:256, 0:256]
    img = np.stack([x, y, 255 - x], 2).astype(np.uint8)
    data, n = encode(img)
    for k in range(n):
        size, where = layout(256, 256, n)
        assert len(np.unique(np.concatenate([a.ravel() for a in where]))) == sum(a.size for a in where), "levels overlap"
    assert np.abs(decode(data, 256, 256, n).astype(int) - img).mean() < 3
    assert np.abs(decode(data, 256, 256, n, 2).astype(int) - img[2::4, 2::4]).mean() < 6
    print("tex.py: ok")
