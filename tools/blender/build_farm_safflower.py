# Safflower farm (2x2 tiles = 10 x 10 m, devlog 091) for art/models/farm_safflower.blend. Run in Blender:
#   exec(open("tools/blender/build_farm_safflower.py").read(), {"__name__": "build"})
#
# A drying yard: at the back an open shed on posts with a thatched roof and a plank wall behind, in it baskets full of
# blossoms and two sacks. In front two cloths on the ground with blossoms drying on them, orange and yellow; between them a
# man in a smock of the party colour with a straw hat turns the blossoms on the left cloth with a rake. On the right three
# rows of safflower. The plant comes from `thistle()`; the same function is in build_field.py (KIND=safflower): change both.
#
# Convention for buildings: the footprint is x in [0, 10], y in [-10, 0]; the front looks towards -y.
# Clip "spiel" (144 frames, drive time): the man rakes the left cloth three times; then a gust lifts a heap of blossoms off
#   the right cloth and whirls it to the front right corner; he turns, runs after it, gathers it up, carries it back to the
#   cloth, drops it there and goes back to his place. Raking and chasing share one clip: the rake hangs on the man, and a part
#   of a model may move in one clip only (data/model_defs.cpp), so a clip of its own for the raking is not possible.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit, ws = {}, {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
exec(open(ROOT + "/tools/blender/workshopkit.py").read(), ws)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]
figure, ease = ws["figure"], ws["ease"]

bpy.context.scene.name = "farm_safflower"
col = kit["fresh_collection"]("modell")
for name, hexc in {
    "boden": "#a08a5a", "erde": "#6a4a2a", "stroh": "#c8a85a", "bretter": "#8a6a3a", "holz_dunkel": "#5c4230",
    "korb": "#a8844a", "sack": "#e0d4b8", "tuch": "#ece2c8", "bluete": "#e8701e", "bluete_gelb": "#f2b42a",
    "blatt": "#6a9a3a", "kittel": "#3a6ea8", "hose": "#4a3c30", "haut": "#c89070", "hut": "#d8b860",
}.items():
    material(name, hexc)

body = Part()
B = body.box


def thistle(part, x, y, z0, h, ang, heads=2, first=0):
    """Safflower: a bushy green stem widening upwards, with `heads` orange or yellow tufts on top (about 18 triangles for the
    bush, 12 per head); `first` = 1 starts with a yellow one. The same function is in build_field.py."""
    def ring(r, z, a):
        return [(x + r * math.cos(a + k * math.pi / 2), y + r * math.sin(a + k * math.pi / 2), z) for k in range(4)]
    part.loft([ring(0.07 * h, z0, ang), ring(0.3 * h, z0 + 0.5 * h, ang + math.pi / 4), ring(0.14 * h, z0 + 0.82 * h, ang)],
              ["blatt"] * 4, cap1="blatt")
    for k in range(heads):
        a = ang + k * math.pi + math.pi / 4
        hx, hy = x + (0.13 * h * math.cos(a) if heads > 1 else 0.0), y + (0.13 * h * math.sin(a) if heads > 1 else 0.0)
        zt = z0 + (0.78 + 0.1 * k) * h
        part.frustum((hx, hy, zt), (0.05 * h, 0.05 * h), (hx, hy, zt + 0.16 * h), (0.14 * h, 0.14 * h),
                     "bluete" if (k + first) % 2 == 0 else "bluete_gelb")


def roof(x0, x1, yf, yb, ze, zr, th, mat):
    """Gable roof of two slabs (th measured vertically), ridge along x; yf/yb = eaves."""
    ym = (yf + yb) / 2
    for ya in (yf, yb):
        rings = [[(x, ya, ze), (x, ym, zr), (x, ym, zr + th), (x, ya, ze + th)] for x in (x0, x1)]
        body.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


# Ground, earth under the rows of thistles
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "boden")
B((7.0, -4.7, 0.1), (9.5, -0.9, 0.14), "erde")

# The open shed: posts, a plank wall at the back, the thatched roof with its ridge
XL, XR, YF, YB = 0.8, 6.2, -4.4, -1.0
ZE, ZR, OV = 2.6, 4.3, 0.5
for x in (XL, (XL + XR) / 2, XR):
    for y in (YF, YB):
        B((x - 0.1, y - 0.1, 0.1), (x + 0.1, y + 0.1, ZE + 0.1), "holz_dunkel")
B((XL, YB - 0.05, 0.1), (XR, YB + 0.05, ZE), "bretter")
B((XL - 0.05, YF - 0.06, ZE - 0.2), (XR + 0.05, YF + 0.06, ZE + 0.02), "holz_dunkel")   # lintel
roof(XL - 0.35, XR + 0.35, YF - OV, YB + OV, ZE - 0.25, ZR, 0.3, "stroh")
B((XL - 0.4, (YF + YB) / 2 - 0.15, ZR + 0.2), (XR + 0.4, (YF + YB) / 2 + 0.15, ZR + 0.42), "stroh")

