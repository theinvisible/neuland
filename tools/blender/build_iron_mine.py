# Iron mine (2x2 tiles = 10 x 10 m, devlog 082) for art/models/iron_mine.blend. Run in Blender:
#   exec(open("tools/blender/build_iron_mine.py").read(), {"__name__": "build"})
#
# At the back, where the mountain begins (the game turns the mine towards its deposit), a mass of rock with rusty veins and a timbered
# adit in it. A track leads out of it to the heap of ore at the front left; at the front right the hut of the miners, in between
# pit props, tools and a lantern.
# Clip "foerdern" (drive work, once per unit of ore): the tub waits in the mountain, rolls out full, tips its load onto the heap and
# rolls back empty. Clip "spiel" (drive time): a bat flutters out of the adit, does a round over the yard and slips in again.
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

bpy.context.scene.name = "iron_mine"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "boden": "#8f8270", "schotter": "#7d7266", "fels": "#857a6c", "fels_hell": "#9a9084", "fels_dunkel": "#6c6258",
    "erz": "#a44a26", "erz_hell": "#d08a54", "erz_dunkel": "#57403c", "stollen": "#17120e", "balken": "#6b4a2b", "balken_hell": "#8a6238",
    "holz": "#a07f52", "holz_dunkel": "#5c4128", "dach": "#7c6a50", "dach_first": "#5e4e3a", "tuer": "#3e2a1a", "glas": "#e8c874",
    "eisen": "#3a3632", "schiene": "#6a6058", "licht": "#ffd070", "fledermaus": "#2c2430", "fluegel": "#4a3c50",
}.items():
    material(name, hexc)

rng = random.Random("iron_mine")
body = Part()
B = body.box


def rock(part, cx, cy, hx, hy, z0, h, n, mats, top=0.5, lean=(0.0, 0.0), rough=0.16):
    """A block of rock in the rectangle (cx +- hx, cy +- hy): wide at the foot, with a tilted top. `mats` in turn, the last one on top."""
    turn = rng.uniform(0, 2 * math.pi)
    rings = []
    for f, z in ((1.0, 0.0), (0.92, 0.5), (top, 1.0)):
        ring = []
        for k in range(n):
            a = turn + 2 * math.pi * (k + rng.uniform(-0.2, 0.2)) / n
            c, s = math.cos(a), math.sin(a)
            g = f * (1.0 - rng.uniform(0.0, rough)) / max(abs(c), abs(s)) ** 0.6  # between a circle and the rectangle
            x, y = min(max(g * c, -1), 1), min(max(g * s, -1), 1)
            up = z0 + h * z * (rng.uniform(0.82, 1.0) if z > 0 else 1.0)
            ring.append(part.bm.verts.new((cx + hx * x + lean[0] * z, cy + hy * y + lean[1] * z, up)))
        rings.append(ring)
    for level in (0, 1):
        for k in range(n):
            j = (k + 1) % n
            part.bm.faces.new((rings[level][k], rings[level][j], rings[level + 1][j], rings[level + 1][k])).material_index = part._mi(mats[(k + 2 * level) % (len(mats) - 1)])
    part.bm.faces.new(rings[2]).material_index = part._mi(mats[-1])


TX, TW, TH = 4.1, 1.05, 2.35  # adit: middle, half width, height
FRONT = -4.35                 # ... and its mouth

# Yard
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.08), "boden")
B((TX - 1.2, -9.2, 0.08), (TX + 1.2, FRONT, 0.12), "schotter")

