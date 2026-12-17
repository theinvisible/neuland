# Smelter (2x2 tiles = 10 x 10 m, devlog 084) for art/models/smelter.blend. Run in Blender:
#   exec(open("tools/blender/build_smelter.py").read(), {"__name__": "build"})
#
# At the back the shaft furnace of stone with iron bands, glowing at the mouth and at the tapping arch; left of it the charging
# platform with its ladder, in front of that heaps of ore and coal; right the bellows with their lever; from the arch a channel runs
# to the sand bed with the moulds; front right the finished bars under a roof.
# Clip "schmelzen" (drive work, once per bar): the bellows pump, smoke rises, and at the end the furnace is tapped: iron runs down the
# channel into the mould. Clip "spiel" (drive time): the furnace blows three smoke rings.
#
# Convention for buildings: the footprint is x in [0, W], y in [-H, 0]; the front looks towards -y.
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit, ws = {}, {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
exec(open(ROOT + "/tools/blender/workshopkit.py").read(), ws)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]
pole, heap, puff, ring, ease, age, swell = ws["pole"], ws["heap"], ws["puff"], ws["ring"], ws["ease"], ws["age"], ws["swell"]

bpy.context.scene.name = "smelter"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "boden": "#857a68", "russ": "#453e38", "sand": "#b8a27a", "stein": "#9a9184", "stein_dunkel": "#7c7468", "stein_hell": "#b4ab9c", "ziegel": "#9a5a40",
    "eisen": "#3a3632", "glut": "#ff7a2a", "glut_hell": "#ffc050", "loch": "#1a120c", "holz": "#a07f52", "holz_dunkel": "#5c4230", "balken": "#6b4a2b",
    "dach": "#7a4434", "leder": "#8a5a3a", "erz": "#a44a26", "erz_hell": "#d08a54", "erz_dunkel": "#57403c", "kohle": "#24211f", "kohle_hell": "#3e3a38",
    "barren": "#8c9098", "barren_dunkel": "#70747c", "rauch": "#cfccc4",
}.items():
    material(name, hexc)

rng = random.Random("smelter")
body = Part()
B = body.box
FX, FY = 5.4, -2.75  # furnace

# Yard
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.08), "boden")
B((3.3, -5.4, 0.08), (7.6, -0.6, 0.11), "russ")

# Furnace: footing, tapering shaft in courses, iron bands, crown with a glowing mouth
body.frustum((FX, FY, 0.0), (1.95, 1.95), (FX, FY, 0.55), (1.8, 1.8), "stein_dunkel")
H0, H1, ZB, ZT = 1.62, 0.98, 0.55, 4.35


def half(z):
    return H0 + (H1 - H0) * (z - ZB) / (ZT - ZB)


courses = 6
for k in range(courses):
    z0, z1 = ZB + (ZT - ZB) * k / courses, ZB + (ZT - ZB) * (k + 1) / courses
    out = 0.05 if k % 2 else 0.0
    body.frustum((FX, FY, z0), (half(z0) + out,) * 2, (FX, FY, z1), (half(z1) + out,) * 2, ("stein", "stein_hell", "stein", "stein_dunkel", "stein", "stein_hell")[k])
for z in (1.55, 2.75, 3.75):
    body.frustum((FX, FY, z), (half(z) + 0.09,) * 2, (FX, FY, z + 0.13), (half(z + 0.13) + 0.09,) * 2, "eisen")
body.frustum((FX, FY, ZT), (1.12, 1.12), (FX, FY, ZT + 0.3), (1.08, 1.08), "ziegel")
B((FX - 0.78, FY - 0.78, ZT + 0.3), (FX + 0.78, FY + 0.78, ZT + 0.33), "loch")
B((FX - 0.6, FY - 0.6, ZT + 0.33), (FX + 0.6, FY + 0.6, ZT + 0.36), "glut")
# Tapping arch at the front
FR = FY - 1.95
B((FX - 0.85, FR - 0.12, 0.08), (FX + 0.85, FR + 0.6, 1.75), "stein_dunkel")
B((FX - 0.5, FR - 0.16, 0.12), (FX + 0.5, FR + 0.3, 1.2), "loch")
B((FX - 0.34, FR - 0.18, 0.14), (FX + 0.34, FR + 0.2, 0.78), "glut")
B((FX - 0.18, FR - 0.2, 0.14), (FX + 0.18, FR + 0.1, 0.5), "glut_hell")
for k in range(5):  # voussoirs
    a = math.pi * (k + 0.5) / 5
    x, z = FX + 0.62 * math.cos(a), 1.05 + 0.5 * math.sin(a)
    B((x - 0.17, FR - 0.2, z - 0.15), (x + 0.17, FR - 0.05, z + 0.15), "stein_hell")