# Baskets full of blossoms and two sacks in the shed
for k, (x, y) in enumerate(((1.8, -2.5), (3.0, -2.1), (4.2, -2.6))):
    body.frustum((x, y, 0.1), (0.32, 0.32), (x, y, 0.62), (0.42, 0.42), "korb")
    body.frustum((x, y, 0.62), (0.4, 0.4), (x, y, 0.78), (0.24, 0.24), "bluete" if k != 1 else "bluete_gelb")
for x in (5.2, 5.7):
    body.frustum((x, -1.7, 0.1), (0.24, 0.2), (x, -1.7, 0.85), (0.17, 0.14), "sack")

# Two cloths in front with heaps of blossoms drying on them
CLOTHS = ((1.0, 4.3), (5.2, 8.5))
CY0, CY1 = -8.5, -5.6
for x0, x1 in CLOTHS:
    B((x0, CY0, 0.1), (x1, CY1, 0.14), "tuch")
HEAPS = [(x0 + 0.55 + i * (x1 - x0 - 1.1) / 3, CY0 + 0.6 + j * (CY1 - CY0 - 1.2), (i + j) % 2) for x0, x1 in CLOTHS for i in range(4) for j in range(2)]
GUST = (6.85, -7.05)   # the heap that flies away lies here (left out below)
for x, y, m in HEAPS:
    if abs(x - GUST[0]) < 0.5 and abs(y - GUST[1]) < 0.9:
        continue
    body.frustum((x, y, 0.14), (0.32, 0.26), (x, y, 0.26), (0.18, 0.14), "bluete" if m else "bluete_gelb")

# Three rows of safflower on the right
for i, y in enumerate((-1.5, -2.8, -4.1)):
    for j, x in enumerate((7.6, 8.9)):
        thistle(body, x + 0.15 * (i % 2), y, 0.14, 1.15 + 0.1 * ((i + j) % 2), math.radians(25 * i + 40 * j))

root = empty("farm_safflower", (0, 0, 0), col)
body.finish("hof", (0, 0, 0), col, root)

# The man: built looking towards -y, then turned to face the left cloth (-x)
MX, MY = 4.75, -7.05
p = Part()
figure(p, MX, MY, "kittel", "hose", "haut")
p.frustum((MX, MY, 1.8), (0.34, 0.34), (MX, MY, 1.86), (0.3, 0.3), "hut")      # brim
p.frustum((MX, MY, 1.86), (0.17, 0.17), (MX, MY, 2.02), (0.12, 0.12), "hut")   # crown
man = p.finish("mann", (MX, MY, 0.1), col, root)
REST_YAW = -math.pi / 2
man.rotation_euler[2] = REST_YAW

# His arms and the rake: from the shoulders forward to the hands, the handle down to the rake on the cloth
p = Part()
for s in (-1, 1):
    p.beam((MX + s * 0.3, MY - 0.02, 1.38), (MX + s * 0.12, MY - 0.55, 1.02), 0.06, "kittel")
p.beam((MX, MY - 0.4, 1.12), (MX, MY - 1.75, 0.2), 0.035, "holz_dunkel")
p.box((MX - 0.42, MY - 1.82, 0.14), (MX + 0.42, MY - 1.7, 0.22), "holz_dunkel")
rake = p.finish("rechen", (MX, MY - 0.02, 1.38), col, man)

tau = 2 * math.pi
RAKE = 0.35   # share of the clip he rakes before the gust comes


def rake_push(t):
    return -0.32 * (0.5 - 0.5 * math.cos(tau * 3 * t / RAKE)) if t < RAKE else 0.0


def rake_lift(t):
    return 0.06 * max(0.0, math.sin(tau * 3 * t / RAKE + math.pi / 2)) if t < RAKE else 0.0


def chase(t):
    """Time of the chase (0..1) at time t of the clip."""
    return max(0.0, (t - RAKE) / (1.0 - RAKE))


# The heap the gust takes: loose blossoms around its middle
p = Part()
for k in range(7):
    a = k * tau / 7
    r = 0.12 + 0.12 * (k % 3)
    x, y = GUST[0] + r * math.cos(a), GUST[1] + r * math.sin(a)
    p.box((x - 0.11, y - 0.09, 0.14), (x + 0.11, y + 0.09, 0.26 - 0.03 * (k % 2)), "bluete" if k % 2 else "bluete_gelb")
heap = p.finish("bluetenhaufen", (GUST[0], GUST[1], 0.14), col, root)


def seq(t, keys):
    """Smooth from key to key: keys = [(t, value), ...] sorted, held before the first and after the last."""
    if t <= keys[0][0]:
        return keys[0][1]
    for (a, va), (b, vb) in zip(keys, keys[1:]):
        if t <= b:
            return va + (vb - va) * ease(a, b, t)
    return keys[-1][1]


LAND = (8.0, -8.9)     # where the gust drops the heap
STOOP = (7.4, -8.2)   # where the man stands to gather it (his rake must stay on the plot)
DROP = (6.1, -7.05)    # where he stands to put it back
FRAMES = 144


