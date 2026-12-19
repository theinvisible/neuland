# Dye works (2x2 tiles = 10 x 10 m, devlog 093) for art/models/dye_works.blend. Run in Blender:
#   exec(open("tools/blender/build_dye_works.py").read(), {"__name__": "build"})
#
# At the back a plank workshop with a board roof and a wide door. In front a yard with three vats of dye on stone plinths, red,
# orange and yellow, as safflower dyes. Over the red vat a reel on two trestles lifts a length of cloth in and out of the dye. The
# dyer, in an apron spotted with dye, stirs the orange vat with a pole. Under the eaves a line with four coloured lengths of
# cloth drying.
#
# Convention for buildings: the footprint is x in [0, 10], y in [-10, 0]; the front looks towards -y.
# Clip "faerben" (48 frames, drive work): the reel turns and the cloth dips into the red vat and comes up again; the dyer stirs.
# Clip "spiel" (144 frames, drive time): a white cat walks up, jumps onto the rim of the red vat and balances along it, slips
#   and falls in with a splash; a red cat jumps out, shakes itself and runs into the workshop; later the white one comes out of
#   the door again and sits down where it started. The colour of a part cannot change, so there are two cats: the one that is
#   not there is shrunk to nothing inside the vat or the house (like the smoke puffs, workshopkit.swell).
#   The dyer does not look after the cat: he moves in "faerben", and a part may move in one clip only (data/model_defs.cpp).
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit, ws = {}, {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
exec(open(ROOT + "/tools/blender/workshopkit.py").read(), ws)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]
figure, pole, ease = ws["figure"], ws["pole"], ws["ease"]

bpy.context.scene.name = "dye_works"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "boden": "#8a7c5e", "stein": "#8e877b", "bretter": "#8a6a44", "dach": "#6a5038", "holz_dunkel": "#5c4230",
    "fass": "#7a5634", "reif": "#3e3a36", "rot": "#b8242a", "orange": "#e8701e", "gelb": "#f2b42a",
    "tuch_rot": "#c8302a", "tuch_orange": "#ee8030", "tuch_gelb": "#f6c43a", "tuch_rosa": "#e87890", "seil": "#c8b48a",
    "tuer": "#5a3b25", "kittel": "#3a6ea8", "hose": "#4a3c30", "haut": "#c89070", "schuerze": "#d8ccb0",
    "katze_weiss": "#f2eee6", "katze_rot": "#c8282e", "nase": "#e89aa0",
}.items():
    material(name, hexc)
ws["setup"](kit, col, None)
tau = 2 * math.pi

body = Part()
B = body.box

# Ground
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "boden")

# The workshop at the back: plank walls, a wide door, a board roof with its ridge along x
HX0, HX1, HY0, HY1, HZ = 1.0, 9.0, -3.5, -0.6, 2.8
B((HX0, HY0, 0.1), (HX1, HY1, HZ), "bretter")
body.gable(HX0, HY0, HX1, HY1, HZ, 4.3, "bretter", along="X", end="bretter")
for x in (HX0, (HX0 + HX1) / 2, HX1):
    B((x - 0.12, HY0 - 0.1, 0.1), (x + 0.12, HY0 + 0.05, HZ), "holz_dunkel")
B((HX0, HY0 - 0.1, HZ - 0.2), (HX1, HY0 + 0.05, HZ), "holz_dunkel")
DOOR = (6.8, HY0)
B((DOOR[0] - 0.6, HY0 - 0.12, 0.1), (DOOR[0] + 0.6, HY0 + 0.02, 2.0), "tuer")
B((2.2, HY0 - 0.12, 1.2), (3.2, HY0 + 0.02, 1.9), "holz_dunkel")   # shutter of a window


def roof(x0, x1, yf, yb, ze, zr, th, mat):
    """Gable roof of two slabs (th measured vertically), ridge along x; yf/yb = eaves."""
    ym = (yf + yb) / 2
    for ya in (yf, yb):
        rings = [[(x, ya, ze), (x, ym, zr), (x, ym, zr + th), (x, ya, ze + th)] for x in (x0, x1)]
        body.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


roof(HX0 - 0.3, HX1 + 0.3, HY0 - 0.9, HY1 + 0.35, HZ - 0.35, 4.4, 0.22, "dach")

