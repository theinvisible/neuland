# Alpaca farm (2x2 tiles = 10 x 10 m, devlog 088) for art/models/farm_alpaca.blend. Run in Blender:
#   exec(open("tools/blender/build_farm_alpaca.py").read(), {"__name__": "build"})
#
# Back left a hut of field stone with a thatched roof, in front of it a pen across the whole width with three alpacas: a brown one
# and a young one grazing, a cream one looking at the herder. The herder stands behind the pen in a poncho in the colour of the
# party, with a felt hat and a staff. By the door sacks of wool, on the right a shearing bench with a fleece on it, hay at the back.
# The alpacas come from `alpaca()`; the same function is in build_field.py (pasture), so both look alike.
#
# Convention for buildings: the footprint is x in [0, 10], y in [-10, 0]; the front looks towards -y.
# Clip "grasen" (48 frames, drive time): the brown alpaca and the young one lower their necks to the grass in turn.
# Clip "spiel" (96 frames, drive time): the cream alpaca lays back its head and spits at the herder, who ducks; the spit flies over
#   him and is gone, he comes up again and shakes his head.
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit, ws = {}, {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
exec(open(ROOT + "/tools/blender/workshopkit.py").read(), ws)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]
pole, heap, ease, bump, figure = ws["pole"], ws["heap"], ws["ease"], ws["bump"], ws["figure"]

bpy.context.scene.name = "farm_alpaca"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "gras": "#86b25a", "erde": "#9a8458", "stein": "#9a9184", "stein_dunkel": "#76705f", "stroh": "#c8a85a", "loch": "#1e1610",
    "holz": "#7a5a3a", "holz_dunkel": "#5c4230", "zaun": "#7a5a3a", "wasser": "#5a86a8", "heu": "#d8c070", "sack": "#e8e0cc",
    "schnur": "#8a6a3a", "alpaka": "#ece0c6", "alpaka_braun": "#a5703f", "alpaka_dunkel": "#4e3626", "poncho": "#c8402e",
    "poncho_rand": "#e8c060", "hose": "#4a3c30", "haut": "#c89070", "hut": "#5a3e2a", "spucke": "#d8e6c8",
}.items():
    material(name, hexc)

rng = random.Random("farm_alpaca")
body = Part()
B = body.box


def alpaca(part, x, y, facing, z0=0.1, head=None, size=1.0, coat="alpaka"):
    """Alpaca around (x, y), head towards +x (facing=1) or -x (facing=-1), hooves on z0. Body 0.84 m long, back at z0 + 1.06, the
    ears at z0 + 1.85; about 116 triangles. Without `head` neck and head go into the same part, else into the part `head` (its own
    object, pivot = the return value, the base of the neck). The same function is in build_field.py: change both."""
    s, f = size, facing
    part.prism((x, y, z0 + 0.8 * s), "X", 0.26 * s, 0.42 * s, 6, coat, phase=math.pi / 6)
    for dx in (-0.28, 0.28):
        for dy in (-0.12, 0.12):
            part.box((x + (dx - 0.05) * s, y + (dy - 0.05) * s, z0), (x + (dx + 0.05) * s, y + (dy + 0.05) * s, z0 + 0.62 * s), coat)
    nx = x + f * 0.34 * s
    hp = head if head is not None else part
    hp.frustum((nx, y, z0 + 0.82 * s), (0.14 * s, 0.13 * s), (nx + f * 0.08 * s, y, z0 + 1.6 * s), (0.1 * s, 0.1 * s), coat)
    hp.frustum((nx + f * 0.02 * s, y, z0 + 1.62 * s), (0.11 * s, 0.11 * s), (nx + f * 0.32 * s, y, z0 + 1.55 * s), (0.06 * s, 0.065 * s),
               coat, axis="X")
    for sy in (-1, 1):  # banana ears
        hp.frustum((nx + f * 0.05 * s, y + sy * 0.07 * s, z0 + 1.68 * s), (0.03 * s, 0.025 * s),
                   (nx + f * 0.08 * s, y + sy * 0.1 * s, z0 + 1.88 * s), (0.015 * s, 0.015 * s), "alpaka_dunkel")
    return (nx, y, z0 + 0.82 * s)


# Ground, trodden earth in the pen and before the door
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "gras")
B((1.5, -9.3, 0.1), (9.4, -6.7, 0.13), "erde")
B((2.9, -6.7, 0.1), (4.4, -5.2, 0.13), "erde")

