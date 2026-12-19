# Paper mill (2x2 tiles = 10 x 10 m, devlog 092) for art/models/paper_mill.blend. Run in Blender:
#   exec(open("tools/blender/build_paper_mill.py").read(), {"__name__": "build"})
#
# A half-timbered mill house with a shingle roof. In front of it a mill race with a water wheel; the river lies beyond the front
# edge, and the game turns the building so that the front faces the river (sim::siteRot). On the right a yard with a line of
# sheets drying, behind it an open lean-to with the stamping mill: a cam shaft out of the house and three stampers over a trough
# of pulp. Logs for the pulp are stacked along the left wall of the house. In the yard stands the papermaker.
#
# Convention for buildings: the footprint is x in [0, 10], y in [-10, 0]; the front looks towards -y.
# Clip "stampfen" (48 frames, drive work): the wheel and the cam shaft turn once, each stamper is lifted by its cam and drops.
# Clip "spiel" (144 frames, drive time): the papermaker folds a sheet into a paper plane, throws it, follows it with his eyes
#   while it flies a loop over the yard, and catches it again.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit, ws = {}, {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
exec(open(ROOT + "/tools/blender/workshopkit.py").read(), ws)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]
figure, pole, ease = ws["figure"], ws["pole"], ws["ease"]

bpy.context.scene.name = "paper_mill"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "boden": "#8a7c5e", "stein": "#8e877b", "wasser": "#4f86a8", "putz": "#e4dac4", "fachwerk": "#4e3826",
    "schindel": "#6e5a48", "holz": "#8a6a44", "holz_dunkel": "#5c4230", "rinde": "#6e5136", "stirn": "#c8a878",
    "papier": "#f6f1e2", "brei": "#d8d2c0", "seil": "#c8b48a", "tuer": "#5a3b25",
    "kittel": "#3a6ea8", "hose": "#4a3c30", "haut": "#c89070", "schuerze": "#d8ccb0",
}.items():
    material(name, hexc)
ws["setup"](kit, col, None)

body = Part()
B = body.box
tau = 2 * math.pi

# Ground, and the mill race along the front between two stone kerbs (the river is beyond the front edge)
RY0, RY1 = -9.5, -8.1   # water of the race
B((0.25, -7.85, -1.25), (9.75, -0.25, 0.1), "boden")
B((0.25, RY0, -1.25), (9.75, RY1, 0.05), "wasser")   # just above the ground: the terrain hides anything below it
B((0.25, -9.75, -1.25), (9.75, RY0, 0.32), "stein")
B((0.25, RY1, -1.25), (9.75, -7.85, 0.32), "stein")

# The mill house: plaster walls, a timber frame on the front and the sides, a door, the gable roof with shingles
HX0, HX1, HY0, HY1, HZ = 1.6, 6.0, -7.4, -3.0, 3.0
B((HX0, HY0, 0.1), (HX1, HY1, HZ), "putz")
body.gable(HX0, HY0, HX1, HY1, HZ, 4.9, "putz", along="X", end="putz")
T = 0.09
for x in (HX0, 3.8, HX1):   # posts on the front and the back
    for y in (HY0, HY1):
        B((x - 0.12, y - T, 0.1), (x + 0.12, y + T, HZ), "fachwerk")
for y in (HY0 + 0.12, -5.2, HY1 - 0.12):   # posts on the sides
    for x in (HX0, HX1):
        B((x - T, y - 0.12, 0.1), (x + T, y + 0.12, HZ), "fachwerk")
for z in (0.1, 1.55, HZ - 0.2):   # sill, middle rail, top rail all round
    B((HX0 - T, HY0 - T, z), (HX1 + T, HY0 + T, z + 0.2), "fachwerk")
    B((HX0 - T, HY1 - T, z), (HX1 + T, HY1 + T, z + 0.2), "fachwerk")
    B((HX0 - T, HY0, z), (HX0 + T, HY1, z + 0.2), "fachwerk")
    B((HX1 - T, HY0, z), (HX1 + T, HY1, z + 0.2), "fachwerk")
