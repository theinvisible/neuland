# Smokehouse (2x2 tiles = 10 x 10 m, devlog 087) for art/models/smokehouse.blend. Run in Blender:
#   exec(open("tools/blender/build_smokehouse.py").read(), {"__name__": "build"})
#
# Back left the dark log house of the smoker with a shingle roof; back right the smoking chamber of clay on a stone footing, with a
# sooty chimney and a glowing hatch at the front. Front left a rack with two rods full of fish turning gold, front right a stack of
# beech logs, by the door baskets of fresh fish. The smoker stands between rack and chamber with a rod of fish in his hands.
# Clip "raeuchern" (drive work): smoke rises from the chimney and seeps from the roof of the chamber, the smoker lifts his rod to the
# hatch and back. At phase 0 no smoke is in the air: that is where the clip stands when the buffer is full.
# Clip "spiel" (drive time): a gull glides in, lands on the rack, tugs at a fish and flies off with it. Later the fish hangs there again.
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
pole, heap, puff, ease, bump, age, swell, figure = ws["pole"], ws["heap"], ws["puff"], ws["ease"], ws["bump"], ws["age"], ws["swell"], ws["figure"]

bpy.context.scene.name = "smokehouse"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "boden": "#7a6c58", "russ": "#3e3833", "erde": "#6b5238", "stein": "#8e877b", "stein_dunkel": "#6f6960", "lehm": "#a5866a", "lehm_dunkel": "#7d644e",
    "holz": "#7a5a3a", "holz_hell": "#9a7a52", "holz_dunkel": "#4e3826", "balken": "#5e4329", "dach": "#4f3f36", "loch": "#16100c", "glut": "#ff7a2a",
    "rinde": "#6e5136", "hirnholz": "#d2ac74", "korb": "#b08a50", "fisch_roh": "#7f98a6", "fisch_gold": "#c98a3e", "fisch_braun": "#9a5e2a",
    "haut": "#d8a080", "kittel": "#5a6678", "hose": "#4a3c30", "hut": "#3a2e24", "schuerze": "#c9b99a", "rauch": "#d6d3cc",
    "moewe": "#f2f0ea", "moewe_grau": "#9aa3aa", "schnabel": "#e8b030",
}.items():
    material(name, hexc)

rng = random.Random("smokehouse")
body = Part()
B = body.box

# Yard, with a sooty patch before the chamber
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.08), "boden")
B((5.9, -6.6, 0.08), (9.4, -4.3, 0.1), "russ")

# --- Log house of the smoker, back left ------------------------------------------------------------------------------------------
HX0, HX1, HY0, HY1, HZ = 0.7, 5.3, -5.0, -0.8, 2.55
B((HX0 - 0.1, HY0 - 0.1, 0.0), (HX1 + 0.1, HY1 + 0.1, 0.3), "stein_dunkel")
for k in range(7):  # courses of logs, ends sticking out at the corners
    z = 0.3 + (HZ - 0.3) * (k + 0.5) / 7
    r = (HZ - 0.3) / 14 + 0.01
    for y in (HY0 + 0.15, HY1 - 0.15):
        pole(body, (HX0 - 0.25, y, z), (HX1 + 0.25, y, z), r, "holz" if k % 2 else "holz_hell", 6, "hirnholz")
    for x in (HX0 + 0.15, HX1 - 0.15):
        pole(body, (x, HY0 - 0.2, z + r * 0.5), (x, HY1 + 0.2, z + r * 0.5), r, "holz_hell" if k % 2 else "holz", 6, "hirnholz")