# --- Hut of field stone, back left ------------------------------------------------------------------------------------------------
HX0, HX1, HY0, HY1, HZ = 1.0, 6.0, -5.2, -1.0, 2.2
B((HX0, HY0, 0.1), (HX1, HY1, HZ), "stein")
for k in range(4):  # rough courses of darker stone
    z = 0.35 + k * 0.5
    B((HX0 - 0.04, HY0 - 0.04, z), (HX1 + 0.04, HY1 + 0.04, z + 0.1), "stein_dunkel")
for x in (HX0, HX1):  # corner stones
    for y in (HY0, HY1):
        B((x - 0.12, y - 0.12, 0.1), (x + 0.12, y + 0.12, HZ), "stein_dunkel")
body.gable(HX0 - 0.5, HY0 - 0.6, HX1 + 0.5, HY1 + 0.6, HZ - 0.15, HZ + 2.0, "stroh", along="X", end="stein")
B((HX0 - 0.55, (HY0 + HY1) / 2 - 0.16, HZ + 1.88), (HX1 + 0.55, (HY0 + HY1) / 2 + 0.16, HZ + 2.06), "holz_dunkel")
B((3.15, HY0 - 0.05, 0.1), (4.15, HY0 + 0.1, 1.85), "loch")  # door
B((3.05, HY0 - 0.1, 1.85), (4.25, HY0 + 0.1, 2.0), "holz_dunkel")
B((1.6, HY0 - 0.05, 1.0), (2.3, HY0 + 0.1, 1.55), "loch")  # window
B((1.5, HY0 - 0.12, 0.92), (2.4, HY0 + 0.1, 1.0), "holz_dunkel")

# --- Pen: x 1.5..9.5, y -9.3..-6.7; posts with two rails, an open gap before the door -----------------------------------------------
PX0, PX1, PY0, PY1 = 1.5, 9.5, -9.3, -6.7
RAILS = (0.45, 0.9)


def fence_x(x0, x1, y, posts):
    for z in RAILS:
        B((x0, y - 0.03, z - 0.05), (x1, y + 0.03, z + 0.05), "zaun")
    for k in range(posts + 1):
        x = x0 + (x1 - x0) * k / posts
        B((x - 0.07, y - 0.07, 0.1), (x + 0.07, y + 0.07, 1.05), "zaun")


def fence_y(y0, y1, x):
    for z in RAILS:
        B((x - 0.03, y0, z - 0.05), (x + 0.03, y1, z + 0.05), "zaun")
    B((x - 0.07, (y0 + y1) / 2 - 0.07, 0.1), (x + 0.07, (y0 + y1) / 2 + 0.07, 1.05), "zaun")


fence_x(PX0, PX1, PY0, 5)
fence_x(PX0, 2.9, PY1, 1)
fence_x(4.4, PX1, PY1, 3)
fence_y(PY0, PY1, PX0)
fence_y(PY0, PY1, PX1)
# Water trough front right, a feeding rack on the left
B((8.2, -9.1, 0.1), (9.2, -8.6, 0.45), "holz_dunkel")
B((8.27, -9.04, 0.38), (9.13, -8.66, 0.42), "wasser")
B((1.7, -9.0, 0.1), (2.2, -7.9, 0.5), "holz_dunkel")
B((1.75, -8.95, 0.5), (2.15, -7.95, 0.72), "heu")

# --- Sacks by the door, shearing bench with a fleece on the right, hay at the back -----------------------------------------------------
for x, y, h in ((4.6, -5.6, 0.75), (5.15, -5.55, 0.68)):
    body.frustum((x, y, 0.1), (0.26, 0.22), (x, y, 0.1 + h), (0.2, 0.16), "sack")
    body.frustum((x, y, 0.1 + h), (0.08, 0.07), (x, y, 0.22 + h), (0.11, 0.09), "schnur")
SBX0, SBX1, SBY0, SBY1 = 7.0, 9.0, -4.3, -3.5
for x in (SBX0 + 0.15, SBX1 - 0.15):
    for y in (SBY0 + 0.12, SBY1 - 0.12):
        B((x - 0.06, y - 0.06, 0.1), (x + 0.06, y + 0.06, 0.72), "holz_dunkel")
B((SBX0, SBY0, 0.72), (SBX1, SBY1, 0.82), "holz")
heap(body, rng, 8.0, -3.9, 0.55, 0.3, (("alpaka_braun", 3), ("alpaka", 1)), 0.82, 8)
body.prism((8.5, -1.7, 0.45), "Z", 0.85, 0.35, 8, "heu", r1=0.8)
body.prism((8.5, -1.7, 1.2), "Z", 0.8, 0.4, 8, "heu", r1=0.35)

