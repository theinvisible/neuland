# Kite maker (2x2 tiles = 10 x 10 m, devlog 094) for art/models/kite_maker.blend. Run in Blender:
#   exec(open("tools/blender/build_kite_maker.py").read(), {"__name__": "build"})
#
# At the back a half-timbered workshop with a shingle roof; two finished kites hang on its front wall. From a short mast on the
# ridge a string runs up to a diamond kite in red and orange with a tail of yellow bows, flying over the roof. In the yard the kite
# maker in the colour of the party stands behind his bench: on it a frame of two laths with paper on it, pots of paint, rolls of
# paper. A bundle of laths and a reel of string lean against the right side of the workshop.
#
# Convention for buildings: the footprint is x in [0, 10], y in [-10, 0]; the front looks towards -y.
# Clip "bespannen" (48 frames, drive work): the maker leans over the bench and smooths the paper over the frame with both hands,
#   then paints it with a brush. At phase 0 everything rests: that is where the clip stands when the buffer is full.
# Clip "spiel" (144 frames, drive time): the kite sways gently on its string and the bows of its tail swing; once a round it flies
#   a loop. The string is a node of its own that follows the kite (turned and stretched). Kite, tail and string move only in
#   "spiel", the maker only in "bespannen": a node may move in one clip only (data/model_defs.cpp).
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit, ws = {}, {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
exec(open(ROOT + "/tools/blender/workshopkit.py").read(), ws)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]
figure, pole, ease, bump = ws["figure"], ws["pole"], ws["ease"], ws["bump"]

bpy.context.scene.name = "kite_maker"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "boden": "#8a7c5e", "pflaster": "#9a9184", "sockel": "#8e877b", "putz": "#e6dcc4", "balken": "#5a3f28", "dach": "#6e5a48",
    "holz": "#8a6a44", "holz_dunkel": "#5c4230", "leiste": "#c8a878", "tuer": "#5a3b25", "papier": "#f4eedc",
    "rot": "#c8302a", "orange": "#ee8030", "gelb": "#f6c43a", "seil": "#e8dcc0",
    "kittel": "#3a6ea8", "hose": "#4a3c30", "haut": "#c89070", "schuerze": "#d8ccb0",
}.items():
    material(name, hexc)
ws["setup"](kit, col, None)
tau = 2 * math.pi

body = Part()
B = body.box


def slab(part, pts, y, th, mat):
    """A flat polygon in the x-z plane at depth y (thickness th): pts = [(x, z), ...]."""
    part.loft([[(x, y - th / 2, z) for x, z in pts], [(x, y + th / 2, z) for x, z in pts]], [mat] * len(pts), cap0=mat, cap1=mat)


def sail(part, cx, cy, cz, s, c1="rot", c2="orange"):
    """A diamond kite in the x-z plane facing -y, the crossing of its laths at (cx, cy, cz), s = size (1 = 1.2 x 1.7 m)."""
    top, left, right, bot, mid = (cx, cz + 0.6 * s), (cx - 0.6 * s, cz), (cx + 0.6 * s, cz), (cx, cz - 1.1 * s), (cx, cz)
    for tri, mat in (((top, left, mid), c1), ((top, mid, right), c2), ((left, bot, mid), c2), ((mid, bot, right), c1)):
        slab(part, tri, cy, 0.04 * s, mat)
    part.box((cx - 0.03 * s, cy - 0.06 * s, cz - 1.08 * s), (cx + 0.03 * s, cy - 0.02 * s, cz + 0.58 * s), "holz_dunkel")
    part.box((cx - 0.58 * s, cy - 0.06 * s, cz - 0.03 * s), (cx + 0.58 * s, cy - 0.02 * s, cz + 0.03 * s), "holz_dunkel")


def bows(part, cx, cy, top, length, n, s, mat="gelb"):
    """A piece of tail from (cx, top) down: a cord with n bows, in the x-z plane."""
    part.box((cx - 0.015 * s, cy - 0.015 * s, top - length), (cx + 0.015 * s, cy + 0.015 * s, top), "seil")
    for k in range(n):
        z = top - length * (k + 0.6) / n
        for d in (-1, 1):
            slab(part, [(cx, z), (cx + d * 0.22 * s, z + 0.13 * s), (cx + d * 0.22 * s, z - 0.13 * s)], cy, 0.03 * s, mat)


# Ground, a paved strip before the bench
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.08), "boden")
B((2.8, -8.2, 0.08), (6.4, -5.0, 0.1), "pflaster")

