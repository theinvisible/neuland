# Fischer (2x2 Tiles = 10 x 10 m) fuer art/models/fisher.blend. Ausfuehren in Blender mit geoeffneter fisher.blend,
# z.B. ueber das Blender-MCP:  exec(open("tools/blender/build_fisher.py").read(), {"__name__": "build"})
#
# Weiterentwicklung des parts-Modells aus models.json, Ausrichtung unveraendert (das Spiel dreht das Gebaeude zum
# Wasser): hohe Bretterhuette links mit blauem Satteldach (First entlang x), Tuer vorn; zur +x-Seite hinten das
# Trockengestell mit dem Netz, vorn rechts quer in der Ecke das Ruderboot mit kurzem Mast. Dazu Reusen hinten links,
# Fischfaesser und Schlachttisch rechts, vor der Tuer ein Bohlensteg an der Vorderkante. Umlauf "wehen"
# (drive time): das Netz schwingt am Querholz, der Wimpel am Bootsmast flattert. Umlauf "spiel" (drive time): ein
# Fisch springt aus dem offenen Fass, zappelt im Sand und springt zurueck.
#
# Gebaeude-Konvention: der Footprint liegt bei x in [0, W], y in [-H, 0]; die Vorderseite (Tuer) zeigt nach -y.
import math
import os

import bmesh
import bpy
from mathutils import Matrix

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "fisher"
col = kit["fresh_collection"]("modell")
COLORS = {
    "sand": "#d9c58c", "bretter": "#d4dde0", "leiste": "#aebcc2", "dach": "#3f6f8f", "first": "#2e4e64",
    "holz": "#a07f52", "holz_dunkel": "#5c4230", "tuer": "#4a3a2a", "glas": "#6f8fb0", "laden": "#3f6f8f",
    "ziegel": "#9a5a40", "boot": "#7a4e2a", "boot_innen": "#5a3a22", "segel": "#e8dfc8", "netz": "#8fa8b8",
    "kork": "#c8a060", "blei": "#4a4a4a", "weide": "#a08a58", "fass": "#8a6238", "eisen": "#3a3632",
    "fisch": "#b8c8d0", "fisch_ruecken": "#3f6a8a", "tau": "#b8a078", "party": "#3060c0",
}
for name, hexc in COLORS.items():
    material(name, hexc)

body = Part()
B = body.box


def rotated(part, angle, centre):
    """Alle bisherigen Ecken eines Teils um die senkrechte Achse durch `centre` drehen."""
    bmesh.ops.rotate(part.bm, verts=part.bm.verts[:], cent=centre, matrix=Matrix.Rotation(angle, 3, "Z"))


# Bodenplatte (Sand) und Bohlensteg an der Vorderkante vor der Tuer
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "sand")
for x in (1.3, 3.1, 4.9):
    B((x - 0.12, -9.7, 0.1), (x + 0.12, -9.46, 0.95), "holz_dunkel")           # Pfaehle, ragen als Poller auf
B((1.0, -9.68, 0.3), (5.6, -9.12, 0.42), "holz")
for x in (1.15, 1.75, 2.35, 2.95, 3.55, 4.15, 4.75, 5.35):
    B((x - 0.02, -9.7, 0.41), (x + 0.02, -9.1, 0.43), "holz_dunkel")           # Fugen zwischen den Bohlen
body.prism((5.25, -9.45, 0.52), "Z", 0.22, 0.09, 8, "tau")                      # Taurolle

# Huette: Bretterwaende mit Deckleisten, Eckpfosten, Schwelle
XL, XR, YF, YB, ZT = 0.95, 5.95, -9.05, -4.05, 4.0
B((XL - 0.08, YF - 0.08, 0.0), (XR + 0.08, YB + 0.08, 0.3), "holz_dunkel")
B((XL, YF, 0.3), (XR, YB, ZT), "bretter")
for x, y in ((XL, YF), (XR, YF), (XL, YB), (XR, YB)):
    B((x - 0.12, y - 0.12, 0.0), (x + 0.12, y + 0.12, ZT), "holz_dunkel")
B((XL - 0.1, YF - 0.1, ZT - 0.2), (XR + 0.1, YB + 0.1, ZT), "holz_dunkel")    # Rahm unter der Traufe