def yaw_to(a, b):
    """Yaw of the man so that his front (-y in the model) looks from a to b."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    return math.atan2(dx, -dy)


def turn(prev, target):
    """The yaw equal to `target` that is nearest to `prev`, so that he never spins round the long way."""
    return prev + ((target - prev + math.pi) % tau - math.pi)


Y_RUN = turn(REST_YAW, yaw_to((MX, MY), STOOP))
Y_BACK = turn(Y_RUN, yaw_to(STOOP, DROP))
Y_CLOTH = turn(Y_BACK, yaw_to(DROP, GUST))
Y_HOME = turn(Y_CLOTH, yaw_to(DROP, (MX, MY)))
Y_END = turn(Y_HOME, REST_YAW)

man_x = [(0.0, MX), (0.17, MX), (0.36, STOOP[0]), (0.52, STOOP[0]), (0.72, DROP[0]), (0.84, DROP[0]), (0.95, MX)]
man_y = [(0.0, MY), (0.17, MY), (0.36, STOOP[1]), (0.52, STOOP[1]), (0.72, DROP[1]), (0.84, DROP[1]), (0.95, MY)]
man_yaw = [(0.0, REST_YAW), (0.12, REST_YAW), (0.17, Y_RUN), (0.48, Y_RUN), (0.54, Y_BACK), (0.7, Y_BACK), (0.74, Y_CLOTH),
           (0.82, Y_CLOTH), (0.86, Y_HOME), (0.93, Y_HOME), (0.98, Y_END)]
man_bend = [(0.0, 0.0), (0.38, 0.0), (0.43, 0.7), (0.48, 0.7), (0.52, 0.0), (0.74, 0.0), (0.78, 0.6), (0.81, 0.6), (0.84, 0.0)]


def run_bob(t):
    """A little hop while he runs, a calmer one while he carries."""
    if 0.18 < t < 0.35:
        return 0.08 * abs(math.sin(math.pi * 10 * (t - 0.18) / 0.17))
    if 0.53 < t < 0.71 or 0.85 < t < 0.94:
        return 0.04 * abs(math.sin(math.pi * 8 * (t - 0.53) / 0.18))
    return 0.0


def man_at(t):
    return seq(t, man_x), seq(t, man_y), seq(t, man_yaw)


def heap_at(t):
    """Where the heap is: on its cloth, whirled by the gust, on the ground, in the man's arms, back on the cloth."""
    if t < 0.08:
        return GUST[0], GUST[1], 0.14
    if t < 0.3:  # the gust: up, a loop, down in the corner
        u = ease(0.08, 0.3, t)
        x = GUST[0] + (LAND[0] - GUST[0]) * u + 0.3 * math.sin(math.pi * 2 * u)
        y = GUST[1] + (LAND[1] - GUST[1]) * u - 0.4 * math.sin(math.pi * u)
        return x, y, 0.14 + 2.4 * math.sin(math.pi * u) * (1 - 0.3 * u)
    if t < 0.46:
        return LAND[0], LAND[1], 0.14
    if t < 0.8:  # in his arms, half a metre before him at waist height
        mx, my, yaw = man_at(t)
        lift = ease(0.46, 0.5, t) * (1 - ease(0.77, 0.8, t))
        fx, fy = math.sin(yaw), -math.cos(yaw)
        hx, hy = mx + 0.55 * fx, my + 0.55 * fy
        if t < 0.5:  # from the ground into his arms
            k = ease(0.46, 0.5, t)
            hx, hy = LAND[0] + (hx - LAND[0]) * k, LAND[1] + (hy - LAND[1]) * k
        if t > 0.77:  # from his arms onto the cloth
            k = ease(0.77, 0.8, t)
            hx, hy = hx + (GUST[0] - hx) * k, hy + (GUST[1] - hy) * k
        return hx, hy, 0.14 + 0.9 * lift
    return GUST[0], GUST[1], 0.14


hp = [heap_at(chase(f / FRAMES)) for f in range(FRAMES + 1)]


def table(values):
    return lambda ph: values[min(FRAMES, int(round(ph * FRAMES)))]


animate("spiel", FRAMES, [
    (man, "location", 0, lambda t: seq(chase(t), man_x) - MX),
    (man, "location", 1, lambda t: seq(chase(t), man_y) - MY),
    (man, "location", 2, lambda t: run_bob(chase(t))),
    (man, "rotation_euler", 2, lambda t: seq(chase(t), man_yaw) - REST_YAW),
    (man, "rotation_euler", 0, lambda t: seq(chase(t), man_bend)),
    (rake, "location", 1, rake_push),
    (rake, "rotation_euler", 0, rake_lift),
    (heap, "location", 0, table([v[0] - GUST[0] for v in hp])),
    (heap, "location", 1, table([v[1] - GUST[1] for v in hp])),
    (heap, "location", 2, table([v[2] - 0.14 for v in hp])),
    (heap, "rotation_euler", 2, lambda t: tau * 3 * ease(0.08, 0.3, chase(t))),
])
bpy.context.scene.frame_set(0)