# The line of coloured cloth under the eaves, along the front of the workshop
LY, LZ = -4.25, 2.3
for x in (1.2, 8.8):
    B((x - 0.07, LY - 0.07, 0.1), (x + 0.07, LY + 0.07, LZ + 0.08), "holz_dunkel")
B((1.2, LY - 0.015, LZ - 0.015), (8.8, LY + 0.015, LZ + 0.015), "seil")
for k, (x, mat) in enumerate(((1.6, "tuch_rot"), (3.3, "tuch_gelb"), (5.0, "tuch_orange"), (7.3, "tuch_rosa"))):   # the cats pass the gap before the door
    B((x, LY - 0.03, 0.55 + 0.1 * (k % 2)), (x + 1.3, LY + 0.03, LZ - 0.01), mat)


def vat(c, r, top, dye):
    """A round vat of staves with two iron hoops on a stone plinth, full of dye."""
    x, y = c
    body.prism((x, y, 0.2), "Z", r + 0.12, 0.1, 8, "stein")
    body.prism((x, y, (0.3 + top) / 2), "Z", r * 0.92, (top - 0.3) / 2, 10, "fass", r1=r)
    for z in (0.5, top - 0.25):
        rr = r * 0.92 + (r - r * 0.92) * (z - 0.3) / (top - 0.3)
        body.prism((x, y, z), "Z", rr + 0.025, 0.05, 10, "reif")
    body.prism((x, y, top), "Z", r - 0.1, 0.02, 10, dye)   # the dye on top of the closed body, a rim of wood around it


RED, RR, RTOP = (3.0, -6.4), 0.95, 1.15
vat(RED, RR, RTOP, "rot")
ORANGE, OR = (6.0, -7.3), 0.8
vat(ORANGE, OR, 1.05, "orange")
YELLOW, YR = (8.3, -5.6), 0.75
vat(YELLOW, YR, 1.0, "gelb")

# Two trestles of the reel over the red vat
for x in (RED[0] - 1.25, RED[0] + 1.25):
    for s in (-1, 1):
        pole(body, (x, RED[1] + s * 0.45, 0.1), (x, RED[1], 2.1), 0.07, "holz_dunkel", n=4)

root = empty("dye_works", (0, 0, 0), col)
body.finish("faerberei", (0, 0, 0), col, root)

# --- Clip "faerben" ---------------------------------------------------------------------------------------------------------
# The reel: a roller along x with four slats, turning about x
p = Part()
p.prism((RED[0], RED[1], 2.05), "X", 0.16, 1.2, 6, "holz_dunkel")
for k in range(4):
    a = tau * k / 4
    p.box((RED[0] - 0.55, RED[1] + 0.2 * math.cos(a) - 0.04, 2.05 + 0.2 * math.sin(a) - 0.04),
          (RED[0] + 0.55, RED[1] + 0.2 * math.cos(a) + 0.04, 2.05 + 0.2 * math.sin(a) + 0.04), "fass")
reel = p.finish("haspel", (RED[0], RED[1], 2.05), col, root)

# The length of cloth from the reel into the dye: it goes down into the vat and comes up again
p = Part()
p.box((RED[0] - 0.45, RED[1] + 0.17, 0.95), (RED[0] + 0.45, RED[1] + 0.23, 2.28), "tuch_rot")   # its top stays in the reel
p.box((RED[0] - 0.45, RED[1] - 0.23, 0.95), (RED[0] + 0.45, RED[1] - 0.17, 2.28), "tuch_rot")
cloth = p.finish("bahn", (RED[0], RED[1], 2.05), col, root)

# The dyer south of the orange vat, looking at it (+y): built looking towards -y, then turned half round
MX, MY = ORANGE[0], ORANGE[1] - 1.3
p = Part()
figure(p, MX, MY, "kittel", "hose", "haut", apron="schuerze")
for k, (dx, dz) in enumerate(((-0.1, 0.9), (0.08, 1.1), (0.12, 0.7))):   # spots of dye on the apron
    p.box((MX + dx - 0.05, MY - 0.24, dz), (MX + dx + 0.05, MY - 0.2, dz + 0.08), ("rot", "orange", "gelb")[k])
p.prism((MX, MY, 1.86), "Z", 0.18, 0.05, 6, "hose", r1=0.15)
man = p.finish("faerber", (MX, MY, 0.1), col, root)
man.rotation_euler[2] = math.pi

# His arms and the pole: from the shoulders to the hands, the pole down into the vat
p = Part()
for s in (-1, 1):
    p.beam((MX + s * 0.3, MY - 0.02, 1.38), (MX + s * 0.08, MY - 0.5, 1.15), 0.06, "kittel")
