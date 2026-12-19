# Cigar maker (2x2 tiles = 10 x 10 m, devlog 096) for art/models/cigar_maker.blend. Run in Blender:
#   exec(open("tools/blender/build_cigar_maker.py").read(), {"__name__": "build"})
#
# At the back a plastered shop with a tiled roof: a door on the left, on the right a shop window with a counter of cigar boxes
# under a striped awning. Beside the house an open drying rack, three rails of tobacco leaves from green at the back to brown at
# the front. In the yard the cigar maker in the colour of the party stands behind his rolling table, a straw hat on his head and
# a cigar in his mouth: leaves and a mould on his left, a row of finished cigars on his right. A signpost with a big wooden cigar
# at the front left, a bale of tobacco before the rack, a stack of cigar boxes at the front right.
#
# Convention for buildings: the footprint is x in [0, 10], y in [-10, 0]; the front looks towards -y.
# Clip "rollen" (48 frames, drive work): he leans over the table and rolls a cigar under both palms, four times forth and back,
#   then lays it aside with one hand. At phase 0 everything rests: that is where the clip stands when the buffer is full.
# Clip "spiel" (144 frames, drive time): the tip of his cigar flares up, and he puffs three smoke rings that rise towards the
#   camera and grow wide and thin. The third is small and fast and flies through the first.
#   The man himself does not move for it: he moves in "rollen", and a part may move in one clip only (data/model_defs.cpp).
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit, ws = {}, {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
exec(open(ROOT + "/tools/blender/workshopkit.py").read(), ws)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]
figure, pole, puff, ring, bump, age, swell = ws["figure"], ws["pole"], ws["puff"], ws["ring"], ws["bump"], ws["age"], ws["swell"]

bpy.context.scene.name = "cigar_maker"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "boden": "#8a7c5e", "pflaster": "#9a9184", "sockel": "#8e877b", "putz": "#e4d2a4", "balken": "#5a3f28", "dach": "#8a4a36",
    "holz": "#8a6a44", "holz_dunkel": "#5c4230", "tuer": "#5a3b25", "fenster": "#3a3028", "eisen": "#3e3a36", "seil": "#c8b48a",
    "plane_hell": "#ece2c8", "plane_rot": "#a8402e", "kiste": "#a07848", "etikett": "#a82a24", "gold": "#d0a030",
    "blatt_gruen": "#7a8a3a", "blatt_gelb": "#b89a3c", "blatt_braun": "#8a5a2c", "zigarre": "#7a4a26", "asche": "#b8b4ac",
    "glut": "#f07a20", "rauch": "#dcdad2",
    "kittel": "#3a6ea8", "hose": "#4a3c30", "haut": "#c89070", "schuerze": "#d8ccb0", "hut": "#d8c080",
}.items():
    material(name, hexc)
root = empty("cigar_maker", (0, 0, 0), col)
ws["setup"](kit, col, root)
tau = 2 * math.pi

body = Part()
B = body.box


def slab(part, pts, y, th, mat):
    """A flat polygon in the x-z plane at depth y (thickness th): pts = [(x, z), ...]."""
    part.loft([[(x, y - th / 2, z) for x, z in pts], [(x, y + th / 2, z) for x, z in pts]], [mat] * len(pts), cap0=mat, cap1=mat)


def leaf(part, x, y, top, length, mat, lean=0.0):
    """A tobacco leaf hanging from (x, top), its face to the front."""
    w = 0.34 * length
    slab(part, [(x, top), (x - w / 2 + lean, top - 0.38 * length), (x + lean * 1.6, top - length), (x + w / 2 + lean, top - 0.38 * length)], y, 0.03, mat)


def cigar(part, a, b, r, band=None):
    """A cigar from a to b, with a band near a if asked for."""
    pole(part, a, b, r, "zigarre", n=6)
    if band:
        m = [a[i] + 0.22 * (b[i] - a[i]) for i in range(3)]
        e = [a[i] + 0.32 * (b[i] - a[i]) for i in range(3)]
        pole(part, m, e, r * 1.12, band, n=6)


def roof(x0, x1, yf, yb, ze, zr, th, mat):
    """Gable roof of two slabs (th measured vertically), ridge along x; yf/yb = eaves."""
    ym = (yf + yb) / 2
    for ya in (yf, yb):
        rings = [[(x, ya, ze), (x, ym, zr), (x, ym, zr + th), (x, ya, ze + th)] for x in (x0, x1)]
        body.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


