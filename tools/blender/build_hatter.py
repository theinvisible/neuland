# Hatter (2x2 tiles = 10 x 10 m, devlog 088) for art/models/hatter.blend. Run in Blender:
#   exec(open("tools/blender/build_hatter.py").read(), {"__name__": "build"})
#
# At the back a half-timbered workshop with a shingle roof; on an iron arm out of the right gable hangs a big hat as the shop sign.
# By the door a board with finished hats. In the yard the hatter in the colour of the party stands at his bench and works felt over a wooden hat
# block; beside him a copper kettle on a fire, for the steam that makes the felt soft. Fleeces of alpaca wool lie in a basket.
# Clip "filzen" (drive work): the hatter presses and rolls the felt over the block, the felt gives a little each time, steam rises from
# the kettle. At phase 0 everything rests: that is where the clip stands when the buffer is full.
# Clip "spiel" (drive time): a gust lifts a hat off the board, it tumbles once round the yard and drops back into its place. The
# hatter keeps working: his arms belong to "filzen", and a node may move in one clip only.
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

bpy.context.scene.name = "hatter"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "boden": "#8a7a62", "pflaster": "#9a9184", "sockel": "#8e877b", "putz": "#e2d6bc", "balken": "#5e4329", "dach": "#6a4a3a",
    "holz": "#8a6a44", "holz_dunkel": "#4e3826", "loch": "#1a120c", "eisen": "#3a3a3e", "kupfer": "#b8693a", "stein": "#7a7266",
    "glut": "#ff7a2a", "filz": "#7d5a3c", "filz_dunkel": "#4a3628", "filz_grau": "#6e6a66", "band": "#b8402e", "alpaka": "#ece0c6",
    "alpaka_braun": "#a5703f", "korb": "#b08a50", "haut": "#d8a080", "kittel": "#5a6678", "hose": "#4a3c30", "schuerze": "#c9b99a",
    "dampf": "#eeece6",
}.items():
    material(name, hexc)

rng = random.Random("hatter")
body = Part()
B = body.box


def hat(part, x, y, z, k, mat, band="band"):
    """A felt hat standing on its brim at height z, `k` = size (1 = a hat for a head)."""
    part.prism((x, y, z + 0.015 * k), "Z", 0.3 * k, 0.015 * k, 8, mat)
    part.prism((x, y, z + 0.14 * k), "Z", 0.16 * k, 0.11 * k, 8, mat, r1=0.13 * k)
    part.prism((x, y, z + 0.075 * k), "Z", 0.165 * k, 0.045 * k, 8, band)


# Ground, a paved strip before the door
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.08), "boden")
B((3.2, -6.4, 0.08), (5.0, -5.0, 0.1), "pflaster")

# --- Half-timbered workshop at the back ---------------------------------------------------------------------------------------------
WX0, WX1, WY0, WY1, WZ = 1.0, 7.2, -5.0, -1.0, 2.7
B((WX0 - 0.1, WY0 - 0.1, 0.0), (WX1 + 0.1, WY1 + 0.1, 0.4), "sockel")
B((WX0, WY0, 0.4), (WX1, WY1, WZ), "putz")
for x in (WX0, 2.6, 3.4, 5.0, 5.8, WX1):  # posts on the front
    B((x - 0.08, WY0 - 0.06, 0.4), (x + 0.08, WY0, WZ), "balken")
for x in (WX0, WX1):  # back corner posts and a rail along each side
    B((x - 0.08, WY1 - 0.08, 0.4), (x + 0.08, WY1 + 0.08, WZ), "balken")
    B((x - 0.05, WY0, 1.55), (x + 0.05, WY1, 1.67), "balken")
for z in (0.4, 1.55, WZ - 0.12):  # rails
    B((WX0, WY0 - 0.06, z), (WX1, WY0, z + 0.12), "balken")
for x0, x1 in ((WX0, 2.6), (5.8, WX1)):  # braces
    body.beam((x0 + 0.1, WY0 - 0.04, 1.62), (x1 - 0.1, WY0 - 0.04, WZ - 0.14), 0.05, "balken")