pole(p, (MX, MY - 0.45, 1.6), (MX, MY - 1.25, 0.75), 0.04, "holz_dunkel", n=4)
arms = p.finish("faerber.arme", (MX, MY - 0.02, 1.38), col, man)

animate("faerben", 48, [
    (reel, "rotation_euler", 0, lambda ph: -tau * ph),
    (cloth, "location", 2, lambda ph: -0.3 * (0.5 - 0.5 * math.cos(tau * ph))),
    (man, "rotation_euler", 2, lambda ph: 0.12 * math.sin(tau * ph)),
    (arms, "rotation_euler", 2, lambda ph: 0.3 * math.sin(tau * ph)),
    (arms, "rotation_euler", 0, lambda ph: 0.12 * math.cos(tau * ph)),
])

# --- Clip "spiel": the cat ---------------------------------------------------------------------------------------------------


def cat(name, fur):
    """A cat looking towards +x, about twice life size so that one sees it from the game camera; origin between its feet."""
    q = Part()
    for dx in (-0.2, 0.2):
        for dy in (-0.09, 0.09):
            q.box((dx - 0.04, dy - 0.04, 0.0), (dx + 0.04, dy + 0.04, 0.2), fur)
    q.frustum((-0.3, 0.0, 0.3), (0.13, 0.14), (0.28, 0.0, 0.32), (0.12, 0.13), fur, axis="X")   # body
    q.box((0.24, -0.12, 0.3), (0.46, 0.12, 0.52), fur)                                         # head
    for s in (-1, 1):
        q.frustum((0.34, s * 0.08, 0.52), (0.04, 0.04), (0.34, s * 0.08, 0.64), (0.01, 0.01), fur)   # ears
    q.box((0.46, -0.03, 0.4), (0.48, 0.03, 0.44), "nase")
    pole(q, (-0.3, 0.0, 0.36), (-0.42, 0.0, 0.7), 0.035, fur, n=4)                              # tail
    return q.finish(name, (0.0, 0.0, 0.0), col, root)


white = cat("katze.weiss", "katze_weiss")
red = cat("katze.rot", "katze_rot")
drops = []
for k in range(3):
    q = Part()
    q.prism((0, 0, 0), "Z", 0.08, 0.06, 5, "rot")
    drops.append(q.finish("spritzer.%d" % k, (0.0, 0.0, 0.0), col, root))

FRAMES = 144
SIT = (4.9, -8.6)      # where the white cat sits at the start and at the end
NEAR = (3.75, -7.7)    # beside the red vat, before the jump
ANG0 = math.atan2(NEAR[1] - RED[1], NEAR[0] - RED[0])
ANG1 = ANG0 + 1.1      # along the rim, counter-clockwise, then it slips
OUT = (4.2, -8.3)      # where the red cat lands
HIDE_VAT = (RED[0], RED[1], 0.45)
HIDE_DOOR = (DOOR[0], DOOR[1] + 0.3, 0.1)


def rim(a, lift=0.0):
    return RED[0] + 0.88 * math.cos(a), RED[1] + 0.88 * math.sin(a), RTOP + lift


def lerp(a, b, u):
    return tuple(a[i] + (b[i] - a[i]) * u for i in range(3))


def hop(a, b, u, h):
    """From a to b in a jump of height h."""
    p = lerp(a, b, u)
    return p[0], p[1], p[2] + h * math.sin(math.pi * u)


def white_at(t):
    """Position, visible (0..1) of the white cat."""
    s0 = (SIT[0], SIT[1], 0.1)
    n0 = (NEAR[0], NEAR[1], 0.1)
    if t < 0.14:
        return s0, 1.0
    if t < 0.24:
        return lerp(s0, n0, ease(0.14, 0.24, t)), 1.0
    if t < 0.3:
        return hop(n0, rim(ANG0), ease(0.24, 0.3, t), 0.5), 1.0
    if t < 0.48:
        return rim(ANG0 + (ANG1 - ANG0) * ease(0.3, 0.48, t)), 1.0
    if t < 0.56:   # slips and falls in
        u = ease(0.48, 0.56, t)
        return lerp(rim(ANG1), HIDE_VAT, u), 1.0 - ease(0.52, 0.56, t)
    if t < 0.88:
        return HIDE_VAT, 0.0
    d0 = (DOOR[0], DOOR[1] - 0.6, 0.1)
    if t < 0.9:
        return d0, ease(0.88, 0.9, t)
    return lerp(d0, s0, ease(0.9, 0.99, t)), 1.0


