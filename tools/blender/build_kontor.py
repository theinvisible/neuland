# Kontor (3x3 Tiles = 15 x 15 m) fuer art/models/kontor.blend (Devlog 062). Ausfuehren in Blender mit geoeffneter
# kontor.blend, z.B. ueber das Blender-MCP:  exec(open("tools/blender/build_kontor.py").read(), {"__name__": "build"})
#
# Ausbaustufen (Devlog 065): LEVEL 1..4 = Kontor I..IV, uebergeben als {"LEVEL": n} im exec-Namensraum oder ueber die
# Umgebungsvariable NEULAND_LEVEL (Vorgabe 1). Stufe 1 ist das Modell aus Devlog 062, jede hoehere baut dazu:
#   II  Schuppen mit Bretterwaenden, mehr Kisten und Faesser im Hof      -> art/models/kontor_2.blend, kontor_2.glb
#   III Turm an der hinteren rechten Ecke mit Walmhaube in Parteifarbe   -> kontor_3
#   IV  steinerner Seitenfluegel statt des Schuppens, Wimpel am Turm     -> kontor_4
# Die bewegten Teile (Kran, Flagge, Banner, Moewe) und der Umlauf "wehen" sind auf allen Stufen dieselben: eine Moewe
# kreist einmal je Umlauf um die Fahnenstange, wiegt sich in der Kurve und steigt und sinkt dabei sacht.
#
# Gebaeude-Konvention: der Footprint liegt bei x in [0, W], y in [-H, 0]; die Vorderseite (Tor) zeigt nach -y.
# Der glTF-Export dreht y-oben (Spiel-z = -Blender-y): das Tor zeigt im Spiel nach +z, wie bei allen Gebaeuden.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
LEVEL = int(globals().get("LEVEL", os.environ.get("NEULAND_LEVEL", 1)))
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "kontor"
col = kit["fresh_collection"]("modell")
COLORS = {
    "sand": "#c9b48a", "pflaster": "#b09870", "sockel": "#9a8a70", "stein": "#d8c7a6", "stein_hell": "#e8dcc0",
    "dach": "#7a3a30", "first": "#4a3a30", "ziegel": "#9a5a40", "tor": "#3e2a1a", "holz": "#a07f52",
    "holz_dunkel": "#5c4230", "eisen": "#3a3632", "glas": "#6f8fb0", "laden": "#4a6a50", "party": "#3060c0",
    "moewe": "#f2f2ee", "moewe_dunkel": "#3a3a3a", "schnabel": "#e0b030",
    "kiste": "#a07f52", "fass": "#8a6238", "sack": "#d8c8a0", "tau": "#4a3a2a", "licht": "#f0c860",
}
for name, hexc in COLORS.items():
    material(name, hexc)

W = H = 15.0
XL, XR, YF, YB = 3.0, 13.0, -10.5, -1.5  # Lagerhaus
ZG, ZP, ZW = 0.22, 1.0, 6.4               # Hofpflaster, Sockel, Traufe

body = Part()
B = body.box


def wbox(wall, p0, p1, o0, o1, z0, z1, mat):
    """Quader an einer Wand des Lagerhauses: p entlang der Wand, o nach aussen (0 = Wandflaeche)."""
    if wall == "front":
        lo, hi = (p0, YF - o1, z0), (p1, YF - o0, z1)
    elif wall == "back":
        lo, hi = (p0, YB + o0, z0), (p1, YB + o1, z1)
    elif wall == "left":
        lo, hi = (XL - o1, p0, z0), (XL - o0, p1, z1)
    else:
        lo, hi = (XR + o0, p0, z0), (XR + o1, p1, z1)
    B(lo, hi, mat)


def window(wall, pc, zb, w=0.8, h=1.4, shutters=True):
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.03, zb, zb + h, "glas")
    wbox(wall, pc - 0.03, pc + 0.03, -0.02, 0.07, zb, zb + h, "holz_dunkel")           # Sprosse senkrecht
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.07, zb + h * 0.55, zb + h * 0.55 + 0.06, "holz_dunkel")
    wbox(wall, pc - w / 2 - 0.12, pc + w / 2 + 0.12, 0, 0.14, zb - 0.12, zb, "stein_hell")  # Sohlbank
    wbox(wall, pc - w / 2 - 0.1, pc + w / 2 + 0.1, 0, 0.1, zb + h, zb + h + 0.2, "stein_hell")  # Sturz
    if shutters:
        wbox(wall, pc - w / 2 - w * 0.5, pc - w / 2 - 0.02, 0, 0.06, zb, zb + h, "laden")
        wbox(wall, pc + w / 2 + 0.02, pc + w / 2 + w * 0.5, 0, 0.06, zb, zb + h, "laden")


