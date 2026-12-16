# What grows and lies in the shallow water along the coast (devlog 077), for art/models/reef_<kind>_<variant>.blend.
# Run in Blender:
#   exec(open("tools/blender/build_reef.py").read(), {"__name__": "build", "KIND": "coral", "VARIANT": 2})
#
# Baked into the terrain chunks like the things of build_nature.py: around the origin, foot at z = 0, a single mesh, no
# animation, few triangles, no bottoms. The shallows are 1.5 m deep, so nothing is higher than that; terrain3d.cpp shrinks what
# would still reach the surface. Weed sways in the game: the vertex shader bends it by its height (mesh.vert.hlsl).
#
# KIND (or NEULAND_KIND) and VARIANT (or NEULAND_VARIANT):
#   coral   1..5  staghorn, brain coral, sea fan, table coral, tube sponge                  <= 62 triangles
#   weed    1..3  kelp, seagrass, red algae                                                 <= 30 triangles
#   clam    1     giant clam with a blue mantle                                             <= 40 triangles
#   urchin  1     sea urchin                                                                <= 32 triangles
#   rock    1..2  boulder with a cushion of algae                                           <= 30 triangles
# The random numbers depend only on kind and variant.
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
KIND = str(globals().get("KIND", os.environ.get("NEULAND_KIND", "coral")))
VARIANT = int(globals().get("VARIANT", os.environ.get("NEULAND_VARIANT", 1)))
COUNT = {"coral": 5, "weed": 3, "clam": 1, "urchin": 1, "rock": 2}
if not 1 <= VARIANT <= COUNT.get(KIND, 0):
    raise ValueError("unknown KIND or VARIANT: %s %d" % (KIND, VARIANT))
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty = kit["Part"], kit["material"], kit["empty"]

TAU = 2 * math.pi
bpy.context.scene.name = "reef_%s_%d" % (KIND, VARIANT)
col = kit["fresh_collection"]("modell")
CORAL = (("#e8765c", "#ffc0a4"), ("#d8a83c", "#f2d478"), ("#a850b4", "#d488dc"), ("#4ca896", "#90dcc4"), ("#e0902c", "#5c2c18"))
koralle = CORAL[VARIANT - 1] if KIND == "coral" else CORAL[0]
tang = (("#5c7a2c", "#94ac48"), ("#3c9450", "#74c46c"), ("#a03c48", "#d06c68"))[(VARIANT - 1) % 3]
for name, hexc in {"koralle": koralle[0], "koralle_hell": koralle[1], "tang": tang[0], "tang_hell": tang[1], "schale": "#e4d8c0",
                   "schale_dunkel": "#b8a488", "mantel": "#2c8cc8", "igel": "#3a2850", "igel_hell": "#6c4c8c", "stein": "#7c8480",
                   "stein_hell": "#a0a69c", "algen": "#5c8c40", "algen_hell": "#84b058"}.items():
    material(name, hexc)

rng = random.Random("%s%d" % (KIND, VARIANT))
body = Part()
bm = body.bm


def face(points, mat):
    bm.faces.new([bm.verts.new(p) for p in points]).material_index = body._mi(mat)


def arm(a, b, r0, r1, n, mats, cap=None):
    """A branch from a to b with n sides; r1 = 0 ends in a point."""
    d = [b[k] - a[k] for k in range(3)]
    l = math.sqrt(sum(c * c for c in d))
    d = [c / l for c in d]
    u = (-d[1], d[0], 0.0) if abs(d[2]) < 0.95 else (1.0, 0.0, 0.0)
    q = math.sqrt(sum(c * c for c in u))
    u = [c / q for c in u]
    v = (d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0])

    def ring(c, r):
        return [tuple(c[i] + r * (math.cos(TAU * k / n) * u[i] + math.sin(TAU * k / n) * v[i]) for i in range(3)) for k in range(n)]
    lo = ring(a, r0)
    if r1 <= 0:
        for k in range(n):
            face([lo[k], lo[(k + 1) % n], b], mats[k % len(mats)])
        return
    hi = ring(b, r1)
    for k in range(n):
        face([lo[k], lo[(k + 1) % n], hi[(k + 1) % n], hi[k]], mats[k % len(mats)])
    if cap:
        face(hi, cap)


def dome(c, rx, ry, h, n, mats, rough=0.1):
    """Half a ball: a rim on the ground, a ring above it, a top. mats = (side a, side b, top a, top b)."""
    rings = []
    for f, z in ((1.0, -0.05), (0.80, 0.62)):
        rings.append([bm.verts.new((c[0] + rx * f * rng.uniform(1 - rough, 1 + rough) * math.cos(TAU * (k + 0.5 * len(rings)) / n),
                                    c[1] + ry * f * rng.uniform(1 - rough, 1 + rough) * math.sin(TAU * (k + 0.5 * len(rings)) / n),
                                    c[2] + h * z * (rng.uniform(1 - rough, 1 + rough) if z > 0 else 1.0))) for k in range(n)])
    top = bm.verts.new((c[0], c[1], c[2] + h))
    for k in range(n):
        j = (k + 1) % n
        bm.faces.new((rings[0][k], rings[0][j], rings[1][k])).material_index = body._mi(mats[0])
        bm.faces.new((rings[0][j], rings[1][j], rings[1][k])).material_index = body._mi(mats[1])
        bm.faces.new((rings[1][k], rings[1][j], top)).material_index = body._mi(mats[2 + k % 2])


