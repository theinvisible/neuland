# Small things on meadows and in the forest (devlog 073), for art/models/meadow_<kind>_<variant>.blend. Run in Blender:
#   exec(open("tools/blender/build_meadow.py").read(), {"__name__": "build", "KIND": "flower", "VARIANT": 2})
#
# Baked into the terrain chunks by the thousand (terrain3d.cpp, addMeadow), like the trees: around the origin, foot at z = 0,
# a single mesh, no animation, few triangles, no bottoms. Grass tufts and field stones are those of build_roadside.py.
#
# KIND (or NEULAND_KIND) and VARIANT (or NEULAND_VARIANT):
#   flower    1..3  a little group of flowers: daisies, buttercups, poppies, ~0.35 m high        <= 32 triangles
#   bush      1..2  a low shrub, the second one with berries, ~0.7 m high                         <= 40 triangles
#   mushroom  1..2  toadstools with a red cap, ceps with a brown one, ~0.25 m high                <= 36 triangles
# They are larger than in nature, otherwise nobody would see them. The random numbers depend only on kind and variant.
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
KIND = str(globals().get("KIND", os.environ.get("NEULAND_KIND", "flower")))
VARIANT = int(globals().get("VARIANT", os.environ.get("NEULAND_VARIANT", 1)))
if KIND not in ("flower", "bush", "mushroom"):
    raise ValueError("KIND must be flower, bush or mushroom, not '%s'" % KIND)
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty = kit["Part"], kit["material"], kit["empty"]

bpy.context.scene.name = "meadow_%s_%d" % (KIND, VARIANT)
col = kit["fresh_collection"]("modell")
for name, hexc in {"halm": "#5f9038", "bluete": ("#f4f1e6", "#f2c832", "#d8402e")[VARIANT - 1], "mitte": ("#e8b020", "#d89a18", "#3a2420")[VARIANT - 1],
                   "laub": "#4a8a3a", "laub_hell": "#67a548", "beere": "#c83848", "stiel": "#e8dcc4", "hut": ("#c8382c", "#8a5a34", "#8a5a34")[VARIANT - 1]}.items():
    material(name, hexc)

rng = random.Random("%s%d" % (KIND, VARIANT))
body = Part()
bm = body.bm


def face(points, mat):
    bm.faces.new([bm.verts.new(p) for p in points]).material_index = body._mi(mat)


def dome(c, r, h, n, mat_low, mat_high, squash=1.0, jitter=0.12):
    """Faceted half ball: a ring at the bottom, a smaller one above, a peak. 4n triangles."""
    phase = rng.uniform(0, 1)
    rings = []
    for k_r, k_z in ((1.0, 0.0), (0.82, 0.55)):
        ring = []
        for k in range(n):
            a = 2 * math.pi * (k + phase + 0.5 * len(rings)) / n
            f = r * k_r * rng.uniform(1 - jitter, 1 + jitter)
            ring.append(bm.verts.new((c[0] + f * math.cos(a), c[1] + f * squash * math.sin(a), c[2] + h * k_z * rng.uniform(1 - jitter, 1 + jitter))))
        rings.append(ring)
    top = bm.verts.new((c[0] + r * 0.1, c[1] - r * 0.06, c[2] + h))
    for k in range(n):
        j = (k + 1) % n
        bm.faces.new((rings[0][k], rings[0][j], rings[1][k])).material_index = body._mi(mat_low)
        bm.faces.new((rings[0][j], rings[1][j], rings[1][k])).material_index = body._mi(mat_low)
        bm.faces.new((rings[1][k], rings[1][j], top)).material_index = body._mi(mat_high)