# Sockel im Gelaende, Hofpflaster, niedrige Hofmauer mit Torlucke vorn
B((0.25, -14.75, -1.25), (14.75, -0.25, 0.1), "sand")
B((0.7, -14.3, 0.1), (14.3, -0.7, ZG), "pflaster")
for lo, hi in (((0.55, -0.95, ZG), (14.45, -0.55, 1.0)), ((0.55, -14.45, ZG), (0.95, -0.55, 1.0)),
               ((14.05, -14.45, ZG), (14.45, -0.55, 1.0)), ((0.55, -14.45, ZG), (5.6, -14.05, 1.0)),
               ((9.4, -14.45, ZG), (14.45, -14.05, 1.0))):
    B(lo, hi, "sockel")
    B((lo[0] - 0.05, lo[1] - 0.05, 1.0), (hi[0] + 0.05, hi[1] + 0.05, 1.1), "stein_hell")
for x in (5.6, 9.0):  # Torpfosten mit Kugel
    B((x, -14.5, ZG), (x + 0.4, -14.0, 1.8), "stein_hell")
    body.prism((x + 0.2, -14.25, 1.95), "Z", 0.17, 0.15, 8, "stein_hell", r1=0.08)

# Lagerhaus: Sockel, Mauern, Gurtgesims, Traufgesims, Eckquader
B((XL - 0.15, YF - 0.15, ZG), (XR + 0.15, YB + 0.15, ZP), "sockel")
B((XL, YF, ZP), (XR, YB, ZW), "stein")
B((XL - 0.08, YF - 0.08, 3.4), (XR + 0.08, YB + 0.08, 3.6), "stein_hell")
B((XL - 0.2, YF - 0.2, 6.3), (XR + 0.2, YB + 0.2, 6.6), "stein_hell")
for cx, cy, sx, sy in ((XL, YF, 1, 1), (XR, YF, -1, 1), (XL, YB, 1, -1), (XR, YB, -1, -1)):
    z, i = ZP, 0
    while z < 6.25:
        a, b = (0.7, 0.4) if i % 2 == 0 else (0.4, 0.7)
        x0, x1 = sorted((cx - sx * 0.08, cx + sx * a))
        y0, y1 = sorted((cy - sy * 0.08, cy + sy * b))
        B((x0, y0, z), (x1, y1, min(z + 0.5, 6.3)), "stein_hell")
        z += 0.55
        i += 1

# Walmdach in Parteifarbe mit First, Gauben nach vorn, zwei Schornsteine
body.frustum((8.0, -6.0, 6.6), (5.6, 5.1), (8.0, -6.0, 9.6), (2.4, 0.3), "dach")
B((5.5, -6.38, 9.55), (10.5, -5.62, 9.75), "first")
for xc in (5.4, 10.6):
    B((xc - 0.75, -9.7, 7.1), (xc + 0.75, -7.2, 8.45), "stein")
    B((xc - 0.35, -9.73, 7.4), (xc + 0.35, -9.68, 8.2), "glas")
    B((xc - 0.03, -9.76, 7.4), (xc + 0.03, -9.68, 8.2), "holz_dunkel")
    body.gable(xc - 0.95, -9.95, xc + 0.95, -7.0, 8.4, 9.15, "dach", along="Y", end="stein")  # hinten im Dach
for xc in (4.6, 11.4):
    B((xc - 0.38, -4.2, 7.6), (xc + 0.38, -3.45, 10.6), "ziegel")
    B((xc - 0.48, -4.3, 10.6), (xc + 0.48, -3.35, 10.78), "stein_hell")

# Tor mit Gewaende, Schlussstein, Stufe; Wappenschild in Parteifarbe darueber; Laternen
B((6.8, YF - 0.22, ZG), (9.2, YF - 0.12, 3.2), "tor")
for x in (7.4, 8.0, 8.6):
    B((x - 0.03, YF - 0.25, ZG), (x + 0.03, YF - 0.12, 3.2), "holz_dunkel")
for z in (0.9, 2.4):
    B((6.8, YF - 0.27, z), (9.2, YF - 0.2, z + 0.12), "eisen")