def box_of_cigars(part, x0, y0, z0, w=0.7, d=0.45, h=0.22):
    """A flat wooden box with a red label and a gold edge on its front."""
    part.box((x0, y0, z0), (x0 + w, y0 + d, z0 + h), "kiste")
    part.box((x0 + 0.12, y0 - 0.01, z0 + 0.05), (x0 + w - 0.12, y0, z0 + h - 0.05), "etikett")
    part.box((x0 + 0.2, y0 - 0.02, z0 + 0.09), (x0 + w - 0.2, y0 - 0.01, z0 + h - 0.09), "gold")


# Ground, a paved strip where the maker stands
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.08), "boden")
B((3.0, -8.2, 0.08), (6.6, -5.4, 0.1), "pflaster")

# --- The shop at the back -----------------------------------------------------------------------------------------------------
HX0, HX1, HY0, HY1, HZ, RZ = 0.9, 6.5, -4.6, -0.9, 2.7, 4.3
B((HX0 - 0.1, HY0 - 0.1, 0.0), (HX1 + 0.1, HY1 + 0.1, 0.4), "sockel")
B((HX0, HY0, 0.4), (HX1, HY1, HZ), "putz")
for x in (HX0, 3.0, HX1):   # posts on the front
    B((x - 0.08, HY0 - 0.06, 0.4), (x + 0.08, HY0, HZ), "balken")
for x in (HX0, HX1):
    B((x - 0.08, HY1 - 0.08, 0.4), (x + 0.08, HY1 + 0.08, HZ), "balken")
B((HX0, HY0 - 0.06, HZ - 0.12), (HX1, HY0, HZ), "balken")
body.gable(HX0, HY0, HX1, HY1, HZ, RZ - 0.1, "putz", along="X", end="putz")
roof(HX0 - 0.3, HX1 + 0.3, HY0 - 0.45, HY1 + 0.35, HZ - 0.25, RZ, 0.22, "dach")
DOOR = 1.95
B((DOOR - 0.45, HY0 - 0.1, 0.4), (DOOR + 0.45, HY0 + 0.02, 2.2), "tuer")
B((DOOR - 0.55, HY0 - 0.45, 0.2), (DOOR + 0.55, HY0 - 0.05, 0.4), "sockel")   # the step before it

# The shop window with its counter and the striped awning
WX0, WX1 = 3.5, 6.1
B((WX0, HY0 - 0.04, 1.05), (WX1, HY0 + 0.02, 2.1), "fenster")
B((WX0 - 0.08, HY0 - 0.08, 0.98), (WX1 + 0.08, HY0, 1.05), "balken")
B((WX0 - 0.1, HY0 - 0.6, 0.98), (WX1 + 0.1, HY0 - 0.04, 1.05), "holz")     # the counter
for x in (WX0 + 0.05, WX1 - 0.05):
    body.beam((x, HY0 - 0.55, 1.0), (x, HY0 - 0.05, 0.5), 0.04, "holz_dunkel")   # its struts
for k in range(3):
    box_of_cigars(body, WX0 + 0.12 + 0.84 * k, HY0 - 0.52, 1.05, w=0.68, d=0.4, h=0.2)
box_of_cigars(body, WX0 + 0.5, HY0 - 0.5, 1.25, w=0.68, d=0.4, h=0.2)
AY0, AZ0, AZ1, STRIPS = HY0 - 1.15, 2.42, 2.08, 6   # the awning: from the wall down to its front edge
for k in range(STRIPS):
    xa = WX0 - 0.2 + (WX1 - WX0 + 0.4) * k / STRIPS
    xb = WX0 - 0.2 + (WX1 - WX0 + 0.4) * (k + 1) / STRIPS
    mat = "plane_rot" if k % 2 == 0 else "plane_hell"
    body.loft([[(x, HY0 - 0.02, AZ0), (x, AY0, AZ1), (x, AY0, AZ1 + 0.05), (x, HY0 - 0.02, AZ0 + 0.05)] for x in (xa, xb)], [mat] * 4, cap0=mat, cap1=mat)
    B((xa, AY0 - 0.02, AZ1 - 0.2), (xb, AY0 + 0.02, AZ1 + 0.02), mat)   # the valance
for x in (WX0 - 0.15, WX1 + 0.15):
    body.beam((x, HY0 - 0.03, 1.75), (x, AY0 + 0.05, AZ1), 0.02, "eisen")

# --- The drying rack beside the house: three rails of leaves, fresh at the back, cured at the front ---------------------------
RX0, RX1, RZT = 7.25, 9.35, 2.5
for x in (RX0, RX1):
    for y in (-4.5, -1.7):
        B((x - 0.07, y - 0.07, 0.08), (x + 0.07, y + 0.07, RZT + 0.1), "holz_dunkel")
    B((x - 0.05, -4.5, RZT), (x + 0.05, -1.7, RZT + 0.1), "holz_dunkel")