def battens(wall, p0, p1, skip=()):
    n = 7
    for i in range(1, n):
        p = p0 + (p1 - p0) * i / n
        if any(a - 0.05 < p < b + 0.05 for a, b in skip):
            continue
        if wall == "front":
            B((p - 0.04, YF - 0.05, 0.3), (p + 0.04, YF, ZT - 0.2), "leiste")
        elif wall == "back":
            B((p - 0.04, YB, 0.3), (p + 0.04, YB + 0.05, ZT - 0.2), "leiste")
        elif wall == "left":
            B((XL - 0.05, p - 0.04, 0.3), (XL, p + 0.04, ZT - 0.2), "leiste")
        else:
            B((XR, p - 0.04, 0.3), (XR + 0.05, p + 0.04, ZT - 0.2), "leiste")


def window(wall, pc, z0=1.6, z1=2.7, w=0.95):
    """Fenster mit Kreuzsprosse, Rahmen und blauen Klappladen; pc = Mitte entlang der Wand."""
    p0, p1 = pc - w / 2, pc + w / 2

    def wb(a0, a1, o0, o1, za, zb, mat):
        if wall == "front":
            B((a0, YF - o1, za), (a1, YF - o0, zb), mat)
        elif wall == "back":
            B((a0, YB + o0, za), (a1, YB + o1, zb), mat)
        elif wall == "left":
            B((XL - o1, a0, za), (XL - o0, a1, zb), mat)
        else:
            B((XR + o0, a0, za), (XR + o1, a1, zb), mat)
    wb(p0, p1, -0.02, 0.03, z0, z1, "glas")
    wb(pc - 0.03, pc + 0.03, -0.02, 0.07, z0, z1, "holz_dunkel")
    wb(p0, p1, -0.02, 0.07, (z0 + z1) / 2 - 0.03, (z0 + z1) / 2 + 0.03, "holz_dunkel")
    wb(p0 - 0.08, p1 + 0.08, 0, 0.12, z0 - 0.1, z0, "holz_dunkel")
    wb(p0 - 0.08, p1 + 0.08, 0, 0.09, z1, z1 + 0.1, "holz_dunkel")
    wb(p0 - w / 2 - 0.02, p0 - 0.02, 0, 0.06, z0, z1, "laden")
    wb(p1 + 0.02, p1 + w / 2 + 0.02, 0, 0.06, z0, z1, "laden")
    return (p0 - w / 2 - 0.05, p1 + w / 2 + 0.05)


DOOR = (2.5, 3.75)
battens("front", XL, XR, skip=[DOOR])
battens("back", XL, XR, skip=[window("back", 2.25)])
battens("left", YF, YB, skip=[window("left", -6.5)])
battens("right", YF, YB, skip=[window("right", -6.0)])

# Tuer vorn mit Rahmen, Querleisten und Fischschild darueber
B((DOOR[0], YF - 0.06, 0.3), (DOOR[1], YF + 0.02, 2.35), "tuer")
for x0, x1 in ((DOOR[0] - 0.14, DOOR[0]), (DOOR[1], DOOR[1] + 0.14)):
    B((x0, YF - 0.15, 0.0), (x1, YF + 0.02, 2.45), "holz_dunkel")
B((DOOR[0] - 0.14, YF - 0.15, 2.35), (DOOR[1] + 0.14, YF + 0.02, 2.5), "holz_dunkel")
for z in (0.8, 1.85):
    B((DOOR[0] + 0.05, YF - 0.1, z), (DOOR[1] - 0.05, YF - 0.05, z + 0.12), "holz_dunkel")
B((DOOR[0] - 0.1, YF - 0.42, 0.0), (DOOR[1] + 0.1, YF - 0.05, 0.3), "holz_dunkel")     # Stufe
body.loft([[(x, YF - 0.06, z) for x, z in ((2.55, 2.95), (3.45, 2.75), (3.45, 3.25), (2.55, 3.05))],
           [(x, YF - 0.12, z) for x, z in ((2.55, 2.95), (3.45, 2.75), (3.45, 3.25), (2.55, 3.05))]],
          ["holz"] * 4, cap0="holz", cap1="holz")