B((6.4, YF - 0.3, ZG), (6.8, YF, 3.4), "stein_hell")
B((9.2, YF - 0.3, ZG), (9.6, YF, 3.4), "stein_hell")
B((6.4, YF - 0.3, 3.2), (9.6, YF, 3.7), "stein_hell")
B((7.7, YF - 0.38, 3.15), (8.3, YF, 3.9), "stein_hell")
B((6.3, YF - 0.85, ZG), (9.7, YF - 0.15, 0.4), "stein_hell")
B((7.2, YF - 0.12, 4.0), (8.8, YF, 5.5), "stein_hell")
B((7.35, YF - 0.16, 4.15), (8.65, YF - 0.1, 5.35), "party")
body.frustum((8.0, YF - 0.13, 4.15), (0.65, 0.03), (8.0, YF - 0.13, 3.85), (0.05, 0.03), "party")
for x in (6.05, 9.95):
    B((x - 0.03, YF - 0.5, 2.7), (x + 0.03, YF, 2.76), "eisen")
    B((x - 0.12, YF - 0.62, 2.3), (x + 0.12, YF - 0.38, 2.7), "licht")
    body.prism((x, YF - 0.5, 2.82), "Z", 0.16, 0.06, 4, "eisen", r1=0.02, phase=math.pi / 4)

# Fenster: zwei Geschosse, alle vier Seiten; rechts oben eine Ladeluke mit Kranbalken
for xc in (4.3, 5.6, 10.4, 11.7):
    window("front", xc, 1.5)
    window("front", xc, 4.2, h=1.5)
for xc in (4.3, 5.6, 8.0, 10.4, 11.7):
    window("back", xc, 4.2, h=1.5)
    if xc != 8.0:
        window("back", xc, 1.5)
for yc in (-8.6, -6.0, -3.4):
    window("left", yc, 1.5)
    window("left", yc, 4.2, h=1.5)
    if yc != -6.0:
        window("right", yc, 1.5)
        window("right", yc, 4.2, h=1.5)
wbox("right", -6.7, -5.3, -0.02, 0.06, 3.7, 5.9, "tor")
wbox("right", -6.85, -5.15, 0, 0.12, 5.9, 6.1, "stein_hell")
wbox("right", -6.08, -5.92, 0, 1.4, 6.0, 6.18, "holz_dunkel")
body.beam((XR + 1.3, -6.0, 6.0), (XR + 1.3, -6.0, 2.9), 0.012, "tau")
body.prism((XR + 1.3, -6.0, 5.92), "Y", 0.12, 0.04, 8, "eisen")

# Schuppen links: Pfosten, Pultdach aus Brettern, darunter Faesser und Saecke
for y in (-9.6, -6.0, -2.4):
    B((1.0, y - 0.1, ZG), (1.2, y + 0.1, 3.1), "holz_dunkel")
B((0.95, -9.75, 2.95), (1.25, -2.25, 3.15), "holz_dunkel")
body.loft([[(0.75, y, 3.0), (XL, y, 3.95), (XL, y, 4.1), (0.75, y, 3.15)] for y in (-10.0, -2.0)],
          ["holz", "holz", "holz", "holz"], cap0="holz", cap1="holz")
for x, y, z in ((1.6, -9.0, 0), (2.25, -9.0, 0), (1.6, -8.35, 0), (1.92, -8.7, 1)):
    body.prism((x, y, ZG + 0.45 + z * 0.9), "Z", 0.3, 0.45, 8, "fass")
    body.prism((x, y, ZG + 0.45 + z * 0.9), "Z", 0.32, 0.05, 8, "eisen")
for x, y in ((1.7, -4.6), (2.4, -4.4), (2.0, -3.7), (1.6, -3.0)):
    body.frustum((x, y, ZG), (0.3, 0.24), (x, y, ZG + 0.6), (0.18, 0.15), "sack")

# Waren im Hof: Kistenstapel, Faesser, Saecke, Handkarren
for lo, hi in (((2.0, -13.6, ZG), (2.9, -12.7, 1.1)), ((2.95, -13.6, ZG), (3.85, -12.7, 0.95)),
               ((2.4, -13.5, 1.1), (3.2, -12.75, 1.85)), ((4.0, -13.55, ZG), (4.7, -12.85, 0.7))):
    B(lo, hi, "kiste")
    B((lo[0] - 0.02, lo[1] - 0.02, hi[2] - 0.08), (hi[0] + 0.02, hi[1] + 0.02, hi[2]), "holz_dunkel")