# Channel and sand bed with four moulds
for s in (-1, 1):
    B((FX + s * 0.27 - 0.1, -7.0, 0.08), (FX + s * 0.27 + 0.1, FR - 0.1, 0.3), "stein")
B((FX - 0.17, -7.0, 0.08), (FX + 0.17, FR - 0.1, 0.13), "loch")
B((FX - 1.55, -9.0, 0.08), (FX + 1.55, -6.95, 0.24), "sand")
B((FX - 0.13, -8.85, 0.24), (FX + 0.13, -6.95, 0.255), "loch")
MOULDS = [(FX + s * 0.8, y) for y in (-7.45, -8.4) for s in (-1, 1)]
for k, (x, y) in enumerate(MOULDS):
    B((x - 0.5, y - 0.24, 0.24), (x + 0.5, y + 0.24, 0.255), "loch")
    if k:  # the first one is filled in the clip
        body.frustum((x, y, 0.25), (0.44, 0.19), (x, y, 0.4), (0.38, 0.14), "barren_dunkel" if k % 2 else "barren")

# Charging platform left of the shaft, with rail, ladder and a basket of coal
PX0, PX1, PY0, PY1, PZ = 1.5, 4.35, -3.75, -1.75, 3.95
for x in (PX0 + 0.15, PX1 - 0.35):
    for y in (PY0 + 0.15, PY1 - 0.15):
        pole(body, (x, y, 0.05), (x, y, PZ), 0.13, "balken", 5)
for y in (PY0 + 0.15, PY1 - 0.15):
    pole(body, (PX0 + 0.15, y, 0.5), (PX1 - 0.35, y, PZ - 0.5), 0.07, "holz_dunkel", 4)
for k in range(6):
    y0 = PY0 + k * (PY1 - PY0) / 6
    B((PX0, y0 + 0.03, PZ), (PX1 + 0.1, y0 + (PY1 - PY0) / 6 - 0.02, PZ + 0.1), "holz" if k % 2 else "balken")
for x in (PX0 + 0.08, (PX0 + PX1) / 2, PX1 - 0.3):
    B((x - 0.05, PY1 - 0.1, PZ + 0.1), (x + 0.05, PY1, PZ + 0.95), "balken")
B((PX0, PY1 - 0.1, PZ + 0.82), (PX1 - 0.2, PY1, PZ + 0.92), "holz")
B((PX0, PY0 + 0.05, PZ + 0.82), (PX0 + 0.1, PY1, PZ + 0.92), "holz")
for s in (-1, 1):
    pole(body, (PX0 + 0.75 + s * 0.26, PY0 - 1.0, 0.08), (PX0 + 0.75 + s * 0.26, PY0 - 0.05, PZ + 0.5), 0.05, "holz", 4)
for k in range(8):
    t = (k + 0.6) / 9
    pole(body, (PX0 + 0.49, PY0 - 1.0 + 0.95 * t, 0.08 + (PZ + 0.4) * t), (PX0 + 1.01, PY0 - 1.0 + 0.95 * t, 0.08 + (PZ + 0.4) * t), 0.035, "holz_dunkel", 4)
body.prism((3.3, -2.7, PZ + 0.35), "Z", 0.3, 0.25, 7, "leder", r1=0.38)
heap(body, rng, 3.3, -2.7, 0.35, 0.28, (("kohle", 2), ("kohle_hell", 1)), PZ + 0.55, 6)

# Heaps of ore and coal, divided by boards
heap(body, rng, 1.55, -6.2, 1.05, 0.95, (("erz", 5), ("erz_dunkel", 2), ("erz_hell", 2)))
heap(body, rng, 1.55, -8.5, 1.05, 0.85, (("kohle", 3), ("kohle_hell", 1)))
B((0.5, -7.4, 0.08), (2.75, -7.28, 0.85), "holz")
for x in (0.6, 2.6):
    B((x - 0.07, -7.46, 0.05), (x + 0.07, -7.22, 1.0), "balken")

