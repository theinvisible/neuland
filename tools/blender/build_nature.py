# Small things on the beach, in the forest and on the mountains (devlog 074), for art/models/nature_<kind>_<variant>.blend.
# Run in Blender:
#   exec(open("tools/blender/build_nature.py").read(), {"__name__": "build", "KIND": "crag", "VARIANT": 2})
#
# Baked into the terrain chunks like the things of build_roadside.py and build_meadow.py: around the origin, foot at z = 0, a
# single mesh, no animation, few triangles, no bottoms.
#
# KIND (or NEULAND_KIND) and VARIANT (or NEULAND_VARIANT):
#   shell   1..3  scallop, starfish, whelk, ~0.3 m (larger than life, otherwise nobody would see them)  <= 16 triangles
#   drift   1..2  driftwood: a bleached, bent trunk with a branch, 1.1 to 1.4 m                          <= 40 triangles
#   fern    1..2  a fern with arching fronds, ~0.5 m high                                                <= 24 triangles
#   log     1..3  fallen trunk, the same with moss, stump                                                <= 44 triangles
#   crag    1..3  a jagged rock, 1 to 1.7 m high; its foot goes deep, it stands on slopes                <= 24 triangles
#   ore     1..3  iron ore in the mountain (devlog 080): two outcrops with rusty veins, a heap of broken ore  <= 60 triangles
#   agave   1     rosette of thick, pointed leaves, ~0.7 m high (devlog 104, warm islands)               <= 44 triangles
#   cactus  1     prickly pear: a stack of flat pads with red fruit, ~1.2 m                               <= 44 triangles
#   scrub   1..2  dry shrub: twigs with narrow leaves; a low, half withered cushion                          <= 44 triangles
# The random numbers depend only on kind and variant.
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
KIND = str(globals().get("KIND", os.environ.get("NEULAND_KIND", "crag")))
VARIANT = int(globals().get("VARIANT", os.environ.get("NEULAND_VARIANT", 1)))
if KIND not in ("shell", "drift", "fern", "log", "crag", "ore", "agave", "cactus", "scrub"):
    raise ValueError("KIND must be shell, drift, fern, log, crag, ore, agave, cactus or scrub, not '%s'" % KIND)
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty = kit["Part"], kit["material"], kit["empty"]

bpy.context.scene.name = "nature_%s_%d" % (KIND, VARIANT)
col = kit["fresh_collection"]("modell")
for name, hexc in {"schale": ("#f2d8c4", "#e0743c", "#e8c9a0")[VARIANT - 1], "schale_dunkel": ("#d8a08c", "#c85a2c", "#b98a5c")[VARIANT - 1],
                   "treibholz": "#b8ab96", "treibholz_hell": "#d0c5b2", "farn": "#4f8a34", "farn_hell": "#76ac48",
                   "rinde": "#5e4632", "holz": "#c9a670", "moos": "#6b9440", "fels": "#8a847c", "fels_hell": "#a8a298",
                   "erz": "#a8481f", "erz_hell": "#d9793a", "erz_dunkel": "#5a3a34",
                   "agave": "#7c9a80", "agave_hell": "#a2b894", "kaktus": "#6c9048", "kaktus_hell": "#8cac5c", "frucht": "#c8443c",
                   "zweig": "#8a7050", "duerr": "#8c8c4c", "duerr_hell": "#b4ac64"}.items():
    material(name, hexc)

rng = random.Random("%s%d" % (KIND, VARIANT))
body = Part()
bm = body.bm


def face(points, mat):
    bm.faces.new([bm.verts.new(p) for p in points]).material_index = body._mi(mat)