for xa, xb in ((HX0 + 0.1, 3.7), (3.9, HX1 - 0.1)):   # braces in the upper field of the front
    pole(body, (xa, HY0 - T, 1.7), (xb, HY0 - T, HZ - 0.15), 0.08, "fachwerk", n=4)
B((4.55, HY0 - 0.12, 0.1), (5.35, HY0 + 0.05, 1.5), "tuer")   # door on the right of the wheel


def roof(x0, x1, yf, yb, ze, zr, th, mat):
    """Gable roof of two slabs (th measured vertically), ridge along x; yf/yb = eaves."""
    ym = (yf + yb) / 2
    for ya in (yf, yb):
        rings = [[(x, ya, ze), (x, ym, zr), (x, ym, zr + th), (x, ya, ze + th)] for x in (x0, x1)]
        body.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


roof(HX0 - 0.35, HX1 + 0.35, HY0 - 0.5, HY1 + 0.5, HZ - 0.3, 5.0, 0.25, "schindel")

# The axle of the wheel comes out of the front wall
WX, WY, WZ, WR = 3.0, -8.8, 1.15, 1.55
pole(body, (WX, HY0, WZ), (WX, WY + 0.2, WZ), 0.1, "holz_dunkel", n=6)
B((WX - 0.3, -7.85, 0.1), (WX + 0.3, HY0, WZ - 0.1), "stein")   # bearing block

# Logs stacked along the left wall
for i, (x, z) in enumerate(((0.6, 0.32), (1.05, 0.32), (0.83, 0.72))):
    for j, (y0, y1) in enumerate(((-7.1, -5.3), (-5.1, -3.3))):
        pole(body, (x, y0 + 0.1 * ((i + j) % 2), z), (x, y1, z), 0.21, "rinde", n=5, end="stirn")

# A line of sheets drying in the yard, along the front
LY, LZ = -7.35, 1.95
for x in (6.5, 9.5):
    B((x - 0.07, LY - 0.07, 0.1), (x + 0.07, LY + 0.07, LZ + 0.1), "holz_dunkel")
B((6.5, LY - 0.015, LZ - 0.015), (9.5, LY + 0.015, LZ + 0.015), "seil")
for k, x in enumerate((6.75, 7.45, 8.15, 8.85)):
    tilt = 0.06 * (k % 2)
    B((x, LY - 0.02 - tilt, LZ - 0.6), (x + 0.5, LY + 0.02 - tilt, LZ - 0.01), "papier")

# A stack of finished paper on a bench by the house
B((6.25, -6.4, 0.1), (6.95, -5.0, 0.55), "holz")
B((6.32, -6.2, 0.55), (6.88, -5.5, 0.78), "papier")

# The lean-to of the stamping mill at the back right: posts, a back wall, a roof falling to the front, a trough of pulp
SX0, SX1, SY0, SY1 = 6.3, 9.6, -3.1, -0.45
for x in (SX0 + 0.1, (SX0 + SX1) / 2, SX1 - 0.1):
    B((x - 0.09, SY0 - 0.09, 0.1), (x + 0.09, SY0 + 0.09, 2.6), "holz_dunkel")
B((SX0, SY1 - 0.15, 0.1), (SX1, SY1, 3.1), "holz")
body.loft([[(x, SY0 - 0.35, 2.55), (x, SY1, 3.15), (x, SY1, 3.35), (x, SY0 - 0.35, 2.75)] for x in (SX0 - 0.1, SX1 + 0.1)],
          ["schindel"] * 4, cap0="schindel", cap1="schindel")
