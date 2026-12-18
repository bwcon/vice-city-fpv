"""The mod's own models as game files: each a copy of a small stock prop with our mesh and our picture in it.

  python models.py <game folder> <vicerpf.exe> <prep folder> <out folder>

Reads two things from your own game (a skateboard rack and the type file of the story props) and writes
<out>/<name>.zdr for each <prep>/<name>.npz + .png (prep.py), and <out>/vcfpv_models.ztyp with their names. The written
files hold parts of game files: they stay on this computer and never go into the repository or a release.

It also writes <out>/release/drone.pack, which goes into the release: for each file above, our own bytes and the places
of the bytes that come from the two game files. src/modelpack.cpp makes the files from it on the player's computer.

How a drawable is put together comes from LarpFPV's tools/zdr (github.com/Printathan/LarpFPV, GPL-3.0; parts of that
from vise-skate, MIT) and vicerpf's docs/FORMAT.md. New here: the picture is in the file itself. The game places the
texture dictionary at +0x08 of a shader group (0x1451E4180) and a material's texture with pixels is used as it is
(0x14032555B); stock props leave the dictionary empty.
"""
import hashlib
import math
import pathlib
import struct
import subprocess
import sys

import numpy as np

import tex

V0, P0 = 0x50000000, 0x60000000
DONOR = "levels.rpf/levels/americas/props/commercial/am_shop_fixings.rpf/mint_skateboards_dsp_01a.zdr"
DONOR_SIZE, DONOR_VIRT = 86672, 31312
TYPES = "levels.rpf/levels/americas/props/level_design/am_ld_mission_metadata.rpf/am_ld_mission"
TYPES_SIZE = 0xD0000
PACK = "vcfpv_models"
SHADER = 2  # of the donor: a plain material with a color, a shine and a bump texture
DIFFUSE, SPECULAR, BUMP, SPECULAR2 = 0xC8E8C282, 0xC6F46E79, 0x1E77BF4C, 0x739E3D0D
# 4 x 4 stock textures: matte, flat
NEUTRAL = {SPECULAR: 0x00CFBD18239C7B54, BUMP: 0x984614F3CA6C6FD5, SPECULAR2: 0x59932052CC65CBEE}
LOD_METRES = 400.0  # seen from this far; a 5" quad is a dot long before


class Block(bytearray):
    def get(self, fmt, at):
        v = struct.unpack_from("<" + fmt, self, at)
        return v[0] if len(v) == 1 else v

    def put(self, fmt, at, *v):
        struct.pack_into("<" + fmt, self, at, *v)

    def ptr(self, at):
        p = self.get("Q", at)
        assert V0 <= p < V0 + len(self), f"{at:#x} holds {p:#x}, not a pointer"
        return p - V0

    def add(self, data, align=16):
        self.extend(bytes(-len(self) % align))
        at = len(self)
        self.extend(data)
        return at


def joaat(s):
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF


