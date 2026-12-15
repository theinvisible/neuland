# Schaffarm (2x2 Tiles = 10 x 10 m) fuer art/models/farm_sheep.blend. Ausfuehren in Blender, z.B. ueber das
# Blender-MCP:  exec(open("tools/blender/build_farm_sheep.py").read(), {"__name__": "build"})
#
# Weiterentwicklung des parts-Modells: Stall aus Brettern mit Satteldach (First entlang x), Tuer vorn (-y), davor
# ein Pferch ueber die ganze Breite mit zwei Schafen (das linke schaut nach +x, das rechte nach -x). Neu: Gatter zum
# Stall, Futterraufe und Wassertrog im Pferch, Wollsaecke neben der Tuer, ein Heuhaufen rechts hinter dem Stall.
# Die Schafe baut `sheep()` — dieselbe Funktion steht in build_field.py (Weide), damit beide gleich aussehen.
#
# Gebaeude-Konvention: Footprint x in [0, 10], y in [-10, 0]; die Vorderseite (Tuer) zeigt nach -y.
# Umlauf "grasen" (48 Bilder): beide Schafe senken den Kopf zum Gras und heben ihn wieder, gegeneinander versetzt.
# Umlauf "spiel" (48 Bilder, verspielt): ein Lamm zwischen den beiden steht still, macht dann zwei Bockspruenge mit
# Drehung und einen kleinen Nachhopser.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "farm_sheep"
col = kit["fresh_collection"]("modell")
COLORS = {
    "gras": "#86b25a", "erde": "#9a8458", "sockel": "#9a8a70", "stall": "#a97c50", "giebel": "#815c3a",
    "dach": "#5b4636", "first": "#3e3026", "tuer": "#463427", "holz_dunkel": "#5c4230", "zaun": "#7a5a3a",
    "wolle": "#f4f1e8", "schaf_kopf": "#3a3a3a", "heu": "#d8c070", "wasser": "#5a86a8", "sack": "#e8e0cc",
    "schnur": "#8a6a3a",
}
for name, hexc in COLORS.items():
    material(name, hexc)

body = Part()
B = body.box


def sheep(part, x, y, facing, z0=0.1, head=None, size=1.0):
    """Schaf um (x, y), Kopf nach +x (facing=1) bzw. -x (facing=-1), Hufe auf z0. Rumpf 0.86 m lang, Ruecken auf
    z0 + 0.87, rund 100 Dreiecke; `size` verkleinert es (Lamm). Ohne `head` landet der Kopf im selben Teil, sonst im
    Part `head` (eigenes Objekt, Drehpunkt = Rueckgabewert, der Nacken)."""
    s = size
    part.prism((x, y, z0 + 0.58 * s), "X", 0.29 * s, 0.43 * s, 8, "wolle", phase=math.pi / 8)
    for dx in (-0.3, 0.3):
        for dy in (-0.14, 0.14):
            part.box((x + (dx - 0.05) * s, y + (dy - 0.05) * s, z0), (x + (dx + 0.05) * s, y + (dy + 0.05) * s, z0 + 0.36 * s),
                     "schaf_kopf")
    hx = x + facing * 0.46 * s
    hp = head if head is not None else part
    # Kopf: vom Hals schraeg nach vorn-oben, Ohren quer
    hp.frustum((hx, y, z0 + 0.62 * s), (0.13 * s, 0.13 * s), (hx + facing * 0.32 * s, y, z0 + 0.78 * s), (0.08 * s, 0.09 * s),
               "schaf_kopf", axis="X")
    hp.box((hx + facing * 0.06 * s - 0.04 * s, y - 0.22 * s, z0 + 0.78 * s), (hx + facing * 0.06 * s + 0.04 * s, y + 0.22 * s, z0 + 0.84 * s),
           "schaf_kopf")
    return (hx, y, z0 + 0.66 * s)   # Drehpunkt des Kopfes (Nacken)


def roof(x0, x1, yf, yb, ze, zr, th, mat):
    """Satteldach aus zwei Platten (Dicke th senkrecht gemessen), First entlang x; yf/yb = Traufkanten."""
    ym = (yf + yb) / 2
    for ya in (yf, yb):
        rings = [[(x, ya, ze), (x, ym, zr), (x, ym, zr + th), (x, ya, ze + th)] for x in (x0, x1)]
        body.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


# Bodenplatte, ausgetretene Erde im Pferch
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "gras")
B((1.6, -9.2, 0.1), (9.4, -7.0, 0.13), "erde")
B((3.6, -7.0, 0.1), (4.9, -6.0, 0.13), "erde")

