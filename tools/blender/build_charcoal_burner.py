# Charcoal burner (2x2 tiles = 10 x 10 m, devlog 083) for art/models/charcoal_burner.blend. Run in Blender:
#   exec(open("tools/blender/build_charcoal_burner.py").read(), {"__name__": "build"})
#
# In the middle the kiln: a mound of wood under earth and turf, smouldering through vents, with an opening at the front where the
# billets show, and a ladder. Back right the hut of the burner, a cone of poles under turf; front left cords of wood, front right the
# finished charcoal in a heap, in baskets and sacks. The burner pokes the kiln with a pole.
# Clip "schwelen" (drive work): the burner pokes, thin smoke rises from the vents. At phase 0 no smoke is in the air: that is where
# the clip stands when the buffer is full.
# Clip "spiel" (drive time): the kiln breathes in, coughs three times, and thick dark clouds burst out of the top; the lid hops.
#
# Convention for buildings: the footprint is x in [0, W], y in [-H, 0]; the front looks towards -y.
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "charcoal_burner"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "boden": "#6e6250", "russ": "#3c3631", "erde": "#6b5238", "erde_dunkel": "#5e4831", "gras": "#6c8a44", "gras_dunkel": "#61803f",
    "stein": "#8a8478", "rinde": "#6e5136", "rinde_hell": "#8a6a46", "hirnholz": "#c9a06a", "kohle": "#24211f", "kohle_hell": "#3e3a38",
    "glut": "#ff7a2a", "loch": "#15100c", "holz": "#a07f52", "holz_dunkel": "#5c4230", "korb": "#b08a50", "sack": "#b8a47c", "eisen": "#3a3632",
    "haut": "#d8a080", "kittel": "#5a6678", "hose": "#4a3c30", "hut": "#3a2e24", "rauch": "#dcdad4", "rauch_dunkel": "#6a6662",
}.items():
    material(name, hexc)

rng = random.Random("charcoal_burner")
body = Part()
B = body.box
KX, KY, KR, KH = 4.15, -4.35, 2.95, 2.75  # kiln: middle, radius, height


def pole(part, a, b, r, mat, n=5, end=None):
    """Round wood from a to b in any direction."""
    d = [b[i] - a[i] for i in range(3)]
    l = math.sqrt(sum(v * v for v in d))
    d = [v / l for v in d]
    u = (0.0, 0.0, 1.0) if abs(d[2]) < 0.9 else (1.0, 0.0, 0.0)
    s = [d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0]]
    m = math.sqrt(sum(v * v for v in s))
    s = [v / m for v in s]
    t = [d[1] * s[2] - d[2] * s[1], d[2] * s[0] - d[0] * s[2], d[0] * s[1] - d[1] * s[0]]
    rings = [[tuple(p[i] + r * (math.cos(2 * math.pi * k / n) * s[i] + math.sin(2 * math.pi * k / n) * t[i]) for i in range(3)) for k in range(n)] for p in (a, b)]
    part.loft(rings, [mat] * n, cap0=end or mat, cap1=end or mat)


# Yard: bare ground, black with soot around the kiln and the heap
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.08), "boden")
for cx, cy, r in ((KX, KY, 3.55), (7.8, -7.7, 1.8)):
    body.prism((cx, cy, 0.09), "Z", r, 0.03, 14, "russ")

# Ring of stones at the foot of the kiln
for k in range(16):
    a = 2 * math.pi * (k + 0.5) / 16
    if abs((a - 1.5 * math.pi + math.pi) % (2 * math.pi) - math.pi) < 0.3:
        continue  # the opening
    r = KR + 0.12
    x, y, s = KX + r * math.cos(a), KY + r * math.sin(a), rng.uniform(0.2, 0.3)
    body.frustum((x, y, 0.05), (s, s * 0.85), (x, y, 0.3 + 0.12 * rng.random()), (s * 0.65, s * 0.6), "stein")

# The hut: a cone of poles under turf, the tips stick out at the top; a low door towards the front
HX, HY, HR, HH = 8.05, -2.0, 1.6, 3.1
n = 9
rings = []
for f, z in ((1.0, 0.05), (0.74, 0.28 * HH), (0.42, 0.6 * HH), (0.12, 0.93 * HH)):
    rings.append([body.bm.verts.new((HX + HR * f * rng.uniform(0.95, 1.05) * math.cos(2 * math.pi * k / n), HY + HR * f * rng.uniform(0.95, 1.05) * math.sin(2 * math.pi * k / n), z)) for k in range(n)])
for lo, hi in zip(rings, rings[1:]):
    for k in range(n):
        j = (k + 1) % n
        body.bm.faces.new((lo[k], lo[j], hi[j], hi[k])).material_index = body._mi(rng.choice(("gras", "gras_dunkel", "gras_dunkel", "erde")))
