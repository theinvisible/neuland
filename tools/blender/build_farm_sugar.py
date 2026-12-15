# Zuckerrohrfarm (2x2 Tiles = 10 x 10 m) fuer art/models/farm_sugar.blend. Ausfuehren in Blender, z.B. ueber das
# Blender-MCP:  exec(open("tools/blender/build_farm_sugar.py").read(), {"__name__": "build"})
#
# Weiterentwicklung des parts-Modells: helles verputztes Haus mit dickem Strohdach (First entlang x), Tuer und Fenster
# vorn (-y), ein Fenster rechts (+x), rechts davon Zuckerrohr, vorn rechts die Presse. Die Presse ist eine
# Rollenmuehle (drei stehende Walzen in einem Rahmen auf einem Steinsockel); ein langer Goepelbalken treibt die
# mittlere Walze. Neu: Fensterlaeden, Holzbank, gebuendeltes Rohr und ein Saftfass neben der Presse.
# Das Zuckerrohr baut `cane()` — dieselbe Form wie im Zuckerrohrfeld (build_field.py, KIND=sugar).
#
# Gebaeude-Konvention: Footprint x in [0, 10], y in [-10, 0]; die Vorderseite (Tuer) zeigt nach -y.
# Umlauf "pressen" (48 Bilder): der Goepelbalken mit der mittleren Walze dreht sich einmal ganz herum.
# Umlauf "spiel" (48 Bilder, verspielt): ein roter Papagei auf dem Rand des Saftfasses nickt, huepft flatternd hoch
# und dreht sich dabei um, tanzt hin und her und huepft zurueck.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "farm_sugar"
col = kit["fresh_collection"]("modell")
COLORS = {
    "sand": "#9a8a4a", "erde": "#8a7442", "sockel": "#9a8a70", "putz": "#e0cfa0", "giebel": "#c4b184",
    "stroh": "#a08a3a", "first": "#7a6a2a", "tuer": "#5a4a2a", "laden": "#6a5a32", "holz": "#a07f52",
    "holz_dunkel": "#5c4230", "glas": "#6f8fb0", "rohr": "#b8c95a", "blatt": "#8fae48", "presse": "#7d6a2a",
    "stein": "#a89c84", "eisen": "#3a3632", "saft": "#c8a040", "schnur": "#6a5630",
    "papagei": "#d03028", "papagei_blau": "#2a5ab0", "papagei_gelb": "#f0c020", "schnabel": "#efe6cf",
}
for name, hexc in COLORS.items():
    material(name, hexc)

body = Part()
B = body.box


def roof(x0, x1, yf, yb, ze, zr, th, mat):
    """Satteldach aus zwei Platten (Dicke th senkrecht gemessen), First entlang x; yf/yb = Traufkanten."""
    ym = (yf + yb) / 2
    for ya in (yf, yb):
        rings = [[(x, ya, ze), (x, ym, zr), (x, ym, zr + th), (x, ya, ze + th)] for x in (x0, x1)]
        body.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


def cane(part, x, y, z0, h, ang, stretch=1.0):
    """Zuckerrohr-Horst: ein Buendel Halme (unten schmal, oben breiter), darueber ein gedrehter, spitz zulaufender
    Blattschopf. `stretch` zieht den Horst entlang x, damit die Horste einer Feldreihe zusammenwachsen."""
    def ring(r, z, a):
        return [(x + stretch * r * math.cos(a + k * math.pi / 2), y + r * math.sin(a + k * math.pi / 2), z)
                for k in range(4)]
    part.loft([ring(0.17, z0, ang), ring(0.3, z0 + h * 0.6, ang)], ["rohr"] * 4, cap0="rohr", cap1="rohr")
    part.loft([ring(0.26, z0 + h * 0.48, ang + math.pi / 4), ring(0.42, z0 + h * 0.78, ang),
               ring(0.04, z0 + h, ang + math.pi / 4)], ["blatt"] * 4, cap0="blatt", cap1="blatt")


# Bodenplatte, Erde um die Presse und vor der Tuer
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "sand")
body.prism((8.45, -8.15, 0.115), "Z", 1.5, 0.015, 12, "erde")
B((3.4, -7.6, 0.1), (5.1, -6.8, 0.13), "erde")

