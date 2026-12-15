# Weberei (2x2 Tiles = 10 x 10 m) fuer art/models/weaver.blend. Ausfuehren in Blender:
#   exec(open("tools/blender/build_weaver.py").read(), {"__name__": "build"})
#
# Konvention wie beim Kontor: Footprint x in [0, W], y in [-H, 0], die Vorderseite zeigt nach -y (im Spiel +z).
# Fliederfarbenes Haus nach dem heutigen Koerper-Modell mit Zeltdach (Pyramide) und einem Zwerchhaus ueber der Tuer:
# Ladeluke und Aufzugsbalken, an dem ein Wollballen haengt. Links (-x, wo heute die Tuchbahnen an der Wand sind)
# das Trockengestell mit drei Tuchbahnen; rechts vorn unter einem Pultdach der Webstuhl mit Bank, links vorn
# Woll-Koerbe.
#
# Animation "wehen" (48 Bilder): die drei Tuchbahnen schwingen leicht um die obere Stange (drive time).
# Animation "spiel" (48 Bilder, drive time): eine Katze spielt vor den Woll-Koerben mit einem Wollknaeuel.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "weaver"
col = kit["fresh_collection"]("modell")
COLORS = {
    "gras": "#a3b06a", "weg": "#b09870", "sockel": "#9a8f84", "putz": "#dccbe2", "dach": "#5a4a6a",
    "dach_kante": "#463a56", "holz": "#a07f52", "holz_dunkel": "#4a3a2a", "tuer": "#4a3a2a", "glas": "#6f8fb0",
    "laden": "#3f6f8f", "tuch_rot": "#c8362e", "tuch_gelb": "#d9a441", "party": "#3060c0", "kette": "#e8e0d0",
    "wolle": "#f4f1e8", "korb": "#a08050", "knauf": "#d9a441", "tau": "#b8a888",
}
for name, hexc in COLORS.items():
    material(name, hexc)

body = Part()
B = body.box


def wall_boxes(xl, xr, yf, yb):
    """Quader an den Waenden eines Kastens: p entlang der Wand, o nach aussen (0 = Wandflaeche)."""
    def point(wall, p, o, z):
        if wall == "front":
            return (p, yf - o, z)
        if wall == "back":
            return (p, yb + o, z)
        if wall == "left":
            return (xl - o, p, z)
        return (xr + o, p, z)

    def wbox(wall, p0, p1, o0, o1, z0, z1, mat):
        a, b = point(wall, p0, o0, z0), point(wall, p1, o1, z1)
        B(tuple(min(a[i], b[i]) for i in range(3)), tuple(max(a[i], b[i]) for i in range(3)), mat)
    return wbox


def window(wbox, wall, pc, zb, w=0.8, h=1.1):
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.03, zb, zb + h, "glas")
    wbox(wall, pc - 0.03, pc + 0.03, -0.02, 0.07, zb, zb + h, "holz_dunkel")
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.07, zb + h * 0.55 - 0.03, zb + h * 0.55 + 0.03, "holz_dunkel")
    wbox(wall, pc - w / 2 - 0.1, pc + w / 2 + 0.1, -0.02, 0.12, zb - 0.1, zb, "sockel")
    wbox(wall, pc - w / 2 - 0.08, pc + w / 2 + 0.08, -0.02, 0.06, zb + h, zb + h + 0.1, "holz_dunkel")
    wbox(wall, pc - w / 2 - w * 0.5, pc - w / 2 - 0.03, 0, 0.06, zb, zb + h, "laden")
    wbox(wall, pc + w / 2 + 0.03, pc + w / 2 + w * 0.5, 0, 0.06, zb, zb + h, "laden")


# Gelaende-Sockel und Weg zur Tuer
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "gras")
B((5.0, -9.75, 0.05), (6.4, -8.0, 0.15), "weg")