for x, y in ((10.8, -13.4), (11.5, -13.5), (11.15, -12.85)):
    body.prism((x, y, ZG + 0.45), "Z", 0.3, 0.45, 8, "fass")
    body.prism((x, y, ZG + 0.45), "Z", 0.32, 0.05, 8, "eisen")
for x, y in ((5.0, -12.2), (5.55, -12.0)):
    body.frustum((x, y, ZG), (0.3, 0.24), (x, y, ZG + 0.6), (0.18, 0.15), "sack")
B((6.6, -12.9, 0.62), (7.9, -12.0, 0.72), "holz")                    # Handkarren
B((6.6, -12.92, 0.72), (7.9, -12.86, 0.98), "holz_dunkel")
B((6.6, -12.04, 0.72), (7.9, -11.98, 0.98), "holz_dunkel")
for y in (-13.0, -11.9):
    body.prism((7.4, y, 0.6), "Y", 0.38, 0.04, 10, "holz_dunkel")
body.beam((6.6, -12.75, 0.67), (5.6, -12.75, 0.35), 0.035, "holz_dunkel")
body.beam((6.6, -12.15, 0.67), (5.6, -12.15, 0.35), 0.035, "holz_dunkel")
body.frustum((7.25, -12.45, 0.72), (0.4, 0.3), (7.25, -12.45, 1.15), (0.28, 0.2), "sack")

# Arme an den Torpfosten, an denen die Banner haengen
B((4.95, -14.64, 2.7), (5.6, -14.56, 2.78), "eisen")
B((9.4, -14.64, 2.7), (10.05, -14.56, 2.78), "eisen")

# Fahnenstange auf dem First
body.prism((8.0, -6.0, 11.35), "Z", 0.08, 1.75, 8, "holz_dunkel", r1=0.05)
body.prism((8.0, -6.0, 13.15), "Z", 0.12, 0.08, 8, "licht")

# --- Ausbaustufen (Devlog 065) ------------------------------------------------------------------------------
if LEVEL >= 2:  # Kontor II: Schuppen geschlossen, mehr Ware im Hof
    B((0.78, -10.0, ZG), (0.92, -2.0, 3.0), "holz")                     # Rueckwand aus Brettern
    for y0, y1 in ((-10.0, -9.86), (-2.14, -2.0)):                      # Seitenwaende
        B((0.78, y0, ZG), (XL, y1, 3.0), "holz")
    for y in (-8.0, -6.0, -4.0):                                         # Deckleisten
        B((0.72, y - 0.05, ZG), (0.78, y + 0.05, 3.0), "holz_dunkel")
    for lo, hi in (((1.3, -11.9, ZG), (2.1, -11.1, 0.85)), ((2.2, -11.9, ZG), (3.0, -11.1, 0.85)),
                   ((1.7, -11.85, 0.85), (2.6, -11.15, 1.55))):
        B(lo, hi, "kiste")
        B((lo[0] - 0.02, lo[1] - 0.02, hi[2] - 0.08), (hi[0] + 0.02, hi[1] + 0.02, hi[2]), "holz_dunkel")
    for x, y in ((11.0, -11.3), (11.65, -11.3), (12.3, -11.3)):
        body.prism((x, y, ZG + 0.45), "Z", 0.3, 0.45, 8, "fass")
        body.prism((x, y, ZG + 0.45), "Z", 0.32, 0.05, 8, "eisen")
    body.prism((11.33, -11.3, ZG + 1.35), "Z", 0.3, 0.45, 8, "fass")
