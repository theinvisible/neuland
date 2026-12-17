# Toolsmith (2x2 tiles = 10 x 10 m, devlog 084) for art/models/toolsmith.blend. Run in Blender:
#   exec(open("tools/blender/build_toolsmith.py").read(), {"__name__": "build"})
#
# At the back the open smithy: stone walls on three sides, shingle roof on posts, the forge with its chimney on the left, a bench on the
# right. In the yard the anvil with the smith, a rack with finished tools, a trough of water, a grindstone and a stack of bars.
# Clip "schmieden" (drive work): the smith hammers, sparks fly. Clip "spiel" (drive time): a nail hops off the anvil, bounces across the
# yard, looks around and hops back; the fire flickers.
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
pole, heap, figure, ease, bump, age = ws["pole"], ws["heap"], ws["figure"], ws["ease"], ws["bump"], ws["age"]

bpy.context.scene.name = "toolsmith"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "boden": "#8a7c66", "russ": "#4a433c", "stein": "#a0978a", "stein_dunkel": "#7e766a", "stein_hell": "#b8afa0", "ziegel": "#9a5a40", "ziegel_hell": "#b06c4c",
    "balken": "#6b4a2b", "holz": "#a07f52", "holz_hell": "#bd9a68", "holz_dunkel": "#5c4230", "dach": "#5f6a72", "first": "#444c52",
    "glut": "#ff7a2a", "glut_hell": "#ffc050", "loch": "#1a120c", "eisen": "#3a3632", "stahl": "#9aa0a8", "stahl_hell": "#c4c9d0", "amboss": "#4c5058",
    "barren": "#8c9098", "barren_dunkel": "#70747c", "wasser": "#5a86a0", "kohle": "#24211f", "kohle_hell": "#3e3a38",
    "haut": "#d8a080", "hemd": "#b0a890", "hose": "#4a3c30", "schuerze": "#6a4630", "haar": "#5a3018", "schild": "#8a6238",
}.items():
    material(name, hexc)

rng = random.Random("toolsmith")
body = Part()
B = body.box

# Yard, soot in and before the smithy
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.08), "boden")
B((0.9, -5.2, 0.08), (9.1, -0.9, 0.11), "russ")

# Walls: back in full height, the sides only halfway, quoins at the corners
X0, X1, Y0, Y1, ZW = 0.95, 9.05, -4.5, -0.85, 2.75
B((X0, Y1 - 0.4, 0.05), (X1, Y1, ZW), "stein")
B((X0, Y0 + 1.1, 0.05), (X0 + 0.4, Y1 - 0.4, ZW), "stein")
B((X1 - 0.4, Y0 + 1.1, 0.05), (X1, Y1 - 0.4, 1.35), "stein")
B((X1 - 0.45, Y0 + 1.05, 1.35), (X1 + 0.05, Y1 - 0.4, 1.47), "stein_hell")
for x in (X0, X1):
    for k in range(6):
        w = 0.34 if k % 2 else 0.22
        B((x - 0.06 if x < 5 else x - w, Y1 - w, 0.05 + 0.45 * k), (x + w if x < 5 else x + 0.06, Y1 + 0.06, 0.45 + 0.45 * k), "stein_hell")
# Posts at the front with braces
for x in (X0 + 0.2, 5.0, X1 - 0.2):
    B((x - 0.15, Y0 - 0.05, 0.05), (x + 0.15, Y0 + 0.25, ZW), "balken")
    B((x - 0.24, Y0 - 0.14, 0.05), (x + 0.24, Y0 + 0.34, 0.3), "stein_dunkel")
    for s in (-1, 1):
        if X0 < x + s * 0.8 < X1:
            pole(body, (x + s * 0.1, Y0 + 0.1, ZW - 0.75), (x + s * 0.75, Y0 + 0.1, ZW - 0.08), 0.07, "balken", 4)
