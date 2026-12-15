# Tabakplantage (2x2 Tiles = 10 x 10 m) fuer art/models/farm_tobacco.blend. Ausfuehren in Blender, z.B. ueber das
# Blender-MCP:  exec(open("tools/blender/build_farm_tobacco.py").read(), {"__name__": "build"})
#
# Weiterentwicklung des parts-Modells: Trockenschuppen mit Lattenwand (senkrechte Bretter mit Luftspalt) und
# Satteldach (First entlang x), Tor vorn (-y), an der rechten Wand (+x) drei aufgeklappte Lueftungsbretter, rechts
# davon drei Pflanzreihen, vorn ueber die ganze Breite ein Trockengestell mit haengenden Blattbuendeln. Neu:
# Lueftungsluken im Giebel, zwei verschnuerte Tabakballen links vom Schuppen.
# Die Tabakpflanze baut `plant()` — dieselbe Form wie im Tabakfeld (build_field.py, KIND=tobacco).
#
# Gebaeude-Konvention: Footprint x in [0, 10], y in [-10, 0]; die Vorderseite (Tor) zeigt nach -y.
# Umlauf "wehen" (48 Bilder): die Blattbuendel am Gestell schaukeln im Wind um die Stange.
# Umlauf "spiel" (48 Bilder, verspielt): eine rote Katze sitzt auf dem linken Pfosten des Gestells, schlaegt mit dem
# Schwanz, schaut zur Kamera, dann zu den Blaettern, zuckt mit dem Schwanz und tatzt zweimal nach dem ersten Buendel.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "farm_tobacco"
col = kit["fresh_collection"]("modell")
COLORS = {
    "sand": "#7a5a34", "erde": "#6a4a2a", "sockel": "#8a7a62", "bretter": "#8a6a3a", "innen": "#3e2c20",
    "giebel": "#6b4f2c", "dach": "#5a4030", "first": "#3e2c20", "tor": "#3e2c20", "holz_dunkel": "#4a3a2a",
    "latte": "#6b4f2c", "blatt": "#5f8a3a", "tabak": "#a86b3a", "tabak_gelb": "#b8944a", "sack": "#c8b088",
    "schnur": "#5a4630", "katze": "#d8893a", "katze_hell": "#f0d8b0", "auge": "#8ab83a",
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


def rbox(part, cx, cy, w, d, ang, z0, z1, mat):
    """Senkrechter Quader um (cx, cy), w entlang der um `ang` gedrehten x-Achse, d quer dazu."""
    c, s = math.cos(ang), math.sin(ang)
    pts = [(cx + c * u - s * v, cy + s * u + c * v) for u, v in ((-w / 2, -d / 2), (w / 2, -d / 2), (w / 2, d / 2), (-w / 2, d / 2))]
    part.loft([[(x, y, z) for x, y in pts] for z in (z0, z1)], [mat] * 4, cap0=mat, cap1=mat)


def plant(part, x, y, z0, h, ang, mat="blatt"):
    """Tabakpflanze: schmaler Stiel, ein Kranz grosser Blaetter unten, ein kleinerer versetzt darueber, Spitze."""
    s = h / 1.4
    rings = []
    for r, z, a in ((0.06, 0.0, 45), (0.58, 0.4, 0), (0.48, 0.92, 45), (0.14, 1.4, 0)):
        aa = math.radians(a) + ang
        rings.append([(x + r * s * math.cos(aa + k * math.pi / 2), y + r * s * math.sin(aa + k * math.pi / 2), z0 + z * s)
                      for k in range(4)])
    part.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


# Bodenplatte, Erde vor dem Tor und unter den Pflanzreihen
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "sand")
B((3.3, -7.4, 0.1), (5.6, -6.8, 0.13), "erde")