# Haus mit Zeltdach
HX0, HX1, HY0, HY1, EZ = 2.8, 8.6, -8.0, -2.2, 3.7
CX, CY = (HX0 + HX1) / 2, (HY0 + HY1) / 2
B((HX0 - 0.06, HY0 - 0.06, 0.05), (HX1 + 0.06, HY1 + 0.06, 0.45), "sockel")
B((HX0, HY0, 0.05), (HX1, HY1, EZ), "putz")
for x in (HX0, HX1):  # Eckbalken
    for y in (HY0, HY1):
        B((x - 0.09, y - 0.09, 0.45), (x + 0.09, y + 0.09, EZ), "holz_dunkel")
B((HX0 - 0.08, HY0 - 0.08, EZ - 0.2), (HX1 + 0.08, HY1 + 0.08, EZ), "holz_dunkel")  # Rahm
OV, ZR0, ZTOP = 0.5, 3.6, 6.55
hx, hy = (HX1 - HX0) / 2 + OV, (HY1 - HY0) / 2 + OV
body.frustum((CX, CY, ZR0 - 0.14), (hx, hy), (CX, CY, ZR0), (hx, hy), "dach_kante")
body.frustum((CX, CY, ZR0), (hx, hy), (CX, CY, ZTOP), (0.14, 0.14), "dach")
body.prism((CX, CY, ZTOP + 0.12), "Z", 0.1, 0.18, 6, "holz_dunkel")
body.prism((CX, CY, ZTOP + 0.42), "Z", 0.16, 0.13, 6, "knauf", r1=0.04)

# Zwerchhaus ueber der Tuer: Wand in der Fassade, Satteldach nach vorn, Ladeluke und Aufzugsbalken
ZX0, ZX1 = CX - 0.85, CX + 0.85
B((ZX0, HY0, EZ - 0.2), (ZX1, HY0 + 2.2, 5.0), "putz")
body.gable(ZX0 - 0.25, HY0 - 0.35, ZX1 + 0.25, HY0 + 2.6, 4.95, 5.85, "dach", along="Y", end="putz")
for x in (ZX0, ZX1):
    B((x - 0.08, HY0 - 0.06, EZ), (x + 0.08, HY0 + 0.05, 5.0), "holz_dunkel")
z = wall_boxes(ZX0, ZX1, HY0, HY0 + 2.2)
z("front", CX - 0.4, CX + 0.4, -0.03, 0.04, 3.85, 4.7, "tuer")
z("front", CX - 0.5, CX + 0.5, 0, 0.1, 3.75, 3.85, "holz_dunkel")
body.beam((CX, HY0 + 0.3, 5.18), (CX, HY0 - 0.95, 5.18), 0.07, "holz_dunkel")
body.beam((CX, HY0 - 0.85, 5.1), (CX, HY0 - 0.85, 4.45), 0.015, "tau")
body.prism((CX, HY0 - 0.85, 4.2), "X", 0.26, 0.32, 8, "wolle")
body.prism((CX, HY0 - 0.85, 4.2), "X", 0.27, 0.03, 8, "tau")

# Erdgeschoss: Tuer mit Stufe, Fenster mit blauen Laeden rundum
w = wall_boxes(HX0, HX1, HY0, HY1)
w("front", CX - 0.5, CX + 0.5, -0.03, 0.04, 0.45, 2.55, "tuer")
w("front", CX - 0.62, CX + 0.62, 0, 0.1, 2.55, 2.72, "holz_dunkel")
for p in (CX - 0.62, CX + 0.5):
    w("front", p, p + 0.12, 0, 0.1, 0.45, 2.55, "holz_dunkel")
B((CX - 0.65, HY0 - 0.4, 0.1), (CX + 0.65, HY0, 0.4), "sockel")
window(w, "front", 3.8, 1.25)
window(w, "front", 7.65, 1.25)
window(w, "right", -6.6, 1.25)
window(w, "right", -3.6, 1.25)
window(w, "back", 4.3, 1.25)
window(w, "back", 7.2, 1.25)
window(w, "left", -3.8, 1.25)

