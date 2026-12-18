"""Blender: a .glb to the plain mesh and color picture that models.py packs.

  blender -b --factory-startup --python prep.py -- in.glb out [triangles] [recipe ...]

Recipes, in order: size=<m> (largest side), scale=<factor>, move=<x,y,z>, side=<picture size>, center, turn=<degrees about up>, mirror (left-right), yellow=<r,g,b>
(yellow parts get this hue), paint=<r,g,b> (everything gets this color, shading kept),
clean=<x0,y0,z0,x1,y1,z1> (a logo: everything on the surface in this box, in the final metres, gets the dark color around it).
Writes out.npz (positions, normals, uv, triangles; metres, X right, Y forward, Z up) and out.png (1024 x 1024, or side=).
"""
import colorsys
import math
import sys

import bpy
import numpy as np
from mathutils import Matrix

SIDE = 1024
argv = sys.argv[sys.argv.index("--") + 1:]
src, out, want = argv[0], argv[1], int(argv[2])
recipe = [a.partition("=")[::2] for a in argv[3:]]

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=src)
obj = next(o for o in bpy.context.scene.objects if o.type == "MESH")
obj.data.transform(obj.matrix_world)
obj.matrix_world = Matrix()
bpy.context.view_layer.objects.active = obj
obj.select_set(True)
mesh = obj.data


def box():
    c = np.array([v.co for v in mesh.vertices])
    return c.min(0), c.max(0)


for key, value in recipe:
    lo, hi = box()
    if key == "size":
        mesh.transform(Matrix.Scale(float(value) / (hi - lo).max(), 4))
    elif key == "scale":
        mesh.transform(Matrix.Scale(float(value), 4))
    elif key == "move":
        mesh.transform(Matrix.Translation([float(v) for v in value.split(",")]))
    elif key == "side":
        SIDE = int(value)
    elif key == "center":
        mesh.transform(Matrix.Translation(-(lo + hi) / 2))
    elif key == "turn":
        mesh.transform(Matrix.Rotation(math.radians(float(value)), 4, "Z"))
    elif key == "mirror":
        mesh.transform(Matrix.Scale(-1, 4, (1, 0, 0)))
        mesh.flip_normals()
if len(mesh.polygons) > want:
    mod = obj.modifiers.new("d", "DECIMATE")
    mod.ratio = want / len(mesh.polygons)
    bpy.ops.object.modifier_apply(modifier=mod.name)
mesh.calc_loop_triangles()

n = len(mesh.loops)
at = np.zeros(n, int)
mesh.loops.foreach_get("vertex_index", at)
co = np.zeros(len(mesh.vertices) * 3)
mesh.vertices.foreach_get("co", co)
nrm = np.array([c.vector for c in mesh.corner_normals])
uv = np.zeros(n * 2)
mesh.uv_layers.active.data.foreach_get("uv", uv)
uv = uv.reshape(-1, 2)
uv[:, 1] = 1 - uv[:, 1]
row = np.hstack([co.reshape(-1, 3)[at], np.round(nrm, 3), np.round(uv, 5)])
_, first, back = np.unique(np.round(row, 6), axis=0, return_index=True, return_inverse=True)
tris = np.array([t.loops for t in mesh.loop_triangles])
tris = back.ravel()[tris]
tris = tris[(tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])]
row = row[first]
np.savez(out + ".npz", pos=row[:, :3], nrm=row[:, 3:6], uv=row[:, 6:], tris=tris)

# the color picture: what the material's base color socket shows
mat = mesh.materials[0]
img = None
for node in mat.node_tree.nodes:
    if node.type == "BSDF_PRINCIPLED":
        link = node.inputs["Base Color"].links
        todo = [link[0].from_node] if link else []
        while todo and img is None:
            cur = todo.pop()
            img = cur.image if cur.type == "TEX_IMAGE" else None
            todo += [l.from_node for i in cur.inputs for l in i.links]
img.scale(SIDE, SIDE)
px = np.array(img.pixels[:]).reshape(SIDE, SIDE, 4)[::-1, :, :3]  # the file's own sRGB values, top row first
for key, value in recipe:
    if key not in ("yellow", "paint"):
        continue
    color = np.array([float(c) for c in value.split(",")]) / 255
    hi, lo = px.max(2), px.min(2)
    sat = np.where(hi > 0, (hi - lo) / np.maximum(hi, 1e-6), 0)
    if key == "yellow":
        r, g, b = px[..., 0], px[..., 1], px[..., 2]
        # how yellow: red and green high, blue low
        m = np.clip((np.minimum(r, g) - b - 0.08) / 0.15, 0, 1) * np.clip((sat - 0.25) / 0.2, 0, 1)
        px = px * (1 - m[..., None]) + (lo[..., None] * 0.6 + color * (hi - lo * 0.6)[..., None]) * m[..., None]
    else:
        light = px @ [0.3, 0.59, 0.11]
        light = np.clip(light / np.percentile(light, 80), 0.35, 1.25)
        px = np.clip(color * light[..., None], 0, 1)


def surface():
    """Where on the model each pixel of the picture is, and which pixels are on it."""
    at, on = np.zeros((SIDE, SIDE, 3)), np.zeros((SIDE, SIDE), bool)
    for t in tris:
        (ax, ay), (bx, by), (cx, cy) = row[t, 6:8] * SIDE - 0.5
        area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay)
        x0, x1 = max(int(min(ax, bx, cx)) - 1, 0), min(int(max(ax, bx, cx)) + 2, SIDE)
        y0, y1 = max(int(min(ay, by, cy)) - 1, 0), min(int(max(ay, by, cy)) + 2, SIDE)
        if abs(area) < 1e-9 or x0 >= x1 or y0 >= y1:
            continue
        y, x = np.mgrid[y0:y1, x0:x1]
        v = ((x - ax) * (cy - ay) - (cx - ax) * (y - ay)) / area
        w = ((bx - ax) * (y - ay) - (x - ax) * (by - ay)) / area
        near = 1.5 * np.abs([bx - ax, cx - ax, by - ay, cy - ay]).max() / abs(area)  # about 1.5 pixels over the edge
        in_, edge = np.minimum(np.minimum(v, w), 1 - v - w) >= 0, np.minimum(np.minimum(v, w), 1 - v - w) >= -near
        take = in_ | (edge & ~on[y0:y1, x0:x1])
        p = row[t, :3]
        at[y0:y1, x0:x1][take] = (p[0] + v[..., None] * (p[1] - p[0]) + w[..., None] * (p[2] - p[0]))[take]
        on[y0:y1, x0:x1] |= in_
    return at


logos = [np.array([float(v) for v in value.split(",")]) for key, value in recipe if key == "clean"]
if logos:
    at = surface()
    for b in logos:
        m = ((at >= b[:3]) & (at <= b[3:])).all(2)
        dark = m & (px.max(2) < 0.2)
        assert dark.any(), "no dark surface in this box"
        px[m] = np.median(px[dark], 0)
        print("clean", m.sum(), "pixels,", dark.sum(), "of them dark")
new = bpy.data.images.new("out", SIDE, SIDE)
new.pixels = np.dstack([px[::-1], np.ones((SIDE, SIDE))]).ravel()
new.filepath_raw, new.file_format = out + ".png", "PNG"
new.save()
lo, hi = box()
print("PREP", out.replace("\\", "/").split("/")[-1], len(row), "vertices", len(tris), "triangles", np.round(hi - lo, 4), np.round((lo + hi) / 2, 4))