# Schuppen: Kern (dunkel) mit senkrechten Brettern davor; Wandflucht x 1.4..7.5, y -6.8..-1.7
XL, XR, YF, YB = 1.4, 7.5, -6.8, -1.7
YM = (YF + YB) / 2
OV, ZE, ZR, TH = 0.4, 3.1, 5.5, 0.16
SLOPE = (ZR - ZE) / (YM - (YF - OV))
ZW = ZE + SLOPE * OV
B((XL - 0.05, YF - 0.05, 0.1), (XR + 0.05, YB + 0.05, 0.35), "sockel")
B((XL + 0.06, YF + 0.06, 0.1), (XR - 0.06, YB - 0.06, ZW), "innen")
body.gable(XL, YF, XR, YB, ZW - 0.03, ZR - 0.04, "giebel", along="X", end="giebel")
roof(XL - 0.4, XR + 0.4, YF - OV, YB + OV, ZE, ZR, TH, "dach")
B((XL - 0.45, YM - 0.14, ZR + TH - 0.06), (XR + 0.45, YM + 0.14, ZR + TH + 0.08), "first")
B((XL, YF, ZW - 0.22), (XR, YB, ZW), "latte")            # Rahm unter dem Dach
for x in (XL, XR):                                        # Eckpfosten
    for y in (YF, YB):
        B((x - 0.09, y - 0.09, 0.35), (x + 0.09, y + 0.09, ZW), "holz_dunkel")

BW, GAP = 0.3, 0.09   # Brettbreite, Luftspalt
VENTS = (-2.65, -4.15, -5.65)   # Mitte der aufgeklappten Bretter rechts (y)