# Trockengestell links: drei Pfosten mit Fuessen, Stange; ein ungefaerbtes Tuch liegt ueber der Stange
RX = 1.35
for y in (-8.4, -5.6, -2.8):
    B((RX - 0.08, y - 0.08, 0.1), (RX + 0.08, y + 0.08, 2.98), "holz")
    B((RX - 0.35, y - 0.08, 0.1), (RX + 0.35, y + 0.08, 0.25), "holz")
B((RX - 0.05, -8.6, 2.8), (RX + 0.05, -2.6, 2.92), "holz_dunkel")
body.loft([[(RX - 0.2, y, 1.45), (RX - 0.06, y, 2.94), (RX + 0.06, y, 2.94), (RX + 0.2, y, 1.45)]
           for y in (-3.85, -3.05)], ["kette"] * 4, cap0="kette", cap1="kette")

# Webstuhl unter dem Pultdach rechts vorn
LX0, LX1, LYF, LYB = 7.0, 8.6, -9.35, -8.4
for x in (LX0, LX1):
    for y in (LYF, LYB):
        B((x - 0.05, y - 0.05, 0.1), (x + 0.05, y + 0.05, 1.75), "holz")
    B((x - 0.05, LYF - 0.05, 1.66), (x + 0.05, LYB + 0.05, 1.76), "holz")
    B((x - 0.05, LYF - 0.05, 0.4), (x + 0.05, LYB + 0.05, 0.48), "holz")
LCX = (LX0 + LX1) / 2
body.prism((LCX, LYF, 1.05), "X", 0.07, 0.8, 6, "holz_dunkel")          # Brustbaum
body.prism((LCX, LYB, 0.8), "X", 0.13, 0.78, 8, "kette")                 # Kettbaum mit Garn
body.loft([[(x, LYF + 0.02, 1.1), (x, LYB, 0.92), (x, LYB, 0.95), (x, LYF + 0.02, 1.13)]
           for x in (LX0 + 0.12, LX1 - 0.12)], ["kette"] * 4, cap0="kette", cap1="kette")   # Kette
body.loft([[(x, LYF + 0.02, 1.11), (x, LYF + 0.35, 1.03), (x, LYF + 0.35, 1.065), (x, LYF + 0.02, 1.145)]
           for x in (LX0 + 0.14, LX1 - 0.14)], ["party"] * 4, cap0="party", cap1="party")   # fertiges Tuch
LY = -8.95  # Lade: haengt vom oberen Riegel
B((LX0, LY - 0.04, 1.64), (LX1, LY + 0.04, 1.72), "holz_dunkel")
for x in (LX0 + 0.12, LX1 - 0.12):
    B((x - 0.03, LY - 0.03, 1.1), (x + 0.03, LY + 0.03, 1.64), "holz_dunkel")
B((LX0 + 0.1, LY - 0.05, 1.08), (LX1 - 0.1, LY + 0.05, 1.18), "holz_dunkel")
B((7.35, -9.75, 0.52), (8.25, -9.5, 0.6), "holz")                          # Bank
for x in (7.42, 8.18):
    B((x - 0.04, -9.7, 0.1), (x + 0.04, -9.55, 0.52), "holz_dunkel")
PX0, PX1 = 6.65, 8.95
body.loft([[(x, HY0, 2.85), (x, -9.8, 2.25), (x, -9.8, 2.4), (x, HY0, 3.0)] for x in (PX0, PX1)],
          ["dach"] * 4, cap0="dach", cap1="dach")
for x in (PX0 + 0.15, PX1 - 0.15):
    B((x - 0.07, -9.62, 0.1), (x + 0.07, -9.48, 2.32), "holz_dunkel")
B((PX0, -9.62, 2.2), (PX1, -9.48, 2.34), "holz_dunkel")