if LEVEL >= 3:  # Kontor III: Turm an der hinteren rechten Ecke, ragt durchs Dach
    TX0, TX1, TY0, TY1, TZ = 11.9, 13.7, -3.3, -1.0, 11.0
    B((TX0 - 0.1, TY0 - 0.1, ZG), (TX1 + 0.1, TY1 + 0.1, ZP), "sockel")
    B((TX0, TY0, ZP), (TX1, TY1, TZ), "stein")
    B((TX0 - 0.12, TY0 - 0.12, TZ - 0.2), (TX1 + 0.12, TY1 + 0.12, TZ + 0.1), "stein_hell")
    for z in (3.4, 6.3):
        B((TX0 - 0.06, TY0 - 0.06, z), (TX1 + 0.06, TY1 + 0.06, z + 0.2), "stein_hell")
    for zb in (7.2, 9.0):
        for wall_lo, wall_hi in ((((TX0 + TX1) / 2 - 0.3, TY0 - 0.03, zb), ((TX0 + TX1) / 2 + 0.3, TY0 + 0.02, zb + 1.1)),
                                 ((TX1 - 0.02, (TY0 + TY1) / 2 - 0.3, zb), (TX1 + 0.03, (TY0 + TY1) / 2 + 0.3, zb + 1.1)),
                                 (((TX0 + TX1) / 2 - 0.3, TY1 - 0.02, zb), ((TX0 + TX1) / 2 + 0.3, TY1 + 0.03, zb + 1.1))):
            B(wall_lo, wall_hi, "glas")
        B(((TX0 + TX1) / 2 - 0.4, TY0 - 0.1, zb - 0.1), ((TX0 + TX1) / 2 + 0.4, TY0, zb), "stein_hell")
    body.frustum(((TX0 + TX1) / 2, (TY0 + TY1) / 2, TZ + 0.1), ((TX1 - TX0) / 2 + 0.25, (TY1 - TY0) / 2 + 0.25),
                 ((TX0 + TX1) / 2, (TY0 + TY1) / 2, TZ + 1.9), (0.08, 0.08), "dach")
    body.prism(((TX0 + TX1) / 2, (TY0 + TY1) / 2, TZ + 2.05), "Z", 0.12, 0.12, 8, "licht")
if LEVEL >= 4:  # Kontor IV: steinerner Seitenfluegel an Stelle des Schuppens, Wimpel am Turm
    B((0.75, -10.25, ZG), (XL, -1.75, 0.8), "sockel")
    B((0.85, -10.15, 0.8), (XL, -1.85, 4.6), "stein")
    B((0.8, -10.2, 4.5), (XL, -1.8, 4.7), "stein_hell")
    body.gable(0.6, -10.4, XL + 0.05, -1.6, 4.7, 6.2, "dach", along="Y", end="stein")
    for yc in (-8.6, -6.0, -3.4):
        B((0.82, yc - 0.35, 1.5), (0.87, yc + 0.35, 2.7), "glas")
        B((0.8, yc - 0.45, 1.4), (0.88, yc + 0.45, 1.5), "stein_hell")
        B((0.8, yc - 0.45, 2.7), (0.88, yc + 0.45, 2.85), "stein_hell")
    B((1.4, -10.22, ZG), (2.4, -10.15, 2.2), "tor")                      # Tor zum Hof
    body.prism((12.8, -2.15, 13.45), "Z", 0.04, 0.35, 6, "holz_dunkel")   # Stange auf der Turmspitze
    body.frustum((12.85, -2.15, 13.6), (0.01, 0.2), (13.85, -2.15, 13.6), (0.01, 0.08), "party", axis="X")

root = empty("kontor", (0, 0, 0), col)
kontor = body.finish("haus", (0, 0, 0), col, root)

# Ladekran im Hof rechts: Fundament und Mast stehen, Ausleger + Last schwenken
p = Part()
p.box((12.8, -13.6, ZG), (14.0, -12.4, 0.8), "stein_hell")
p.box((13.22, -13.18, 0.8), (13.58, -12.82, 5.0), "holz_dunkel")
crane_base = p.finish("kran.fuss", (13.4, -13.0, 0.8), col, root)
p = Part()
p.box((10.2, -13.12, 4.55), (13.6, -12.88, 4.8), "holz")
p.beam((13.4, -13.0, 3.1), (11.9, -13.0, 4.55), 0.08, "holz")
p.box((13.5, -13.15, 4.4), (14.0, -12.85, 5.0), "kiste")                # Gegengewicht
p.prism((10.35, -13.0, 4.5), "Y", 0.14, 0.09, 8, "eisen")
crane = p.finish("kran", (13.4, -13.0, 4.7), col, root)
p = Part()
p.beam((10.35, -13.0, 4.45), (10.35, -13.0, 2.25), 0.015, "tau")
p.box((9.98, -13.37, 1.55), (10.72, -12.63, 2.25), "kiste")
p.box((9.96, -13.39, 2.15), (10.74, -12.61, 2.25), "holz_dunkel")
load = p.finish("kran.last", (10.35, -13.0, 4.45), col, crane)