B((HX0 + 0.1, HY0 + 0.1, 0.3), (HX1 - 0.1, HY1 - 0.1, HZ), "holz_dunkel")  # the inside, closes the gaps
# Door and a small window at the front
B((1.6, HY0 - 0.06, 0.3), (2.6, HY0 + 0.2, 2.0), "loch")
B((1.5, HY0 - 0.1, 1.95), (2.7, HY0 + 0.2, 2.1), "balken")
B((3.6, HY0 - 0.06, 1.15), (4.4, HY0 + 0.2, 1.8), "loch")
B((3.5, HY0 - 0.1, 1.08), (4.5, HY0 + 0.25, 1.16), "balken")
# Shingle roof, ridge along x, with overhang and a dark gable
body.gable(HX0 - 0.45, HY0 - 0.55, HX1 + 0.45, HY1 + 0.55, HZ, HZ + 1.75, "dach", along="X", end="holz_dunkel")
B((HX0 - 0.5, (HY0 + HY1) / 2 - 0.12, HZ + 1.66), (HX1 + 0.5, (HY0 + HY1) / 2 + 0.12, HZ + 1.82), "balken")

# --- Smoking chamber of clay, back right ---------------------------------------------------------------------------------------
CX0, CX1, CY0, CY1, CZ = 6.1, 9.2, -4.3, -1.0, 2.9
CXM, CYM = (CX0 + CX1) / 2, (CY0 + CY1) / 2
B((CX0 - 0.15, CY0 - 0.15, 0.0), (CX1 + 0.15, CY1 + 0.15, 0.55), "stein")
body.frustum((CXM, CYM, 0.55), ((CX1 - CX0) / 2, (CY1 - CY0) / 2), (CXM, CYM, CZ), ((CX1 - CX0) / 2 - 0.15, (CY1 - CY0) / 2 - 0.15), "lehm")
for z in (1.25, 2.1):  # clay bands
    w = (CX1 - CX0) / 2 - 0.15 * (z - 0.55) / (CZ - 0.55) + 0.04
    d = (CY1 - CY0) / 2 - 0.15 * (z - 0.55) / (CZ - 0.55) + 0.04
    body.frustum((CXM, CYM, z), (w, d), (CXM, CYM, z + 0.12), (w, d), "lehm_dunkel")
# Hatch with glow, soot above it
B((CXM - 0.65, CY0 - 0.05, 0.6), (CXM + 0.65, CY0 + 0.25, 1.55), "loch")
B((CXM - 0.45, CY0 - 0.07, 0.62), (CXM + 0.45, CY0 + 0.2, 0.95), "glut")
B((CXM - 0.8, CY0 - 0.05, 1.55), (CXM + 0.8, CY0 + 0.1, 2.35), "russ")
B((CXM - 0.78, CY0 - 0.12, 1.5), (CXM + 0.78, CY0 + 0.05, 1.6), "balken")
# Low hipped roof of boards, slats for the smoke, chimney
body.frustum((CXM, CYM, CZ), ((CX1 - CX0) / 2 + 0.25, (CY1 - CY0) / 2 + 0.25), (CXM, CYM, CZ + 0.85), (0.45, 0.35), "dach")
for k in range(3):
    x = CX0 + 0.7 + k * 0.85
    B((x - 0.18, CY0 + 0.2, CZ + 0.15), (x + 0.18, CY0 + 0.55, CZ + 0.32), "russ")
CHX, CHY, CHZ = CX1 - 0.85, CY1 - 0.85, CZ + 1.7
body.frustum((CHX, CHY, CZ + 0.3), (0.42, 0.42), (CHX, CHY, CHZ), (0.36, 0.36), "stein_dunkel")
body.frustum((CHX, CHY, CHZ), (0.42, 0.42), (CHX, CHY, CHZ + 0.14), (0.42, 0.42), "russ")
B((CHX - 0.24, CHY - 0.24, CHZ + 0.14), (CHX + 0.24, CHY + 0.24, CHZ + 0.16), "loch")

# --- Rack with two rods of fish, front left ----------------------------------------------------------------------------------------
RX0, RX1, RY = 0.9, 5.0, -7.7
TOP, LOW = 2.3, 1.45
for x in (RX0, RX1):
    for s in (-1, 1):
        pole(body, (x, RY + s * 0.65, 0.08), (x, RY, TOP + 0.2), 0.08, "balken", 5)