B((X1 - 0.35, Y1 - 2.2, 1.4), (X1 - 0.1, Y1 - 1.95, ZW), "balken")
B((X0 - 0.15, Y0 - 0.06, ZW - 0.02), (X1 + 0.15, Y0 + 0.26, ZW + 0.2), "balken")
# Roof: ridge along x
YE0, YE1, ZE, ZR = Y0 - 0.55, Y1 + 0.5, ZW + 0.12, 4.45
YM = (YE0 + YE1) / 2


def eave(x):
    return [(x, YE0, ZE), (x, YM, ZR), (x, YE1, ZE), (x, YE1, ZE + 0.17), (x, YM, ZR + 0.17), (x, YE0, ZE + 0.17)]


body.loft([eave(X0 - 0.4), eave(X1 + 0.4)], ["dach"] * 6, cap0="balken", cap1="balken")
B((X0 - 0.45, YM - 0.14, ZR + 0.06), (X1 + 0.45, YM + 0.14, ZR + 0.27), "first")
for x in (X0 + 0.05, X1 - 0.25):  # gables of boards
    body.loft([[(x + o, Y0 + 0.1, ZW + 0.15), (x + o, Y1 - 0.1, ZW + 0.15), (x + o, YM, ZR - 0.05)] for o in (0.0, 0.2)], ["holz"] * 3, cap0="holz", cap1="holz")

# Forge: brick hearth with hood and chimney on the left
B((1.5, -3.2, 0.05), (3.4, -1.3, 0.95), "ziegel")
B((1.42, -3.28, 0.95), (3.48, -1.25, 1.07), "stein_hell")
B((1.75, -2.95, 1.07), (3.15, -1.6, 1.12), "kohle")
body.frustum((2.45, -2.1, 2.1), (0.95, 0.8), (2.45, -2.0, 3.2), (0.42, 0.42), "ziegel_hell")
B((2.03, -2.42, 3.2), (2.87, -1.58, 5.35), "ziegel")
B((1.95, -2.5, 5.35), (2.95, -1.5, 5.52), "stein_hell")
B((2.2, -2.25, 5.52), (2.7, -1.75, 5.56), "loch")
for s in (-1, 1):
    B((2.45 + s * 0.85 - 0.08, -2.9, 1.07), (2.45 + s * 0.85 + 0.08, -2.74, 2.15), "eisen")
# Bench with a vice, tools on the wall behind it
B((5.6, -2.2, 0.85), (8.5, -1.3, 1.0), "holz")
for x in (5.75, 8.35):
    B((x - 0.1, -2.1, 0.05), (x + 0.1, -1.4, 0.85), "balken")
B((6.0, -2.35, 0.95), (6.35, -2.0, 1.3), "amboss")
for k, x in enumerate((6.9, 7.35, 7.8)):
    pole(body, (x, -2.0, 1.04), (x + 0.12, -1.5, 1.04), 0.035, "holz_hell", 4)
    B((x - 0.1, -2.1, 1.0), (x + 0.1, -1.96, 1.12), "stahl")

# Anvil on its block in the middle of the yard
AX, AY = 4.35, -6.75
body.prism((AX, AY, 0.33), "Z", 0.42, 0.3, 8, "holz_dunkel", r1=0.38)
body.prism((AX, AY, 0.5), "Z", 0.42, 0.05, 8, "eisen")
B((AX - 0.26, AY - 0.2, 0.63), (AX + 0.26, AY + 0.2, 0.76), "amboss")
B((AX - 0.16, AY - 0.13, 0.76), (AX + 0.16, AY + 0.13, 0.9), "amboss")
B((AX - 0.42, AY - 0.19, 0.9), (AX + 0.34, AY + 0.19, 1.07), "amboss")
pole(body, (AX + 0.34, AY, 0.99), (AX + 0.86, AY, 1.03), 0.13, "amboss", 6, r1=0.025)
B((AX - 0.38, AY - 0.05, 1.07), (AX + 0.12, AY + 0.05, 1.12), "glut")  # the workpiece