# --- Half-timbered workshop at the back ---------------------------------------------------------------------------------------------
WX0, WX1, WY0, WY1, WZ, RZ = 1.0, 7.4, -4.4, -0.8, 2.7, 4.4
B((WX0 - 0.1, WY0 - 0.1, 0.0), (WX1 + 0.1, WY1 + 0.1, 0.4), "sockel")
B((WX0, WY0, 0.4), (WX1, WY1, WZ), "putz")
for x in (WX0, 2.8, 4.6, 5.4, WX1):   # posts on the front
    B((x - 0.08, WY0 - 0.06, 0.4), (x + 0.08, WY0, WZ), "balken")
for x in (WX0, WX1):
    B((x - 0.08, WY1 - 0.08, 0.4), (x + 0.08, WY1 + 0.08, WZ), "balken")
B((WX0, WY0 - 0.06, 1.55), (WX1, WY0, 1.65), "balken")   # rail along the front
B((WX0, WY0 - 0.06, WZ - 0.12), (WX1, WY0, WZ), "balken")
for xa, xb in ((WX0, 2.8), (5.4, WX1)):                    # braces
    body.beam((xa + 0.1, WY0 - 0.04, 0.45), (xb - 0.1, WY0 - 0.04, 1.5), 0.05, "balken")
body.gable(WX0, WY0, WX1, WY1, WZ, RZ - 0.1, "putz", along="X", end="putz")
DOOR = 5.0
B((DOOR - 0.45, WY0 - 0.1, 0.4), (DOOR + 0.45, WY0 + 0.02, 2.2), "tuer")
B((6.0, WY0 - 0.1, 1.75), (6.9, WY0 + 0.02, 2.45), "holz_dunkel")   # window shutter


def roof(x0, x1, yf, yb, ze, zr, th, mat):
    """Gable roof of two slabs (th measured vertically), ridge along x; yf/yb = eaves."""
    ym = (yf + yb) / 2
    for ya in (yf, yb):
        rings = [[(x, ya, ze), (x, ym, zr), (x, ym, zr + th), (x, ya, ze + th)] for x in (x0, x1)]
        body.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


roof(WX0 - 0.3, WX1 + 0.3, WY0 - 0.6, WY1 + 0.35, WZ - 0.25, RZ, 0.22, "dach")
RY = (WY0 - 0.6 + WY1 + 0.35) / 2

# The mast on the ridge that holds the string
MAST = (2.2, RY, RZ + 1.0)
pole(body, (MAST[0], RY, RZ + 0.1), MAST, 0.07, "holz_dunkel", n=5)

# Two finished kites on the front wall, their tails hanging down
for x, z, c1, c2 in ((1.95, 1.95, "orange", "rot"), (3.7, 2.05, "rot", "orange")):
    sail(body, x, WY0 - 0.1, z, 0.45, c1, c2)
    bows(body, x, WY0 - 0.1, z - 0.5, 0.9, 2, 0.6)

# A bundle of laths and a reel of string against the right side of the workshop
for k in range(5):
    pole(body, (WX1 + 0.35 + 0.09 * k, WY0 + 0.6 + 0.05 * (k % 2), 0.1), (WX1 + 0.2 + 0.07 * k, WY0 + 0.95, 2.1 - 0.06 * k), 0.035,
         "leiste", n=4)
body.prism((8.6, -5.2, 0.38), "X", 0.3, 0.2, 8, "holz")
body.prism((8.6, -5.2, 0.38), "X", 0.22, 0.17, 8, "seil")
for s in (-1, 1):
    B((8.6 + s * 0.24 - 0.04, -5.25, 0.08), (8.6 + s * 0.24 + 0.04, -5.15, 0.4), "holz_dunkel")

# The bench in the yard, the maker behind it looking at the camera's side (-y)
BX0, BX1, BY0, BY1, BZ = 3.2, 6.0, -6.75, -6.05, 0.9
B((BX0, BY0, BZ - 0.08), (BX1, BY1, BZ), "holz")
for x in (BX0 + 0.15, BX1 - 0.15):
    for y in (BY0 + 0.12, BY1 - 0.12):
        B((x - 0.06, y - 0.06, 0.08), (x + 0.06, y + 0.06, BZ - 0.08), "holz_dunkel")