# Bellows on a trestle right of the shaft: nozzle, lower board; the upper half moves
BX, BY = 7.15, FY  # hinge at the nozzle
pole(body, (FX + 1.3, BY, 1.0), (BX + 0.1, BY, 1.0), 0.13, "eisen", 6, r1=0.2)
B((BX, BY - 0.75, 0.86), (BX + 2.2, BY + 0.75, 0.98), "balken")
for x in (BX + 0.35, BX + 1.9):
    for s in (-1, 1):
        pole(body, (x, BY + s * 0.75, 0.05), (x, BY + s * 0.55, 0.9), 0.09, "holz_dunkel", 4)
pole(body, (BX + 1.5, BY + 1.15, 0.05), (BX + 1.5, BY + 1.15, 2.75), 0.11, "balken", 5)  # post of the lever

# Finished bars under a roof, front right
RX0, RX1, RY0, RY1 = 7.45, 9.5, -9.15, -5.9
for x in (RX0 + 0.1, RX1 - 0.1):
    for y in (RY0 + 0.15, RY1 - 0.15):
        h = 1.95 if x < 8 else 1.5
        pole(body, (x, y, 0.05), (x, y, h), 0.09, "balken", 5)
body.loft([[(RX0 - 0.3, y, 2.0), (RX1 + 0.15, y, 1.42), (RX1 + 0.15, y, 1.54), (RX0 - 0.3, y, 2.12)] for y in (RY0 - 0.2, RY1 + 0.2)], ["dach"] * 4, cap0="dach", cap1="dach")
for lvl in range(3):
    for k in range(5 - lvl):
        if lvl % 2:
            x = RX0 + 0.55 + 0.02 * k
            y = RY0 + 0.55 + 0.48 * k
            body.frustum((x + 0.45, y, 0.1 + 0.2 * lvl), (0.6, 0.2), (x + 0.45, y, 0.28 + 0.2 * lvl), (0.54, 0.15), "barren" if k % 2 else "barren_dunkel")
        else:
            y = RY0 + 0.5 + 0.5 * k + 0.1 * lvl
            body.frustum((RX0 + 1.0, y, 0.1 + 0.2 * lvl), (0.62, 0.2), (RX0 + 1.0, y, 0.28 + 0.2 * lvl), (0.56, 0.15), "barren_dunkel" if k % 2 else "barren")
# Tongs and poker lean at the arch
pole(body, (FX + 1.3, FR - 0.55, 0.08), (FX + 1.05, FR - 0.02, 1.9), 0.03, "eisen", 4)
pole(body, (FX + 1.55, FR - 0.45, 0.08), (FX + 1.2, FR - 0.02, 1.7), 0.03, "eisen", 4)

root = empty("smelter", (0, 0, 0), col)
ws["setup"](kit, col, root)
body.finish("haus", (0, 0, 0), col, root)

# --- Bellows and lever -----------------------------------------------------------------------------------------------------------
p = Part()
p.loft([[(BX, BY - 0.18, 0.98), (BX, BY + 0.18, 0.98), (BX, BY + 0.18, 1.08), (BX, BY - 0.18, 1.08)],
        [(BX + 2.15, BY - 0.7, 0.98), (BX + 2.15, BY + 0.7, 0.98), (BX + 2.15, BY + 0.7, 1.85), (BX + 2.15, BY - 0.7, 1.85)]], ["leder"] * 4, cap0="leder", cap1="leder")
p.loft([[(BX - 0.05, BY - 0.24, 1.08), (BX - 0.05, BY + 0.24, 1.08), (BX - 0.05, BY + 0.24, 1.18), (BX - 0.05, BY - 0.24, 1.18)],
        [(BX + 2.3, BY - 0.76, 1.86), (BX + 2.3, BY + 0.76, 1.86), (BX + 2.3, BY + 0.76, 1.97), (BX + 2.3, BY - 0.76, 1.97)]], ["balken"] * 4, cap0="balken", cap1="balken")