def crag(cx, cy, hx, hy, z0, h, n, peak=(0.0, 0.0), veins=2):
    """A jagged mass of rock in the rectangle (cx +- hx, cy +- hy): ledges of uneven height up to a broken ridge. `veins` facets
    show ore."""
    steps = ((1.0, 0.0), (0.97, 0.26), (0.80, 0.34), (0.74, 0.62), (0.52, 0.72), (0.30, 0.97))  # steep faces and ledges in turn
    turn = rng.uniform(0, 2 * math.pi)
    wob = [rng.uniform(-0.28, 0.28) for _ in range(n)]
    tall = [rng.uniform(0.78, 1.08) for _ in range(n)]
    rings = []
    for f, z in steps:
        ring = []
        for k in range(n):
            a = turn + 2 * math.pi * (k + wob[k] + rng.uniform(-0.08, 0.08)) / n
            c, q = math.cos(a), math.sin(a)
            g = f * rng.uniform(0.84, 1.04) / max(abs(c), abs(q)) ** 0.7
            x = min(max(g * c + peak[0] * z, -1), 1)
            y = min(max(g * q + peak[1] * z, -1), 1)
            ring.append(body.bm.verts.new((cx + hx * x, cy + hy * y, z0 + h * z * tall[k])))
        rings.append(ring)
    faces = []
    for lo, hi in zip(rings, rings[1:]):
        for k in range(n):
            j = (k + 1) % n
            for tri in ((lo[k], lo[j], hi[j]), (lo[k], hi[j], hi[k])):
                f = body.bm.faces.new(tri)
                f.material_index = body._mi(rng.choices(("fels", "fels_dunkel", "fels_hell"), (5, 3, 2))[0])
                faces.append(f)
    for f in rng.sample(faces[: 8 * n], veins):  # a vein: one facet and the one beside it
        f.material_index = body._mi("erz")
        faces[faces.index(f) ^ 1].material_index = body._mi(rng.choice(("erz", "erz_dunkel")))
    body.bm.faces.new(rings[-1]).material_index = body._mi("fels_hell")


# The rock: left and right of the adit, a lintel above it, outliers in front
crag(1.65, -2.25, 1.45, 2.05, 0.0, 3.5, 7, (0.15, 0.1), 2)
crag(7.35, -2.15, 2.45, 1.95, 0.0, 3.9, 9, (-0.2, 0.2), 3)
crag(4.2, -1.95, 2.7, 1.75, TH, 2.7, 9, (0.25, 0.2), 2)
crag(4.1, -0.62, 1.7, 0.36, 0.0, 3.2, 8, (0.0, -0.2), 1)  # closes the gap behind the adit
crag(2.45, -3.6, 0.72, 0.8, 0.0, 2.8, 6, (0.0, 0.2), 1)
crag(5.85, -3.5, 0.75, 0.9, 0.0, 3.0, 6, (0.0, 0.2), 1)
rock(body, 9.0, -4.6, 0.65, 0.6, 0.0, 1.2, 5, ("fels", "fels_dunkel", "fels_hell"), 0.6)
rock(body, 0.95, -4.75, 0.6, 0.55, 0.0, 1.0, 5, ("fels_dunkel", "fels", "fels_hell"), 0.6)

# The adit: dark lining, timber frames, boards above the mouth
X0, X1 = TX - TW, TX + TW
B((X0 - 0.15, FRONT + 0.15, 0.0), (X0, -0.9, TH), "stollen")
B((X1, FRONT + 0.15, 0.0), (X1 + 0.15, -0.9, TH), "stollen")
B((X0 - 0.15, FRONT + 0.15, TH), (X1 + 0.15, -0.9, TH + 0.12), "stollen")
B((X0 - 0.15, -1.05, 0.0), (X1 + 0.15, -0.9, TH), "stollen")
B((X0, FRONT + 0.2, 0.08), (X1, -0.95, 0.13), "stollen")
for y, r, m in ((FRONT, 0.17, "balken_hell"), (FRONT + 1.1, 0.13, "balken")):
    for s in (-1, 1):  # the posts lean in a little
        body.beam((TX + s * (TW - 0.02), y, 0.05), (TX + s * (TW - 0.16), y, TH - 0.12), r, m)
    B((X0 - 0.3, y - r, TH - 0.14), (X1 + 0.3, y + r, TH + 0.2), m)
for s in (-1, 1):  # braces
    body.beam((TX + s * (TW - 0.2), FRONT, TH - 0.75), (TX + s * (TW - 0.75), FRONT, TH - 0.1), 0.07, "balken")
B((X0 - 0.2, FRONT - 0.1, TH + 0.2), (X1 + 0.2, FRONT + 0.5, TH + 0.3), "holz_dunkel")
for k in range(5):
    x = X0 - 0.1 + k * (2 * TW + 0.2) / 5
    B((x + 0.03, FRONT - 0.04, TH + 0.3), (x + (2 * TW + 0.2) / 5 - 0.03, FRONT + 0.06, TH + 0.62 + 0.07 * (k % 2)), "holz")