MX = 4.6
# On the bench: the frame with its paper, lying flat, so the camera looks at it
FY = (BY0 + BY1) / 2
for tri in (((MX, FY + 0.5), (MX - 0.42, FY + 0.05), (MX, FY + 0.05)), ((MX, FY + 0.5), (MX, FY + 0.05), (MX + 0.42, FY + 0.05)),
            ((MX - 0.42, FY + 0.05), (MX, FY - 0.3), (MX, FY + 0.05)), ((MX, FY + 0.05), (MX, FY - 0.3), (MX + 0.42, FY + 0.05))):
    body.loft([[(x, y, BZ) for x, y in tri], [(x, y, BZ + 0.02) for x, y in tri]], ["papier"] * 3, cap0="papier", cap1="papier")
B((MX - 0.02, FY - 0.32, BZ + 0.02), (MX + 0.02, FY + 0.52, BZ + 0.05), "leiste")
B((MX - 0.44, FY + 0.03, BZ + 0.02), (MX + 0.44, FY + 0.07, BZ + 0.05), "leiste")
B((MX - 0.18, FY + 0.12, BZ + 0.02), (MX - 0.02, FY + 0.3, BZ + 0.025), "rot")    # the first paint on it
# Pots of paint at the left end, rolls of paper at the right
for k, mat in enumerate(("rot", "orange", "gelb")):
    x = BX0 + 0.3 + 0.28 * k
    body.prism((x, FY, BZ + 0.1), "Z", 0.1, 0.1, 6, "holz_dunkel")
    body.prism((x, FY, BZ + 0.205), "Z", 0.08, 0.005, 6, mat)
for k in range(3):
    body.prism((BX1 - 0.45, BY0 + 0.15 + 0.2 * k, BZ + 0.09 + 0.0 * k), "X", 0.09, 0.35, 6, "papier")
body.prism((BX1 - 0.45, BY0 + 0.35, BZ + 0.26), "X", 0.09, 0.35, 6, "papier")
# A crate of finished kites at the front right of the yard
B((7.2, -8.7, 0.08), (8.6, -7.7, 0.7), "holz")
for k, (c1, c2) in enumerate((("rot", "orange"), ("orange", "rot"))):
    sail(body, 7.6 + 0.55 * k, -8.2 + 0.1 * k, 1.05, 0.42, c1, c2)

root = empty("kite_maker", (0, 0, 0), col)
body.finish("drachenmacher", (0, 0, 0), col, root)

# --- Clip "bespannen": the maker --------------------------------------------------------------------------------------------------
MY = BY1 + 0.5
p = Part()
figure(p, MX, MY, "kittel", "hose", "haut", apron="schuerze")
p.prism((MX, MY, 1.86), "Z", 0.18, 0.05, 6, "hose", r1=0.15)   # cap
man = p.finish("macher", (MX, MY, 0.1), col, root)

SH = 1.38   # shoulder height
arms = []
for s, name in ((-1, "macher.arm_l"), (1, "macher.arm_r")):
    p = Part()
    hand = (MX + s * 0.2, FY + 0.15, BZ + 0.12)
    p.beam((MX + s * 0.3, MY - 0.02, SH), hand, 0.06, "kittel")
    p.box((hand[0] - 0.06, hand[1] - 0.06, hand[2] - 0.06), (hand[0] + 0.06, hand[1] + 0.06, hand[2] + 0.06), "haut")
    if s > 0:   # the brush in the right hand, its tip red
        pole(p, (hand[0], hand[1], hand[2] + 0.12), (hand[0] - 0.05, hand[1] - 0.12, hand[2] - 0.08), 0.02, "holz_dunkel", n=4)
        p.box((hand[0] - 0.08, hand[1] - 0.15, hand[2] - 0.12), (hand[0] - 0.02, hand[1] - 0.1, hand[2] - 0.06), "rot")
    arms.append(p.finish(name, (MX + s * 0.3, MY - 0.02, SH), col, man))
arm_l, arm_r = arms


def stroke(ph):
    """Smoothing the paper: both hands sweep out to the sides and back, twice."""
    return bump(ph, 0.05, 0.4) * math.sin(tau * 2 * (ph - 0.05) / 0.4) if 0.05 < ph < 0.45 else 0.0


def paint(ph):
    """Painting: the brush goes to and fro four times."""
    return bump(ph, 0.52, 0.42) * math.sin(tau * 4 * (ph - 0.52) / 0.42) if 0.52 < ph < 0.94 else 0.0