body.bm.faces.new(rings[-1]).material_index = body._mi("erde_dunkel")
for k in range(6):
    a = 2 * math.pi * k / 6 + 0.3
    pole(body, (HX - 0.10 * math.cos(a), HY - 0.10 * math.sin(a), 0.86 * HH), (HX + 0.3 * math.cos(a), HY + 0.3 * math.sin(a), HH + rng.uniform(0.2, 0.5)), 0.05, "rinde", 4)
B((HX - 0.48, HY - HR - 0.02, 0.05), (HX + 0.48, HY - 0.6, 1.35), "holz_dunkel")  # porch
B((HX - 0.34, HY - HR - 0.06, 0.08), (HX + 0.34, HY - HR + 0.05, 1.2), "loch")
for s in (-1, 1):
    pole(body, (HX + s * 0.46, HY - HR - 0.05, 0.05), (HX + s * 0.40, HY - HR - 0.05, 1.35), 0.07, "rinde_hell", 5, "hirnholz")
pole(body, (HX - 0.62, HY - HR - 0.05, 1.38), (HX + 0.62, HY - HR - 0.05, 1.38), 0.08, "rinde_hell", 5, "hirnholz")

# Cords of wood, front left: two rows of billets between stakes
for row, y in enumerate((-9.05, -8.0)):
    for lvl in range(3 - row):
        for k in range(7 - (lvl % 2)):
            r = 0.17
            x = 0.75 + 0.17 * (lvl % 2) + 0.36 * k
            pole(body, (x, y - 0.45, 0.27 + lvl * 0.31), (x, y + 0.45, 0.27 + lvl * 0.31), r * rng.uniform(0.9, 1.05), "rinde" if rng.random() < 0.6 else "rinde_hell", 5, "hirnholz")
    for x in (0.5, 3.18):
        pole(body, (x, y, 0.05), (x, y, 1.35), 0.06, "holz_dunkel", 4)
# Chopping block with an axe
body.prism((4.35, -8.75, 0.35), "Z", 0.32, 0.3, 8, "rinde")
body.prism((4.35, -8.75, 0.66), "Z", 0.29, 0.02, 8, "hirnholz")
body.beam((4.35, -8.75, 0.7), (4.75, -8.95, 1.25), 0.03, "holz")
B((4.22, -8.83, 0.64), (4.46, -8.69, 0.84), "eisen")


def coal(cx, cy, r, h, z0=0.08, m=8):
    """A heap of charcoal"""
    rs = []
    for f, z in ((1.0, 0.0), (0.72, 0.5), (0.3, 0.95)):
        rs.append([body.bm.verts.new((cx + r * f * rng.uniform(0.82, 1.1) * math.cos(2 * math.pi * k / m), cy + r * f * rng.uniform(0.82, 1.1) * math.sin(2 * math.pi * k / m), z0 + h * z * rng.uniform(0.85, 1.1))) for k in range(m)])
    for lo, hi in zip(rs, rs[1:]):
        for k in range(m):
            j = (k + 1) % m
            for tri in ((lo[k], lo[j], hi[j]), (lo[k], hi[j], hi[k])):
                body.bm.faces.new(tri).material_index = body._mi("kohle_hell" if rng.random() < 0.35 else "kohle")
    body.bm.faces.new(rs[-1]).material_index = body._mi("kohle_hell")


# Charcoal, front right: the heap, two full baskets, two sacks
coal(7.85, -7.6, 1.3, 0.95, m=9)
for x, y in ((9.1, -5.95), (6.2, -9.1)):
    body.prism((x, y, 0.36), "Z", 0.3, 0.3, 8, "korb", r1=0.4)
    coal(x, y, 0.36, 0.28, 0.62, 6)
for x, y, h in ((8.75, -8.75, 0.95), (9.25, -8.1, 0.82)):
    body.loft([[(x + r * math.cos(k * math.pi / 3 + 0.4), y + 0.8 * r * math.sin(k * math.pi / 3 + 0.4), 0.08 + z * h) for k in range(6)] for z, r in ((0.0, 0.3), (0.35, 0.38), (0.8, 0.27), (0.9, 0.1), (1.06, 0.19))],
              ["sack"] * 6, cap0="sack", cap1="kohle")
# Rake and shovel lean at the hut
pole(body, (6.55, -2.55, 0.08), (6.95, -1.95, 1.9), 0.035, "holz", 4)
B((6.3, -2.7, 0.08), (6.8, -2.58, 0.2), "eisen")

root = empty("charcoal_burner", (0, 0, 0), col)
body.finish("haus", (0, 0, 0), col, root)

