# Getreidehof (2x2 Tiles = 10 x 10 m) fuer art/models/farm_grain.blend. Ausfuehren in Blender, z.B. ueber das
# Blender-MCP:  exec(open("tools/blender/build_farm_grain.py").read(), {"__name__": "build"})
#
# Weiterentwicklung des parts-Modells: rote Bretterscheune mit Satteldach (First entlang x), Tor vorn (-y), Heuluke
# an der rechten Giebelwand (+x), rechts davon zwei Stapel Strohballen, vorn rechts ein Silo aus Holzdauben mit
# Kegeldach. Neu: helle Eckleisten und Torrahmen, Wetterfahne auf dem First, Kornsaecke und ein Handkarren.
#
# Gebaeude-Konvention: Footprint x in [0, 10], y in [-10, 0]; die Vorderseite (Tor) zeigt nach -y.
# Umlauf "wehen" (48 Bilder): die Wetterfahne pendelt im Wind.
# Umlauf "spiel" (48 Bilder, verspielt): zwei Huehner im Hof picken dreimal, drehen sich um, huepfen flatternd zweimal
# hoch und drehen sich zurueck — das zweite um einen halben Umlauf versetzt.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "farm_grain"
col = kit["fresh_collection"]("modell")
COLORS = {
    "sand": "#c9b35a", "hof": "#a89458", "sockel": "#9a8a70", "scheune": "#c0503a", "giebel": "#963c2c",
    "leiste": "#e6d8b8", "tor": "#5a3b25", "luke": "#3e2a1a", "dach": "#6b4a2b", "first": "#4a3a2a",
    "stroh": "#e2cc66", "schnur": "#8a6a3a", "silo": "#a68c3a", "silodach": "#6b4a2b", "eisen": "#3a3632",
    "sack": "#d8c8a0", "holz": "#a07f52", "holz_dunkel": "#5c4230", "korn": "#e0c060",
    "huhn": "#f4efe4", "huhn_braun": "#a8683a", "kamm": "#c8302a", "schnabel": "#e0a030",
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


# Bodenplatte und festgetretener Hof vor dem Tor
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "sand")
B((2.6, -9.4, 0.1), (6.3, -7.1, 0.14), "hof")

# Scheune: Waende x 1.4..7.5, y -7.1..-1.7; Dach mit 0.45 m Ueberstand an den Traufen, 0.4 m an den Giebeln
XL, XR, YF, YB = 1.4, 7.5, -7.1, -1.7
YM = (YF + YB) / 2
OV, ZE, ZR, TH = 0.45, 3.0, 5.5, 0.16
SLOPE = (ZR - ZE) / (YM - (YF - OV))
ZW = ZE + SLOPE * OV                                   # Wandhoehe an der Traufe
B((XL - 0.08, YF - 0.08, 0.1), (XR + 0.08, YB + 0.08, 0.45), "sockel")
B((XL, YF, 0.1), (XR, YB, ZW), "scheune")
body.gable(XL, YF, XR, YB, ZW - 0.03, ZR - 0.04, "giebel", along="X", end="giebel")
roof(XL - 0.4, XR + 0.4, YF - OV, YB + OV, ZE, ZR, TH, "dach")
B((XL - 0.45, YM - 0.14, ZR + TH - 0.06), (XR + 0.45, YM + 0.14, ZR + TH + 0.08), "first")
for x in (XL, XR):  # Eckleisten
    for y in (YF, YB):
        B((x - 0.1, y - 0.1, 0.45), (x + 0.1, y + 0.1, ZW), "leiste")
for x in (XL - 0.4, XR + 0.4):  # Windbretter an den Giebeln
    for ya in (YF - OV, YB + OV):
        body.beam((x, ya, ZE - 0.05), (x, YM, ZR - 0.05), 0.07, "leiste")
B((XL - 0.02, YF - 0.06, ZW - 0.25), (XR + 0.02, YF, ZW - 0.12), "leiste")  # Traufbrett vorn