# Rack with finished tools, front right
for s, x in ((-1, 6.35), (1, 9.35)):
    for y0 in (-8.95, -7.95):
        pole(body, (x, y0, 0.05), (x, -8.45, 1.65), 0.07, "balken", 4)
pole(body, (6.2, -8.45, 1.6), (9.5, -8.45, 1.6), 0.07, "holz", 5)
B((6.3, -9.0, 0.3), (9.4, -8.88, 0.42), "holz")


def tool(x, kind):
    """Leans at the rail with its foot in front, head up."""
    foot, top = (x, -9.12, 0.1), (x, -8.55, 1.78)
    pole(body, foot, top, 0.035, "holz_hell", 4)
    cx, cy, cz = top
    if kind == "axe":
        body.loft([[(cx - 0.06, cy - 0.04, cz - 0.2), (cx - 0.06, cy + 0.04, cz - 0.2), (cx - 0.06, cy + 0.04, cz), (cx - 0.06, cy - 0.04, cz)],
                   [(cx + 0.28, cy - 0.01, cz - 0.3), (cx + 0.28, cy + 0.01, cz - 0.3), (cx + 0.28, cy + 0.01, cz + 0.08), (cx + 0.28, cy - 0.01, cz + 0.08)]], ["stahl_hell"] * 4, cap0="stahl", cap1="stahl_hell")
    elif kind == "hammer":
        B((cx - 0.2, cy - 0.08, cz - 0.12), (cx + 0.2, cy + 0.08, cz + 0.06), "amboss")
    elif kind == "shovel":
        body.frustum((cx, cy, cz - 0.05), (0.16, 0.025), (cx, cy + 0.04, cz + 0.36), (0.12, 0.02), "stahl_hell")
    elif kind == "pick":
        pole(body, (cx - 0.02, cy, cz - 0.02), (cx + 0.38, cy, cz - 0.16), 0.05, "stahl", 4, r1=0.01)
        pole(body, (cx + 0.02, cy, cz - 0.02), (cx - 0.38, cy, cz - 0.16), 0.05, "stahl", 4, r1=0.01)
    else:  # rake
        B((cx - 0.26, cy - 0.04, cz - 0.04), (cx + 0.26, cy + 0.04, cz + 0.04), "stahl")
        for k in range(4):
            B((cx - 0.24 + 0.15 * k, cy - 0.16, cz - 0.03), (cx - 0.2 + 0.15 * k, cy, cz + 0.02), "stahl")


for x, kind in ((6.75, "axe"), (7.3, "hammer"), (7.8, "shovel"), (8.35, "pick"), (8.95, "rake")):
    tool(x, kind)

# Trough of water beside the anvil, bars front left, coal at the wall, grindstone right
B((1.9, -6.3, 0.08), (3.2, -5.6, 0.62), "holz_dunkel")
B((2.0, -6.2, 0.56), (3.1, -5.7, 0.63), "wasser")
for lvl in range(3):
    for k in range(4 - lvl):
        x = 0.85 + 0.46 * k + 0.23 * lvl
        body.frustum((x, -8.55, 0.1 + 0.2 * lvl), (0.19, 0.62), (x, -8.55, 0.28 + 0.2 * lvl), (0.14, 0.56), "barren" if (k + lvl) % 2 else "barren_dunkel")
heap(body, rng, 1.25, -5.95, 0.55, 0.5, (("kohle", 3), ("kohle_hell", 1)), n=7)
GX, GY = 8.2, -6.2
for s in (-1, 1):
    pole(body, (GX - 0.4, GY + s * 0.22, 0.05), (GX, GY + s * 0.2, 0.85), 0.06, "balken", 4)
    pole(body, (GX + 0.4, GY + s * 0.22, 0.05), (GX, GY + s * 0.2, 0.85), 0.06, "balken", 4)