# Haus: Waende x 1.4..7.25, y -6.8..-1.7; Strohdach 0.4 m ueber Traufen und Giebel, dick
XL, XR, YF, YB = 1.4, 7.25, -6.8, -1.7
YM = (YF + YB) / 2
OV, ZE, ZR, TH = 0.4, 2.75, 5.1, 0.35
SLOPE = (ZR - ZE) / (YM - (YF - OV))
ZW = ZE + SLOPE * OV
B((XL - 0.08, YF - 0.08, 0.1), (XR + 0.08, YB + 0.08, 0.45), "sockel")
B((XL, YF, 0.1), (XR, YB, ZW), "putz")
body.gable(XL, YF, XR, YB, ZW - 0.03, ZR - 0.04, "giebel", along="X", end="giebel")
roof(XL - 0.4, XR + 0.4, YF - OV, YB + OV, ZE, ZR, TH, "stroh")
body.prism(((XL + XR) / 2, YM, ZR + TH - 0.02), "X", 0.22, (XR - XL) / 2 + 0.45, 6, "first")   # Firstwulst
B((XL - 0.02, YF - 0.06, ZW - 0.16), (XR + 0.02, YF, ZW - 0.04), "holz_dunkel")   # Traufbalken vorn
B((XL - 0.02, YB, ZW - 0.16), (XR + 0.02, YB + 0.06, ZW - 0.04), "holz_dunkel")


def window_y(x0, x1, y, out, z0, z1):
    """Fenster in einer Laengswand mit Sturz, Sims und zwei offenen Laeden."""
    ya, yb = sorted((y, y + out * 0.03))
    B((x0, ya, z0), (x1, yb, z1), "glas")
    xm = (x0 + x1) / 2
    ya, yb = sorted((y, y + out * 0.06))
    B((xm - 0.03, ya, z0), (xm + 0.03, yb, z1), "holz_dunkel")
    B((x0 - 0.1, ya, z1), (x1 + 0.1, yb, z1 + 0.12), "holz_dunkel")
    ya, yb = sorted((y, y + out * 0.12))
    B((x0 - 0.08, ya, z0 - 0.1), (x1 + 0.08, yb, z0), "holz_dunkel")
    w = (x1 - x0) / 2
    ya, yb = sorted((y, y + out * 0.05))
    B((x0 - w - 0.04, ya, z0), (x0 - 0.04, yb, z1), "laden")
    B((x1 + 0.04, ya, z0), (x1 + w + 0.04, yb, z1), "laden")


def window_x(y0, y1, x, z0, z1):
    B((x, y0, z0), (x + 0.03, y1, z1), "glas")
    ym = (y0 + y1) / 2
    B((x, ym - 0.03, z0), (x + 0.06, ym + 0.03, z1), "holz_dunkel")
    B((x, y0 - 0.1, z1), (x + 0.06, y1 + 0.1, z1 + 0.12), "holz_dunkel")
    B((x, y0 - 0.08, z0 - 0.1), (x + 0.12, y1 + 0.08, z0), "holz_dunkel")
    w = (y1 - y0) / 2
    B((x, y0 - w - 0.04, z0), (x + 0.05, y0 - 0.04, z1), "laden")
    B((x, y1 + 0.04, z0), (x + 0.05, y1 + w + 0.04, z1), "laden")


# Tuer, Fenster
B((3.6, YF - 0.05, 0.45), (4.9, YF, 2.0), "tuer")
B((3.5, YF - 0.09, 2.0), (5.0, YF, 2.14), "holz_dunkel")
B((3.45, YF - 0.3, 0.1), (5.05, YF, 0.45), "stein")       # Stufe
window_y(5.55, 6.3, YF, -1, 1.1, 2.0)
window_y(2.1, 2.85, YF, -1, 1.1, 2.0)
window_y(3.0, 3.75, YB, 1, 1.1, 2.0)
window_y(5.0, 5.75, YB, 1, 1.1, 2.0)
window_x(-4.9, -3.6, XR, 1.1, 2.0)
B((XL - 0.04, -4.6, 3.2), (XL, -3.9, 3.8), "laden")       # Bodenluke im linken Giebel
# Bank an der Hauswand links der Tuer
B((1.75, -7.25, 0.45), (3.2, -6.85, 0.52), "holz")
for x in (1.85, 3.1):
    B((x - 0.05, -7.2, 0.1), (x + 0.05, -6.9, 0.45), "holz_dunkel")