def red_at(t):
    """Position, visible of the red cat."""
    o = (OUT[0], OUT[1], 0.1)
    d = (DOOR[0], DOOR[1] - 0.2, 0.1)
    if t < 0.56:
        return HIDE_VAT, 0.0
    if t < 0.64:   # out of the vat in one jump
        u = ease(0.56, 0.64, t)
        return hop(HIDE_VAT, o, u, 1.2), ease(0.56, 0.59, t)
    if t < 0.74:
        return o, 1.0
    if t < 0.86:
        return lerp(o, d, ease(0.74, 0.86, t)), 1.0 - ease(0.84, 0.86, t)
    return HIDE_DOOR, 0.0


def heading(f, at):
    """Direction of travel in frame f, held while it stands still."""
    for k in range(f, -1, -1):
        a, b = at(max(0, k - 1) / FRAMES)[0], at(min(FRAMES, k + 1) / FRAMES)[0]
        if math.hypot(b[0] - a[0], b[1] - a[1]) > 0.004:
            return math.atan2(b[1] - a[1], b[0] - a[0])
    return 0.0


def unwrap(vals):
    out = [vals[0]]
    for v in vals[1:]:
        out.append(out[-1] + ((v - out[-1] + math.pi) % tau - math.pi))
    return out


WP = [white_at(f / FRAMES) for f in range(FRAMES + 1)]
RP = [red_at(f / FRAMES) for f in range(FRAMES + 1)]
WH = unwrap([heading(f, white_at) for f in range(FRAMES + 1)])
RH = unwrap([heading(f, red_at) for f in range(FRAMES + 1)])
# At the start and the end the white cat sits looking at the camera's side of the yard (-y)
for i in range(FRAMES + 1):
    t = i / FRAMES
    if t < 0.14:
        WH[i] = WH[i] + (-math.pi / 2 - WH[i]) * (1 - ease(0.1, 0.14, t))
    if t > 0.97:
        WH[i] = WH[i] + ((-math.pi / 2 + round((WH[i] + math.pi / 2) / tau) * tau) - WH[i]) * ease(0.97, 1.0, t)
# Balancing on the rim: it wobbles; the red one shakes itself
w_roll = [0.25 * math.sin(tau * 5 * i / FRAMES) if 0.3 < i / FRAMES < 0.48 else 0.0 for i in range(FRAMES + 1)]
r_roll = [0.4 * math.sin(tau * 14 * i / FRAMES) * math.sin(math.pi * (i / FRAMES - 0.64) / 0.1) if 0.64 < i / FRAMES < 0.74 else 0.0
          for i in range(FRAMES + 1)]


def table(values):
    return lambda ph: values[min(FRAMES, int(round(ph * FRAMES)))]


def scale_track(vis):
    return table([max(0.01, v) - 1.0 for v in vis])


tracks = []
for ob, pos, hd, roll in ((white, WP, WH, w_roll), (red, RP, RH, r_roll)):
    tracks += [(ob, "location", i, table([p[0][i] for p in pos])) for i in range(3)]
    tracks += [(ob, "rotation_euler", 2, table(hd)), (ob, "rotation_euler", 0, table(roll))]
    tracks += [(ob, "scale", i, scale_track([p[1] for p in pos])) for i in range(3)]

# The splash: three drops of red fly up out of the vat and fall back
for k, ob in enumerate(drops):
    a = ANG1 + (k - 1) * 0.9
    start, end = (RED[0], RED[1], RTOP), (RED[0] + 0.6 * math.cos(a), RED[1] + 0.6 * math.sin(a), RTOP - 0.1)
    pos = [hop(start, end, min(1.0, max(0.0, (i / FRAMES - 0.53) / 0.1)), 1.0 + 0.3 * k) for i in range(FRAMES + 1)]
    vis = [1.0 if 0.53 < i / FRAMES < 0.63 else 0.0 for i in range(FRAMES + 1)]
    tracks += [(ob, "location", i, table([p[i] for p in pos])) for i in range(3)]
    tracks += [(ob, "scale", i, scale_track(vis)) for i in range(3)]

animate("spiel", FRAMES, tracks)
bpy.context.scene.frame_set(0)