animate("bespannen", 48, [
    (man, "rotation_euler", 0, lambda ph: 0.22 * bump(ph, 0.04, 0.42) + 0.12 * bump(ph, 0.5, 0.46)),   # leans over the bench
    (arm_l, "rotation_euler", 2, lambda ph: 0.3 * stroke(ph)),
    (arm_r, "rotation_euler", 2, lambda ph: -0.3 * stroke(ph) + 0.25 * paint(ph)),
    (arm_r, "rotation_euler", 0, lambda ph: 0.1 * abs(paint(ph))),
])

# --- Clip "spiel": the kite on its string -----------------------------------------------------------------------------------------
TILT = -0.35                      # the kite leans back, its face turned a little up to the camera
K0 = (6.8, -3.0, 9.8)             # where the crossing of its laths rests
U = (1.0, 0.0, 0.0)
V = (0.0, -math.sin(TILT), math.cos(TILT))   # "up" in the plane of the kite
R = 1.4                           # radius of the loop

kite = empty("drache", K0, col, root)
kite.rotation_euler[0] = TILT
# Built upright around K0 in model coordinates; the empty leans them back (children sit relative to the pivot of their parent)
KX, KY, KZ = K0
p = Part()
sail(p, KX, KY, KZ, 1.0)
canvas = p.finish("drache.segel", K0, col, kite)
p = Part()
bows(p, KX, KY, KZ - 1.1, 1.2, 2, 1.0)
tail1 = p.finish("drache.schwanz", (KX, KY, KZ - 1.1), col, canvas)
p = Part()
bows(p, KX, KY, KZ - 2.3, 1.2, 2, 1.0)
tail2 = p.finish("drache.schwanz2", (KX, KY, KZ - 2.3), col, tail1)

p = Part()   # the string, 1 m along +z; turned to the kite and stretched to its length in every frame
p.box((MAST[0] - 0.02, MAST[1] - 0.02, MAST[2]), (MAST[0] + 0.02, MAST[1] + 0.02, MAST[2] + 1.0), "seil")
string = p.finish("schnur", MAST, col, root)

FRAMES = 144
L0, L1 = 0.4, 0.65   # the loop


def theta(t):
    return tau * ease(L0, L1, t)


def offset(t):
    """Offset of the kite in its own plane (along U, along V): a gentle sway, and the loop to the left and round."""
    th = theta(t)
    ou = 0.3 * math.sin(tau * 2 * t) + R * (math.cos(th) - 1.0)
    ov = 0.15 * math.sin(tau * 3 * t) + R * math.sin(th)
    return ou, ov


def spin(t):
    """Turn of the kite in its plane: its nose follows the loop (velocity along (-sin th, cos th) = nose at -th)."""
    return 0.12 * math.sin(tau * 2 * t + 0.5) - theta(t)


def lag(t):
    """The tail trails behind while the kite turns fast."""
    return 0.9 * bump(t, L0 + 0.02, L1 - L0)


def where(t):
    ou, ov = offset(t)
    return tuple(K0[i] + U[i] * ou + V[i] * ov for i in range(3))


def frames(fn):
    vals = [fn(f / FRAMES) for f in range(FRAMES + 1)]
    return lambda ph: vals[min(FRAMES, int(round(ph * FRAMES)))]


def aim(t):
    """Euler x, y and the length that point the string from the mast to the kite (XYZ: R = Ry Rx, +z to d)."""
    k = where(t)
    d = [k[i] - MAST[i] for i in range(3)]
    n = math.sqrt(sum(v * v for v in d))
    return -math.asin(d[1] / n), math.atan2(d[0], d[2]), n


tracks = [(kite, "location", i, frames(lambda t, i=i: where(t)[i] - K0[i])) for i in range(3)]
tracks += [
    (canvas, "rotation_euler", 1, frames(spin)),
    (tail1, "rotation_euler", 1, frames(lambda t: 0.18 * math.sin(tau * 2 * t - 0.8) + lag(t))),
    (tail2, "rotation_euler", 1, frames(lambda t: 0.22 * math.sin(tau * 2 * t - 1.6) + 0.7 * lag(max(0.0, t - 0.03)))),
    (string, "rotation_euler", 0, frames(lambda t: aim(t)[0])),
    (string, "rotation_euler", 1, frames(lambda t: aim(t)[1])),
    (string, "scale", 2, frames(lambda t: aim(t)[2] - 1.0)),
]
animate("spiel", FRAMES, tracks)
bpy.context.scene.frame_set(0)