for row, (y, mat) in enumerate(((-2.0, "blatt_gruen"), (-3.1, "blatt_gelb"), (-4.2, "blatt_braun"))):
    pole(body, (RX0, y, RZT - 0.05), (RX1, y, RZT - 0.05), 0.04, "holz", n=5)
    for k in range(6):
        x = RX0 + 0.25 + 0.32 * k
        leaf(body, x, y, RZT - 0.08, 1.05 + 0.12 * ((k + row) % 3), mat, lean=0.03 * ((k * 2 + row) % 3 - 1))

# --- The rolling table in the yard --------------------------------------------------------------------------------------------
BX0, BX1, BY0, BY1, BZ = 3.4, 6.0, -7.6, -6.9, 0.9
B((BX0, BY0, BZ - 0.08), (BX1, BY1, BZ), "holz")
for x in (BX0 + 0.15, BX1 - 0.15):
    for y in (BY0 + 0.12, BY1 - 0.12):
        B((x - 0.06, y - 0.06, 0.08), (x + 0.06, y + 0.06, BZ - 0.08), "holz_dunkel")
MX, FY = 4.7, (BY0 + BY1) / 2
# On his left a fan of leaves and the mould, on his right the finished cigars in a row
for k, mat in enumerate(("blatt_braun", "blatt_gelb", "blatt_braun")):
    body.loft([[(BX0 + 0.12 + 0.06 * k, BY0 + 0.1 + 0.05 * k, z), (BX0 + 0.62 + 0.06 * k, BY0 + 0.16 + 0.03 * k, z),
                (BX0 + 0.7 + 0.04 * k, BY1 - 0.2 + 0.03 * k, z), (BX0 + 0.2 + 0.05 * k, BY1 - 0.12, z)] for z in (BZ + 0.02 * k, BZ + 0.02 * k + 0.02)],
              [mat] * 4, cap0=mat, cap1=mat)
B((BX0 + 0.85, BY0 + 0.12, BZ), (BX0 + 1.05, BY1 - 0.12, BZ + 0.09), "holz_dunkel")   # the mould, a block with grooves
for k in range(3):
    B((BX0 + 0.87, BY0 + 0.18 + 0.15 * k, BZ + 0.09), (BX0 + 1.03, BY0 + 0.24 + 0.15 * k, BZ + 0.1), "holz")
for k in range(5):
    x = MX + 0.62 + 0.1 * k
    cigar(body, (x, BY1 - 0.14, BZ + 0.04), (x, BY0 + 0.14, BZ + 0.04), 0.038, band="gold")

# --- A signpost with a big wooden cigar, a bale of tobacco, a stack of boxes ----------------------------------------------------
SX, SY, SZ = 1.1, -8.6, 3.1
B((SX - 0.08, SY - 0.08, 0.08), (SX + 0.08, SY + 0.08, SZ), "holz_dunkel")
B((SX - 0.06, SY - 0.05, SZ - 0.25), (SX + 1.75, SY + 0.05, SZ - 0.15), "holz_dunkel")
body.beam((SX + 0.05, SY, SZ - 0.9), (SX + 0.7, SY, SZ - 0.22), 0.04, "holz_dunkel")
for x in (SX + 0.6, SX + 1.45):
    B((x - 0.015, SY - 0.015, SZ - 0.5), (x + 0.015, SY + 0.015, SZ - 0.25), "eisen")
cigar(body, (SX + 0.35, SY, SZ - 0.68), (SX + 1.65, SY, SZ - 0.68), 0.19, band="etikett")
pole(body, (SX + 1.65, SY, SZ - 0.68), (SX + 1.8, SY, SZ - 0.68), 0.17, "asche", n=6, r1=0.12)
pole(body, (SX + 0.23, SY, SZ - 0.68), (SX + 0.35, SY, SZ - 0.68), 0.12, "zigarre", n=6, r1=0.19)

B((7.5, -6.7, 0.08), (8.8, -5.7, 0.85), "blatt_braun")   # a bale of tobacco before the rack, tied twice
for x in (7.85, 8.45):
    B((x - 0.04, -6.72, 0.08), (x + 0.04, -5.68, 0.87), "seil")

for k, (dx, dy) in enumerate(((0.0, 0.0), (0.08, 0.05), (-0.04, 0.02))):   # the stack at the front right
    box_of_cigars(body, 7.5 + dx, -8.6 + dy, 0.08 + 0.3 * k, w=1.1, d=0.7, h=0.3)
box_of_cigars(body, 8.75, -8.3, 0.08, w=0.8, d=0.55, h=0.3)

body.finish("zigarrenmacher", (0, 0, 0), col, root)