B((6.6, -2.25, 0.1), (9.3, -1.25, 0.55), "holz")       # trough
B((6.7, -2.15, 0.55), (9.2, -1.35, 0.58), "brei")       # pulp in it
STAMPERS = (7.1, 7.95, 8.8)
SY, SHY, SHZ = -1.75, -0.95, 2.1   # stampers at y SY; the cam shaft runs along x behind them
for x in STAMPERS:   # guides of the stampers: two rails above the trough
    B((x - 0.32, SY - 0.2, 1.9), (x + 0.32, SY - 0.14, 2.02), "holz_dunkel")

root = empty("paper_mill", (0, 0, 0), col)
body.finish("muehle", (0, 0, 0), col, root)

# --- Clip "stampfen" -------------------------------------------------------------------------------------------------------
# The water wheel: two rims, crossed spokes, ten paddles; it turns about y
p = Part()
N = 10
for s in (-1, 1):
    y = WY + s * 0.36
    ring = []
    for k in range(N):
        a = tau * k / N
        ring.append([(WX + r * math.cos(a), y + d, WZ + r * math.sin(a)) for r, d in ((WR - 0.18, -0.05), (WR, -0.05), (WR, 0.05), (WR - 0.18, 0.05))])
    for k in range(N):
        a, b = ring[k], ring[(k + 1) % N]
        p.loft([a, b], ["holz"] * 4)
    for k in range(2):
        a = tau * k / 4 + math.pi / 4
        pole(p, (WX - (WR - 0.15) * math.cos(a), y, WZ - (WR - 0.15) * math.sin(a)), (WX + (WR - 0.15) * math.cos(a), y, WZ + (WR - 0.15) * math.sin(a)),
             0.06, "holz", n=4)
for k in range(N):
    a = tau * (k + 0.5) / N
    c, sn = math.cos(a), math.sin(a)
    rect = []
    for r, t in ((WR - 0.5, -0.04), (WR + 0.12, -0.04), (WR + 0.12, 0.04), (WR - 0.5, 0.04)):
        rect.append((r * c - t * sn, r * sn + t * c))
    p.loft([[(WX + u, WY + y, WZ + v) for u, v in rect] for y in (-0.42, 0.42)], ["holz_dunkel"] * 4, cap0="holz_dunkel", cap1="holz_dunkel")
p.prism((WX, WY, WZ), "Y", 0.22, 0.45, 6, "holz_dunkel")
wheel = p.finish("wasserrad", (WX, WY, WZ), col, root)

# The cam shaft from the house wall to the end of the lean-to, with one cam per stamper at a third of a turn from the next
p = Part()
p.prism((7.8, SHY, SHZ), "X", 0.14, 1.95, 6, "holz_dunkel")
for k, x in enumerate(STAMPERS):
    a = tau * k / 3
    c, sn = math.cos(a), math.sin(a)
    rect = [(r * c - t * sn, r * sn + t * c) for r, t in ((0.05, -0.07), (0.42, -0.07), (0.42, 0.07), (0.05, 0.07))]
    p.loft([[(x + dx, SHY + u, SHZ + v) for u, v in rect] for dx in (-0.08, 0.08)], ["holz"] * 4, cap0="holz", cap1="holz")
shaft = p.finish("nockenwelle", (7.8, SHY, SHZ), col, root)

# The stampers: a post with a tappet towards the shaft and an iron-shod head
stampers = []
for k, x in enumerate(STAMPERS):
    p = Part()
    B2 = p.box
    B2((x - 0.13, SY - 0.13, 0.6), (x + 0.13, SY + 0.13, 2.4), "holz")
    B2((x - 0.08, SY + 0.13, 1.72), (x + 0.08, SY + 0.6, 1.84), "holz_dunkel")   # tappet the cam lifts
    B2((x - 0.17, SY - 0.17, 0.58), (x + 0.17, SY + 0.17, 0.85), "holz_dunkel")
    stampers.append(p.finish("stampfer.%d" % k, (x, SY, 0.6), col, root))