for z in (TOP, LOW):
    pole(body, (RX0 - 0.2, RY, z), (RX1 + 0.2, RY, z), 0.06, "holz_dunkel", 5)
for s in (-1, 1):  # lower rod rests on pegs
    pole(body, (RX0, RY + s * 0.33, LOW - 0.02), (RX1, RY + s * 0.33, LOW - 0.02), 0.03, "holz", 4)


def fish(part, x, y, z, length, mat):
    """A fish hanging by its tail from a rod at height z."""
    part.frustum((x, y, z - 0.06), (0.05, 0.025), (x, y, z - 0.18), (0.11, 0.035), mat, axis="Z")  # tail fin
    part.frustum((x, y, z - 0.18), (0.035, 0.03), (x, y, z - 0.3), (0.035, 0.03), mat)
    part.frustum((x, y, z - 0.3), (0.07, 0.05), (x, y, z - 0.3 - 0.55 * length), (0.1, 0.065), mat)
    part.frustum((x, y, z - 0.3 - 0.55 * length), (0.1, 0.065), (x, y, z - 0.3 - length), (0.045, 0.04), mat)


N_FISH, K_STOLEN = 8, 3  # fish per rod; the gull takes number 3 of the top rod


def fish_x(k):
    return RX0 + 0.35 + k * (RX1 - RX0 - 0.7) / (N_FISH - 1)


STOLEN = (fish_x(K_STOLEN), RY, TOP)
for z in (TOP, LOW):
    for k in range(N_FISH):
        if z == TOP and k == K_STOLEN:
            continue
        fish(body, fish_x(k), RY + (0.02 if k % 2 else -0.02), z - 0.04, 0.5 + 0.08 * ((k * 3) % 4) / 3, "fisch_gold" if (k + int(z)) % 3 else "fisch_braun")

# --- Beech logs stacked front right, a chopping block ------------------------------------------------------------------------------
for row in range(3):
    for k in range(6 - row):
        x = 6.55 + 0.27 * row + k * 0.5
        z = 0.08 + 0.21 + row * 0.38
        pole(body, (x, -9.35, z), (x, -8.0, z), 0.21, "rinde", 6, "hirnholz")
for x in (6.25, 9.45):
    B((x - 0.06, -9.4, 0.05), (x + 0.06, -7.95, 1.25), "balken")
body.prism((5.6, -8.7, 0.38), "Z", 0.32, 0.3, 7, "rinde")
body.prism((5.6, -8.7, 0.69), "Z", 0.3, 0.01, 7, "hirnholz")

# --- Baskets of fresh fish by the door ---------------------------------------------------------------------------------------------
for x, y in ((1.0, -5.65), (3.2, -5.75), (0.9, -6.45)):
    body.prism((x, y, 0.33), "Z", 0.34, 0.25, 8, "korb", r1=0.4)
    heap(body, rng, x, y, 0.33, 0.18, (("fisch_roh", 4), ("fisch_gold", 1)), 0.55, 7)

root = empty("smokehouse", (0, 0, 0), col)
ws["setup"](kit, col, root)
body.finish("haus", (0, 0, 0), col, root)

# --- The smoker with his rod -------------------------------------------------------------------------------------------------------
MX, MY = 7.0, -6.25
p = Part()
figure(p, MX, MY, "kittel", "hose", "haut", hat="hut", apron="schuerze")
man = p.finish("raeucherer", (MX, MY, 0.08), col, root)
man.rotation_euler[2] = math.pi  # faces the hatch (+y)
p = Part()
for s in (-1, 1):  # built looking towards -y like the figure; the turn of the man carries them round to the hatch
    pole(p, (MX + s * 0.3, MY, 1.35), (MX + s * 0.22, MY - 0.55, 1.2), 0.085, "kittel", 5)