# Tor vorn: zwei Fluegel mit Rahmen und Z-Streben
TX0, TX1, TZ = 3.4, 5.5, 2.4
B((TX0 - 0.14, YF - 0.1, 0.1), (TX0, YF, TZ + 0.14), "leiste")
B((TX1, YF - 0.1, 0.1), (TX1 + 0.14, YF, TZ + 0.14), "leiste")
B((TX0 - 0.14, YF - 0.1, TZ), (TX1 + 0.14, YF, TZ + 0.14), "leiste")
TM = (TX0 + TX1) / 2
for a, b in ((TX0, TM - 0.02), (TM + 0.02, TX1)):
    B((a, YF - 0.06, 0.1), (b, YF, TZ), "tor")
    for z0 in (0.35, TZ - 0.35):
        B((a + 0.06, YF - 0.11, z0 - 0.07), (b - 0.06, YF - 0.06, z0 + 0.07), "leiste")
    body.beam((a + 0.1, YF - 0.085, 0.42), (b - 0.1, YF - 0.085, TZ - 0.42), 0.05, "leiste")
B((TM - 0.08, YF - 0.13, 1.1), (TM - 0.03, YF - 0.06, 1.35), "eisen")

def framed(x0, x1, y, out, z0, z1, mat):
    """Luke/Tuer auf einer Laengswand (Ebene y, `out` = -1 vorn, +1 hinten) mit hellem Rahmen."""
    ya, yb = sorted((y, y + out * 0.05))
    B((x0, ya, z0), (x1, yb, z1), mat)
    ya, yb = sorted((y, y + out * 0.09))
    B((x0 - 0.1, ya, z0 - 0.1), (x0, yb, z1 + 0.1), "leiste")
    B((x1, ya, z0 - 0.1), (x1 + 0.1, yb, z1 + 0.1), "leiste")
    B((x0, ya, z1), (x1, yb, z1 + 0.1), "leiste")
    B((x0, ya, z0 - 0.1), (x1, yb, z0), "leiste")


framed(2.0, 2.7, YF, -1, 1.55, 2.3, "luke")   # Stallfenster vorn
framed(6.2, 6.9, YF, -1, 1.55, 2.3, "luke")
framed(5.4, 6.5, YB, 1, 0.1, 2.1, "tor")       # Hintertuer
framed(2.6, 3.3, YB, 1, 1.55, 2.3, "luke")

# Heuluke an der rechten Giebelwand (+x), darueber eine Luke im Giebeldreieck
for (y0, y1, z0, z1) in ((-5.25, -3.5, 1.25, 2.25), (-4.85, -3.95, 3.7, 4.6)):
    B((XR, y0, z0), (XR + 0.05, y1, z1), "luke")
    B((XR, y0 - 0.1, z0 - 0.1), (XR + 0.09, y0, z1 + 0.1), "leiste")
    B((XR, y1, z0 - 0.1), (XR + 0.09, y1 + 0.1, z1 + 0.1), "leiste")
    B((XR, y0 - 0.1, z1), (XR + 0.09, y1 + 0.1, z1 + 0.1), "leiste")
    B((XR, y0 - 0.1, z0 - 0.1), (XR + 0.09, y1 + 0.1, z0), "leiste")
body.beam((XR + 0.4, -4.4, 4.95), (XR + 1.15, -4.4, 4.95), 0.07, "holz_dunkel")  # Aufzugsbalken
B((XR + 1.0, -4.43, 4.2), (XR + 1.03, -4.37, 4.88), "schnur")
body.prism((XR + 1.015, -4.4, 4.1), "Z", 0.12, 0.12, 6, "eisen")
# Kleine Luke im linken Giebel
B((XL - 0.05, -4.75, 3.75), (XL, -4.05, 4.4), "luke")
B((XL - 0.09, -4.85, 3.65), (XL, -3.95, 3.75), "leiste")

# Strohballen: zwei Stapel rechts der Scheune (je zwei unten, einer quer obenauf), mit Schnueren
def bale(x0, y0, x1, y1, z0, z1, along):
    B((x0, y0, z0), (x1, y1, z1), "stroh")
    for t in (0.3, 0.7):
        if along == "X":
            xc = x0 + (x1 - x0) * t
            B((xc - 0.03, y0 - 0.015, z0 + 0.02), (xc + 0.03, y1 + 0.015, z1 + 0.015), "schnur")
        else:
            yc = y0 + (y1 - y0) * t
            B((x0 - 0.015, yc - 0.03, z0 + 0.02), (x1 + 0.015, yc + 0.03, z1 + 0.015), "schnur")


for yc in (-3.1, -4.9):
    bale(8.0, yc - 0.62, 9.25, yc - 0.02, 0.1, 0.6, "X")
    bale(8.0, yc + 0.02, 9.25, yc + 0.62, 0.1, 0.6, "X")
    bale(8.32, yc - 0.6, 8.93, yc + 0.6, 0.6, 1.1, "Y")