def stamp(ph, k):
    """Height of stamper k: its cam lifts it slowly for a third of the turn, then it drops at once."""
    u = (ph - k / 3.0) % 1.0
    if u < 0.3:
        return 0.4 * ease(0.0, 0.3, u)
    if u < 0.36:
        return 0.4 * (1.0 - (u - 0.3) / 0.06) ** 2
    return 0.0


animate("stampfen", 48, [
    (wheel, "rotation_euler", 1, lambda ph: tau * ph),
    (shaft, "rotation_euler", 0, lambda ph: -tau * ph),
] + [(s, "location", 2, (lambda k: lambda ph: stamp(ph, k))(k)) for k, s in enumerate(stampers)])

# --- Clip "spiel": the papermaker and his paper plane ------------------------------------------------------------------------
MX, MY = 7.9, -5.6
p = Part()
figure(p, MX, MY, "kittel", "hose", "haut", apron="schuerze")
p.prism((MX, MY, 1.86), "Z", 0.18, 0.05, 6, "hose", r1=0.15)   # flat cap
man = p.finish("mann", (MX, MY, 0.1), col, root)

# His arms: from the shoulders forward to the hands in front of his chest; they swing up for the throw
p = Part()
for s in (-1, 1):
    p.beam((MX + s * 0.3, MY - 0.02, 1.38), (MX + s * 0.1, MY - 0.5, 1.12), 0.06, "kittel")
arms = p.finish("mann.arme", (MX, MY - 0.02, 1.38), col, man)

# The plane: nose towards +x, two wings and a keel of paper, half a metre long so that one sees it from the game camera
p = Part()
PL = 0.6
nose, tail = (PL / 2, 0.0, 0.0), (-PL / 2, 0.0, 0.0)


def leaf(tri, d):
    """A paper triangle with a little thickness `d` (a closed prism, so that it shows from both sides)."""
    p.loft([[(x - d[0], y - d[1], z - d[2]) for x, y, z in tri], [(x + d[0], y + d[1], z + d[2]) for x, y, z in tri]], ["papier"] * 3,
           cap0="papier", cap1="papier")


for s in (-1, 1):
    leaf([nose, (-PL / 2, s * 0.26, 0.04), tail], (0.0, 0.0, 0.008))
leaf([nose, tail, (-PL / 2, 0.0, -0.1)], (0.0, 0.008, 0.0))
plane_ob = p.finish("flieger", (0.0, 0.0, 0.0), col, root)
FRAMES = 144
HOLD = (MX, MY - 0.5, 1.15)   # in his hands


def seq(t, keys):
    """Smooth from key to key: keys = [(t, value), ...] sorted, held before the first and after the last."""
    if t <= keys[0][0]:
        return keys[0][1]
    for (a, va), (b, vb) in zip(keys, keys[1:]):
        if t <= b:
            return va + (vb - va) * ease(a, b, t)
    return keys[-1][1]


THROW, CATCH = 0.26, 0.84   # the plane leaves his hands and comes back
LC, LR = (8.0, -5.0), 1.45  # middle and radius of the loop over the yard, clear of the gable


def flight(t):
    """Where the plane is: in his hands, then once round the loop, rising and gliding down again, back into his hands."""
    if t <= THROW or t >= CATCH:
        x, y, z = HOLD
        if t < THROW:   # folding: the sheet bobs a little in his hands
            z += 0.04 * math.sin(tau * 3 * t / THROW)
        return x, y, z
    u = (t - THROW) / (CATCH - THROW)
    a = -math.pi / 2 + tau * ease(0.0, 1.0, u)
    x, y = LC[0] + LR * math.cos(a), LC[1] + LR * math.sin(a)
    w = 1.0 - ease(0.0, 0.2, u) + ease(0.8, 1.0, u)   # from his hands onto the loop, and back
    x, y = x + (HOLD[0] - LC[0]) * w, y + (HOLD[1] - (LC[1] - LR)) * w
    z = HOLD[2] + 2.4 * math.sin(math.pi * u) ** 0.8
    return x, y, z


pts = [flight(f / FRAMES) for f in range(FRAMES + 1)]