if KIND == "coral":
    if VARIANT == 1:
        # Staghorn: branches from one foot, each with a pale tip and most with a fork
        for k in range(6):
            a, lean = TAU * (k + rng.uniform(-0.2, 0.2)) / 6, rng.uniform(0.26, 0.42)
            h = rng.uniform(0.38, 0.6)
            knee = (lean * math.cos(a), lean * math.sin(a), h)
            arm((0.05 * math.cos(a), 0.05 * math.sin(a), 0.0), knee, 0.075, 0.05, 3, ["koralle"])
            for s in ((-0.5, 0.6) if k < 4 else (0.1,)):
                b = a + s
                arm(knee, (knee[0] + 0.2 * math.cos(b), knee[1] + 0.2 * math.sin(b), h + rng.uniform(0.2, 0.34)), 0.055, 0.0, 2 if k % 2 else 3, ["koralle_hell", "koralle"])
    elif VARIANT == 2:
        # Brain coral: a big dome and a small one, grooves as stripes of two colours
        dome((-0.05, 0.0, 0.0), 0.5, 0.44, 0.44, 8, ("koralle", "koralle_hell", "koralle_hell", "koralle"), 0.05)
        dome((0.44, 0.28, 0.0), 0.2, 0.2, 0.2, 5, ("koralle", "koralle_hell", "koralle_hell", "koralle"), 0.06)
    elif VARIANT == 3:
        # Sea fan: two lattices at an angle, ribs light and dark in turn, notches between them
        for turn, r, dx, n in ((0.2, 0.78, 0.0, 7), (1.4, 0.55, 0.12, 5)):
            c, s = math.cos(turn), math.sin(turn)
            foot = (dx, 0.0, 0.0)
            for k in range(n):
                a0, a1 = 0.35 + 2.45 * k / n, 0.35 + 2.45 * (k + 1) / n
                am, rr = (a0 + a1) / 2, r * rng.uniform(0.88, 1.08)

                def at(w, q, bulge=0.0):
                    return (dx + c * q * math.cos(w) - s * bulge, s * q * math.cos(w) + c * bulge, 0.06 + q * math.sin(w))
                face([foot, at(a0 + 0.03, rr * 0.72), at(am, rr, 0.07)], "koralle")
                face([foot, at(am, rr, 0.07), at(a1 - 0.03, rr * 0.72)], "koralle_hell")
            arm((dx, 0.0, -0.05), (dx, 0.0, 0.14), 0.05, 0.03, 3, ["koralle"])
    elif VARIANT == 4:
        # Table coral: a stem and two uneven plates with a pale edge
        for (x, y, z, r), n in (((0.0, 0.0, 0.46, 0.56), 8), ((0.32, -0.24, 0.24, 0.3), 6)):
            arm((x * 0.6, y * 0.6, -0.05), (x, y, z - 0.03), 0.12 if n == 8 else 0.07, 0.05, 3, ["koralle"])
            rim = []
            for k in range(n):
                a, f = TAU * k / n, r * rng.uniform(0.82, 1.1)
                rim.append((x + f * math.cos(a), y + f * math.sin(a), z + rng.uniform(0.02, 0.08)))
            for k in range(n):
                j = (k + 1) % n
                mid = [(x + 0.66 * (p[0] - x), y + 0.66 * (p[1] - y), z + 0.01) for p in (rim[k], rim[j])]
                face([mid[0], rim[k], rim[j], mid[1]], "koralle_hell")
            face([(x + 0.66 * (p[0] - x), y + 0.66 * (p[1] - y), z + 0.01) for p in rim], "koralle")
    else:
        # Tube sponge: a bunch of tubes with dark mouths
        for x, y, h, r in ((0.0, 0.0, 0.78, 0.13), (0.2, 0.1, 0.55, 0.11), (-0.16, 0.16, 0.48, 0.11), (-0.06, -0.2, 0.62, 0.1)):
            arm((x * 0.5, y * 0.5, -0.04), (x * 1.5, y * 1.5, h), r * 0.7, r, 4, ["koralle"], cap="koralle_hell")