def trunk(points, radii, n, mat, cap=None, top=None):
    """Round wood along a line of points lying on the ground; `top` = material of the two upper sides, `cap` of the ends."""
    rings = []
    for k, (p, r) in enumerate(zip(points, radii)):
        a = points[max(k - 1, 0)]
        b = points[min(k + 1, len(points) - 1)]
        d = math.hypot(b[0] - a[0], b[1] - a[1]) or 1.0
        side = (-(b[1] - a[1]) / d, (b[0] - a[0]) / d)
        ring = []
        for q in range(n):
            w = 2 * math.pi * (q + 0.5) / n
            ring.append((p[0] + side[0] * r * math.cos(w), p[1] + side[1] * r * math.cos(w), p[2] + r * math.sin(w)))
        rings.append(ring)
    mats = [top if top and 0.15 < (q + 1.0) / n < 0.45 else mat for q in range(n)]
    body.loft(rings, mats, cap0=cap or mat, cap1=cap or mat)


if KIND == "shell":
    if VARIANT == 1:
        # Scallop: ribs from the hinge to a wavy rim, the light and dark ones in turn
        n, r = 6, 0.17
        hinge = (-0.09, 0.0, 0.02)
        for k in range(n):
            a0, a1 = -1.15 + 2.3 * k / n, -1.15 + 2.3 * (k + 1) / n
            am = (a0 + a1) / 2
            p0, p1 = (r * math.cos(a0) - 0.05, r * math.sin(a0), 0.0), (r * math.cos(a1) - 0.05, r * math.sin(a1), 0.0)
            m = (0.62 * r * math.cos(am) - 0.05, 0.62 * r * math.sin(am), 0.075)
            face([hinge, p0, m], "schale")
            face([hinge, m, p1], "schale_dunkel")
    elif VARIANT == 2:
        # Starfish: five arms with a ridge
        phase, r = 0.3, 0.2
        for k in range(5):
            a = phase + 2 * math.pi * k / 5
            tip = (r * rng.uniform(0.9, 1.1) * math.cos(a), r * rng.uniform(0.9, 1.1) * math.sin(a), 0.005)
            for s in (-1, 1):
                b = a + s * math.pi / 5
                inner = (0.4 * r * math.cos(b), 0.4 * r * math.sin(b), 0.008)
                face([(0, 0, 0.06), tip, inner] if s > 0 else [(0, 0, 0.06), inner, tip], "schale" if s > 0 else "schale_dunkel")
    else:
        # Whelk: a pointed cone on its side with a bulge
        body.loft([[(-0.12 + 0.02 * math.cos(q), 0.085 * math.cos(q * 2 * math.pi / 5), 0.07 + 0.085 * math.sin(q * 2 * math.pi / 5)) for q in range(5)],
                   [(0.02, 0.06 * math.cos(q * 2 * math.pi / 5), 0.06 + 0.06 * math.sin(q * 2 * math.pi / 5)) for q in range(5)]],
                  ["schale", "schale_dunkel"] * 2 + ["schale"], cap0="schale_dunkel")
        ring = [(0.02, 0.06 * math.cos(q * 2 * math.pi / 5), 0.06 + 0.06 * math.sin(q * 2 * math.pi / 5)) for q in range(5)]
        for q in range(3):
            face([ring[q], ring[(q + 1) % 5], (0.19, 0.01, 0.045)], "schale" if q % 2 else "schale_dunkel")
elif KIND == "drift":
    if VARIANT == 1:
        trunk([(-0.6, -0.05, 0.06), (-0.1, 0.07, 0.09), (0.35, 0.02, 0.1), (0.72, -0.14, 0.2)], [0.085, 0.1, 0.075, 0.03], 4, "treibholz", top="treibholz_hell")
        body.beam((0.1, 0.06, 0.1), (0.36, 0.36, 0.3), 0.028, "treibholz_hell")
    else:
        trunk([(-0.5, 0.1, 0.07), (0.0, -0.04, 0.09), (0.55, 0.05, 0.06)], [0.06, 0.095, 0.04], 5, "treibholz", top="treibholz_hell")