body.loft([[(x, YF - 0.12, z) for x, z in ((2.7, 3.0), (3.3, 2.96), (3.45, 3.0), (3.3, 3.07))],
           [(x, YF - 0.16, z) for x, z in ((2.7, 3.0), (3.3, 2.96), (3.45, 3.0), (3.3, 3.07))]],
          ["fisch"] * 4, cap0="fisch", cap1="fisch")
body.frustum((2.68, YF - 0.14, 3.02), (0.02, 0.02), (2.55, YF - 0.14, 3.02), (0.02, 0.12), "fisch", axis="X")

# Dach: zwei Platten mit Ueberstand, Giebeldreiecke aus Brettern, Firstbrett, Ladeluke mit Kranbalken zur +x-Seite,
# Ziegelschornstein im hinteren Dach
ZE, ZR, YE0, YE1 = 3.85, 6.0, -9.45, -3.65
ym = (YE0 + YE1) / 2
slope = (ZR - ZE) / (ym - YE0)
zw = ZE + slope * (YF - YE0)  # Unterkante der Dachplatte ueber der Wandflucht


def roof(x0, x1, t, mat):
    def ring(x):
        return [(x, YE0, ZE), (x, ym, ZR), (x, YE1, ZE), (x, YE1, ZE + t), (x, ym, ZR + t), (x, YE0, ZE + t)]
    body.loft([ring(x0), ring(x1)], [mat] * 6, cap0=mat, cap1=mat)


body.gable(XL, YF, XR, YB, ZT, ZT + slope * (YB - YF) / 2 - 0.05, "bretter", along="X")
roof(0.55, 6.35, 0.18, "dach")
B((0.53, ym - 0.12, ZR + 0.1), (6.37, ym + 0.12, ZR + 0.3), "first")
B((XR, ym - 0.45, 4.3), (XR + 0.06, ym + 0.45, 5.2), "tuer")                       # Ladeluke im Giebel
B((XR, ym - 0.55, 5.2), (XR + 0.1, ym + 0.55, 5.3), "holz_dunkel")
B((XR - 0.2, ym - 0.08, 5.5), (XR + 0.3, ym + 0.08, 5.66), "holz_dunkel")          # Kranbalken
body.beam((XR + 0.25, ym, 5.5), (XR + 0.25, ym, 4.6), 0.012, "tau")
B((XR + 0.17, ym - 0.08, 4.45), (XR + 0.33, ym + 0.08, 4.6), "eisen")
B((1.75, -5.2, 4.2), (2.25, -4.7, 6.3), "ziegel")
B((1.68, -5.27, 6.3), (2.32, -4.63, 6.42), "ziegel")

# Reusen hinten links (Weidenkegel mit dunklen Reifen), gestapelt und eine aufrecht
for x, y, z, axis in ((1.9, -1.9, 0.46, "X"), (1.9, -2.65, 0.46, "X"), (1.95, -2.27, 1.1, "X"), (2.95, -1.3, 0.46, "Y")):
    body.prism((x, y, z), axis, 0.36, 0.55, 8, "weide", r1=0.12)
    for d, rr in ((-0.45, 0.35), (0.05, 0.26)):
        c = (x + d, y, z) if axis == "X" else (x, y + d, z)
        body.prism(c, axis, rr + 0.02, 0.03, 8, "holz_dunkel")
body.prism((3.85, -1.3, 0.85), "Z", 0.32, 0.75, 8, "weide", r1=0.12)
body.prism((3.85, -1.3, 0.25), "Z", 0.34, 0.03, 8, "holz_dunkel")

# Fischfaesser und Schlachttisch rechts zwischen Huette und Boot
for x, y, lid in ((6.6, -4.8, True), (7.25, -4.95, True), (9.15, -4.9, False)):
    body.prism((x, y, 0.55), "Z", 0.3, 0.45, 8, "fass", r1=0.3)
    body.prism((x, y, 0.55), "Z", 0.33, 0.06, 8, "eisen")
    body.prism((x, y, 0.85), "Z", 0.31, 0.04, 8, "eisen")
    if lid:
        body.prism((x, y, 1.02), "Z", 0.27, 0.02, 8, "holz")
    else:
        for k in range(3):
            body.loft([[(x - 0.2 + dx, y - 0.12 + k * 0.12 + dy, 0.98) for dx, dy in ((0, 0), (0.38, -0.03), (0.38, 0.05), (0, 0.04))],
                       [(x - 0.2 + dx, y - 0.12 + k * 0.12 + dy, 1.04) for dx, dy in ((0, 0), (0.38, -0.03), (0.38, 0.05), (0, 0.04))]],
                      ["fisch"] * 4, cap0="fisch", cap1="fisch")