# --- Clip "rollen": the maker --------------------------------------------------------------------------------------------------
MY = BY1 + 0.45
p = Part()
figure(p, MX, MY, "kittel", "hose", "haut", hat="hut", apron="schuerze")
p.prism((MX, MY, 1.8), "Z", 0.36, 0.015, 8, "hut")   # the brim of the straw hat
TIP = (MX + 0.1, MY - 0.46, 1.6)   # the burning end of his cigar
cigar(p, (MX + 0.05, MY - 0.16, 1.62), TIP, 0.03)
p.box((TIP[0] - 0.03, TIP[1] - 0.03, TIP[2] - 0.03), (TIP[0] + 0.03, TIP[1] + 0.01, TIP[2] + 0.03), "glut")
man = p.finish("macher", (MX, MY, 0.1), col, root)

SH, HY, HZ2 = 1.38, FY + 0.12, BZ + 0.11   # shoulder height; where the palms lie
arms = []
for s, name in ((-1, "macher.arm_l"), (1, "macher.arm_r")):
    p = Part()
    hand = (MX + s * 0.17, HY, HZ2)
    p.beam((MX + s * 0.3, MY - 0.02, SH), hand, 0.06, "kittel")
    p.box((hand[0] - 0.07, hand[1] - 0.08, hand[2] - 0.04), (hand[0] + 0.07, hand[1] + 0.08, hand[2] + 0.04), "haut")
    arms.append(p.finish(name, (MX + s * 0.3, MY - 0.02, SH), col, man))
arm_l, arm_r = arms

p = Part()   # the cigar under his palms
cigar(p, (MX - 0.26, HY, BZ + 0.045), (MX + 0.26, HY, BZ + 0.045), 0.045)
roll = p.finish("rolle", (MX, HY, BZ + 0.045), col, root)

PUSH = 0.1   # how far the palms go forward, in metres


def push(ph):
    """Rolling: the palms go forward and come back, four times."""
    u = (ph - 0.06) / 0.56
    return 0.5 - 0.5 * math.cos(tau * 4 * u) if 0.0 < u < 1.0 else 0.0


animate("rollen", 48, [
    (man, "rotation_euler", 0, lambda ph: 0.16 * bump(ph, 0.03, 0.62) + 0.06 * bump(ph, 0.66, 0.3)),   # leans over the table
    (arm_l, "location", 1, lambda ph: -PUSH * push(ph)),
    (arm_r, "location", 1, lambda ph: -PUSH * push(ph)),
    (arm_r, "rotation_euler", 2, lambda ph: 0.45 * bump(ph, 0.66, 0.28)),        # lays it aside
    (roll, "location", 1, lambda ph: -PUSH * push(ph)),
    (roll, "rotation_euler", 0, lambda ph: -PUSH * push(ph) / 0.045),              # it rolls without slipping
])

# --- Clip "spiel": the flare and three smoke rings ------------------------------------------------------------------------------
TILT = 0.9                                     # the rings face the camera: their axis points up and to the front
D = (0.0, -math.sin(TILT), math.cos(TILT))
flare = puff("flamme", TIP, 0.08, "glut")
tracks = [(flare, "scale", ax, lambda t: swell(age(t, 0.04, 0.1), 1.9)) for ax in range(3)]
tracks.append((flare, "location", 2, lambda t: 0.12 * (age(t, 0.04, 0.1) or 0.0)))
# (start, life, way in metres, how much wider it gets, drift to the side): the third is small and fast and passes through the first
for i, (st, life, way, grow, dx) in enumerate(((0.16, 0.50, 2.6, 2.9, 0.0), (0.30, 0.40, 2.2, 2.3, 0.7), (0.46, 0.26, 3.8, 0.9, 0.0))):
    ob = ring("ring.%d" % i, TIP, 0.2, 0.035, "rauch")
    ob.rotation_euler[0] = TILT

    def wide(t, st=st, life=life, grow=grow):
        a = age(t, st, life)
        return -0.99 if a is None else min(a / 0.08, 1.0) * (0.5 + grow * a) - 1.0

    def thin(t, st=st, life=life):
        a = age(t, st, life)
        return -0.99 if a is None else max(0.01, min(a / 0.08, 1.0) * (1.0 - a) ** 0.6) - 1.0

    def far(t, st=st, life=life, way=way):
        a = age(t, st, life) or 0.0
        return way * (1.0 - (1.0 - a) ** 2)
    tracks += [(ob, "scale", 0, wide), (ob, "scale", 1, wide), (ob, "scale", 2, thin),
               (ob, "location", 1, lambda t, far=far: D[1] * far(t)),
               (ob, "location", 2, lambda t, far=far: D[2] * far(t)),
               (ob, "location", 0, lambda t, st=st, life=life, dx=dx: dx * (age(t, st, life) or 0.0) ** 1.5)]
animate("spiel", 144, tracks)
bpy.context.scene.frame_set(0)