# Crossed picks on the boards
body.beam((TX - 0.35, FRONT - 0.07, TH + 0.33), (TX + 0.3, FRONT - 0.07, TH + 0.66), 0.03, "balken")
body.beam((TX + 0.35, FRONT - 0.07, TH + 0.33), (TX - 0.3, FRONT - 0.07, TH + 0.66), 0.03, "balken")
# Lantern on a hook at the right post
body.beam((X1 + 0.05, FRONT - 0.15, TH - 0.2), (X1 + 0.05, FRONT - 0.5, TH - 0.2), 0.03, "eisen")
B((X1 - 0.07, FRONT - 0.6, TH - 0.62), (X1 + 0.17, FRONT - 0.38, TH - 0.3), "licht")
B((X1 - 0.1, FRONT - 0.63, TH - 0.3), (X1 + 0.2, FRONT - 0.35, TH - 0.24), "eisen")
B((X1 - 0.1, FRONT - 0.63, TH - 0.68), (X1 + 0.2, FRONT - 0.35, TH - 0.62), "eisen")

# Track: sleepers, two rails, a stop at the end
for k in range(12):
    y = -8.5 + k * 0.62
    B((TX - 0.62, y - 0.11, 0.1), (TX + 0.62, y + 0.11, 0.19), "holz_dunkel")
for s in (-1, 1):
    B((TX + s * 0.38 - 0.04, -8.75, 0.19), (TX + s * 0.38 + 0.04, -1.1, 0.29), "schiene")
for s in (-1, 1):
    body.beam((TX + s * 0.45, -9.1, 0.1), (TX + s * 0.45, -9.1, 0.8), 0.09, "balken")
B((TX - 0.65, -9.18, 0.5), (TX + 0.65, -9.0, 0.72), "balken_hell")

# Heap of ore beside the end of the track, where the tub tips
rock(body, 1.95, -7.75, 1.25, 1.15, 0.0, 0.95, 8, ("erz", "erz_dunkel", "erz", "erz_hell", "erz_dunkel", "erz"), 0.4)
for x, y, r, h, m in ((1.2, -7.1, 0.42, 0.75, ("erz_hell", "erz", "erz_hell")), (2.5, -8.3, 0.4, 0.7, ("erz", "erz_dunkel", "erz_hell")), (1.5, -8.45, 0.45, 0.8, ("erz_dunkel", "erz", "erz")),
                      (2.1, -7.3, 0.38, 1.25, ("erz", "erz_hell", "erz_hell")), (0.8, -8.9, 0.28, 0.4, ("erz", "erz_dunkel", "erz_hell")), (2.85, -6.85, 0.24, 0.32, ("erz_dunkel", "erz_hell", "erz"))):
    rock(body, x, y, r, r, 0.05, h, 5, m, 0.55)
# Shovel in the heap
body.beam((1.75, -8.7, 0.7), (1.25, -9.25, 1.75), 0.035, "holz")
B((1.68, -8.75, 0.45), (1.9, -8.6, 0.8), "eisen")

# Pit props, stacked beside the rock
for k, (y, z) in enumerate(((-5.55, 0.24), (-5.9, 0.24), (-6.25, 0.24), (-5.72, 0.53), (-6.08, 0.53))):
    body.prism((1.6 + 0.08 * (k % 2), y, z), "X", 0.165, 1.0, 6, "balken_hell" if k % 2 else "balken")

# Hut of the miners: log walls on a stone footing, shingle roof with the ridge along y, door to the track
HX0, HX1, HY0, HY1, HZ = 6.35, 9.35, -9.05, -6.1, 2.15
B((HX0 - 0.1, HY0 - 0.1, 0.0), (HX1 + 0.1, HY1 + 0.1, 0.35), "fels_dunkel")
for k in range(5):
    z = 0.35 + k * 0.36
    o = 0.05 if k % 2 else 0.0
    B((HX0 + o, HY0 + o, z), (HX1 - o, HY1 - o, z + 0.36), "holz" if k % 2 else "balken_hell")