def name64(s):
    """The low half of MurmurHash3 x64 128, seed 0."""
    d, m = s.lower().encode(), (1 << 64) - 1
    c1, c2 = 0x87C37B91114253D5, 0x4CF5AD432745937F
    rot = lambda x, r: (x << r | x >> (64 - r)) & m

    def mix(k):
        k = ((k ^ k >> 33) * 0xFF51AFD7ED558CCD) & m
        k = ((k ^ k >> 33) * 0xC4CEB9FE1A85EC53) & m
        return k ^ k >> 33
    a = b = 0
    for i in range(0, len(d) // 16 * 16, 16):
        k1, k2 = struct.unpack_from("<QQ", d, i)
        a ^= rot(k1 * c1 & m, 31) * c2 & m
        a = ((rot(a, 27) + b) * 5 + 0x52DCE729) & m
        b ^= rot(k2 * c2 & m, 33) * c1 & m
        b = ((rot(b, 31) + a) * 5 + 0x38495AB5) & m
    t = d[len(d) // 16 * 16:]
    k1, k2 = struct.unpack("<QQ", t.ljust(16, b"\0"))
    if len(t) > 8:
        b ^= rot(k2 * c2 & m, 33) * c1 & m
    if t:
        a ^= rot(k1 * c1 & m, 31) * c2 & m
    a ^= len(d)
    b ^= len(d)
    a = (a + b) & m
    b = (b + a) & m
    a, b = mix(a), mix(b)
    return (a + b) & m


def meshlets(pos, tris):
    """Groups of up to 128 corners and 128 triangles that lie together: [(vertex numbers, local triangles)]."""
    by_vertex = [[] for _ in pos]
    for k, t in enumerate(tris):
        for v in t:
            by_vertex[v].append(k)
    left = np.ones(len(tris), bool)
    mid = pos[tris].mean(1)
    cell = np.clip((mid - mid.min(0)) / max(np.ptp(mid, axis=0).max(), 1e-9) * 1023, 0, 1023).astype(int)
    order = np.argsort(sum(((cell[:, a] >> k) & 1) << (3 * k + a) for k in range(10) for a in range(3)))  # near ones follow
    out, seed = [], 0
    while True:
        refs, local, mine, edge = [], {}, [], []
        while len(mine) < 128:
            # the neighbor that adds the fewest corners, or the next one along
            edge = [k for k in dict.fromkeys(edge) if left[k]]
            if not edge:
                while seed < len(order) and not left[order[seed]]:
                    seed += 1
                if seed == len(order):
                    break
                edge = [order[seed]]
            k = min(edge, key=lambda k: sum(v not in local for v in tris[k]))
            new = [v for v in dict.fromkeys(tris[k]) if v not in local]
            if len(refs) + len(new) > 128:
                break
            for v in new:
                local[v] = len(refs)
                refs.append(v)
            mine.append([local[v] for v in tris[k]])
            left[k] = False
            edge += [n for v in new for n in by_vertex[v] if left[n]]
        if not mine:
            return out
        out.append((refs, mine))


def vertex_data(head, pos, nrm, uv):
    n = len(pos)
    offs = [0x80, 0x80 + 8 * n, 0x80 + 12 * n, 0x80 + 16 * n]
    head = Block(head)
    old = sorted({(head.get("I", 4 * k) >> 8) * 2 for k in range(23) if head.get("I", 4 * k)})
    assert len(old) == 4
    for k in range(23):
        w = head.get("I", 4 * k)
        if w:
            head.put("I", 4 * k, offs[old.index((w >> 8) * 2)] // 2 << 8 | w & 0xFF)
    assert head.get("I", 0x6C) == 1  # fields hold z, x, y
    q = pos[:, [2, 0, 1]].astype(np.float64)
    top = np.array([(1 << 24) - 1, (1 << 24) - 1, (1 << 16) - 1])
    lo = q.min(0).astype(np.float32)
    scale = np.maximum((q.max(0) - lo) / top * (1 + 1e-6), 1e-9).astype(np.float32)
    f = np.clip(np.rint((q - lo) / scale), 0, top).astype(np.uint64)
    head.put("3f", 0x60, *lo)
    head.put("3f", 0x70, *scale)
    word = f[:, 0] << np.uint64(8) | (f[:, 1] >> np.uint64(8)) << np.uint64(32) | f[:, 1] & np.uint64(255) | f[:, 2] << np.uint64(48)
    v = nrm / np.maximum(np.abs(nrm).sum(1, keepdims=True), 1e-9)
    xy = v[:, :2].copy()
    under = v[:, 2] < 0
    xy[under] = (1 - np.abs(v[under][:, [1, 0]])) * np.where(v[under][:, :2] >= 0, 1, -1)
    o = np.clip(np.rint((xy + 1) / 2 * 1023), 0, 1023).astype(np.uint32)
    normal = o[:, 0] | o[:, 1] << 10 | np.uint32(1 << 31)
    coords = np.clip(np.rint(uv * 8192), -32768, 32767).astype(np.int16)
    data = bytes(head) + word.tobytes() + normal.astype(np.uint32).tobytes() + b"\xff" * (4 * n) + coords.tobytes()
    real = (f * scale + lo)[:, [1, 2, 0]]
    return data, offs, real


def meshlet_data(pos, tris):
    groups = meshlets(pos, tris)
    assert len(groups) <= 2048 and len(pos) <= 0x10000
    desc, tri, ref = bytearray(), bytearray(), bytearray()
    fr = ft = 0
    for k, (refs, mine) in enumerate(groups):
        p = pos[refs]
        cell = np.floor((p.min(0) + p.max(0)) / 2 * 16).astype(int)
        assert (np.abs(cell) < 2048).all() and fr < 1 << 17 and ft < 1 << 17
        radius = max(np.linalg.norm(p - (cell + c) / 16, axis=1).max() for c in (0.5, 1))
        half = np.frombuffer(np.float16(radius).tobytes(), np.uint16)[0]
        while float(np.frombuffer(np.uint16(half).tobytes(), np.float16)[0]) < radius + 1e-6:
            half += 1
        c = [int(x) + 0x800 for x in cell]
        desc += struct.pack("<HHHHQ", len(refs) - 1 | len(mine) - 1 << 7 | fr >> 16 << 14 | ft >> 16 << 15, half,
                            fr & 0xFFFF, ft & 0xFFFF, c[0] | c[1] << 12 | c[2] << 32)
        for a, b, d in mine:
            tri += struct.pack("<I", a | b << 7 | d << 14 | k << 21)
        ref += np.array(refs, np.uint16).tobytes()
        fr += len(refs)
        ft += len(mine)
    data = struct.pack("<III", len(groups) | 0x80000000, ft, fr) + desc + tri + ref
    return data + bytes(-len(data) % 16), len(groups), ft, fr


def drawable(donor, name, pos, nrm, uv, tris, picture):
    """The .zdr file, and which of its places come from the donor: [(place, size, place in the donor)]."""
    b = Block(donor[:DONOR_VIRT])
    phys_old = donor[DONOR_VIRT:]
    pixels, levels = tex.encode(picture)
    side = picture.shape[0]

    # the donor's geometry with our material, in its first level of detail
    lod = b.ptr(0x50)
    model = b.ptr(b.ptr(lod))
    geoms, shaders, boxes = b.ptr(model + 8), b.ptr(model + 0x20), b.ptr(model + 0x18)
    count = b.get("H", model + 0x10)
    pick = next(i for i in range(count) if b.get("H", shaders + 2 * i) == SHADER)
    geom = b.ptr(geoms + 8 * pick)
    vb, mo = b.ptr(geom + 8), b.ptr(geom + 0x40)
    decl, mb = b.ptr(vb + 0x40), b.ptr(mo)

    head_at = b.get("Q", vb + 0x18) - P0
    vd, offs, pos = vertex_data(phys_old[head_at:head_at + 0x80], pos, nrm, uv)
    md, groups, ntri, nref = meshlet_data(pos, tris)
    phys = bytearray(pixels)  # first: its tiles want 4 KiB places
    vd_at = len(phys)
    phys += vd + bytes(-len(vd) % 16)
    md_at = len(phys)
    phys += md
    phys += bytes(-len(phys) % 0x10000)

    every = []  # every geometry of every level: their buffers are gone
    for k in range(4):
        if b.get("Q", 0x50 + 8 * k):
            at = b.ptr(0x50 + 8 * k)
            for i in range(b.get("H", at + 8)):
                m = b.ptr(b.ptr(at) + 8 * i)
                every += [b.ptr(b.ptr(m + 8) + 8 * g) for g in range(b.get("H", m + 0x10))]
    for g in every:
        b.put("Q", b.ptr(g + 8) + 0x18, 0)
        b.put("Q", b.ptr(b.ptr(g + 0x40)) + 0x18, 0)
    flat = every.index(geom)

    b.put("I", vb + 8, len(vd) // (b.get("H", vb + 0xC) & 0xFFF))
    b.put("Q", vb + 0x18, P0 + vd_at)
    for slot, o in zip((0, 4, 24, 28), offs):
        b.put("I", decl + 4 * slot, o)
    b.put("I", decl + 0x138, len(pos) << 10 | b.get("I", decl + 0x138) & 0x3FF)
    b.put("I", mb + 8, len(md) // (b.get("H", mb + 0xC) & 0xFFF))
    b.put("Q", mb + 0x18, P0 + md_at)
    b.put("HHI", mo + 8, groups, ntri & 0xFFFF, nref << 8 | ntri >> 16)
    b.put("Q", geom + 0x30, name64(name) & ~0xFF)  # tells meshes apart

    lo, hi = [float(x) for x in pos.min(0)], [float(x) for x in pos.max(0)]
    mid = [(p + q) / 2 for p, q in zip(lo, hi)]
    for o in (0x10, 0x12, 0x16, 0x36):
        b.put("H", model + o, 1)
    b.put("B", model + 0x35, 2)
    for i in range(count):
        b.put("Q", geoms + 8 * i, V0 + geom if i == 0 else 0)
        b.put("H", shaders + 2 * i, SHADER if i == 0 else 0)
    for i in range(count + 1):
        b.put("8f", boxes + 32 * i, *((*lo, lo[0], *hi, hi[0]) if i == 0 else (0.0,) * 8))
    for k in (1, 2, 3):
        b.put("Q", 0x50 + 8 * k, 0)
    b.put("4f", 0x70, *(9998.0,) * 4)
    b.put("4I", 0x80, 0xFF01, 0, 0, 0)
    b.put("4f", 0x20, *mid, math.dist(lo, hi) / 2)
    b.put("4f", 0x30, *lo, 0.0)
    b.put("4f", 0x40, *hi, 0.0)
    lists = b.ptr(0xB0)
    at = [b.ptr(lists + 16 * k) for k in range(5)]
    b[at[0]:at[0] + 16] = b[at[0] + 16 * flat:at[0] + 16 * flat + 16]
    moved = at[0], at[0] + 16 * flat
    for k in (1, 2, 3):
        b.put("I", at[k], 1 << 16)
    b.put("20f", at[4], *lo, 0.0, *hi, 0.0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0)
    for k, n in enumerate((4, 1, 1, 1, 1)):
        b.put("HH", lists + 16 * k + 8, n, n)
    s = (name + ".#dr").encode()
    b.put("Q", 0xA8, V0 + b.add(s + b"\0"))

    # the texture dictionary with one texture, as in a stock .ztd
    label = name + "_c"
    b.add(b"")
    t = b.add(bytes(0x70))
    named = b.add(struct.pack("<Q", 0) + label.encode() + b"\0")
    b.put("IHHHH", t + 8, len(pixels) // 8, 8, 8, 0x980, 0)
    b.put("Q", t + 0x18, P0)
    b.put("Q", t + 0x28, V0 + t + 0x50)
    b.put("Q", t + 0x30, V0 + named)
    b.put("HHHBBBBBBI", t + 0x38, side, side, 1, 1, tex.BC1_SRGB, 5, 0, levels, 0, 0x00010000)
    b.put("I", t + 0x4C, 2)
    b.put("Q", t + 0x60, 0xFFFFFFFFFFFF0241)
    keys = b.add(struct.pack("<I", joaat(label)))
    ptrs = b.add(struct.pack("<Q", V0 + t))
    d = b.add(bytes(0x40))
    b.put("I", d + 0x18, 1)
    b.put("QHH", d + 0x20, V0 + keys, 1, 1)
    b.put("QHH", d + 0x30, V0 + ptrs, 1, 1)
    group = b.ptr(0x10)
    b.put("Q", group + 8, V0 + d)
    shader = b.ptr(b.ptr(group + 0x10) + 8 * SHADER)
    slots, params = b.ptr(shader + 0x10), b.ptr(shader + 0x20)
    left = {DIFFUSE, *NEUTRAL}
    for k in range(b.get("B", params + 1)):
        h, o = b.get("II", params + 8 + 8 * k)
        slot = slots + 8 * (o >> 2)
        if h == DIFFUSE:
            b.put("Q", slot, V0 + t)
        elif h in NEUTRAL:
            ref = b.ptr(b.ptr(slot) + 0x30)
            assert b.get("Q", ref) & 7 == 5  # a chain of names, the kind in the low 3 bits: 5 is a 64-bit hash
            b.put("Q", ref + 8, NEUTRAL[h])
        left.discard(h)
    assert not left, f"the donor's material lacks {left}"

    b.add(b"")
    assert len(b) < 0x10000
    pages = b.ptr(8)
    assert b.get("BB", pages + 8) == (1, 1)
    maps = [(16, DONOR_VIRT, 0), (16 + moved[0], 16, moved[1]), (16 + len(b) + vd_at, 0x80, DONOR_VIRT + head_at)]
    return struct.pack("<4sIII", b"RSC8", 0x1FB1, len(b) | 0xB, len(phys) | 1) + b + phys, maps


def types(stock, files):
    """The .ztyp file: a copy of the story props' types that names only our models."""
    base, size, like = 0x58E80, 184, 178  # record 178 is the story's own small drone
    b = Block(stock)
    assert b.get("Q", base + like * size + 8) == 0x755EADB389142843
    row = bytes(b[base + like * size:base + (like + 1) * size])
    n = len(files)
    b.put("HH", 0x9A180, n, n)
    b.put("I", 0x99830 + 2 * 16 + 4, n * 8)
    b.put("I", 0x99830 + 23 * 16 + 4, n * size)
    for i, (name, data) in enumerate(files):
        at = base + i * size
        b[at:at + size] = row
        for o in (8, 32):
            b.put("Q", at + o, name64(name))
        for o in (116, 120, 128, 136):
            b.put("I", at + o, joaat(name))
        for o in (160, 168):
            b.put("Q", at + o, name64(name + "#id"))
        b.put("f", at + 56, LOD_METRES)
        b.put("f", at + 112, LOD_METRES)
        sphere, lo, hi = (struct.unpack_from("<" + f, data, 16 + o) for f, o in (("4f", 0x20), ("3f", 0x30), ("3f", 0x40)))
        b.put("3f3f4f", at + 64, *lo, *hi, *sphere)
    maps = [(16, len(b), 0)] + [(16 + base + i * size, size, base + like * size) for i in range(n)]
    return struct.pack("<4sIII", b"RSC8", 0x1F03, len(b), 3) + b, maps


def recipe(name, data, maps, stock, source):
    """One file of drone.pack. No byte of the game's goes in: where the two agree, only the place does."""
    a, s = np.frombuffer(data, np.uint8), np.frombuffer(stock, np.uint8)
    came = np.full(len(a), -2, np.int64)  # not -1: place 0 would look like the next one
    for at, size, frm in maps:
        came[at:at + size] = np.where(a[at:at + size] == s[frm:frm + size], np.arange(frm, frm + size), -2)
    cut = np.flatnonzero(np.where(came[1:] < 0, came[:-1] >= 0, came[1:] != came[:-1] + 1)) + 1
    ops, ours = [], bytearray()
    for lo, hi in zip([0, *cut], [*cut, len(a)]):
        if came[lo] >= 0:
            ops.append((source, int(came[lo]), hi - lo))
            continue
        ops.append((255, len(ours), hi - lo))
        ours += data[lo:hi]
    # 16 bytes in a row that the game's file has too, zeros and plain tables aside, are the game's (8 can be chance)
    theirs = {stock[k:k + 16] for k in range(len(stock) - 15)}
    for k in range(len(ours) - 15):
        run = bytes(ours[k:k + 16])
        assert run not in theirs or len(set(run)) < 6, f"{name}: game bytes at {k:#x} of ours"
    print(f"  {name}: {len(ops)} steps, {len(ours) // 1024} KB of our own")
    head = struct.pack("<48s32sIII", name.encode(), hashlib.sha256(data).digest(), len(data), len(ops), len(ours))
    return head + b"".join(struct.pack("<III", *o) for o in ops) + ours


def check(data, pos, uv, tris, picture):
    """Reads a written drawable back the way the game does."""
    v, p = (x & 0x7FFFFFF0 for x in struct.unpack_from("<II", data, 8))
    assert len(data) == 16 + v + p
    b, phys = Block(data[16:16 + v]), data[16 + v:]
    lod = b.ptr(0x50)
    model = b.ptr(b.ptr(lod))
    geom = b.ptr(b.ptr(model + 8))
    vb, mo = b.ptr(geom + 8), b.ptr(geom + 0x40)
    decl, mb = b.ptr(vb + 0x40), b.ptr(mo)
    n = b.get("I", decl + 0x138) >> 10
    d = phys[b.get("Q", vb + 0x18) - P0:]
    w = np.frombuffer(d, np.uint64, n, 0x80)
    m24, m16 = np.uint64(0xFFFFFF), np.uint64(0xFFFF)
    f = np.stack([w >> np.uint64(8) & m24, (w >> np.uint64(32) & m16) << np.uint64(8) | w & np.uint64(255), w >> np.uint64(48)], 1)
    got = (f * np.frombuffer(d, np.float32, 3, 0x70) + np.frombuffer(d, np.float32, 3, 0x60))[:, [1, 2, 0]]
    assert n == len(pos) and np.abs(got - pos).max() < 2e-4
    assert np.abs(np.frombuffer(d, np.int16, 2 * n, b.get("I", decl + 4 * 28)).reshape(-1, 2) / 8192 - uv).max() < 1e-3
    e = phys[b.get("Q", mb + 0x18) - P0:]
    groups, ntri, nref = struct.unpack_from("<III", e)
    groups &= 0xFFFF
    assert (b.get("H", mo + 8), b.get("H", mo + 10)) == (groups, ntri & 0xFFFF)
    t = np.frombuffer(e, np.uint32, ntri, 12 + 16 * groups)
    r = np.frombuffer(e, np.uint16, nref, 12 + 16 * groups + 4 * ntri)
    start = np.cumsum([0] + [(struct.unpack_from("<H", e, 12 + 16 * k)[0] & 127) + 1 for k in range(groups)])
    back = np.stack([r[start[t >> 21] + (t >> s & 127)] for s in (0, 7, 14)], 1)
    norm = lambda a: sorted(tuple(np.roll(x, -int(np.argmin(x)))) for x in a)
    assert norm(back) == norm(tris)
    group = b.ptr(0x10)
    d = b.ptr(group + 8)
    t = b.ptr(b.ptr(d + 0x30))
    shader = b.ptr(b.ptr(group + 0x10) + 8 * SHADER)
    assert V0 + t in [b.get("Q", b.ptr(shader + 0x10) + 8 * k) for k in range(8)]
    size = b.get("I", t + 8) * 8
    shown = tex.decode(phys[b.get("Q", t + 0x18) - P0:][:size], *b.get("HH", t + 0x38), b.get("B", t + 0x42))
    assert np.abs(shown.astype(int) - picture).mean() < 8
    return groups


def main():
    from PIL import Image
    game, tool, prep, out = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]), pathlib.Path(sys.argv[4])
    assert name64("dzy200") == 0xA63BAA8E11CBBCFF and joaat("DiffuseTex") == DIFFUSE
    read = lambda path: subprocess.run([tool, "cat", f"{game}/{path}"], capture_output=True, check=True).stdout
    donor, stock = read(DONOR), read(TYPES)
    assert (len(donor), len(stock)) == (DONOR_SIZE, TYPES_SIZE), "another version of the game"
    out.mkdir(parents=True, exist_ok=True)
    files, packed = [], []
    for mesh in sorted(prep.glob("*.npz")):
        m = np.load(mesh)
        picture = np.array(Image.open(mesh.with_suffix(".png")).convert("RGB"))
        data, maps = drawable(donor, mesh.stem, m["pos"], m["nrm"], m["uv"], m["tris"], picture)
        groups = check(data, m["pos"], m["uv"], m["tris"], picture)
        (out / (mesh.stem + ".zdr")).write_bytes(data)
        files.append((mesh.stem, data))
        packed.append(recipe(mesh.stem + ".zdr", data, maps, donor, 0))
        print(f"{mesh.stem}: {len(m['pos'])} vertices, {len(m['tris'])} triangles, {groups} groups, {len(data) // 1024} KB")
    data, maps = types(stock, files)
    (out / (PACK + ".ztyp")).write_bytes(data)
    packed.append(recipe(PACK + ".ztyp", data, maps, stock, 1))
    head = struct.pack("<8sI", b"VCFPVM2", 2)
    for path, data in ((DONOR, donor), (TYPES, stock)):
        head += struct.pack("<160s32s", path.encode(), hashlib.sha256(data).digest())
    head += struct.pack("<I", len(packed))
    (out / "release").mkdir(exist_ok=True)
    (out / "release" / "drone.pack").write_bytes(head + b"".join(packed))


if __name__ == "__main__":
    main()