B((6.35, -6.15, 0.95), (7.95, -5.45, 1.05), "holz")                              # Schlachttisch
for x in (6.45, 7.85):
    for y in (-6.05, -5.55):
        B((x - 0.05, y - 0.05, 0.1), (x + 0.05, y + 0.05, 0.95), "holz_dunkel")
for k, x in enumerate((6.7, 7.15, 7.55)):
    body.frustum((x, -5.8, 1.05), (0.17, 0.05), (x, -5.8, 1.1), (0.15, 0.03), "fisch")
B((7.95, -6.1, 0.1), (8.55, -5.5, 0.45), "holz")                                 # Kiste neben dem Tisch

# Ruderboot quer in der vorderen rechten Ecke auf zwei Pallhoelzern
bt = Part()
L = 2.15
STATIONS = [(-L, 0.42, 0.78, 0.2), (-L * 0.55, 0.66, 0.72, 0.12), (0.0, 0.72, 0.7, 0.1),
            (L * 0.55, 0.6, 0.74, 0.14), (L, 0.04, 0.95, 0.45)]  # (x, halbe Breite oben, Bordhoehe, Kielhoehe)
rings = []
for x, w, h, k in STATIONS:
    rings.append([(x, -0.12 * w, k), (x, -0.88 * w, k + 0.3 * (h - k)), (x, -w, h), (x, w, h),
                  (x, 0.88 * w, k + 0.3 * (h - k)), (x, 0.12 * w, k)])
bt.loft(rings, ["boot", "boot", "boot_innen", "boot", "boot", "boot"], cap0="boot", cap1="boot")
for x in (-1.0, 0.45):
    bt.box((x - 0.12, -0.62, 0.55), (x + 0.12, 0.62, 0.62), "holz")
bt.box((-L - 0.02, -0.4, 0.72), (-L + 0.05, 0.4, 0.8), "holz_dunkel")             # Spiegel-Leiste
for y in (-0.3, 0.3):  # Riemen quer ueber den Duchten
    bt.beam((-1.6, y, 0.66), (0.9, y * 0.5, 0.68), 0.03, "holz")
    bt.box((0.9, y * 0.5 - 0.07, 0.66), (1.4, y * 0.5 + 0.07, 0.69), "holz")
bt.prism((0.45, 0.0, 1.4), "Z", 0.05, 0.85, 6, "holz_dunkel", r1=0.035)             # Mast
bt.beam((0.45, 0.0, 1.0), (-1.4, 0.0, 1.0), 0.03, "holz_dunkel")                    # Baum mit gerolltem Segel
bt.prism((-0.45, 0.0, 1.08), "X", 0.08, 0.8, 6, "segel")
for x in (-1.4, 1.4):  # Pallhoelzer
    bt.box((x - 0.1, -0.7, -0.02), (x + 0.1, 0.7, 0.14), "holz_dunkel")
BX, BY, BANG = 7.9, -7.9, math.radians(45)
rotated(bt, BANG, (0, 0, 0))
bmesh.ops.translate(bt.bm, verts=bt.bm.verts[:], vec=(BX, BY, 0.1))

# Trockengestell zur +x-Seite: zwei Pfosten mit Querholz, das Netz haengt daran
P0, P1 = (7.25, -4.75), (9.4, -2.35)
ZN = 3.6
for x, y in (P0, P1):
    B((x - 0.09, y - 0.09, 0.1), (x + 0.09, y + 0.09, ZN + 0.25), "holz_dunkel")
    B((x - 0.14, y - 0.14, 0.1), (x + 0.14, y + 0.14, 0.3), "holz_dunkel")