B((3.5, WY0 - 0.05, 0.4), (4.9, WY0 + 0.1, 2.2), "loch")  # door
B((1.5, WY0 - 0.05, 0.75), (2.3, WY0 + 0.1, 1.4), "loch")  # windows
B((6.1, WY0 - 0.05, 0.75), (6.9, WY0 + 0.1, 1.4), "loch")
body.gable(WX0 - 0.4, WY0 - 0.5, WX1 + 0.4, WY1 + 0.5, WZ, WZ + 2.0, "dach", along="X", end="putz")
B((WX0 - 0.45, (WY0 + WY1) / 2 - 0.12, WZ + 1.9), (WX1 + 0.45, (WY0 + WY1) / 2 + 0.12, WZ + 2.05), "balken")
B((5.9, -2.3, WZ + 0.8), (6.4, -1.8, WZ + 2.3), "stein")  # chimney

# --- The sign: a big hat on an iron arm out of the right gable -----------------------------------------------------------------
SX, SY, SZ = WX1 + 1.1, -3.9, 2.6
pole(body, (WX1 - 0.05, SY, SZ + 1.0), (SX + 0.15, SY, SZ + 1.0), 0.04, "eisen", 4)
pole(body, (WX1 + 0.02, SY, SZ + 0.35), (SX - 0.45, SY, SZ + 1.0), 0.025, "eisen", 4)  # brace
pole(body, (SX, SY, SZ + 1.0), (SX, SY, SZ + 0.44), 0.015, "eisen", 4)  # the hat hangs from a short rod
hat(body, SX, SY, SZ - 0.14, 2.4, "filz_dunkel")

# --- Board with finished hats by the door --------------------------------------------------------------------------------------
BX0, BX1, BY, BZ = 5.15, 7.0, WY0 - 0.22, 1.25
B((BX0, BY - 0.2, BZ - 0.05), (BX1, BY + 0.2, BZ), "holz")
for x in (BX0 + 0.15, BX1 - 0.15):
    B((x - 0.04, BY - 0.04, 0.1), (x + 0.04, BY + 0.04, BZ - 0.05), "holz_dunkel")
HATS = ((5.55, "filz"), (6.15, "filz_grau"), (6.7, "filz_dunkel"))
K_FLY = 1  # the gust takes the grey one
for k, (x, mat) in enumerate(HATS):
    if k != K_FLY:
        hat(body, x, BY, BZ, 0.85, mat)

# --- Bench, hat blocks, basket of fleece -----------------------------------------------------------------------------------------
TX0, TX1, TY0, TY1, TZ = 1.6, 4.6, -8.2, -7.4, 0.9
for x in (TX0 + 0.12, TX1 - 0.12):
    for y in (TY0 + 0.1, TY1 - 0.1):
        B((x - 0.06, y - 0.06, 0.08), (x + 0.06, y + 0.06, TZ - 0.08), "holz_dunkel")
B((TX0, TY0, TZ - 0.08), (TX1, TY1, TZ), "holz")
for x in (1.95, 4.25):  # spare blocks
    body.prism((x, -7.8, TZ + 0.13), "Z", 0.13, 0.13, 6, "holz", r1=0.11)
hat(body, 2.45, -7.85, TZ, 0.8, "filz")
BLOCK = (3.3, -7.75)
body.prism((BLOCK[0], BLOCK[1], TZ + 0.13), "Z", 0.13, 0.13, 6, "holz", r1=0.11)
body.prism((1.0, -6.6, 0.33), "Z", 0.38, 0.25, 8, "korb", r1=0.44)
heap(body, rng, 1.0, -6.6, 0.36, 0.22, (("alpaka", 2), ("alpaka_braun", 2)), 0.55, 7)

# --- Copper kettle on a fire ----------------------------------------------------------------------------------------------------
KX, KY = 6.2, -7.6
body.prism((KX, KY, 0.2), "Z", 0.55, 0.12, 8, "stein")
body.prism((KX, KY, 0.34), "Z", 0.32, 0.02, 6, "glut")
for a in (0.0, 2.1, 4.2):
    pole(body, (KX + 0.5 * math.cos(a), KY + 0.5 * math.sin(a), 0.1), (KX + 0.42 * math.cos(a), KY + 0.42 * math.sin(a), 0.6), 0.035, "eisen", 4)
body.prism((KX, KY, 0.72), "Z", 0.42, 0.28, 8, "kupfer", r1=0.48)
body.prism((KX, KY, 1.01), "Z", 0.46, 0.02, 8, "loch")

root = empty("hatter", (0, 0, 0), col)
ws["setup"](kit, col, root)
body.finish("werkstatt", (0, 0, 0), col, root)