elif KIND == "fern":
    n = (7, 6)[VARIANT - 1]
    for k in range(n):
        a = 2 * math.pi * (k + rng.uniform(-0.2, 0.2)) / n
        d, l, h, w = (math.cos(a), math.sin(a)), rng.uniform(0.42, 0.6), rng.uniform(0.26, 0.42), rng.uniform(0.075, 0.1)
        mid = (d[0] * l * 0.5, d[1] * l * 0.5, h)
        left, right = (mid[0] - d[1] * w, mid[1] + d[0] * w, h - 0.03), (mid[0] + d[1] * w, mid[1] - d[0] * w, h - 0.03)
        tip = (d[0] * l, d[1] * l, h * 0.45)
        mat = "farn_hell" if k % 2 else "farn"
        face([(d[0] * 0.03, d[1] * 0.03, 0.0), right, left], mat)
        face([left, right, tip], mat)
        face([mid, left, (d[0] * l * 0.75, d[1] * l * 0.75, h * 0.86)], "farn_hell")
elif KIND == "log":
    if VARIANT < 3:
        r = 0.17 if VARIANT == 1 else 0.2
        trunk([(-0.85, 0.0, r * 0.75), (0.0, 0.05, r * 0.8), (0.8, -0.03, r * 0.7)], [r, r * 0.95, r * 0.82], 6, "rinde", cap="holz", top="moos" if VARIANT == 2 else None)
        body.beam((0.25, 0.1, r), (0.42, 0.22, r + 0.3), 0.04, "rinde")
    else:
        body.prism((0, 0, 0.14), "Z", 0.25, 0.2, 6, "rinde", r1=0.19)
        ring = [(0.185 * math.cos(q * math.pi / 3), 0.185 * math.sin(q * math.pi / 3), 0.345) for q in range(6)]
        face(ring, "holz")
        for a in (0.4, 2.3, 4.5):  # roots
            c, s = math.cos(a), math.sin(a)
            face([(0.18 * c - 0.09 * s, 0.18 * s + 0.09 * c, 0.0), (0.18 * c + 0.09 * s, 0.18 * s - 0.09 * c, 0.0), (0.15 * c, 0.15 * s, 0.24)], "rinde")
            face([(0.18 * c + 0.09 * s, 0.18 * s - 0.09 * c, 0.0), (0.46 * c, 0.46 * s, -0.02), (0.15 * c, 0.15 * s, 0.24)], "rinde")
            face([(0.46 * c, 0.46 * s, -0.02), (0.18 * c - 0.09 * s, 0.18 * s + 0.09 * c, 0.0), (0.15 * c, 0.15 * s, 0.24)], "rinde")
elif KIND == "ore":
    def lump(x, y, r, h, n, mats, lean=0.0, deep=-0.5):
        """A block with a flat, tilted top: `mats` = materials around it in turn, the last one for the top."""
        turn = rng.uniform(0, 2 * math.pi)
        rings = []
        for f, z in ((1.1, deep), (1.0, 0.45 * h), (0.55, h)):
            ring = []
            for k in range(n):
                a = turn + 2 * math.pi * (k + rng.uniform(-0.22, 0.22)) / n
                g = r * f * rng.uniform(0.82, 1.12)
                up = z * rng.uniform(0.85, 1.15) if z > 0 else z
                ring.append(bm.verts.new((x + g * math.cos(a) + lean * max(z, 0), y + g * math.sin(a), up)))
            rings.append(ring)
        for level in (0, 1):
            for k in range(n):
                j = (k + 1) % n
                bm.faces.new((rings[level][k], rings[level][j], rings[level + 1][j], rings[level + 1][k])).material_index = body._mi(mats[(k + level) % (len(mats) - 1)])
        bm.faces.new(rings[2]).material_index = body._mi(mats[-1])

    if VARIANT == 1:  # outcrop: a slab of rock between two of ore
        lump(0.0, 0.0, 0.62, 1.55, 5, ("fels", "erz", "fels", "erz_hell", "erz"), 0.12)
        lump(0.62, -0.28, 0.40, 0.85, 5, ("erz", "erz_dunkel", "erz_hell"), 0.1)
    elif VARIANT == 2:
        lump(0.0, 0.1, 0.72, 0.95, 6, ("erz", "fels", "erz_hell", "fels", "erz_dunkel", "erz_hell"), -0.1)
        lump(-0.60, -0.35, 0.34, 0.6, 5, ("erz_dunkel", "erz", "erz_hell"))
    else:  # broken pieces
        for k, (x, y) in enumerate(((0.0, 0.0), (0.46, 0.18), (0.10, -0.46))):
            lump(x, y, rng.uniform(0.26, 0.34), rng.uniform(0.32, 0.5), 4, (("erz", "erz_dunkel", "erz_hell"), ("erz_hell", "erz", "erz"), ("erz_dunkel", "erz", "erz_hell"))[k], 0.1, -0.2)