if KIND == "flower":
    # Blossom: a flat pyramid of four petals seen from above, a dark or yellow middle on top; a single blade as stem.
    n = (5, 5, 4)[VARIANT - 1]
    for k in range(n):
        a = 2 * math.pi * (k + rng.uniform(-0.25, 0.25)) / n
        d = rng.uniform(0.10, 0.30) if k else 0.03
        x, y, h = d * math.cos(a), d * math.sin(a), rng.uniform(0.22, 0.38)
        w, t = 0.02, rng.uniform(0, math.pi)
        face([(x * 0.8 - w, y * 0.8, 0), (x * 0.8 + w, y * 0.8, 0), (x, y, h)], "halm")
        r = rng.uniform(0.075, 0.105) * (1.15 if VARIANT == 3 else 1.0)
        tilt = (rng.uniform(-0.03, 0.03), rng.uniform(-0.03, 0.03))
        for q in range(2):  # two crossed lozenges: eight-pointed from above with four triangles
            b = t + q * math.pi / 2
            c0, s0 = math.cos(b), math.sin(b)
            face([(x + r * c0, y + r * s0, h + tilt[q]), (x - 0.45 * r * s0, y + 0.45 * r * c0, h + 0.005 * q),
                  (x - r * c0, y - r * s0, h - tilt[q]), (x + 0.45 * r * s0, y - 0.45 * r * c0, h + 0.005 * q)], "bluete")
        m = r * 0.34
        face([(x + m, y, h + 0.035), (x - m * 0.5, y + m * 0.9, h + 0.035), (x - m * 0.5, y - m * 0.9, h + 0.035)], "mitte")
    for k in range(2):
        a = rng.uniform(0, 2 * math.pi)
        face([(-0.05 * math.sin(a), 0.05 * math.cos(a), 0), (0.05 * math.sin(a), -0.05 * math.cos(a), 0), (0.22 * math.cos(a), 0.22 * math.sin(a), 0.12)], "halm")
elif KIND == "bush":
    dome((0, 0, -0.05), 0.42, 0.62, 6, "laub", "laub_hell")
    if VARIANT == 1:
        dome((0.34, 0.18, -0.05), 0.24, 0.36, 4, "laub", "laub_hell")
    else:
        for k in range(7):
            a = 2 * math.pi * k / 7 + rng.uniform(-0.3, 0.3)
            z = rng.uniform(0.12, 0.40)
            r = 0.44 - 0.28 * max(0.0, z - 0.2)
            x, y = r * math.cos(a), r * math.sin(a)
            s = 0.055
            face([(x + s * math.sin(a), y - s * math.cos(a), z), (x - s * math.sin(a), y + s * math.cos(a), z), (x * 0.94, y * 0.94, z + 1.7 * s)], "beere")
else:
    for k in range(3):
        a, f = 2.1 * k + rng.uniform(-0.3, 0.3), (1.0, 0.72, 0.5)[k]
        d = 0.0 if k == 0 else rng.uniform(0.15, 0.22)
        x, y, h = d * math.cos(a), d * math.sin(a), 0.15 * f
        r = 0.035 * f * (1.5 if VARIANT == 2 else 1.0)
        for q in range(3):  # stem: three sides, open above and below
            b0, b1 = 2 * math.pi * q / 3, 2 * math.pi * (q + 1) / 3
            face([(x + r * math.cos(b0), y + r * math.sin(b0), 0), (x + r * math.cos(b1), y + r * math.sin(b1), 0), (x + 0.6 * r * math.cos(b1), y + 0.6 * r * math.sin(b1), h + 0.02),
                  (x + 0.6 * r * math.cos(b0), y + 0.6 * r * math.sin(b0), h + 0.02)], "stiel")
        n = 6 if k == 0 else 5
        top = bm.verts.new((x, y, h + 0.10 * f))
        ring = [bm.verts.new((x + 0.11 * f * math.cos(2 * math.pi * q / n), y + 0.11 * f * math.sin(2 * math.pi * q / n), h)) for q in range(n)]
        for q in range(n):
            bm.faces.new((ring[q], ring[(q + 1) % n], top)).material_index = body._mi("hut")

root = empty("meadow", (0, 0, 0), col)
# finish() would turn the normals of loose triangles at random; the game derives them from the view anyway.
body.finish(KIND, (0, 0, 0), col, root)