# --- The hatter at his block ------------------------------------------------------------------------------------------------------
MX, MY = BLOCK[0], -6.95   # looks towards -y, at the block
p = Part()
figure(p, MX, MY, "kittel", "hose", "haut", apron="schuerze")
hat(p, MX, MY, 1.82, 0.7, "filz_dunkel")
man = p.finish("hutmacher", (MX, MY, 0.08), col, root)
p = Part()
for s in (-1, 1):  # arms from the shoulders down to the block
    pole(p, (MX + s * 0.3, MY, 1.38), (MX + s * 0.14, MY - 0.62, TZ + 0.42), 0.075, "kittel", 5)
    p.prism((MX + s * 0.14, MY - 0.64, TZ + 0.4), "Z", 0.06, 0.05, 5, "haut")
arms = p.finish("arme", (MX, MY, 1.38), col, man)
p = Part()
p.prism((BLOCK[0], BLOCK[1], TZ + 0.27), "Z", 0.17, 0.02, 8, "filz_grau")       # loose brim of the felt
p.prism((BLOCK[0], BLOCK[1], TZ + 0.36), "Z", 0.16, 0.08, 8, "filz_grau", r1=0.13)  # the cone pulled over the block
felt = p.finish("filz", (BLOCK[0], BLOCK[1], TZ + 0.26), col, root)

STEAM = [(puff("dampf.%d" % i, (KX + 0.1 * (i - 1), KY, 1.15), 0.26, "dampf"), 0.04 + 0.22 * i) for i in range(4)]
tracks = []
for ob, st in STEAM:
    for ax in range(3):
        tracks.append((ob, "scale", ax, (lambda st: lambda t: swell(age(t, st, 0.4), 1.6))(st)))
    tracks.append((ob, "location", 2, (lambda st: lambda t: 1.8 * (age(t, st, 0.4) or 0.0))(st)))
    tracks.append((ob, "location", 0, (lambda st: lambda t: -0.5 * (age(t, st, 0.4) or 0.0) ** 1.5)(st)))
PRESS = [(0.1, 0.12), (0.3, 0.12), (0.5, 0.12), (0.7, 0.12)]  # four presses per round
press = lambda t: sum(bump(t, c, w) for c, w in PRESS)  # noqa: E731
roll = lambda t: math.sin(2 * math.pi * 4 * t) * ease(0.05, 0.15, t) * (1.0 - ease(0.82, 0.92, t))  # noqa: E731
tracks.append((arms, "rotation_euler", 0, lambda t: 0.12 * press(t)))     # down onto the block (towards -y)
tracks.append((arms, "rotation_euler", 2, lambda t: 0.1 * roll(t)))       # and round it
tracks.append((felt, "scale", 2, lambda t: -0.25 * press(t)))
tracks.append((felt, "rotation_euler", 2, lambda t: 0.3 * roll(t)))
animate("filzen", 96, tracks)

# --- The gust ---------------------------------------------------------------------------------------------------------------------
FX, FZ = HATS[K_FLY][0], BZ
p = Part()
hat(p, FX, BY, FZ, 0.85, HATS[K_FLY][1])
flier = p.finish("hut_flug", (FX, BY, FZ + 0.1), col, root)
T_LIFT, T_LAND = 0.2, 0.75


def fly(t):
    """Offset of the hat from its place on the board: out over the yard in a loop and back, never towards the wall."""
    u = ease(T_LIFT, T_LAND, t)
    if u <= 0.0 or u >= 1.0:
        return (0.0, 0.0, 0.0)
    return (1.2 * math.sin(2 * math.pi * u), -3.2 * math.sin(math.pi * u), 2.2 * math.sin(math.pi * u) ** 0.8)


tracks = [(flier, "location", ax, (lambda ax: lambda t: fly(t)[ax])(ax)) for ax in range(3)]
tracks.append((flier, "rotation_euler", 0, lambda t: 2 * math.pi * ease(T_LIFT, T_LAND, t) + 0.25 * math.sin(2 * math.pi * 3 * t) * bump(t, T_LIFT, T_LAND - T_LIFT)))
tracks.append((flier, "rotation_euler", 2, lambda t: 4 * math.pi * ease(T_LIFT, T_LAND, t)))
tracks.append((flier, "rotation_euler", 1, lambda t: 0.3 * bump(t, T_LAND, 0.06)))  # wobbles as it settles
animate("spiel", 144, tracks)
bpy.context.scene.frame_set(0)