# Woll-Koerbe links vorn
for x, y in ((2.1, -9.0), (2.75, -9.2), (2.35, -8.45)):
    body.prism((x, y, 0.35), "Z", 0.32, 0.25, 8, "korb", r1=0.36)
    body.prism((x, y, 0.62), "Z", 0.3, 0.06, 8, "wolle", r1=0.18)

root = empty("weaver", (0, 0, 0), col)
body.finish("haus", (0, 0, 0), col, root)

# --- Tuchbahnen am Trockengestell: Querschnitt mit Falten, unten weiter gefaechert ------------------------------
CLOTHS = ((-7.6, "tuch_rot", 0.95), (-6.35, "party", 1.0), (-4.55, "tuch_gelb", 1.05))
ZT, ZB = 2.86, 0.7
bahnen = []
for i, (yc, mat, wd) in enumerate(CLOTHS):
    p = Part()
    rings = []
    for z, amp in ((ZT - 0.04, 0.03), (ZB, 0.09)):
        n = 4
        front, back = [], []
        for k in range(n + 1):
            y = yc - wd / 2 + wd * k / n
            off = amp * (1 if k % 2 else -1)
            front.append((RX + off + 0.02, y, z))
            back.append((RX + off - 0.02, y, z))
        rings.append(front + back[::-1])
    p.loft(rings, [mat] * len(rings[0]), cap0=mat, cap1=mat)
    bahnen.append(p.finish("bahn.%d" % i, (RX, yc, ZT), col, root))

tau = 2 * math.pi
animate("wehen", 48, [(b, "rotation_euler", 1, (lambda off, a: lambda ph: math.radians(a) * math.sin(tau * 3 * ph + off))(i * 1.9, 6 - i))
                      for i, b in enumerate(bahnen)])

# --- Katze mit Wollknaeuel vor den Woll-Koerben (Clip "spiel", drive time): die Katze tatzt das Knaeuel weg, es
# rollt zum Korb, prallt ab und rollt zurueck; die Katze duckt sich, wackelt mit dem Hinterteil und springt drauf,
# dann huepft sie zurueck auf ihren Platz. Der Schwanz zuckt die ganze Zeit. Katze etwa anderthalbfach gross.
for name, hexc in (("katze", "#d08a3a"), ("katze_hell", "#f0d8b0"), ("auge", "#6ab04a"), ("nase", "#e08080"),
                   ("garn", "#8a2420")):
    material(name, hexc)
KX, KY, ZG = 4.5, -9.3, 0.1        # Katze schaut nach -x, zu den Koerben
p = Part()
for dx in (-0.2, 0.22):
    for dy in (-0.08, 0.08):
        p.box((KX + dx - 0.04, KY + dy - 0.04, ZG), (KX + dx + 0.04, KY + dy + 0.04, 0.34), "katze")
p.frustum((KX + 0.28, KY, 0.42), (0.14, 0.13), (KX - 0.2, KY, 0.42), (0.12, 0.12), "katze", axis="X")
p.frustum((KX - 0.05, KY, 0.31), (0.1, 0.03), (KX - 0.22, KY, 0.36), (0.08, 0.06), "katze_hell", axis="X")  # Brust
p.frustum((KX - 0.2, KY, 0.58), (0.13, 0.12), (KX - 0.42, KY, 0.56), (0.11, 0.1), "katze", axis="X")
for s in (-1, 1):
    p.frustum((KX - 0.3, KY + s * 0.075, 0.66), (0.045, 0.04), (KX - 0.29, KY + s * 0.085, 0.8), (0.006, 0.006),
              "katze")
    p.box((KX - 0.43, KY + s * 0.05 - 0.025, 0.58), (KX - 0.41, KY + s * 0.05 + 0.025, 0.62), "auge")