# Stall: Waende x 1.4..7.0, y -6.0..-1.5; Dach 0.4 m ueber die Giebel, 0.4 m ueber die Traufen
XL, XR, YF, YB = 1.4, 7.0, -6.0, -1.5
YM = (YF + YB) / 2
OV, ZE, ZR, TH = 0.4, 2.4, 4.4, 0.15
SLOPE = (ZR - ZE) / (YM - (YF - OV))
ZW = ZE + SLOPE * OV
B((XL - 0.06, YF - 0.06, 0.1), (XR + 0.06, YB + 0.06, 0.35), "sockel")
B((XL, YF, 0.1), (XR, YB, ZW), "stall")
body.gable(XL, YF, XR, YB, ZW - 0.03, ZR - 0.04, "giebel", along="X", end="giebel")
roof(XL - 0.4, XR + 0.4, YF - OV, YB + OV, ZE, ZR, TH, "dach")
B((XL - 0.45, YM - 0.13, ZR + TH - 0.06), (XR + 0.45, YM + 0.13, ZR + TH + 0.07), "first")
for x in (XL, XR):            # Eckpfosten
    for y in (YF, YB):
        B((x - 0.1, y - 0.1, 0.1), (x + 0.1, y + 0.1, ZW), "holz_dunkel")
for x in (3.0, 5.4):          # Staender auf der Vorderwand
    B((x - 0.07, YF - 0.06, 0.35), (x + 0.07, YF, ZW), "holz_dunkel")
B((XL, YF - 0.06, ZW - 0.18), (XR, YF, ZW), "holz_dunkel")
B((XL, YB, ZW - 0.18), (XR, YB + 0.06, ZW), "holz_dunkel")
# Tuer vorn (geteilte Stalltuer: die obere Haelfte steht offen) und Fensterluken
B((3.5, YF - 0.05, 0.1), (5.0, YF, 1.0), "tuer")
B((3.5, YF - 0.02, 1.0), (5.0, YF, 1.8), "first")        # dunkle Oeffnung
B((3.42, YF - 0.75, 1.0), (3.5, YF - 0.02, 1.8), "tuer")  # aufgeklappter Fluegel
B((3.4, YF - 0.09, 1.8), (5.1, YF, 1.9), "holz_dunkel")
for x0, x1 in ((1.9, 2.6), (5.8, 6.5)):
    B((x0, YF - 0.04, 1.2), (x1, YF, 1.75), "first")
    B((x0 - 0.06, YF - 0.08, 1.12), (x1 + 0.06, YF, 1.2), "holz_dunkel")
B((XR, -4.1, 1.2), (XR + 0.04, -3.4, 1.75), "first")       # Luke rechts
B((XL - 0.04, -4.1, 2.75), (XL, -3.4, 3.3), "first")       # Luke im linken Giebel

# Pferch: x 1.5..9.5, y -9.3..-6.9; Pfosten mit zwei Riegeln, hinten ein Gatter vor der Stalltuer
PX0, PX1, PY0, PY1 = 1.5, 9.5, -9.3, -6.9
RAILS = (0.45, 0.85)


def fence_x(x0, x1, y, posts):
    for z in RAILS:
        B((x0, y - 0.03, z - 0.05), (x1, y + 0.03, z + 0.05), "zaun")
    for k in range(posts + 1):
        x = x0 + (x1 - x0) * k / posts
        B((x - 0.07, y - 0.07, 0.1), (x + 0.07, y + 0.07, 1.0), "zaun")


def fence_y(y0, y1, x):
    for z in RAILS:
        B((x - 0.03, y0, z - 0.05), (x + 0.03, y1, z + 0.05), "zaun")
    B((x - 0.07, (y0 + y1) / 2 - 0.07, 0.1), (x + 0.07, (y0 + y1) / 2 + 0.07, 1.0), "zaun")


fence_x(PX0, PX1, PY0, 5)
fence_x(PX0, 3.55, PY1, 1)
fence_x(4.95, PX1, PY1, 3)
fence_y(PY0, PY1, PX0)
fence_y(PY0, PY1, PX1)
# Gatter halb offen, nach innen geschwenkt
for z in RAILS:
    a, b = (3.62, PY1 - 0.05, z), (3.62 + 1.2 * math.cos(0.55), PY1 - 0.05 - 1.2 * math.sin(0.55), z)
    body.beam(a, b, 0.045, "zaun")