body.prism((GX, GY, 0.8), "Y", 0.42, 0.09, 10, "stein_hell")
pole(body, (GX, GY - 0.3, 0.8), (GX, GY + 0.3, 0.8), 0.04, "eisen", 4)
# Sign at the left post: a hammer on a board
pole(body, (X0 + 0.2, Y0, 2.45), (X0 + 0.2, Y0 - 1.0, 2.45), 0.05, "eisen", 4)
B((X0 + 0.16, Y0 - 0.95, 1.65), (X0 + 0.24, Y0 - 0.2, 2.35), "schild")
for o in (0.11, 0.29):
    B((X0 + o - 0.015, Y0 - 0.6, 1.75), (X0 + o + 0.015, Y0 - 0.53, 2.1), "holz_hell")
    B((X0 + o - 0.02, Y0 - 0.76, 2.08), (X0 + o + 0.02, Y0 - 0.38, 2.24), "stahl_hell")

root = empty("toolsmith", (0, 0, 0), col)
ws["setup"](kit, col, root)
body.finish("haus", (0, 0, 0), col, root)

# --- The smith behind the anvil ------------------------------------------------------------------------------------------------------
SX, SY = AX - 0.1, AY + 0.95
p = Part()
figure(p, SX, SY, "hemd", "hose", "haut", hat="haar", apron="schuerze")
p.frustum((SX, SY - 0.16, 1.5), (0.14, 0.05), (SX, SY - 0.17, 1.68), (0.13, 0.04), "haar")  # beard
pole(p, (SX + 0.33, SY, 1.36), (SX + 0.18, SY - 0.48, 1.14), 0.09, "haut", 5)               # left hand with the tongs
pole(p, (SX + 0.2, SY - 0.42, 1.15), (AX + 0.02, AY + 0.04, 1.12), 0.025, "eisen", 4)
smith = p.finish("schmied", (SX, SY, 0.08), col, root)
p = Part()
SH = (SX - 0.36, SY, 1.36)
pole(p, SH, (SX - 0.30, SY - 0.5, 1.22), 0.1, "haut", 5)
pole(p, (SX - 0.30, SY - 0.46, 1.22), (SX - 0.14, SY - 0.92, 1.26), 0.035, "holz_hell", 4)
p.box((SX - 0.24, SY - 1.05, 1.13), (SX - 0.04, SY - 0.83, 1.4), "eisen")
arm = p.finish("hammer", SH, col, smith)

HITS = 3  # per cycle, the third one is followed by a pause
BLOWS = (0.22, 0.46, 0.70)


def swing(t):
    """Angle of the arm: raised before each blow, down on it."""
    r = 0.0
    for b in BLOWS:
        r = max(r, ease(b - 0.17, b - 0.05, t) * (1.0 - ease(b - 0.045, b, t)) if t < b else 0.0)
    return r


tracks = [(arm, "rotation_euler", 0, lambda t: -1.25 * swing(t)), (smith, "rotation_euler", 0, lambda t: -0.08 * swing(t) + 0.06 * sum(bump(t, b - 0.01, 0.08) for b in BLOWS))]
for i in range(9):  # sparks: each flies at every blow, in its own direction
    q = Part()
    q.frustum((0, 0, -0.05), (0.035, 0.035), (0, 0, 0.05), (0.01, 0.01), "glut_hell" if i % 2 else "glut")
    ob = q.finish("funke.%d" % i, (0, 0, 0), col, root)
    at = (AX - 0.12, AY, 1.14)
    ob.location = at
    ob["pivot"] = list(at)
    a, v, up = 2 * math.pi * (i + 0.5 * rng.random()) / 9, rng.uniform(0.55, 1.0), rng.uniform(0.7, 1.3)

    def since(t):
        for b in BLOWS:
            g = age(t, b - 0.005, 0.16)
            if g is not None:
                return g
        return None
    tracks += [(ob, "location", 0, (lambda a, v: lambda t: v * math.cos(a) * (since(t) or 0.0))(a, v)), (ob, "location", 1, (lambda a, v: lambda t: v * math.sin(a) * (since(t) or 0.0))(a, v)),
               (ob, "location", 2, (lambda up: lambda t: (lambda g: up * 4 * g * (1 - g) * 0.6 - 0.6 * g * g)(since(t) or 0.0))(up))]
    tracks += [(ob, "scale", ax, lambda t: -0.99 if since(t) is None else -0.6 * since(t)) for ax in range(3)]