bale(8.55, -6.65, 9.4, -5.85, 0.1, 0.5, "Y")

# Silo vorn rechts: Steinsockel, Holzdauben mit Eisenreifen, Kegeldach, Leiter
SX, SY = 8.75, -8.0
body.prism((SX, SY, 0.3), "Z", 0.78, 0.2, 12, "sockel")
body.prism((SX, SY, 1.75), "Z", 0.65, 1.3, 12, "silo")
for z in (0.9, 1.8, 2.7):
    body.prism((SX, SY, z), "Z", 0.68, 0.05, 12, "eisen")
body.prism((SX, SY, 3.12), "Z", 0.85, 0.07, 12, "silodach")
body.prism((SX, SY, 3.69), "Z", 0.85, 0.5, 12, "silodach", r1=0.04)
body.prism((SX, SY, 4.3), "Z", 0.04, 0.12, 4, "eisen")
for dx in (-0.2, 0.2):  # Leiter auf der Vorderseite des Silos
    B((SX + dx - 0.03, SY - 0.74, 0.1), (SX + dx + 0.03, SY - 0.67, 3.0), "holz_dunkel")
for z in (0.5, 0.9, 1.3, 1.7, 2.1, 2.5):
    B((SX - 0.2, SY - 0.72, z - 0.02), (SX + 0.2, SY - 0.68, z + 0.02), "holz_dunkel")

# Kornsaecke neben dem Tor und ein Handkarren
for x, y, h in ((2.0, -7.55, 0.7), (2.55, -7.5, 0.62), (2.25, -8.05, 0.66)):
    body.frustum((x, y, 0.1), (0.24, 0.2), (x, y, 0.1 + h), (0.15, 0.12), "sack")
    body.frustum((x, y, 0.1 + h), (0.08, 0.06), (x, y, 0.2 + h), (0.1, 0.08), "schnur")
CX, CY = 1.4, -8.9   # Karren: Kasten, Achse mit zwei Raedern (Achse entlang y), Deichsel nach -x
B((CX - 0.8, CY - 0.5, 0.55), (CX + 0.8, CY + 0.5, 0.65), "holz")
for s in (-1, 1):
    B((CX - 0.8, CY + s * 0.5 - 0.04, 0.65), (CX + 0.8, CY + s * 0.5 + 0.04, 0.95), "holz")
for s in (-1, 1):
    B((CX + s * 0.8 - 0.04, CY - 0.46, 0.65), (CX + s * 0.8 + 0.04, CY + 0.46, 0.95), "holz")
B((CX - 0.7, CY - 0.4, 0.65), (CX + 0.7, CY + 0.4, 0.85), "korn")
body.prism((CX, CY, 0.4), "Y", 0.04, 0.6, 4, "holz_dunkel")
for s in (-1, 1):
    body.prism((CX, CY + s * 0.58, 0.4), "Y", 0.36, 0.04, 10, "holz_dunkel")
body.beam((CX - 0.8, CY - 0.25, 0.6), (CX - 1.1, CY - 0.25, 0.2), 0.035, "holz_dunkel")
body.beam((CX - 0.8, CY + 0.25, 0.6), (CX - 1.1, CY + 0.25, 0.2), 0.035, "holz_dunkel")

# Fahnenstange der Wetterfahne auf dem First
VX = 6.6
body.prism((VX, YM, ZR + TH + 0.45), "Z", 0.035, 0.4, 4, "eisen")
B((VX - 0.18, YM - 0.18, ZR + TH + 0.06), (VX + 0.18, YM + 0.18, ZR + TH + 0.14), "first")

root = empty("farm_grain", (0, 0, 0), col)
body.finish("hof", (0, 0, 0), col, root)

# Wetterfahne: Pfeil mit Hahn, dreht um die Stange
ZV = ZR + TH + 0.9
p = Part()
p.box((VX - 0.45, YM - 0.015, ZV - 0.02), (VX + 0.45, YM + 0.015, ZV + 0.02), "eisen")
p.frustum((VX + 0.45, YM, ZV), (0.012, 0.1), (VX + 0.6, YM, ZV), (0.012, 0.01), "eisen", axis="X")
p.box((VX - 0.5, YM - 0.012, ZV - 0.02), (VX - 0.32, YM + 0.012, ZV + 0.22), "eisen")   # Schwanzfeder
p.box((VX - 0.15, YM - 0.012, ZV + 0.02), (VX + 0.15, YM + 0.012, ZV + 0.22), "eisen")  # Hahn: Rumpf
p.box((VX + 0.06, YM - 0.012, ZV + 0.22), (VX + 0.18, YM + 0.012, ZV + 0.36), "eisen")  # Kopf
p.box((VX - 0.22, YM - 0.012, ZV + 0.16), (VX - 0.1, YM + 0.012, ZV + 0.34), "eisen")  # Schwanz
vane = p.finish("wetterfahne", (VX, YM, ZV), col, root)