# Flagge auf dem Dach, Banner an den Torpfosten — Parteifarbe
p = Part()
p.box((8.06, -6.01, 12.0), (9.5, -5.99, 13.0), "party")
flag_a = p.finish("flagge", (8.0, -6.0, 12.5), col, root)
p = Part()
p.frustum((9.5, -6.0, 12.5), (0.01, 0.5), (10.9, -6.0, 12.5), (0.01, 0.28), "party", axis="X")
flag_b = p.finish("flagge.ende", (9.5, -6.0, 12.5), col, flag_a)
banners = []
for i, x in enumerate((5.35, 9.65)):
    p = Part()
    p.box((x - 0.3, -14.62, 1.35), (x + 0.3, -14.58, 2.65), "party")
    p.box((x - 0.36, -14.65, 2.62), (x + 0.36, -14.55, 2.7), "holz_dunkel")
    banners.append(p.finish("banner.%d" % i, (x, -14.6, 2.66), col, root))

# Moewe (Spannweite 2,5 m, uebertrieben gross), Kopf nach +x; kreist um die Fahnenstange (8, -6) mit Radius 4,5 m
# ueber der Flagge. In Ruhelage (Bild 0) fliegt sie vorn ueber dem Hof nach +x.
GULL_C, GULL_R, GULL_Z = (8.0, -6.0), 4.5, 12.9
p = Part()
p.frustum((-0.45, 0, 0), (0.06, 0.06), (0.25, 0, 0.02), (0.13, 0.13), "moewe", axis="X")
p.frustum((0.25, 0, 0.03), (0.12, 0.12), (0.5, 0, 0.08), (0.08, 0.08), "moewe", axis="X")
p.frustum((0.5, 0, 0.07), (0.03, 0.03), (0.68, 0, 0.05), (0.012, 0.015), "schnabel", axis="X")
p.frustum((-0.45, 0, 0), (0.06, 0.04), (-0.68, 0, 0.01), (0.15, 0.015), "moewe", axis="X")
for sd in (-1, 1):
    p.frustum((0.02, sd * 0.1, 0.05), (0.025, 0.22), (-0.05, sd * 0.75, 0.24), (0.02, 0.2), "moewe", axis="Y")
    p.frustum((-0.05, sd * 0.75, 0.24), (0.02, 0.2), (-0.22, sd * 1.25, 0.12), (0.012, 0.09), "moewe_dunkel", axis="Y")
gull = p.finish("moewe", (0, 0, 0), col, root)
gull.location = (GULL_C[0], GULL_C[1] - GULL_R, GULL_Z)


def gull_angle(ph):
    """Winkel auf dem Kreis (gegen den Uhrzeigersinn), mit leicht wechselndem Tempo; schliesst nach einem Umlauf."""
    return -math.pi / 2 + 2 * math.pi * (ph + 0.04 * math.sin(4 * math.pi * ph))


def gull_pos(ph, i):
    a = gull_angle(ph)
    if i == 2:
        return GULL_Z + 0.35 * math.sin(2 * (a + math.pi / 2))
    return (GULL_C[0] + GULL_R * math.cos(a), GULL_C[1] + GULL_R * math.sin(a))[i]


# Umlauf "wehen" (48 Bilder, im Spiel 8 s): Flagge schlaegt sechsmal, Banner schwingen, Kran schwenkt einmal hin
# und her, die Last pendelt nach.
tau = 2 * math.pi
tracks = [
    (flag_a, "rotation_euler", 2, lambda ph: math.radians(10) * math.sin(tau * 6 * ph)),
    (flag_b, "rotation_euler", 2, lambda ph: math.radians(24) * math.sin(tau * 6 * ph - 1.3)),
    (crane, "rotation_euler", 2, lambda ph: math.radians(20) * math.sin(tau * ph)),  # mehr: die Last schwenkt aus dem Footprint
    (load, "rotation_euler", 0, lambda ph: math.radians(5) * math.sin(tau * 2 * ph + 0.5)),
    (load, "rotation_euler", 1, lambda ph: math.radians(4) * math.sin(tau * ph - 0.9)),
]
for i, b in enumerate(banners):
    tracks.append((b, "rotation_euler", 0, (lambda off: lambda ph: math.radians(9) * math.sin(tau * 3 * ph + off))(i * 1.7)))
for i in range(3):
    tracks.append((gull, "location", i, (lambda i: lambda ph: gull_pos(ph, i) - gull_pos(0, i))(i)))
tracks += [
    (gull, "rotation_euler", 2, lambda ph: gull_angle(ph) + math.pi / 2),               # Kurs = Tangente
    (gull, "rotation_euler", 0, lambda ph: -0.4 - 0.15 * math.sin(tau * 3 * ph)),      # in die Kurve gelegt
]
animate("wehen", 48, tracks)
bpy.context.scene.frame_set(0)