pole(p, (MX - 0.75, MY - 0.62, 1.22), (MX + 0.75, MY - 0.62, 1.22), 0.035, "holz_dunkel", 4)
for k in range(4):
    fish(p, MX - 0.5 + k * 0.33, MY - 0.62, 1.2, 0.42, "fisch_roh" if k % 2 else "fisch_gold")
rod = p.finish("stange", (MX, MY, 1.3), col, man)

# Smoke: from the chimney, and thinly from the slats of the roof
CHIMNEY, SLATS = [], []
for i in range(4):
    CHIMNEY.append((puff("rauch.%d" % i, (CHX, CHY, CHZ + 0.35), 0.38, "rauch"), 0.03 + 0.17 * i))
for i, k in enumerate((0, 2, 1)):
    SLATS.append((puff("schwaden.%d" % i, (CX0 + 0.7 + k * 0.85, CY0 + 0.4, CZ + 0.45), 0.26, "rauch"), 0.08 + 0.22 * i))
tracks = []
for ob, st in CHIMNEY:
    for ax in range(3):
        tracks.append((ob, "scale", ax, (lambda st: lambda t: swell(age(t, st, 0.42), 1.8))(st)))
    tracks.append((ob, "location", 2, (lambda st: lambda t: 2.6 * (age(t, st, 0.42) or 0.0))(st)))
    tracks.append((ob, "location", 0, (lambda st: lambda t: 0.9 * (age(t, st, 0.42) or 0.0) ** 1.5)(st)))
for ob, st in SLATS:
    for ax in range(3):
        tracks.append((ob, "scale", ax, (lambda st: lambda t: swell(age(t, st, 0.36), 1.4))(st)))
    tracks.append((ob, "location", 2, (lambda st: lambda t: 1.3 * (age(t, st, 0.36) or 0.0))(st)))
    tracks.append((ob, "location", 1, (lambda st: lambda t: -0.5 * (age(t, st, 0.36) or 0.0))(st)))
lift = lambda t: ease(0.1, 0.35, t) * (1.0 - ease(0.6, 0.85, t))  # noqa: E731 - up to the hatch and back
tracks.append((rod, "location", 2, lambda t: 0.45 * lift(t)))
tracks.append((rod, "location", 1, lambda t: -0.35 * lift(t)))  # the man is turned: -y of the rod is towards the hatch
tracks.append((man, "rotation_euler", 0, lambda t: 0.08 * lift(t)))
animate("raeuchern", 96, tracks)

# --- The gull ------------------------------------------------------------------------------------------------------------------------
PX, PY, PZ = STOLEN[0], RY, TOP + 0.06  # where it perches, right above the fish
def at(x, y, z):
    """Gull coordinates (beak towards +x, feet at 0) to model coordinates at the perch."""
    return (PX + x, PY + y, PZ + z)


p = Part()
p.loft([[at(x, s * w, z + s2 * h) for s, s2 in ((1, 0), (0, 1), (-1, 0), (0, -1))] for x, w, h, z in
        ((-0.5, 0.02, 0.02, 0.22), (-0.3, 0.12, 0.1, 0.22), (0.05, 0.15, 0.14, 0.24), (0.28, 0.1, 0.1, 0.3), (0.42, 0.07, 0.07, 0.4))],
       ["moewe"] * 4, cap0="moewe_grau", cap1="moewe")
p.frustum(at(0.42, 0.0, 0.4), (0.03, 0.025), at(0.6, 0.0, 0.37), (0.01, 0.01), "schnabel", axis="X")
for s in (-1, 1):
    p.frustum(at(0.0, s * 0.05, 0.0), (0.012, 0.012), at(0.0, s * 0.05, 0.12), (0.012, 0.012), "schnabel")