def fly_heading(i):
    """Direction the plane flies in frame i, from its neighbours."""
    a, b = pts[max(0, i - 1)], pts[min(FRAMES, i + 1)]
    return math.atan2(b[1] - a[1], b[0] - a[0])


def yaw_to(x, y):
    """Yaw of the man (his front is -y) so that he looks at x, y."""
    return math.atan2(x - MX, -(y - MY))


look = []
for i in range(FRAMES + 1):
    t = i / FRAMES
    x, y, _ = pts[i]
    target = yaw_to(x, y) if THROW < t < CATCH and math.hypot(x - MX, y - MY) > 0.6 else 0.0
    look.append(target)
for i in range(1, FRAMES + 1):
    look[i] = look[i - 1] + ((look[i] - look[i - 1] + math.pi) % tau - math.pi)
# He turns his whole body, but not faster than a quarter turn per half second, and back to the front at the end
smooth = [0.0] * (FRAMES + 1)
for i in range(1, FRAMES + 1):
    d = look[i] - smooth[i - 1]
    smooth[i] = smooth[i - 1] + max(-0.2, min(0.2, d))
lift = smooth[-1]
for i in range(int(0.88 * FRAMES), FRAMES + 1):
    smooth[i] -= lift * ease(0.88, 1.0, i / FRAMES)
smooth[-1] = 0.0


def table(values):
    return lambda ph: values[min(FRAMES, int(round(ph * FRAMES)))]


def held(i):
    """In his hands the plane turns with him: its place relative to him at rest, turned by his yaw."""
    t = i / FRAMES
    if THROW < t < CATCH:
        return pts[i]
    yaw = smooth[i]
    dx, dy = HOLD[0] - MX, HOLD[1] - MY
    c, s = math.cos(yaw), math.sin(yaw)
    return MX + dx * c - dy * s, MY + dx * s + dy * c, pts[i][2]


pos = [held(i) for i in range(FRAMES + 1)]
# Heading: in his hands it points where he looks (-y turned by his yaw); in the air where it flies; after the catch he turns it
# back in his hands. Unwrapped, so that it never spins round the long way; the last frame may differ from the first by full turns.
yaw_plane = []
for i in range(FRAMES + 1):
    t = i / FRAMES
    hold = -math.pi / 2 + smooth[i]
    if t <= THROW:
        h = hold
    elif t < CATCH:
        h = fly_heading(i)
    else:
        h = arrive + ((hold - arrive + math.pi) % tau - math.pi)
        h = arrive + (h - arrive) * ease(CATCH, CATCH + 0.08, t)
    if yaw_plane:
        h = yaw_plane[-1] + ((h - yaw_plane[-1] + math.pi) % tau - math.pi)
    if t < CATCH:
        arrive = h
    yaw_plane.append(h)
bank = [0.0] * (FRAMES + 1)
for i in range(1, FRAMES):   # it leans into the curve
    if THROW < i / FRAMES < CATCH:
        bank[i] = max(-0.7, min(0.7, -4.0 * (yaw_plane[i + 1] - yaw_plane[i - 1])))
arm_up = [(0.0, 0.0), (0.18, 0.0), (0.23, -1.2), (0.27, 0.2), (0.34, 0.0), (0.76, 0.0), (0.82, -0.9), (0.88, 0.0)]   # negative = up

animate("spiel", FRAMES, [
    (man, "rotation_euler", 2, table(smooth)),
    (arms, "rotation_euler", 0, lambda t: seq(t, arm_up)),
    (plane_ob, "location", 0, table([v[0] for v in pos])),
    (plane_ob, "location", 1, table([v[1] for v in pos])),
    (plane_ob, "location", 2, table([v[2] for v in pos])),
    (plane_ob, "rotation_euler", 2, table(yaw_plane)),
    (plane_ob, "rotation_euler", 0, table(bank)),
])
bpy.context.scene.frame_set(0)