root = empty("farm_alpaca", (0, 0, 0), col)
ws["setup"](kit, col, root)

# Grazing: the brown alpaca and the young one, each with its own head
grazers = []
for x, y, facing, size, coat in ((3.0, -8.0, 1, 1.0, "alpaka_braun"), (5.4, -8.6, -1, 0.65, "alpaka")):
    hp = Part()
    pivot = alpaca(body, x, y, facing, head=hp, size=size, coat=coat)
    grazers.append((hp, pivot, facing))
body.finish("hof", (0, 0, 0), col, root)
heads = [(hp.finish("alpaka_hals.%d" % i, pivot, col, root), facing) for i, (hp, pivot, facing) in enumerate(grazers)]


def graze(ph):
    s = max(0.0, math.sin(2 * math.pi * ph))
    return min(1.0, s * 1.6)


tracks = []
for i, (ob, facing) in enumerate(heads):
    tracks.append((ob, "rotation_euler", 1, (lambda f, o: lambda ph: f * math.radians(100) * graze((ph + o) % 1.0))(facing, 0.5 * i)))
animate("grasen", 48, tracks)

# --- The spitter, the herder and the spit ----------------------------------------------------------------------------------------
AX, AY = 7.5, -7.75   # the cream alpaca, turned to look at the herder (+y)
p = Part()
hp = Part()
neck = alpaca(p, AX, AY, 1, head=hp)
spitter = p.finish("alpaka", (AX, AY, 0.1), col, root)
spitter.rotation_euler[2] = math.pi / 2
spit_head = hp.finish("alpaka_kopf", neck, col, spitter)   # built looking towards +x; the turn of the body carries it round to +y

HX, HY = 7.5, -5.65   # the herder, looking towards -y at the pen
p = Part()
figure(p, HX, HY, "poncho", "hose", "haut", hat="hut")
p.frustum((HX, HY, 0.95), (0.44, 0.32), (HX, HY, 1.5), (0.22, 0.17), "poncho")
p.frustum((HX, HY, 0.9), (0.45, 0.33), (HX, HY, 0.98), (0.45, 0.33), "poncho_rand")
p.prism((HX, HY, 1.86), "Z", 0.34, 0.015, 8, "hut")   # wide brim of the felt hat
pole(p, (HX + 0.45, HY - 0.15, 0.1), (HX + 0.5, HY - 0.2, 2.05), 0.04, "holz", 4)
herder = p.finish("hirte", (HX, HY, 0.1), col, root)

MOUTH = (AX, AY + 0.34 + 0.32, 0.1 + 1.55)   # tip of the head after the turn
p = Part()
p.prism(MOUTH, "Y", 0.07, 0.06, 5, "spucke")
spit = p.finish("spucke", MOUTH, col, root)

T_BACK, T_SPIT, T_OVER, T_UP = (0.12, 0.3), 0.32, 0.52, (0.58, 0.74)
FLY = (0.0, 2.6, 0.4)   # from the mouth over the ducking herder to behind him


def spit_at(t):
    u = ease(T_SPIT, T_OVER, t)
    return (FLY[0] * u, FLY[1] * u, FLY[2] * u + 0.35 * math.sin(math.pi * u))


duck = lambda t: ease(T_SPIT - 0.06, T_SPIT + 0.02, t) * (1.0 - ease(*T_UP, t))  # noqa: E731
tracks = [
    # head: back and up, then a jerk forward at the spit, back to rest
    (spit_head, "rotation_euler", 1, lambda t: -0.35 * ease(*T_BACK, t) * (1.0 - ease(T_SPIT - 0.01, T_SPIT + 0.03, t))
     + 0.3 * bump(t, T_SPIT - 0.01, 0.12)),
    (herder, "location", 2, lambda t: -0.35 * duck(t)),
    (herder, "rotation_euler", 0, lambda t: -0.35 * duck(t)),
    (herder, "rotation_euler", 2, lambda t: 0.25 * (bump(t, 0.78, 0.06) - bump(t, 0.84, 0.06) + bump(t, 0.9, 0.06))),
]
for ax in range(3):
    tracks.append((spit, "location", ax, (lambda ax: lambda t: spit_at(t)[ax])(ax)))
    tracks.append((spit, "scale", ax, lambda t: (max(0.01, 1.0 - ease(T_OVER - 0.05, T_OVER, t)) - 1.0) if T_SPIT < t < T_OVER else -0.99))
animate("spiel", 96, tracks)
bpy.context.scene.frame_set(0)