elif KIND == "agave":
    for t, (n, l, h, w) in enumerate(((7, 0.62, 0.30, 0.10), (5, 0.42, 0.66, 0.085))):
        for k in range(n):
            a = 2 * math.pi * (k + 0.5 * t + rng.uniform(-0.12, 0.12)) / n
            d, g = (math.cos(a), math.sin(a)), l * rng.uniform(0.9, 1.1)
            mid, z = 0.45 * g, h * 0.52
            left, right = (d[0] * mid - d[1] * w, d[1] * mid + d[0] * w, z + 0.05), (d[0] * mid + d[1] * w, d[1] * mid - d[0] * w, z + 0.05)
            foot, keel, tip = (d[0] * 0.05, d[1] * 0.05, 0.0), (d[0] * mid, d[1] * mid, z - 0.02), (d[0] * g, d[1] * g, h * rng.uniform(0.9, 1.1))
            # A trough: two halves from the foot to the tip, folded along the keel. The upper leaves have one face each half less.
            if t == 0:
                face([foot, keel, tip, left], "agave_hell")
                face([foot, right, tip, keel], "agave")
            else:
                face([foot, left, tip], "agave_hell")
                face([foot, tip, right], "agave")
elif KIND == "cactus":
    def pad(c, a, tilt, r, h, back=True):
        """A flat, oval pad standing on c, turned by a, leaning by tilt: 5 triangles in front, 5 behind. Returns points on its upper edge."""
        d, up = (math.cos(a), math.sin(a), 0.0), (-math.sin(a) * math.sin(tilt), math.cos(a) * math.sin(tilt), math.cos(tilt))
        out = (up[1] * d[2] - up[2] * d[1], up[2] * d[0] - up[0] * d[2], up[0] * d[1] - up[1] * d[0])
        roll = 0.35 * math.copysign(1, tilt)  # the pads fan out in their own plane

        def at(u, v, t):
            u, v = u * math.cos(roll) + v * math.sin(roll), v * math.cos(roll) - u * math.sin(roll)
            return tuple(c[i] + d[i] * u + up[i] * v + out[i] * t for i in range(3))
        rim = [at(0, 0, 0), at(0.85 * r, 0.32 * h, 0), at(0.8 * r, 0.8 * h, 0), at(0, h, 0), at(-0.8 * r, 0.8 * h, 0), at(-0.85 * r, 0.32 * h, 0)]
        for s in ((1, -1) if back else (1,)):
            vs = [bm.verts.new(p) for p in rim]
            m = bm.verts.new(at(0, 0.55 * h, 0.08 * s))
            for k in range(6):
                bm.faces.new((vs[k], vs[(k + 1) % 6], m)).material_index = body._mi("kaktus_hell" if (k < 3) == (s > 0) else "kaktus")
        return rim[2], rim[3], rim[4]
    e = pad((0, 0, -0.05), 0.3, 0.12, 0.30, 0.58)
    f = pad(e[0], 0.8, 0.45, 0.22, 0.44)
    g = pad(e[2], -0.2, -0.5, 0.23, 0.48)
    for p in (f[1], f[2], g[0], g[1]):  # fruit on the edges of the upper pads
        r = 0.045
        face([(p[0] - r, p[1], p[2] - 0.03), (p[0] + r, p[1], p[2] - 0.03), (p[0] + 0.6 * r, p[1], p[2] + 0.07), (p[0] - 0.6 * r, p[1], p[2] + 0.07)], "frucht")