animate("schmieden", 72, tracks)

# --- The nail ------------------------------------------------------------------------------------------------------------------------------
NX, NY, NZ = AX + 0.24, AY - 0.12, 1.10
p = Part()
pole(p, (NX - 0.17, NY, NZ + 0.02), (NX + 0.10, NY, NZ + 0.02), 0.012, "stahl", 4, r1=0.032)
p.prism((NX + 0.115, NY, NZ + 0.02), "X", 0.085, 0.016, 6, "stahl_hell")
nail = p.finish("nagel", (NX - 0.03, NY, NZ + 0.02), col, root)
# Stations: time of landing, place (offset), height of the hop that leads there
G = -(NZ - 0.16)
HOPS = ((0.10, (0.0, 0.0, 0.0), 0.0), (0.20, (0.9, -0.55, G), 0.9), (0.27, (1.5, -0.95, G), 0.6), (0.33, (1.95, -1.3, G), 0.4), (0.38, (2.25, -1.5, G), 0.22),
        (0.62, (2.25, -1.5, G), 0.0), (0.69, (1.45, -1.0, G), 0.5), (0.76, (0.75, -0.5, G), 0.6), (0.86, (0.0, 0.0, 0.0), 1.1))


def nail_at(t):
    last = HOPS[0]
    for h in HOPS[1:]:
        if t < h[0]:
            u = min(max((t - last[0]) / (h[0] - last[0]), 0.0), 1.0)
            return [last[1][i] + (h[1][i] - last[1][i]) * u + (4 * h[2] * u * (1 - u) if i == 2 else 0.0) for i in range(3)], u, h
        last = h
    return list(last[1]), 1.0, last


def upright(t):  # on its point while it is on its way, head up
    return ease(0.10, 0.17, t) * (1.0 - ease(0.79, 0.86, t))


def spin(t):
    return -2 * math.pi * (ease(0.11, 0.20, t) + ease(0.20, 0.27, t) - ease(0.69, 0.76, t) - ease(0.76, 0.86, t))


tracks = [(nail, "location", ax, (lambda ax: lambda t: nail_at(t)[0][ax])(ax)) for ax in range(3)]
tracks += [(nail, "rotation_euler", 1, lambda t: -0.5 * math.pi * upright(t) + spin(t)),
           (nail, "rotation_euler", 2, lambda t: 0.7 * math.sin(2 * math.pi * 2 * (t - 0.40) / 0.2) if 0.40 < t < 0.60 else 0.0)]
tracks += [(nail, "scale", ax, lambda t: 0.9 * ease(0.10, 0.14, t) * (1.0 - ease(0.82, 0.86, t))) for ax in range(3)]  # larger than life on its trip, otherwise nobody sees it
p = Part()
for x, y, h in ((2.2, -2.4, 0.55), (2.55, -2.2, 0.75), (2.8, -2.5, 0.45)):
    p.frustum((x, y, 1.1), (0.17, 0.15), (x + 0.03, y, 1.1 + h), (0.02, 0.02), "glut" if x < 2.5 or x > 2.7 else "glut_hell")
p.box((1.95, -2.75, 1.1), (2.95, -1.85, 1.16), "glut")
fire = p.finish("feuer", (2.45, -2.3, 1.1), col, root)
tracks += [(fire, "scale", 2, lambda t: 0.22 * math.sin(2 * math.pi * 11 * t) + 0.13 * math.sin(2 * math.pi * 17 * t)), (fire, "scale", 0, lambda t: 0.05 * math.sin(2 * math.pi * 7 * t))]
animate("spiel", 144, tracks)
bpy.context.scene.frame_set(0)