elif KIND == "weed":
    if VARIANT == 1:
        # Kelp: long ribbons that twist on the way up
        for k in range(5):
            a, h = TAU * (k + rng.uniform(-0.3, 0.3)) / 5, rng.uniform(0.85, 1.35)
            x, y, turn = 0.14 * math.cos(a), 0.14 * math.sin(a), rng.uniform(0, math.pi)
            row = []
            for q in range(4):
                t = q / 3
                w = (0.05, 0.10, 0.08, 0.0)[q]
                cx, cy = x * (1 + 1.1 * t) + 0.06 * math.sin(3.0 * t + a), y * (1 + 1.1 * t) + 0.06 * math.cos(2.6 * t + a)
                b = turn + 1.1 * t
                row.append(((cx - w * math.cos(b), cy - w * math.sin(b), h * t - 0.03), (cx + w * math.cos(b), cy + w * math.sin(b), h * t - 0.03)))
            for q in range(3):
                mat = "tang_hell" if (q + k) % 2 else "tang"
                face([row[q][0], row[q][1], row[q + 1][1], row[q + 1][0]] if q < 2 else [row[q][0], row[q][1], row[q + 1][0]], mat)
    elif VARIANT == 2:
        # Seagrass: a loose tuft of narrow blades, each with one bend
        for k in range(10):
            a, r, h = TAU * k / 10 + rng.uniform(-0.3, 0.3), rng.uniform(0.04, 0.34), rng.uniform(0.4, 0.72)
            x, y, b, w = r * math.cos(a), r * math.sin(a), rng.uniform(0, math.pi), 0.035
            dx, dy = w * math.cos(b), w * math.sin(b)
            lx, ly = 0.12 * math.cos(a), 0.12 * math.sin(a)
            mat = "tang_hell" if k % 2 else "tang"
            p, q = (x - dx + lx * 0.3, y - dy + ly * 0.3, h * 0.55), (x + dx + lx * 0.3, y + dy + ly * 0.3, h * 0.55)
            face([(x - dx, y - dy, -0.03), (x + dx, y + dy, -0.03), q, p], mat)
            face([p, q, (x + lx, y + ly, h)], mat)
    else:
        # Red algae: a low bush of forked leaves
        for k in range(7):
            a, l, h = TAU * (k + rng.uniform(-0.2, 0.2)) / 7, rng.uniform(0.28, 0.42), rng.uniform(0.28, 0.5)
            c, s, w = math.cos(a), math.sin(a), 0.1
            left, right = (0.6 * l * c - w * s, 0.6 * l * s + w * c, h * 0.7), (0.6 * l * c + w * s, 0.6 * l * s - w * c, h * 0.7)
            face([(0.03 * c, 0.03 * s, -0.02), right, left], "tang")
            for q, side in ((left, 1), (right, -1)):
                face([(0.6 * l * c, 0.6 * l * s, h * 0.66), q, (l * c - side * 0.13 * s, l * s + side * 0.13 * c, h)], "tang_hell" if side > 0 else "tang")
elif KIND == "clam":
    # Giant clam: two ribbed shells gaping upwards, the mantle between them
    n = 5
    for side in (-1, 1):
        rim, low = [], []
        for k in range(n + 1):
            t = -1 + 2 * k / n
            x, wave = 0.42 * t, 0.07 if k % 2 else -0.02
            z = 0.34 - 0.22 * t * t + wave
            rim.append((x, side * (0.22 - 0.10 * t * t + 0.6 * wave), z))
            low.append((x * 0.72, side * 0.10 * (1 - 0.5 * t * t), -0.02))
        for k in range(n):
            face([low[k], low[k + 1], rim[k + 1], rim[k]], "schale" if k % 2 else "schale_dunkel")
            face([rim[k], rim[k + 1], (0.36 * (-1 + 2 * (k + 0.5) / n), 0.0, 0.17)], "mantel")
elif KIND == "urchin":
    dome((0.0, 0.0, 0.0), 0.12, 0.12, 0.17, 4, ("igel", "igel", "igel", "igel_hell"), 0.02)
    for k in range(16):
        up = rng.uniform(0.15, 1.35)
        a = TAU * k * 0.381966
        d = (math.cos(a) * math.cos(up), math.sin(a) * math.cos(up), math.sin(up))
        w = 0.03
        face([(0.09 * d[0] - w * math.sin(a), 0.09 * d[1] + w * math.cos(a), 0.05 + 0.09 * d[2]),
              (0.09 * d[0] + w * math.sin(a), 0.09 * d[1] - w * math.cos(a), 0.05 + 0.09 * d[2]),
              (0.32 * d[0], 0.32 * d[1], 0.05 + 0.32 * d[2])], "igel_hell" if k % 3 == 0 else "igel")
else:
    if VARIANT == 1:
        dome((0.0, 0.0, 0.0), 0.5, 0.4, 0.42, 6, ("stein", "stein_hell", "algen", "algen_hell"), 0.2)
    else:
        dome((-0.1, 0.05, 0.0), 0.38, 0.34, 0.55, 5, ("stein", "stein_hell", "algen", "algen_hell"), 0.22)
        dome((0.34, -0.14, 0.0), 0.24, 0.2, 0.22, 4, ("stein_hell", "stein", "algen_hell", "algen"), 0.2)

root = empty("reef", (0, 0, 0), col)
body.finish(KIND, (0, 0, 0), col, root)