# --- The kiln: its own part, it coughs -------------------------------------------------------------------------------------
p = Part()
PROFILE = ((1.0, 0.0), (0.97, 0.22), (0.82, 0.52), (0.58, 0.78), (0.30, 0.95), (0.17, 1.0))
n = 14
rings = [[p.bm.verts.new((KX + KR * f * rng.uniform(0.97, 1.03) * math.cos(2 * math.pi * k / n), KY + KR * f * rng.uniform(0.97, 1.03) * math.sin(2 * math.pi * k / n), 0.05 + KH * z)) for k in range(n)] for f, z in PROFILE]
FRONT = (10, 11)  # these two sides look to the front: there the mantle is open at the bottom
for lvl, (lo, hi) in enumerate(zip(rings, rings[1:])):
    for k in range(n):
        j = (k + 1) % n
        if lvl < 2 and k in FRONT:
            m = "loch"
        elif lvl < 2:
            m = rng.choice(("gras", "gras_dunkel"))
        elif lvl == 2:
            m = "gras_dunkel" if k % 5 == 1 else rng.choice(("erde", "erde_dunkel"))
        else:
            m = rng.choice(("erde", "erde_dunkel")) if lvl == 3 else "russ"
        p.bm.faces.new((lo[k], lo[j], hi[j], hi[k])).material_index = p._mi(m)
p.bm.faces.new(rings[-1]).material_index = p._mi("loch")
p.bm.faces.new(rings[0][::-1]).material_index = p._mi("erde_dunkel")
# Billets standing in the opening, embers between them
for k in range(6):
    a = 1.5 * math.pi + (k - 2.5) * 0.135
    pole(p, (KX + (KR + 0.05) * math.cos(a), KY + (KR + 0.05) * math.sin(a), 0.08), (KX + KR * 0.83 * math.cos(a), KY + KR * 0.83 * math.sin(a), 1.35 + 0.12 * (k % 2)), 0.15, "rinde" if k % 2 else "rinde_hell", 5, "hirnholz")
for k in range(5):
    a = 1.5 * math.pi + (k - 2) * 0.135
    x, y = KX + KR * 0.955 * math.cos(a), KY + KR * 0.955 * math.sin(a)
    p.frustum((x, y, 0.1), (0.07, 0.07), (x, y + 0.12, 0.75), (0.04, 0.04), "glut")
# Vents: dark holes with a glow, around the shoulder
VENTS = [2 * math.pi * k / 7 + 0.25 for k in range(7)]
for a in VENTS:
    x, y, z = KX + KR * 0.80 * math.cos(a), KY + KR * 0.80 * math.sin(a), 0.05 + KH * 0.56
    p.prism((x, y, z), "Z", 0.17, 0.09, 6, "loch")
    p.prism((x, y, z + 0.085), "Z", 0.1, 0.02, 5, "glut")
# Ladder up the right side
for s in (-1, 1):
    pole(p, (KX + 3.15, KY + 0.9 + s * 0.24, 0.1), (KX + 1.0, KY + 0.3 + s * 0.2, KH + 0.25), 0.05, "holz", 4)
for k in range(6):
    t = 0.1 + 0.15 * k
    c = (KX + 3.15 - 2.15 * t, KY + 0.9 - 0.6 * t, 0.1 + (KH + 0.15) * t)
    pole(p, (c[0], c[1] - 0.24, c[2]), (c[0], c[1] + 0.24, c[2]), 0.035, "holz_dunkel", 4)
kiln = p.finish("meiler", (KX, KY, 0.05), col, root)
p = Part()
p.prism((KX, KY, KH + 0.10), "Z", 0.62, 0.06, 7, "stein", r1=0.54)
lid = p.finish("deckel", (KX - 0.45, KY, KH + 0.06), col, kiln)


def puff(name, at, r, mat):
    q = Part()
    q.loft([[(s * r * math.cos(0.4 * math.pi * k), s * r * math.sin(0.4 * math.pi * k), z * r) for k in range(5)] for z, s in ((-0.75, 0.4), (-0.25, 1.0), (0.35, 1.0), (0.8, 0.45))],
           [mat] * 5, cap0=mat, cap1=mat)
    ob = q.finish(name, (0, 0, 0), col, root)
    ob.location = at
    ob["pivot"] = list(at)
    return ob


# --- The burner, beside the opening, with his pole ------------------------------------------------------------------------------
MX, MY = 5.95, -7.7
p = Part()
for s in (-1, 1):
    p.frustum((MX + s * 0.16, MY, 0.08), (0.11, 0.13), (MX + s * 0.13, MY, 0.8), (0.13, 0.14), "hose")