gull = p.finish("moewe", (PX, PY, PZ), col, root)
gull.rotation_euler[2] = math.pi  # it comes from the right and flies off to the left (-x), beak first
wings = []
for s in (-1, 1):
    p = Part()
    p.frustum(at(-0.03, s * 0.1, 0.27), (0.02, 0.16), at(-0.07, s * 0.55, 0.3), (0.015, 0.15), "moewe_grau", axis="Y")
    p.frustum(at(-0.07, s * 0.55, 0.3), (0.015, 0.15), at(-0.2, s * 0.9, 0.31), (0.008, 0.07), "moewe_grau", axis="Y")
    wings.append((p.finish("fluegel.%d" % (s + 1), (PX, PY + s * 0.1, PZ + 0.27), col, gull), s))
p = Part()
fish(p, PX, RY, TOP - 0.04, 0.55, "fisch_gold")
stolen = p.finish("fisch_dieb", (PX, RY, TOP - 0.04), col, root)

T_IN, T_LAND, T_GRAB, T_OFF, T_GONE = 0.08, 0.32, 0.5, 0.56, 0.8
# Start of the glide and where it vanishes, relative to the perch (world axes). The whole flight stays above the 10 x 10 m of the
# building: the model may not reach beyond its footprint (test "models: ... deckt alle Gebaeude"), it fades in and out up high.
IN = (5.8, 1.6, 4.6)
OUT = (-1.0, 4.6, 5.4)


def path(t):
    """Offset of the gull from its perch in world axes."""
    if t < T_LAND:
        u = 1.0 - ease(T_IN, T_LAND, t)
        return (IN[0] * u, IN[1] * u, IN[2] * u * u)
    if t < T_OFF:
        return (0.0, 0.0, 0.0)
    u = ease(T_OFF, T_GONE, t)
    return (OUT[0] * u, OUT[1] * u, OUT[2] * u ** 1.6)


def seen(t):
    return T_IN < t < T_GONE


def flap(t):
    if T_LAND - 0.02 < t < T_OFF:
        return 0.15 * bump(t, T_LAND - 0.02, 0.05) + 0.6 * bump(t, T_GRAB - 0.03, 0.04)  # folds them in, a jerk at the grab
    return 0.55 * math.sin(2 * math.pi * 18 * t) if seen(t) else 0.0


tracks = []
for ax in range(3):
    tracks.append((gull, "location", ax, (lambda ax: lambda t: path(t)[ax])(ax)))
    tracks.append((gull, "scale", ax, lambda t: (max(0.01, ease(T_IN, T_IN + 0.05, t) * (1.0 - ease(T_GONE - 0.06, T_GONE, t))) - 1.0) if seen(t) else -0.99))
tracks.append((gull, "rotation_euler", 1, lambda t: 0.5 * bump(t, T_GRAB - 0.08, 0.06) + 0.45 * bump(t, T_GRAB - 0.01, 0.05)))  # pecks, tugs
for ob, s in wings:
    tracks.append((ob, "rotation_euler", 0, (lambda s: lambda t: s * flap(t))(s)))


def carried(t):
    """The fish goes with the gull from the grab on, a little below its beak; it is back on the rack later."""
    if t < T_GRAB:
        return (0.0, 0.0, 0.0)
    if t < T_GONE:
        g = path(t)
        lift = 0.3 * ease(T_GRAB, T_GRAB + 0.04, t)
        return (g[0] - 0.35 * ease(T_GRAB, T_OFF, t), g[1], g[2] + lift)
    return (0.0, 0.0, 0.0)


for ax in range(3):
    tracks.append((stolen, "location", ax, (lambda ax: lambda t: carried(t)[ax])(ax)))
    tracks.append((stolen, "scale", ax, lambda t: (max(0.01, 1.0 - ease(T_GONE - 0.06, T_GONE, t)) - 1.0) if t < T_GONE else
                   (-0.99 if t < 0.88 else max(0.01, ease(0.88, 0.96, t)) - 1.0)))
animate("spiel", 168, tracks)
bpy.context.scene.frame_set(0)
