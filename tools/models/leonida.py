"""LeonidaFPV's three quads (.mesh) to the plain meshes and color pictures that models.py packs.

  python leonida.py <LeonidaFPV>/loader/quad <prep folder>

The meshes are from LeonidaFPV by DeraFPV, a fork of LarpFPV by Printathan (GPL-3.0, tools/quad and tools/whoops there). The 5" is
"FPV quadcopter 5 in freestyle, assembled" by Innerscene Corp (CC0 1.0), the two whoops are their own work.

Their axes are ours (X right, Y forward, Z up, metres), but their origin is on the ground: the frames go down to where
ours touch it. Their *_static.mesh is the frame with the four rotors on it, for a parked quad: not needed here.
"""
import pathlib
import struct
import sys

import numpy as np
from PIL import Image

# their paint: a place on the picture of a stock skateboard, and the color there (tools/zdr/glb2zdr.py, ATLAS)
PAINT = [((60, 59, 60), (0.3481, 0.5981)), ((200, 31, 36), (0.6372, 0.5356)), ((27, 146, 148), (0.6333, 0.6411)),
         ((98, 177, 165), (0.8364, 0.7349)), ((151, 114, 87), (0.7388, 0.0747)), ((214, 132, 30), (0.6919, 0.8247)),
         ((220, 179, 5), (0.6841, 0.3403)), ((101, 128, 192), (0.2935, 0.5435)), ((173, 182, 208), (0.2935, 0.4575)),
         ((219, 219, 219), (0.5630, 0.5317))]
CELLS, CELL = 4, 16  # the picture: 4 x 4 swatches of 16 pixels
# ours, theirs, how far our frames go down, the front right motor's hub in their frame
QUADS = [("vcfpv_l5", "lfpv5", 0.0450, (0.079549514, 0.079549514, 0.0303)),
         ("vcfpv_l65", "lfpv65", 0.0201, (0.0230, 0.0230, 0.0260)),
         ("vcfpv_l75", "lfpv75", 0.0201, (0.0286, 0.0286, 0.0320))]


def read(path):
    """Positions, normals, swatch numbers and triangles."""
    d = path.read_bytes()
    n, *f = struct.unpack_from("<I18f", d)
    lo, scale = np.array(f[0:3]), np.array(f[3:6])
    at = 84  # after the count, the scale, the box and a name
    w = np.frombuffer(d, np.uint64, n, at)
    low = lambda s, bits: (w >> np.uint64(s) & np.uint64((1 << bits) - 1)).astype(np.int64)
    pos = (np.stack([low(8, 24), low(32, 16) << 8 | low(0, 8), low(48, 16)], 1) * scale + lo)[:, [1, 2, 0]]  # z, x, y
    o = np.frombuffer(d, np.uint32, n, at + 8 * n)
    x, y = (o & 1023) / 1023 * 2 - 1, (o >> 10 & 1023) / 1023 * 2 - 1
    z = 1 - np.abs(x) - np.abs(y)
    under = np.maximum(-z, 0)
    nrm = np.stack([x - np.copysign(under, x), y - np.copysign(under, y), z], 1)
    nrm /= np.linalg.norm(nrm, axis=1, keepdims=True)
    uv = np.frombuffer(d, np.int16, 2 * n, at + 16 * n).reshape(-1, 2) / 8192
    far = np.linalg.norm(uv[:, None] - np.array([p for _, p in PAINT])[None], axis=2)
    assert far.min(1).max() < 1e-3, "paint that is not on the list"
    at += 20 * n
    groups, ntri, nref = struct.unpack_from("<III", d, at)
    groups &= 0x7FFFFFFF
    desc = np.frombuffer(d, np.uint16, 8 * groups, at + 12).reshape(-1, 8)
    start = np.cumsum([0, *((desc[:, 0] & 127) + 1)])
    t = np.frombuffer(d, np.uint32, ntri, at + 12 + 16 * groups)
    ref = np.frombuffer(d, np.uint16, nref, at + 12 + 16 * groups + 4 * ntri).astype(np.int64)
    tris = np.stack([ref[start[t >> 21] + (t >> s & 127)] for s in (0, 7, 14)], 1)
    box = np.array([f[10:13], f[14:17]])
    assert start[-1] == nref and np.abs([pos.min(0), pos.max(0)] - box).max() < 1e-5
    side = np.cross(pos[tris[:, 1]] - pos[tris[:, 0]], pos[tris[:, 2]] - pos[tris[:, 0]])
    assert (np.einsum("ij,ij->i", side, nrm[tris].sum(1)) >= 0).mean() > 0.97, "inside out"
    return pos, nrm, far.argmin(1), tris


def main():
    src, out = map(pathlib.Path, sys.argv[1:3])
    out.mkdir(parents=True, exist_ok=True)
    picture = np.zeros((CELLS * CELL,) * 2 + (3,), np.uint8)
    for k, (color, _) in enumerate(PAINT):
        y, x = k // CELLS * CELL, k % CELLS * CELL
        picture[y:y + CELL, x:x + CELL] = color
    for ours, theirs, down, hub in QUADS:
        count = {}
        for end, kind in (("", "frame"), ("_prop_a", "rotor_a"), ("_prop_b", "rotor_b")):
            pos, nrm, paint, tris = read(src / f"{theirs}_{kind}.mesh")
            if not end:
                assert abs(pos[:, 2].min()) < 1e-5
                pos = pos - (0, 0, down)
            # Their vertices come in order, so the triangles would count 498, 499, 500 ... as the stock prop's do, and
            # models.py would take that for game bytes: another order
            order = np.random.RandomState(1).permutation(len(pos))
            pos, nrm, paint, tris = pos[order], nrm[order], paint[order], np.argsort(order)[tris]
            uv = np.stack([(paint % CELLS + 0.5) / CELLS, (paint // CELLS + 0.5) / CELLS], 1)
            np.savez_compressed(out / f"{ours}{end}.npz", pos=pos, nrm=nrm, uv=uv, tris=tris)
            Image.fromarray(picture).save(out / f"{ours}{end}.png")
            count[kind] = len(tris)
        assert len(read(src / f"{theirs}_static.mesh")[3]) == count["frame"] + 2 * count["rotor_a"] + 2 * count["rotor_b"]
        print(f"{ours}: {count['frame']} triangles, front right hub {hub[0]:.4f} {hub[1]:.4f} {hub[2] - down:.4f}")


if __name__ == "__main__":
    main()