p.frustum((MX, MY, 0.75), (0.3, 0.2), (MX, MY, 1.45), (0.32, 0.2), "kittel")
p.prism((MX, MY, 1.66), "Z", 0.17, 0.17, 6, "haut")
p.prism((MX, MY, 1.81), "Z", 0.36, 0.03, 8, "hut")
p.prism((MX, MY, 1.94), "Z", 0.2, 0.12, 6, "hut", r1=0.15)
man = p.finish("koehler", (MX, MY, 0.08), col, root)
p = Part()
TIP = (KX + 1.35, KY - 2.05, 1.05)
for s in (-1, 1):
    pole(p, (MX + s * 0.3, MY, 1.35), (MX - 0.12 + s * 0.14, MY + 0.52, 1.12), 0.085, "kittel", 5)
pole(p, (MX + 0.12, MY - 0.5, 1.24), TIP, 0.04, "holz", 5)
arms = p.finish("stange", (MX, MY, 1.3), col, man)

# Thin smoke from three of the vents, one after the other
THIN = []
for i, k in enumerate((1, 3, 5, 0)):
    a = VENTS[k]
    THIN.append((puff("rauch.%d" % i, (KX + KR * 0.8 * math.cos(a), KY + KR * 0.8 * math.sin(a), KH * 0.6 + 0.1), 0.34, "rauch"), 0.02 + 0.14 * i, a))
LIFE = 0.5


def age(t, start, life):
    a = (t - start) / life
    return a if 0.0 < a < 1.0 else None


def swell(a, top):
    if a is None:
        return -0.99
    s = min(a / 0.2, 1.0) * (0.45 + 0.55 * a) if a < 0.65 else (0.45 + 0.55 * a) * (1.0 - (a - 0.65) / 0.35)
    return max(0.01, s * top) - 1.0


tracks = []
for ob, start, a0 in THIN:
    for ax in range(3):
        tracks.append((ob, "scale", ax, (lambda st: lambda t: swell(age(t, st, LIFE), 1.7))(start)))
    tracks.append((ob, "location", 2, (lambda st: lambda t: 2.3 * (age(t, st, LIFE) or 0.0))(start)))
    tracks.append((ob, "location", 0, (lambda st: lambda t: 0.8 * (age(t, st, LIFE) or 0.0) ** 1.5)(start)))
push = lambda t: 0.5 - 0.5 * math.cos(4 * math.pi * t)  # noqa: E731 - two pokes per cycle
tracks.append((arms, "location", 0, lambda t: -0.08 * push(t)))
tracks.append((arms, "location", 1, lambda t: 0.30 * push(t)))
tracks.append((man, "rotation_euler", 0, lambda t: -0.10 * push(t)))
animate("schwelen", 60, tracks)

# The cough: a deep breath, three coughs, each with two thick clouds
COUGH = (0.30, 0.40, 0.50)
THICK = []
for i, c in enumerate(COUGH):
    for s in (0, 1):
        THICK.append((puff("husten.%d" % (2 * i + s), (KX, KY, KH + 0.15), 0.42 - 0.05 * s, "rauch_dunkel"), c + 0.012 * s, (0.9 - 0.5 * i) * (1 if s else -0.7), 0.25 * (i - 1) + 0.3 * s))


def bump(t, c, w):
    u = (t - c) / w
    return math.sin(math.pi * u) if 0.0 < u < 1.0 else 0.0


def breath(t):
    return 0.055 * (0.5 - 0.5 * math.cos(math.pi * min(max((t - 0.06) / 0.2, 0.0), 1.0))) * (1.0 if t < 0.30 else max(0.0, 1.0 - (t - 0.30) / 0.02))


def height(t):
    return breath(t) - sum(0.10 * bump(t, c, 0.045) - 0.04 * bump(t, c + 0.045, 0.04) for c in COUGH)


tracks = [(kiln, "scale", 2, height), (kiln, "scale", 0, lambda t: -0.45 * height(t)), (kiln, "scale", 1, lambda t: -0.45 * height(t)),
          (lid, "location", 2, lambda t: sum(0.42 * bump(t, c + 0.008, 0.06) for c in COUGH)),
          (lid, "rotation_euler", 1, lambda t: -sum(0.75 * bump(t, c + 0.008, 0.06) for c in COUGH))]
for ob, start, dx, dy in THICK:
    life = 0.36
    for ax in range(3):
        tracks.append((ob, "scale", ax, (lambda st: lambda t: swell(age(t, st, life), 2.5))(start)))
    tracks.append((ob, "location", 2, (lambda st: lambda t: 3.4 * (age(t, st, life) or 0.0) ** 0.7)(start)))
    tracks.append((ob, "location", 0, (lambda st, d: lambda t: (d + 0.6) * (age(t, st, life) or 0.0))(start, dx)))
    tracks.append((ob, "location", 1, (lambda st, d: lambda t: d * (age(t, st, life) or 0.0))(start, dy)))
animate("spiel", 144, tracks)
bpy.context.scene.frame_set(0)