def boards_x(x0, x1, y, skip=()):
    n = int((x1 - x0 + GAP) // (BW + GAP))
    pad = (x1 - x0 - n * BW - (n - 1) * GAP) / 2
    for k in range(n):
        a = x0 + pad + k * (BW + GAP)
        if any(s0 < a + BW and a < s1 for s0, s1 in skip):
            continue
        B((a, y - 0.04, 0.35), (a + BW, y + 0.04, ZW - 0.22), "bretter")


def boards_y(y0, y1, x, vents=()):
    n = int((y1 - y0 + GAP) // (BW + GAP))
    pad = (y1 - y0 - n * BW - (n - 1) * GAP) / 2
    for k in range(n):
        a = y0 + pad + k * (BW + GAP)
        if any(abs(a + BW / 2 - v) < 0.3 for v in vents):
            continue
        B((x - 0.04, a, 0.35), (x + 0.04, a + BW, ZW - 0.22), "bretter")


boards_x(XL + 0.1, XR - 0.1, YF, skip=((3.4, 5.5),))
for k in range(5):  # Bretter ueber dem Tor
    a = 3.45 + k * 0.4
    B((a, YF - 0.04, 2.54), (a + BW, YF + 0.04, ZW - 0.22), "bretter")
boards_x(XL + 0.1, XR - 0.1, YB)
boards_y(YF + 0.1, YB - 0.1, XL)
boards_y(YF + 0.1, YB - 0.1, XR, vents=VENTS)
for v in VENTS:   # aufgeklappte Lueftungsbretter: Spalt dunkel, Brett um 60 Grad nach aussen gedreht
    B((XR - 0.02, v - 0.3, 0.6), (XR + 0.03, v + 0.3, ZW - 0.45), "innen")
    rbox(body, XR + 0.19, v - 0.04, 0.6, 0.06, math.radians(60), 0.6, ZW - 0.45, "latte")

# Tor: zwei Fluegel mit Querriegeln und Strebe
TX0, TX1, TZ = 3.5, 5.4, 2.4
B((TX0 - 0.1, YF - 0.1, 0.1), (TX1 + 0.1, YF + 0.02, 0.18), "holz_dunkel")
B((TX0 - 0.12, YF - 0.1, TZ), (TX1 + 0.12, YF + 0.02, TZ + 0.14), "holz_dunkel")
TM = (TX0 + TX1) / 2
for a, b in ((TX0, TM - 0.02), (TM + 0.02, TX1)):
    B((a, YF - 0.06, 0.18), (b, YF + 0.02, TZ), "tor")
    for z in (0.5, TZ - 0.4):
        B((a + 0.05, YF - 0.1, z - 0.07), (b - 0.05, YF - 0.06, z + 0.07), "latte")
    body.beam((a + 0.08, YF - 0.08, 0.57), (b - 0.08, YF - 0.08, TZ - 0.47), 0.045, "latte")

# Lueftungsluken in beiden Giebeldreiecken (Lamellen)
for x, out in ((XL, -1), (XR, 1)):
    xa, xb = sorted((x - out * 0.02, x + out * 0.03))
    B((xa, -4.85, 3.7), (xb, -3.65, 4.6), "innen")
    for z in (3.8, 4.05, 4.3):
        xa, xb = sorted((x, x + out * 0.1))
        body.loft([[(xa, y, z), (xb, y, z - 0.08), (xb, y, z + 0.06), (xa, y, z + 0.14)] for y in (-4.85, -3.65)],
                  ["latte"] * 4, cap0="latte", cap1="latte")

# Drei Pflanzreihen rechts (Reihen entlang x, wie im parts-Modell)
for i, yc in enumerate((-2.4, -3.9, -5.4)):
    B((8.05, yc - 0.42, 0.1), (9.4, yc + 0.42, 0.2), "erde")
    for j, xc in enumerate((8.4, 9.05)):
        plant(body, xc, yc + (0.08 if j else -0.08), 0.2, 1.25 + 0.12 * ((i + j) % 2), math.radians(15 * i + 30 * j))

# Zwei verschnuerte Tabakballen links vom Schuppen
for y in (-5.6, -4.6):
    B((0.45, y - 0.4, 0.1), (1.15, y + 0.4, 0.75), "sack")
    for t in (-0.2, 0.2):
        B((0.43, y + t - 0.03, 0.1), (1.17, y + t + 0.03, 0.77), "schnur")

# Trockengestell vorn: drei Pfosten mit Streben, Stange obenauf
RY, RZ = -7.9, 1.7
for x in (2.1, 4.75, 7.4):
    B((x - 0.08, RY - 0.08, 0.1), (x + 0.08, RY + 0.08, RZ), "holz_dunkel")
    for s in (-1, 1):
        body.beam((x, RY + s * 0.55, 0.1), (x, RY + s * 0.06, 0.9), 0.04, "holz_dunkel")
B((1.95, RY - 0.05, RZ - 0.08), (7.55, RY + 0.05, RZ + 0.02), "latte")

root = empty("farm_tobacco", (0, 0, 0), col)
body.finish("hof", (0, 0, 0), col, root)

# Blattbuendel: oben am Stiel gebunden, in der Mitte breit, unten spitz; schaukeln gemeinsam um die Stange
p = Part()
xs = [2.45 + k * 0.5 for k in range(11)]
for k, x in enumerate(xs):
    if abs(x - 4.75) < 0.2:
        continue
    m = "tabak" if k % 3 else "tabak_gelb"
    top, mid, bot = RZ - 0.08, RZ - 0.42 - 0.05 * (k % 2), RZ - 0.95 + 0.06 * (k % 3)
    p.box((x - 0.03, RY - 0.03, top - 0.06), (x + 0.03, RY + 0.03, top + 0.03), "schnur")
    p.frustum((x, RY, top - 0.06), (0.05, 0.04), (x, RY, mid), (0.19, 0.11), m)
    p.frustum((x, RY, mid), (0.19, 0.11), (x, RY, bot), (0.04, 0.03), m)
leaves = p.finish("blaetter", (4.75, RY, RZ - 0.05), col, root)

tau = 2 * math.pi
animate("wehen", 48, [
    (leaves, "rotation_euler", 0, lambda ph: math.radians(7) * math.sin(tau * 2 * ph) + math.radians(3) * math.sin(tau * 5 * ph)),
])


# Katze auf dem linken Pfosten (Blick nach +x, zu den Blaettern): Rumpf fest, Kopf, Schwanz und Pfote beweglich
K = 1.5
CX, CY, CZ = 2.1, RY, RZ + 0.02
p = Part()
p.frustum((CX - 0.03 * K, CY, CZ), (0.14 * K, 0.1 * K), (CX + 0.03 * K, CY, CZ + 0.27 * K), (0.07 * K, 0.07 * K), "katze")
p.frustum((CX + 0.06 * K, CY, CZ), (0.04 * K, 0.06 * K), (CX + 0.08 * K, CY, CZ + 0.22 * K), (0.025 * K, 0.045 * K), "katze_hell")
p.box((CX + 0.03 * K, CY + 0.02 * K, CZ), (CX + 0.11 * K, CY + 0.07 * K, CZ + 0.18 * K), "katze")   # zweites Vorderbein
cat = p.finish("katze", (CX, CY, CZ), col, root)

p = Part()
HX, HZ = CX + 0.07 * K, CZ + 0.36 * K
p.box((HX - 0.075 * K, CY - 0.085 * K, HZ - 0.07 * K), (HX + 0.075 * K, CY + 0.085 * K, HZ + 0.07 * K), "katze")
p.box((HX + 0.06 * K, CY - 0.045 * K, HZ - 0.07 * K), (HX + 0.11 * K, CY + 0.045 * K, HZ - 0.01 * K), "katze_hell")
for sy in (-1, 1):
    p.frustum((HX - 0.01 * K, CY + sy * 0.05 * K, HZ + 0.06 * K), (0.03 * K, 0.028 * K),
              (HX - 0.01 * K, CY + sy * 0.06 * K, HZ + 0.15 * K), (0.004 * K, 0.004 * K), "katze")
    p.box((HX + 0.07 * K, CY + sy * 0.04 * K - 0.014 * K, HZ + 0.005 * K), (HX + 0.08 * K, CY + sy * 0.04 * K + 0.014 * K,
                                                                          HZ + 0.03 * K), "auge")
head = p.finish("katze.kopf", (CX + 0.04 * K, CY, CZ + 0.27 * K), col, cat)

p = Part()
TX, TZ = CX - 0.13 * K, CZ + 0.04 * K
p.beam((TX, CY, TZ), (TX - 0.05 * K, CY, TZ - 0.28 * K), 0.025 * K, "katze")
p.beam((TX - 0.05 * K, CY, TZ - 0.27 * K), (TX + 0.02 * K, CY, TZ - 0.42 * K), 0.022 * K, "katze_hell")
tail = p.finish("katze.schwanz", (TX, CY, TZ), col, cat)

p = Part()
SX, SZ = CX + 0.07 * K, CZ + 0.17 * K
p.box((SX - 0.03 * K, CY - 0.075 * K, SZ - 0.17 * K), (SX + 0.03 * K, CY - 0.025 * K, SZ + 0.01 * K), "katze")
p.box((SX - 0.03 * K, CY - 0.08 * K, SZ - 0.19 * K), (SX + 0.05 * K, CY - 0.02 * K, SZ - 0.15 * K), "katze_hell")
paw = p.finish("katze.pfote", (SX, CY, SZ), col, cat)


def bump(t, a, b):
    """0 ausserhalb [a, b], dazwischen ein Sinusbogen 0 -> 1 -> 0."""
    return math.sin(math.pi * (t - a) / (b - a)) if a < t < b else 0.0


def hold(t, a, b, c, d):
    """Weich hoch von a bis b, halten, weich zurueck von c bis d."""
    if t <= a or t >= d:
        return 0.0
    if t < b:
        return 0.5 - 0.5 * math.cos(math.pi * (t - a) / (b - a))
    if t <= c:
        return 1.0
    return 0.5 + 0.5 * math.cos(math.pi * (t - c) / (d - c))


animate("spiel", 48, [
    (tail, "rotation_euler", 0, lambda t: 0.45 * math.sin(tau * 2 * t) + 0.35 * math.sin(tau * 8 * t) * hold(t, 0.44, 0.47, 0.52, 0.55)),
    (head, "rotation_euler", 2, lambda t: -0.8 * hold(t, 0.04, 0.1, 0.26, 0.32)),
    (head, "rotation_euler", 1, lambda t: 0.35 * hold(t, 0.36, 0.42, 0.8, 0.88) - 0.15 * bump(t, 0.12, 0.24)),
    (paw, "rotation_euler", 1, lambda t: -1.25 * (bump(t, 0.56, 0.64) + bump(t, 0.67, 0.75))),
])
bpy.context.scene.frame_set(0)