# Zuckerrohr rechts vom Haus: drei Doppelreihen entlang y
for i, x in enumerate((8.0, 8.65, 9.25)):
    for j, y in enumerate((-2.0, -3.1, -4.2, -5.3)):
        cane(body, x + 0.1 * ((i + j) % 2), y - 0.15 * (i % 2), 0.1, 2.3 + 0.25 * ((i * 3 + j) % 3) - 0.3 * (i == 2),
             math.radians(20 * i + 35 * j))

# Presse: Steinsockel, drei Walzen in einem Rahmen (die mittlere dreht mit dem Balken)
PX, PY = 8.45, -8.15
body.prism((PX, PY, 0.27), "Z", 0.85, 0.17, 12, "stein")
body.prism((PX, PY, 0.46), "Z", 0.75, 0.03, 12, "presse")
for dx in (-0.4, 0.4):
    body.prism((PX + dx, PY, 0.87), "Z", 0.18, 0.38, 8, "presse")
    body.prism((PX + dx, PY, 0.87), "Z", 0.19, 0.04, 8, "eisen")
for dy in (-0.26, 0.26):
    B((PX - 0.72, PY + dy - 0.06, 1.25), (PX + 0.72, PY + dy + 0.06, 1.39), "holz_dunkel")
for dx in (-0.66, 0.66):
    for dy in (-0.26, 0.26):
        B((PX + dx - 0.06, PY + dy - 0.06, 0.49), (PX + dx + 0.06, PY + dy + 0.06, 1.39), "holz_dunkel")
B((PX - 0.25, PY - 0.95, 0.1), (PX + 0.25, PY - 0.55, 0.42), "holz_dunkel")   # Saftrinne vorn
B((PX - 0.2, PY - 0.9, 0.36), (PX + 0.2, PY - 0.6, 0.4), "saft")

# Gebuendeltes Rohr und ein Saftfass neben der Presse
for k, (dy, dz) in enumerate(((-0.17, 0), (0.17, 0), (0, 0.27))):
    body.prism((6.15, -9.1 + dy, 0.24 + dz), "X", 0.15, 0.6, 6, "rohr")
for dx in (-0.35, 0.35):
    body.prism((6.15 + dx, -9.1, 0.32), "X", 0.3, 0.04, 6, "schnur")
body.prism((6.3, -7.85, 0.5), "Z", 0.32, 0.4, 10, "holz", r1=0.3)
for z in (0.28, 0.75):
    body.prism((6.3, -7.85, z), "Z", 0.34, 0.03, 10, "eisen")
body.prism((6.3, -7.85, 0.92), "Z", 0.28, 0.02, 10, "saft")

root = empty("farm_sugar", (0, 0, 0), col)
body.finish("hof", (0, 0, 0), col, root)

# Goepel: mittlere Walze, Welle, Balken mit Joch am Ende; dreht um die Walzenachse
ZB = 1.62
p = Part()
p.prism((PX, PY, 0.87), "Z", 0.18, 0.38, 8, "presse")
p.prism((PX, PY, 0.87), "Z", 0.19, 0.04, 8, "eisen")
p.prism((PX, PY, 1.5), "Z", 0.09, 0.25, 8, "holz_dunkel")
p.prism((PX, PY, ZB), "Z", 0.16, 0.1, 8, "holz_dunkel")
p.beam((PX - 0.45, PY, ZB), (PX + 1.4, PY, ZB - 0.25), 0.06, "holz")
p.box((PX + 1.28, PY - 0.3, ZB - 0.35), (PX + 1.38, PY + 0.3, ZB - 0.25), "holz_dunkel")   # Joch
for dy in (-0.25, 0.25):
    p.box((PX + 1.3, PY + dy - 0.015, ZB - 0.62), (PX + 1.36, PY + dy + 0.015, ZB - 0.35), "schnur")
gin = p.finish("goepel", (PX, PY, 0.87), col, root)