for x in (HX0, HX1):
    for y in (HY0, HY1):
        B((x - 0.12, y - 0.12, 0.3), (x + 0.12, y + 0.12, HZ), "balken")
xm, ridge = (HX0 + HX1) / 2, 3.45
body.gable(HX0, HY0 + 0.05, HX1, HY1 - 0.05, HZ, ridge - 0.12, "holz", along="Y", end="holz")


def roofside(s):
    def ring(y):
        return [(xm, y, ridge), (xm + s * 1.95, y, HZ - 0.28), (xm + s * 1.95, y, HZ - 0.14), (xm, y, ridge + 0.16)]
    body.loft([ring(HY0 - 0.35), ring(HY1 + 0.35)], ["dach"] * 4, cap0="dach_first", cap1="dach_first")


roofside(-1)
roofside(1)
B((xm - 0.12, HY0 - 0.4, ridge + 0.08), (xm + 0.12, HY1 + 0.4, ridge + 0.24), "dach_first")
B((HX0 - 0.05, -7.95, 0.35), (HX0 + 0.05, -7.05, 1.95), "tuer")  # door towards the track
for y in (-8.02, -6.98):
    B((HX0 - 0.09, y - 0.07, 0.35), (HX0 + 0.02, y + 0.07, 2.05), "balken")
B((HX0 - 0.09, -8.12, 1.95), (HX0 + 0.02, -6.88, 2.1), "balken")
B((HX0 - 0.5, -7.95, 0.08), (HX0 - 0.1, -7.05, 0.24), "fels_hell")
B((7.35, HY0 - 0.05, 1.0), (8.35, HY0 + 0.05, 1.75), "glas")     # lit window to the front
for x in (7.28, 7.85, 8.42):
    B((x - 0.05, HY0 - 0.09, 0.95), (x + 0.05, HY0 + 0.02, 1.8), "balken")
B((7.2, HY0 - 0.16, 0.86), (8.5, HY0, 0.97), "balken")
B((7.2, HY0 - 0.1, 1.78), (8.5, HY0, 1.9), "balken")
# Picks and a barrel at the wall behind the hut
body.beam((6.0, -6.2, 0.1), (6.25, -6.0, 1.35), 0.035, "holz_dunkel")
body.beam((5.85, -6.25, 1.3), (6.6, -5.75, 1.3), 0.04, "eisen")
body.prism((8.9, -5.6, 0.5), "Z", 0.36, 0.42, 8, "balken_hell")
body.prism((8.9, -5.6, 0.5), "Z", 0.385, 0.06, 8, "eisen")

root = empty("iron_mine", (0, 0, 0), col)
body.finish("haus", (0, 0, 0), col, root)

# --- The tub: chassis with wheels, the tipping trough on it, the load in that ------------------------------------------
Y_IN, Y_OUT = -1.95, -7.75
p = Part()
p.box((TX - 0.36, Y_IN - 0.6, 0.45), (TX + 0.36, Y_IN + 0.6, 0.56), "holz_dunkel")
for s in (-1, 1):
    for y in (-0.38, 0.38):
        p.prism((TX + s * 0.38, Y_IN + y, 0.46), "X", 0.18, 0.05, 8, "eisen")
tub = p.finish("wagen", (TX, Y_IN, 0.3), col, root)
p = Part()
p.frustum((TX, Y_IN, 0.6), (0.3, 0.5), (TX, Y_IN, 1.15), (0.52, 0.68), "balken")
p.box((TX - 0.55, Y_IN - 0.71, 1.08), (TX + 0.55, Y_IN + 0.71, 1.17), "eisen")
PIVOT = (TX - 0.35, Y_IN, 0.62)
trough = p.finish("mulde", PIVOT, col, tub)
p = Part()
for dx, dy, r, h, m in ((-0.12, -0.28, 0.32, 0.42, ("erz", "erz_dunkel", "erz_hell")), (0.14, 0.05, 0.34, 0.5, ("erz_hell", "erz", "erz_hell")), (-0.1, 0.36, 0.28, 0.4, ("erz_dunkel", "erz", "erz"))):
    rock(p, TX + dx, Y_IN + dy, r, r, 1.05, h, 5, m, 0.55)