tau = 2 * math.pi
animate("wehen", 48, [
    (vane, "rotation_euler", 2,
     lambda ph: math.radians(22) * math.sin(tau * ph) + math.radians(8) * math.sin(tau * 3 * ph + 0.7)),
])


def hen(name, x, y, z0, mat, yaw, k=1.5):
    """Huhn mit Blick nach +x (vor der Drehung um `yaw`), Drehpunkt zwischen den Fuessen; die Fluegel sind ein eigenes
    Kind-Objekt, gebaut ausgebreitet und in Ruhe per Skalierung (y) an den Rumpf gelegt."""
    p = Part()
    for dy in (-0.04, 0.04):
        p.box((x - 0.015 * k, y + (dy - 0.015) * k, z0), (x + 0.015 * k, y + (dy + 0.015) * k, z0 + 0.15 * k), "schnabel")
    p.prism((x, y, z0 + 0.24 * k), "X", 0.12 * k, 0.13 * k, 6, mat)
    p.frustum((x - 0.12 * k, y, z0 + 0.26 * k), (0.05 * k, 0.045 * k), (x - 0.2 * k, y, z0 + 0.44 * k), (0.025 * k, 0.05 * k), mat)
    p.box((x + 0.08 * k, y - 0.045 * k, z0 + 0.27 * k), (x + 0.18 * k, y + 0.045 * k, z0 + 0.42 * k), mat)
    p.box((x + 0.1 * k, y - 0.012 * k, z0 + 0.42 * k), (x + 0.17 * k, y + 0.012 * k, z0 + 0.48 * k), "kamm")
    p.box((x + 0.16 * k, y - 0.012 * k, z0 + 0.24 * k), (x + 0.185 * k, y + 0.012 * k, z0 + 0.3 * k), "kamm")
    p.frustum((x + 0.18 * k, y, z0 + 0.36 * k), (0.022 * k, 0.02 * k), (x + 0.25 * k, y, z0 + 0.35 * k), (0.005 * k, 0.005 * k),
              "schnabel", axis="X")
    ob = p.finish(name, (x, y, z0), col, root)
    w = Part()
    for side in (-1, 1):
        w.frustum((x - 0.02 * k, y + side * 0.08 * k, z0 + 0.29 * k), (0.012 * k, 0.08 * k),
                  (x - 0.06 * k, y + side * 0.34 * k, z0 + 0.32 * k), (0.008 * k, 0.045 * k), mat, axis="Y")
    wings = w.finish(name + ".fluegel", (x, y, z0 + 0.3 * k), col, ob)
    ob.rotation_euler[2] = yaw
    return ob, wings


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


tracks = []
for i, (x, y, mat, yaw, off) in enumerate(((3.75, -8.45, "huhn", 0.4, 0.0), (5.55, -8.25, "huhn_braun", 2.8, 0.5))):
    ob, wings = hen("huhn.%d" % i, x, y, 0.14, mat, yaw)
    T = (lambda o: lambda ph: (ph + o) % 1.0)(off)
    tracks += [
        (ob, "rotation_euler", 1, (lambda T: lambda ph: 0.85 * sum(bump(T(ph), a, a + 0.07) for a in (0.08, 0.18, 0.28))
                                   - 0.3 * bump(T(ph), 0.55, 0.78))(T)),
        (ob, "rotation_euler", 2, (lambda T: lambda ph: 0.8 * ramp(T(ph), 0.38, 0.46) - 0.8 * ramp(T(ph), 0.88, 0.96))(T)),
        (ob, "location", 2, (lambda T: lambda ph: 0.32 * bump(T(ph), 0.55, 0.66) + 0.24 * bump(T(ph), 0.67, 0.78))(T)),
        (wings, "scale", 1, (lambda T: lambda ph: -0.62 + 0.62 * flap(T(ph), 0.53, 0.8, 4))(T)),
    ]
animate("spiel", 48, tracks)
bpy.context.scene.frame_set(0)