elif KIND == "scrub":
    if VARIANT == 1:
        for k in range(8):
            a = 2 * math.pi * (k + rng.uniform(-0.25, 0.25)) / 8
            l, h, w = rng.uniform(0.25, 0.48), rng.uniform(0.42, 0.75), 0.03
            c, s = math.cos(a), math.sin(a)
            face([(-w * s, w * c, 0), (w * s, -w * c, 0), (l * c, l * s, h)], "zweig")
            for q in range(3):  # narrow leaves along the twig, pointing up and to both sides
                t = 0.45 + 0.25 * q
                b = a + (0.9 if q % 2 else -0.9)
                m, g = (l * c * t, l * s * t, h * t), rng.uniform(0.14, 0.20)
                face([(m[0] + 0.05 * s, m[1] - 0.05 * c, m[2]), (m[0] - 0.05 * s, m[1] + 0.05 * c, m[2] + 0.03), (m[0] + g * math.cos(b), m[1] + g * math.sin(b), m[2] + 0.17)],
                     "duerr_hell" if q % 2 else "duerr")
    else:
        # Low cushion of stiff, half withered shoots: ridges that run out from the middle, long and short ones in turn
        for k in range(11):
            a = 2 * math.pi * (k + rng.uniform(-0.2, 0.2)) / 11
            c, s, l, h = math.cos(a), math.sin(a), rng.uniform(0.40, 0.52) if k % 2 else rng.uniform(0.22, 0.32), rng.uniform(0.24, 0.34) if k % 2 else rng.uniform(0.44, 0.56)
            w, mid = 0.11, (0.55 * l * c, 0.55 * l * s, 0.62 * h)
            left, right = (0.45 * l * c - w * s, 0.45 * l * s + w * c, 0.30 * h), (0.45 * l * c + w * s, 0.45 * l * s - w * c, 0.30 * h)
            face([(0, 0, 0.02), mid, left], "duerr")
            face([(0, 0, 0.02), right, mid], "duerr_hell")
            face([left, mid, (l * c, l * s, h)], "duerr_hell")
            face([mid, right, (l * c, l * s, h)], "duerr")
else:
    n = (5, 6, 5)[VARIANT - 1]
    r, h = (0.62, 0.8, 0.5)[VARIANT - 1], (1.7, 1.15, 1.35)[VARIANT - 1]
    rings = []
    for f, z in ((1.12, -0.7), (0.85, 0.30 * h)):
        ring = []
        for k in range(n):
            a = 2 * math.pi * (k + rng.uniform(-0.25, 0.25) + 0.3 * len(rings)) / n
            g = r * f * rng.uniform(0.75, 1.15)
            ring.append(bm.verts.new((g * math.cos(a), 0.8 * g * math.sin(a), z * rng.uniform(0.75, 1.25) if z > 0 else z)))
        rings.append(ring)
    # Two peaks: the ridge between them keeps it from looking like a tent
    a = rng.uniform(0, math.pi)
    p = bm.verts.new((0.22 * r * math.cos(a), 0.22 * r * math.sin(a), h))
    q = bm.verts.new((-0.30 * r * math.cos(a), -0.30 * r * math.sin(a), h * rng.uniform(0.66, 0.8)))
    for k in range(n):
        j = (k + 1) % n
        bm.faces.new((rings[0][k], rings[0][j], rings[1][j], rings[1][k])).material_index = body._mi("fels")
    side = []
    for v in rings[1]:
        side.append(p if (v.co.x * math.cos(a) + v.co.y * math.sin(a)) > 0 else q)
    for k in range(n):
        j = (k + 1) % n
        bm.faces.new((rings[1][k], rings[1][j], side[k])).material_index = body._mi("fels_hell" if k % 2 else "fels")
        if side[k] is not side[j]:
            bm.faces.new((rings[1][j], side[j], side[k])).material_index = body._mi("fels_hell")

root = empty("nature", (0, 0, 0), col)
body.finish(KIND, (0, 0, 0), col, root)