bellows = p.finish("balg", (BX, BY, 1.0), col, root)
p = Part()
pole(p, (BX + 2.1, BY + 0.2, 2.75), (BX + 0.6, BY + 2.35, 2.75), 0.08, "holz", 5)
pole(p, (BX + 2.02, BY + 0.3, 1.9), (BX + 2.02, BY + 0.3, 2.72), 0.03, "eisen", 4)
B2 = (BX + 0.68, BY + 2.22)
p.box((B2[0] - 0.22, B2[1] - 0.2, 2.2), (B2[0] + 0.22, B2[1] + 0.2, 2.72), "stein_dunkel")
lever = p.finish("hebel", (BX + 1.5, BY + 1.15, 2.75), col, root)

# --- Iron: the stream in the channel and the bar it fills -------------------------------------------------------------------------
p = Part()
p.box((FX - 0.15, -7.4, 0.13), (FX + 0.15, FR - 0.1, 0.25), "glut_hell")
stream = p.finish("strom", (FX, FR - 0.1, 0.13), col, root)
p = Part()
p.box((MOULDS[0][0] + 0.4, -7.55, 0.25), (FX + 0.12, -7.33, 0.29), "glut_hell")
side = p.finish("arm", (FX, -7.44, 0.25), col, root)
x, y = MOULDS[0]
p = Part()
p.frustum((x, y, 0.25), (0.44, 0.19), (x, y, 0.4), (0.38, 0.14), "glut")
hot = p.finish("barren_heiss", (x, y, 0.25), col, root)

PUMPS = 12


def pump(t):
    return 0.5 - 0.5 * math.cos(2 * math.pi * PUMPS * t)


def run(t):  # length of the stream
    return ease(0.80, 0.86, t) * (1.0 - ease(0.94, 0.97, t))


tracks = [(bellows, "rotation_euler", 1, lambda t: 0.26 * pump(t)), (bellows, "scale", 2, lambda t: -0.25 * pump(t)), (lever, "rotation_euler", 0, lambda t: 0.16 * (pump(t) - 0.5)),
          (stream, "scale", 1, lambda t: max(0.01, run(t)) - 1.0), (stream, "scale", 2, lambda t: max(0.05, run(t)) - 1.0),
          (side, "scale", 0, lambda t: max(0.01, ease(0.85, 0.88, t) * (1.0 - ease(0.95, 0.98, t))) - 1.0)]
for ax in range(3):  # the bar cools away while the next one is smelted: lifted out at the start of the cycle
    tracks.append((hot, "scale", ax, lambda t: (max(0.01, ease(0.87, 0.96, t)) if t > 0.5 else max(0.01, 1.0 - ease(0.06, 0.12, t))) - 1.0))
PUFFS = []
for i in range(4):
    ob = puff("rauch.%d" % i, (FX, FY, ZT + 0.5), 0.5, "rauch")
    st = 0.03 + 0.2 * i
    for ax in range(3):
        tracks.append((ob, "scale", ax, (lambda st: lambda t: swell(age(t, st, 0.34), 1.7))(st)))
    tracks.append((ob, "location", 2, (lambda st: lambda t: 3.2 * (age(t, st, 0.34) or 0.0))(st)))
    tracks.append((ob, "location", 0, (lambda st: lambda t: 1.1 * (age(t, st, 0.34) or 0.0) ** 1.5)(st)))
animate("schmelzen", 144, tracks)

# Smoke rings: they shoot up, slow down, grow wide and thin out
tracks = []
for i in range(3):
    ob = ring("ring.%d" % i, (FX, FY, ZT + 0.55), 0.5, 0.17, "rauch")
    st, life = 0.10 + 0.11 * i, 0.42

    def wide(t, st=st):
        a = age(t, st, life)
        return -0.99 if a is None else (min(a / 0.08, 1.0) * (0.7 + 1.5 * a)) - 1.0

    def thin(t, st=st):
        a = age(t, st, life)
        return -0.99 if a is None else max(0.01, min(a / 0.08, 1.0) * (1.0 - a) ** 0.6) - 1.0
    tracks += [(ob, "scale", 0, wide), (ob, "scale", 1, wide), (ob, "scale", 2, thin),
               (ob, "location", 2, (lambda st: lambda t: 4.6 * (1 - (1 - (age(t, st, life) or 0.0)) ** 2))(st)),
               (ob, "rotation_euler", 0, (lambda st, i: lambda t: 0.25 * (i - 1) * (age(t, st, life) or 0.0))(st, i))]
animate("spiel", 120, tracks)
bpy.context.scene.frame_set(0)