body.beam((P0[0], P0[1], ZN + 0.1), (P1[0], P1[1], ZN + 0.1), 0.06, "holz")  # Querholz (wird entlang y gezogen)

root = empty("fisher", (0, 0, 0), col)
body.finish("haus", (0, 0, 0), col, root)
bt.finish("boot", (0, 0, 0), col, root)

# Netz am Querholz, in eigenem Rahmen gebaut (entlang x) und dann gedreht: Bahnen mit leichtem Durchhang,
# Korkschwimmer oben, Bleileine unten
span = math.hypot(P1[0] - P0[0], P1[1] - P0[1])
ang = math.atan2(P1[1] - P0[1], P1[0] - P0[0])
p = Part()
n = 6
for i in range(n):
    x0, x1 = 0.1 + (span - 0.2) * i / n, 0.1 + (span - 0.2) * (i + 1) / n
    sag0 = 0.25 * math.sin(math.pi * i / n)
    sag1 = 0.25 * math.sin(math.pi * (i + 1) / n)
    p.loft([[(x0, -0.015, 0.0), (x0, 0.015, 0.0), (x0, 0.015 + sag0 * 0.3, -2.4 - sag0), (x0, -0.015 + sag0 * 0.3, -2.4 - sag0)],
            [(x1, -0.015, 0.0), (x1, 0.015, 0.0), (x1, 0.015 + sag1 * 0.3, -2.4 - sag1), (x1, -0.015 + sag1 * 0.3, -2.4 - sag1)]],
           ["netz"] * 4, cap0="netz", cap1="netz")
    xm = (x0 + x1) / 2
    p.box((xm - 0.1, -0.05, -0.12), (xm + 0.1, 0.05, 0.0), "kork")
    sm = 0.25 * math.sin(math.pi * (i + 0.5) / n)
    p.box((xm - 0.06, -0.04 + sm * 0.3, -2.46 - sm), (xm + 0.06, 0.04 + sm * 0.3, -2.36 - sm), "blei")
for k in (1, 2, 3):  # Maschenlinien quer
    z = -0.6 * k
    p.box((0.1, -0.025, z - 0.02), (span - 0.1, 0.025, z + 0.02), "tau")
net = p.finish("netz", (0, 0, 0), col, root)
net.location = (P0[0], P0[1], ZN)
net.rotation_euler = (0.0, 0.0, ang)
net["pivot"] = [P0[0], P0[1], ZN]

# Wimpel in Parteifarbe am Bootsmast (Mastspitze nach der Drehung des Boots)
mx = BX + 0.45 * math.cos(BANG)
my = BY + 0.45 * math.sin(BANG)
p = Part()
p.frustum((mx + 0.03, my, 2.2), (0.01, 0.13), (mx + 0.75, my, 2.17), (0.01, 0.02), "party", axis="X")
pen = p.finish("wimpel", (mx, my, 2.2), col, root)

# Fisch, der aus dem offenen Fass springt (ueberzeichnet gross): Rumpf aus Rauten-Querschnitten, Schwanzflosse.
# Gebaut mit Blick nach +x um den Ursprung; in Ruhe steht er kopfueber im Fass und ist nicht zu sehen.
FS = 1.6  # Ueberzeichnung
p = Part()
p.loft([[(FS * x, -FS * w, 0.0), (FS * x, 0.0, -FS * h), (FS * x, FS * w, 0.0), (FS * x, 0.0, FS * h)]
        for x, w, h in ((-0.17, 0.015, 0.025), (-0.06, 0.05, 0.08), (0.08, 0.055, 0.09), (0.2, 0.012, 0.02))],
       ["fisch", "fisch", "fisch_ruecken", "fisch_ruecken"], cap0="fisch", cap1="fisch")
p.frustum((FS * -0.16, 0.0, 0.0), (0.01, FS * 0.02), (FS * -0.28, 0.0, 0.0), (0.01, FS * 0.11), "fisch_ruecken", axis="X")
p.box((FS * 0.1, FS * -0.06, FS * 0.02), (FS * 0.13, FS * 0.06, FS * 0.05), "blei")  # Augen
fish = p.finish("fisch", (0, 0, 0), col, root)
FB = (9.15, -4.9, 0.55)        # im offenen Fass
FG = (7.95, -4.3, 0.18)        # liegt im Sand vor dem Netz
PSI = math.atan2(FG[1] - FB[1], FG[0] - FB[0])
fish.location = FB
fish.rotation_euler = (0.0, -math.pi / 2, PSI)
fish["pivot"] = list(FB)