animate("pressen", 48, [(gin, "rotation_euler", 2, lambda ph: -2 * math.pi * ph)])

# Papagei auf dem Fassrand, gebaut mit Blick nach +x und dann zur Kamera (-y) gedreht; die Fluegel sind ein Kind-Objekt,
# ausgebreitet gebaut und in Ruhe per Skalierung (y) angelegt
K = 1.6
QX, QY, QZ = 6.3, -8.07, 0.94
p = Part()
p.box((QX - 0.02 * K, QY - 0.035 * K, QZ - 0.01), (QX + 0.03 * K, QY + 0.035 * K, QZ + 0.03 * K), "eisen")
p.frustum((QX, QY, QZ + 0.02 * K), (0.07 * K, 0.06 * K), (QX + 0.01 * K, QY, QZ + 0.2 * K), (0.05 * K, 0.05 * K), "papagei")
p.box((QX - 0.03 * K, QY - 0.045 * K, QZ + 0.18 * K), (QX + 0.07 * K, QY + 0.045 * K, QZ + 0.28 * K), "papagei")
p.frustum((QX + 0.07 * K, QY, QZ + 0.25 * K), (0.025 * K, 0.022 * K), (QX + 0.12 * K, QY, QZ + 0.19 * K), (0.006 * K, 0.006 * K),
          "schnabel", axis="X")
p.frustum((QX - 0.05 * K, QY, QZ + 0.08 * K), (0.035 * K, 0.04 * K), (QX - 0.2 * K, QY, QZ + 0.03 * K), (0.008 * K, 0.025 * K),
          "papagei_blau")
parrot = p.finish("papagei", (QX, QY, QZ), col, root)
w = Part()
for side in (-1, 1):
    w.frustum((QX - 0.01 * K, QY + side * 0.05 * K, QZ + 0.15 * K), (0.012 * K, 0.06 * K),
              (QX - 0.05 * K, QY + side * 0.2 * K, QZ + 0.13 * K), (0.01 * K, 0.06 * K), "papagei_blau", axis="Y")
    w.frustum((QX - 0.05 * K, QY + side * 0.2 * K, QZ + 0.13 * K), (0.01 * K, 0.06 * K),
              (QX - 0.1 * K, QY + side * 0.34 * K, QZ + 0.12 * K), (0.006 * K, 0.035 * K), "papagei_gelb", axis="Y")
wings = w.finish("papagei.fluegel", (QX, QY, QZ + 0.14 * K), col, parrot)
parrot.rotation_euler[2] = -math.pi / 2


def bump(t, a, b):
    """0 ausserhalb [a, b], dazwischen ein Sinusbogen 0 -> 1 -> 0."""
    return math.sin(math.pi * (t - a) / (b - a)) if a < t < b else 0.0


def ramp(t, a, b):
    """Weich von 0 (vor a) nach 1 (ab b)."""
    if t <= a:
        return 0.0
    if t >= b:
        return 1.0
    return 0.5 - 0.5 * math.cos(math.pi * (t - a) / (b - a))


def flap(t, a, b, beats):
    return abs(math.sin(math.pi * beats * (t - a) / (b - a))) if a < t < b else 0.0


HOP1, HOP2 = (0.36, 0.56), (0.8, 0.98)
animate("spiel", 48, [
    (parrot, "location", 2, lambda t: 0.5 * bump(t, *HOP1) + 0.5 * bump(t, *HOP2)),
    (parrot, "rotation_euler", 2, lambda t: math.pi * ramp(t, 0.4, 0.52) - math.pi * ramp(t, 0.84, 0.95)),
    (parrot, "rotation_euler", 1, lambda t: 0.45 * sum(bump(t, a, a + 0.06) for a in (0.06, 0.14, 0.22))),
    (parrot, "rotation_euler", 0, lambda t: 0.3 * math.sin(2 * math.pi * 3 * (t - 0.6) / 0.15) * bump(t, 0.6, 0.75) if 0.6 < t < 0.75 else 0.0),
    (wings, "scale", 1, lambda t: -0.7 + 0.7 * (flap(t, 0.34, 0.6, 4) + flap(t, 0.78, 1.0, 4))),
])
bpy.context.scene.frame_set(0)