p.box((KX - 0.435, KY - 0.02, 0.535), (KX - 0.415, KY + 0.02, 0.565), "nase")
katze = p.finish("katze", (KX, KY, ZG), col, root)
p = Part()
p.beam((KX + 0.27, KY, 0.45), (KX + 0.42, KY, 0.74), 0.035, "katze")
p.beam((KX + 0.42, KY, 0.72), (KX + 0.36, KY, 0.97), 0.03, "katze")
schwanz = p.finish("katze.schwanz", (KX + 0.27, KY, 0.45), col, katze)

BX0, BR = 3.85, 0.16               # Knaeuel in Ruhe vor den Pfoten, Radius
p = Part()
vs = []
for z, r in ((-0.09, 0.14), (0.09, 0.14)):
    vs.append([p.bm.verts.new((BX0 + r * math.cos(k * math.pi / 4 + (0.39 if z > 0 else 0)),
                               KY + r * math.sin(k * math.pi / 4 + (0.39 if z > 0 else 0)), ZG + BR + z))
               for k in range(8)])
bot, top = p.bm.verts.new((BX0, KY, ZG)), p.bm.verts.new((BX0, KY, ZG + 2 * BR))
mi = p._mi("tuch_rot")
for k in range(8):
    j = (k + 1) % 8
    lo, hi = vs
    for f in ((lo[j], lo[k], bot), (lo[k], lo[j], hi[j]), (lo[k], hi[j], hi[k]), (hi[k], hi[j], top)):
        p.bm.faces.new(f).material_index = mi
p.prism((BX0, KY, ZG + BR), "X", BR + 0.01, 0.025, 8, "garn")       # Fadenband: man sieht es rollen
knaeuel = p.finish("knaeuel", (BX0, KY, ZG + BR), col, root)


def win(ph, a, b):
    return min(1.0, max(0.0, (ph - a) / (b - a)))


def ease(t):
    return t * t * (3 - 2 * t)


def hump(ph, a, b):
    return math.sin(math.pi * win(ph, a, b))


def ball_x(ph):
    out = 1 - (1 - win(ph, 0.14, 0.4)) ** 2
    return -0.5 * out + 0.5 * ease(win(ph, 0.46, 0.68))


def crouch(ph):
    return ease(win(ph, 0.5, 0.56)) - ease(win(ph, 0.68, 0.71))


def hold(ph):
    return ease(win(ph, 0.78, 0.81)) - ease(win(ph, 0.86, 0.9))


def squish(ph):
    return hump(ph, 0.79, 0.87)


animate("spiel", 48, [
    (katze, "location", 0, lambda ph: -0.15 * hump(ph, 0.08, 0.2) - 0.45 * ease(win(ph, 0.7, 0.8))
     + 0.45 * ease(win(ph, 0.88, 0.98))),
    (katze, "location", 2, lambda ph: -0.07 * crouch(ph) + 0.42 * hump(ph, 0.7, 0.8) + 0.07 * hold(ph)
     + 0.16 * hump(ph, 0.88, 0.98)),
    (katze, "rotation_euler", 2, lambda ph: math.radians(10) * math.sin(6 * math.pi * win(ph, 0.56, 0.69))),
    (katze, "rotation_euler", 1, lambda ph: math.radians(15) * math.sin(2 * math.pi * win(ph, 0.7, 0.8))),
    (schwanz, "rotation_euler", 0, lambda ph: math.radians(25) * math.sin(10 * math.pi * ph)
     + math.radians(15) * crouch(ph) * math.sin(16 * math.pi * ph)),
    (knaeuel, "location", 0, ball_x),
    (knaeuel, "location", 2, lambda ph: 0.12 * hump(ph, 0.38, 0.46) - 0.06 * squish(ph)),
    (knaeuel, "rotation_euler", 1, lambda ph: ball_x(ph) / BR),
    (knaeuel, "scale", 0, lambda ph: 0.18 * squish(ph)),
    (knaeuel, "scale", 1, lambda ph: 0.18 * squish(ph)),
    (knaeuel, "scale", 2, lambda ph: -0.38 * squish(ph)),
])
bpy.context.scene.frame_set(0)