def ease(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def lerp(a, b, t):
    return a + (b - a) * t


def fish_pose(ph):
    """(x, y, z, roll, pitch, yaw) des Fisches; pitch -90 Grad = Kopf nach oben."""
    r = math.radians
    if ph < 0.40:
        return (*FB, 0.0, r(-90), PSI)
    if ph < 0.45:  # schiesst aus dem Fass
        u = ease((ph - 0.40) / 0.05)
        return (FB[0], FB[1], lerp(FB[2], 1.45, u), 0.0, r(-90), PSI)
    if ph < 0.56:  # Bogen in den Sand
        u = (ph - 0.45) / 0.11
        return (lerp(FB[0], FG[0], u), lerp(FB[1], FG[1], u), lerp(1.45, FG[2], u) + 2.0 * u * (1 - u),
                0.0, lerp(r(-90), r(70), u), PSI)
    if ph < 0.58:  # klatscht auf die Seite
        u = ease((ph - 0.56) / 0.02)
        return (*FG, lerp(0.0, r(90), u), lerp(r(70), 0.0, u), PSI)
    if ph < 0.74:  # zappelt dreimal und dreht sich dabei um
        u = (ph - 0.58) / 0.16
        return (FG[0], FG[1], FG[2] + 0.24 * abs(math.sin(3 * math.pi * u)),
                r(90) + r(35) * math.sin(6 * math.pi * u), 0.0, PSI + math.pi * ease(u))
    if ph < 0.76:  # richtet sich auf, Kopf hoch
        u = ease((ph - 0.74) / 0.02)
        return (*FG, lerp(r(90), 0.0, u), lerp(0.0, r(-60), u), PSI + math.pi)
    if ph < 0.88:  # Bogen zurueck ins Fass
        u = (ph - 0.76) / 0.12
        return (lerp(FG[0], FB[0], u), lerp(FG[1], FB[1], u), lerp(FG[2], 1.3, u) + 3.2 * u * (1 - u),
                0.0, lerp(r(-60), r(90), u), PSI + math.pi)
    if ph < 0.92:  # taucht ab
        u = ease((ph - 0.88) / 0.04)
        return (FB[0], FB[1], lerp(1.3, FB[2], u), 0.0, r(90), PSI + math.pi)
    u = ease((ph - 0.92) / 0.08)  # im Fass zurueck in die Ruhelage (Kopf oben)
    return (*FB, 0.0, lerp(r(90), r(270), u), PSI + math.pi * (1 + u))


REST = (*FB, 0.0, -math.pi / 2, PSI)
fish_tracks = [(fish, "location", i, (lambda i: lambda ph: fish_pose(ph)[i] - REST[i])(i)) for i in range(3)]
fish_tracks += [(fish, "rotation_euler", i, (lambda i: lambda ph: fish_pose(ph)[3 + i] - REST[3 + i])(i)) for i in range(3)]
# im Fass dreht er sich klein, sonst stuende er seitlich aus den Dauben
fish_tracks += [(fish, "scale", i, lambda ph: -0.6 * math.sin(math.pi * ease((ph - 0.9) / 0.1)) if ph > 0.9 else 0.0)
                for i in range(3)]

# Umlauf "wehen" (48 Bilder, im Spiel 6 s): Netz schwingt um das Querholz, Wimpel flattert
tau = 2 * math.pi
animate("wehen", 48, [
    (net, "rotation_euler", 0, lambda ph: math.radians(5) * math.sin(tau * 2 * ph)),
    (pen, "rotation_euler", 2, lambda ph: math.radians(25) * math.sin(tau * 4 * ph)),
])
# Umlauf "spiel" (48 Bilder, drive time): der Fisch springt aus dem Fass, zappelt im Sand, dreht sich und springt
# zurueck
animate("spiel", 48, fish_tracks)
bpy.context.scene.frame_set(0)