load = p.finish("ladung", (TX, Y_IN, 1.1), col, trough)


def ease(a, b, t):
    u = min(max((t - a) / (b - a), 0.0), 1.0)
    return u * u * (3 - 2 * u)


def travel(t):
    return (Y_OUT - Y_IN) * (ease(0.34, 0.60, t) - ease(0.80, 0.98, t))


animate("foerdern", 120, [
    (tub, "location", 1, travel),
    (trough, "rotation_euler", 1, lambda t: -1.15 * (ease(0.62, 0.68, t) - ease(0.74, 0.79, t))),
    *[(load, "scale", ax, lambda t: -0.99 * ease(0.665, 0.70, t) if t < 0.995 else 0.0) for ax in range(3)],
])

# --- The bat --------------------------------------------------------------------------------------------------------------
BX, BY, BZ = TX, -3.0, 1.45
p = Part()
p.loft([[(BX + x + 0.0, BY + r * math.cos(q * math.pi / 2), BZ + r * math.sin(q * math.pi / 2)) for q in range(4)] for x, r in ((-0.24, 0.03), (-0.08, 0.12), (0.12, 0.13), (0.26, 0.05))],
       ["fledermaus"] * 4, cap0="fledermaus", cap1="fledermaus")
for s in (-1, 1):  # ears
    p.frustum((BX + 0.18, BY + s * 0.07, BZ + 0.08), (0.03, 0.04), (BX + 0.17, BY + s * 0.1, BZ + 0.27), (0.005, 0.005), "fledermaus")
bat = p.finish("fledermaus", (BX, BY, BZ), col, root)
wings = []
for s in (-1, 1):
    p = Part()
    pts = [(0.14, 0.07), (0.22, 0.42), (0.08, 0.80), (-0.10, 0.56), (-0.16, 0.36), (-0.22, 0.07)]
    top = [(BX + x, BY + s * y, BZ + 0.05) for x, y in pts]
    low = [(x, y, z - 0.03) for x, y, z in top]
    p.loft([low, top], ["fluegel"] * 6, cap0="fluegel", cap1="fluegel")
    wings.append(p.finish("fluegel.%d" % (s + 1), (BX, BY + s * 0.06, BZ + 0.05), col, bat))

A, E = 0.08, 0.72  # the flight, as a share of the clip; the rest of the time the bat sleeps in the mountain


def flight(t):
    """Offset from the resting place: straight out of the adit, a round over the yard, straight back in."""
    u = min(max((t - A) / (E - A), 0.0), 1.0)
    out = min(u / 0.2, 1.0, (1.0 - u) / 0.2)
    k = out * out * (3 - 2 * out)
    w = min(max((u - 0.12) / 0.76, 0.0), 1.0)
    ang = 2 * math.pi * w
    return (2.6 * math.sin(ang) * k, -2.0 * k - 1.9 * (1 - math.cos(ang)), 2.1 * math.sin(math.pi * w) + 0.12 * math.sin(26 * math.pi * u) * k)


HEAD = []
last = -math.pi / 2
for f in range(161):
    t0, t1 = max(f - 1, 0) / 160, min(f + 1, 160) / 160
    a, b = flight(t0), flight(t1)
    if math.hypot(b[0] - a[0], b[1] - a[1]) > 1e-3:
        h = math.atan2(b[1] - a[1], b[0] - a[0])
        while h - last > math.pi:
            h -= 2 * math.pi
        while h - last < -math.pi:
            h += 2 * math.pi
        last = h
    HEAD.append(last)
tracks = [(bat, "location", ax, (lambda ax: lambda t: flight(t)[ax])(ax)) for ax in range(3)]
tracks.append((bat, "rotation_euler", 2, lambda t: HEAD[min(160, int(round(t * 160)))]))
tracks += [(bat, "scale", ax, lambda t: 0.0 if A + 0.01 < t < E - 0.01 else -0.99) for ax in range(3)]
for s, ob in zip((-1, 1), wings):
    tracks.append((ob, "rotation_euler", 0, (lambda s: lambda t: s * (0.15 + 0.75 * math.sin(2 * math.pi * 24 * t)))(s)))
animate("spiel", 160, tracks)
bpy.context.scene.frame_set(0)