body.beam((3.62, PY1 - 0.05, 0.4), (3.62 + 1.2 * math.cos(0.55), PY1 - 0.05 - 1.2 * math.sin(0.55), 0.9), 0.04, "zaun")
# Futterraufe an der linken Seite und Wassertrog vorn rechts
B((1.75, -8.7, 0.1), (2.35, -7.4, 0.5), "holz_dunkel")
B((1.8, -8.65, 0.5), (2.3, -7.45, 0.75), "heu")
for y in (-8.7, -7.4):
    B((1.75, y - 0.04, 0.1), (1.83, y + 0.04, 1.1), "holz_dunkel")
    B((2.27, y - 0.04, 0.1), (2.35, y + 0.04, 1.1), "holz_dunkel")
for k in range(5):
    y = -8.6 + k * 0.29
    body.beam((1.83, y, 0.75), (1.83, y, 1.1), 0.02, "holz_dunkel")
B((1.79, -8.72, 1.06), (1.85, -7.38, 1.12), "holz_dunkel")
B((7.6, -9.05, 0.1), (9.1, -8.55, 0.45), "holz_dunkel")
B((7.68, -8.98, 0.38), (9.02, -8.62, 0.42), "wasser")

# Wollsaecke neben der Stalltuer, Heuhaufen rechts hinter dem Stall
for x, y, h in ((5.6, -6.45, 0.75), (6.15, -6.4, 0.68)):
    body.frustum((x, y, 0.1), (0.26, 0.22), (x, y, 0.1 + h), (0.2, 0.16), "sack")
    body.frustum((x, y, 0.1 + h), (0.08, 0.07), (x, y, 0.22 + h), (0.11, 0.09), "schnur")
body.prism((8.4, -3.4, 0.5), "Z", 1.05, 0.4, 10, "heu", r1=1.0)
body.prism((8.4, -3.4, 1.4), "Z", 1.0, 0.5, 10, "heu", r1=0.55)
body.prism((8.4, -3.4, 2.05), "Z", 0.55, 0.15, 10, "heu", r1=0.15)
body.prism((8.4, -3.4, 2.3), "Z", 0.04, 0.2, 4, "holz_dunkel")

root = empty("farm_sheep", (0, 0, 0), col)
heads = []
for x, y, facing in ((3.5, -7.95, 1), (7.0, -8.25, -1)):
    hp = Part()
    pivot = sheep(body, x, y, facing, head=hp)
    heads.append((hp, pivot, facing))
body.finish("hof", (0, 0, 0), col, root)
head_obs = [(hp.finish("schaf_kopf.%d" % i, pivot, col, root), facing) for i, (hp, pivot, facing) in enumerate(heads)]

# Umlauf "grasen": Kopf senkt sich um den Nacken (Drehung um y; Vorzeichen je Blickrichtung), haelt kurz, hebt sich
def graze(ph):
    s = max(0.0, math.sin(2 * math.pi * ph))
    return min(1.0, s * 1.6)


tracks = []
for i, (ob, facing) in enumerate(head_obs):
    off = 0.5 * i
    tracks.append((ob, "rotation_euler", 1,
                   (lambda f, o: lambda ph: f * math.radians(68) * graze((ph + o) % 1.0))(facing, off)))
animate("grasen", 48, tracks)


def bump(ph, a, b):
    """0 ausserhalb [a, b], dazwischen ein Sinusbogen 0 -> 1 -> 0."""
    return math.sin(math.pi * (ph - a) / (b - a)) if a < ph < b else 0.0


def swing(ph, a, b):
    """Eine volle Sinusschwingung 0 -> 1 -> -1 -> 0 in [a, b], sonst 0."""
    return math.sin(2 * math.pi * (ph - a) / (b - a)) if a < ph < b else 0.0


# Lamm: eigenes Objekt, Drehpunkt zwischen den Hufen
LX, LY = 5.3, -8.55
p = Part()
sheep(p, LX, LY, 1, z0=0.1, size=0.62)
lamb = p.finish("lamm", (LX, LY, 0.1), col, root)
J1, J2, J3 = (0.32, 0.47), (0.5, 0.65), (0.72, 0.82)
animate("spiel", 48, [
    (lamb, "location", 2, lambda ph: 0.55 * bump(ph, *J1) + 0.5 * bump(ph, *J2) + 0.18 * bump(ph, *J3)),
    (lamb, "rotation_euler", 1, lambda ph: -0.4 * swing(ph, *J1) - 0.4 * swing(ph, *J2) - 0.2 * swing(ph, *J3)),
    (lamb, "rotation_euler", 2, lambda ph: 0.5 * bump(ph, *J1) - 0.5 * bump(ph, *J2)),
    (lamb, "rotation_euler", 0, lambda ph: 0.3 * bump(ph, *J2)),
])
bpy.context.scene.frame_set(0)
