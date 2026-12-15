# Markthaus (2x2 Tiles = 10 x 10 m) fuer art/models/markthaus.blend (Devlog 062). Ausfuehren in Blender mit
# geoeffneter markthaus.blend:  exec(open("tools/blender/build_markthaus.py").read(), {"__name__": "build"})
#
# Konvention wie beim Kontor: Footprint x in [0, W], y in [-H, 0], die Vorderseite zeigt nach -y (im Spiel +z).
# Fachwerkhaus mit vorkragendem Obergeschoss, darunter ein offener Laubengang; davor drei Marktstaende mit
# Markisen in Parteifarbe.
#
# Ausbaustufen (Devlog 065): LEVEL 1..3 = Markthaus I..III, uebergeben als {"LEVEL": n} im exec-Namensraum oder ueber
# NEULAND_LEVEL (Vorgabe 1). Stufe 1 ist das Modell aus Devlog 062:
#   II  Seitenstand links unter einem Schleppdach, Wimpelketten ueber den Marktstaenden  -> markthaus_2.blend/.glb
#   III Dachreiter mit Haube in Parteifarbe, steinerne Arkade um die Laubengang-Pfosten   -> markthaus_3
# Auf allen Stufen sitzt eine rote Katze oben auf dem Fassstapel rechts am Haus: sie schlaegt mit dem Schwanz, haelt
# inne, dreht den Kopf zu den Marktstaenden, legt ihn schief und schaut wieder nach vorn (im Umlauf "wehen").
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
LEVEL = int(globals().get("LEVEL", os.environ.get("NEULAND_LEVEL", 1)))
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "markthaus"
col = kit["fresh_collection"]("modell")
COLORS = {
    "sand": "#b9a67a", "pflaster": "#b09870", "sockel": "#9a8a70", "putz": "#e6d8b8", "fachwerk": "#4a3426",
    "dach": "#4f6d8f", "first": "#34465a", "ziegel": "#9a5a40", "holz": "#a07f52", "holz_dunkel": "#5c4230",
    "eisen": "#3a3632", "glas": "#6f8fb0", "laden": "#7a4a38", "party": "#3060c0", "markise": "#f2ead6",
    "kiste": "#a07f52", "fass": "#8a6238", "sack": "#d8c8a0", "licht": "#f0c860", "ton": "#b0643a",
    "apfel": "#c83a2a", "birne": "#d8c040", "kohl": "#6a9a40", "tuch_rot": "#a0302a", "tuch_blau": "#3a5a9a",
    "tuch_gelb": "#d0a030", "katze": "#d0843a", "katze_hell": "#f0e4cc",
}
for name, hexc in COLORS.items():
    material(name, hexc)

ZG = 0.22  # Pflaster
body = Part()
B = body.box


def wall_boxes(xl, xr, yf, yb):
    """Quader an den Waenden eines Kastens: p entlang der Wand, o nach aussen (0 = Wandflaeche). Die Funktion kennt
    ausserdem `wbox.point(wall, p, o, z)` fuer schraege Teile (Streben)."""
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
    wbox.point = point
    return wbox


def window(wbox, wall, pc, zb, w=0.7, h=1.0):
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.03, zb, zb + h, "glas")
    wbox(wall, pc - 0.03, pc + 0.03, -0.02, 0.07, zb, zb + h, "fachwerk")
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.07, zb + h * 0.5 - 0.03, zb + h * 0.5 + 0.03, "fachwerk")
    wbox(wall, pc - w / 2 - 0.08, pc + w / 2 + 0.08, 0, 0.1, zb - 0.1, zb, "fachwerk")
    wbox(wall, pc - w / 2 - w * 0.5, pc - w / 2 - 0.03, 0, 0.06, zb, zb + h, "laden")
    wbox(wall, pc + w / 2 + 0.03, pc + w / 2 + w * 0.5, 0, 0.06, zb, zb + h, "laden")


def frame(wbox, wall, p0, p1, z0, z1, posts, braces=()):
    """Fachwerk auf einer Wand: Schwelle, Rahm, Staender an den Stellen `posts`, Streben in den Feldern `braces`
    (Paare von Staender-Indizes; die Strebe laeuft von unten am ersten zu oben am zweiten)."""
    wbox(wall, p0, p1, 0, 0.05, z0, z0 + 0.16, "fachwerk")
    wbox(wall, p0, p1, 0, 0.05, z1 - 0.16, z1, "fachwerk")
    for p in posts:
        wbox(wall, p - 0.08, p + 0.08, 0, 0.05, z0, z1, "fachwerk")
    for a, b in braces:
        # schraeger Balken in der Wandebene: Querschnitt 14 cm breit, 4,5 cm vor der Wand
        pa, pb = posts[a], posts[b]
        za, zb = z0 + 0.16, z1 - 0.16
        dp, dz = pb - pa, zb - za
        n = math.hypot(dp, dz)
        qp, qz = -dz / n * 0.07, dp / n * 0.07
        rings = [[wbox.point(wall, p + qp, 0, z + qz), wbox.point(wall, p - qp, 0, z - qz),
                  wbox.point(wall, p - qp, 0.045, z - qz), wbox.point(wall, p + qp, 0.045, z + qz)]
                 for p, z in ((pa, za), (pb, zb))]
        body.loft(rings, ["fachwerk"] * 4, cap0="fachwerk", cap1="fachwerk")


# Sockel im Gelaende und Pflaster
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "sand")
B((0.6, -9.4, 0.1), (9.4, -0.6, ZG), "pflaster")

# Erdgeschoss: hinten geschlossen, vorn ein Laubengang (Rueckwand bei y = -5.2, Pfosten vorn bei -6.1)
GX0, GX1, GY0, GY1, GZ = 1.4, 8.6, -5.2, -0.9, 3.0
B((GX0 - 0.1, GY0 - 0.05, ZG), (GX1 + 0.1, GY1 + 0.1, 0.6), "sockel")
B((GX0, GY0, ZG), (GX1, GY1, GZ), "putz")
B((GX0, -6.2, ZG), (GX0 + 0.3, GY0, GZ), "putz")
B((GX1 - 0.3, -6.2, ZG), (GX1, GY0, GZ), "putz")
for x in (3.2, 5.0, 6.8):
    B((x - 0.13, -6.23, ZG), (x + 0.13, -5.97, GZ), "fachwerk")
    B((x - 0.18, -6.28, ZG), (x + 0.18, -5.92, 0.45), "sockel")
    for s in (-1, 1):  # Kopfbaender
        body.beam((x, -6.1, GZ - 0.75), (x + s * 0.65, -6.1, GZ - 0.05), 0.06, "fachwerk")
B((GX0, -6.25, GZ - 0.2), (GX1, -5.95, GZ), "fachwerk")  # Unterzug ueber dem Laubengang
g = wall_boxes(GX0, GX1, GY0, GY1)
frame(g, "back", GX0, GX1, 0.6, GZ, [GX0 + 0.1, 3.2, 5.0, 6.8, GX1 - 0.1], braces=((0, 1), (4, 3)))
frame(g, "left", GY0, GY1, 0.6, GZ, [GY0 + 0.1, -3.0, GY1 - 0.1], braces=((0, 1),))
frame(g, "right", GY0, GY1, 0.6, GZ, [GY0 + 0.1, -3.0, GY1 - 0.1], braces=((2, 1),))
B((4.4, GY0 - 0.06, ZG), (5.6, GY0 + 0.02, 2.3), "holz_dunkel")  # Tuer im Laubengang
window(g, "back", 2.3, 1.2)
window(g, "back", 7.7, 1.2)
window(g, "left", -3.9, 1.2)
window(g, "right", -2.1, 1.2)
# Ladentheke unter dem Laubengang mit Waren
B((2.0, -5.15, ZG), (8.0, -4.6, 1.05), "holz")
B((1.95, -5.2, 1.05), (8.05, -4.55, 1.12), "holz_dunkel")
for i, x in enumerate((2.4, 3.0, 3.6, 6.4, 7.0, 7.6)):
    body.prism((x, -4.9, 1.3), "Z", 0.17, 0.18, 8, ("ton", "kiste", "fass")[i % 3], r1=0.12)

# Obergeschoss, vorkragend, mit Fachwerk und Fenstern
UX0, UX1, UY0, UY1, UZ = 1.3, 8.7, -6.5, -0.8, 5.6
B((UX0, UY0, GZ), (UX1, UY1, UZ), "putz")
B((UX0 - 0.05, UY0 - 0.05, GZ - 0.05), (UX1 + 0.05, UY1 + 0.05, GZ + 0.18), "fachwerk")
for x in (1.6, 2.6, 3.6, 4.6, 5.6, 6.6, 7.6, 8.4):  # Balkenkoepfe unter der Vorkragung
    B((x - 0.09, UY0 - 0.02, GZ - 0.22), (x + 0.09, UY0 + 0.4, GZ - 0.04), "fachwerk")
u = wall_boxes(UX0, UX1, UY0, UY1)
posts_x = [UX0 + 0.1, 2.5, 3.7, 5.0, 6.3, 7.5, UX1 - 0.1]
frame(u, "front", UX0, UX1, GZ + 0.18, UZ, posts_x, braces=((0, 1), (6, 5), (3, 2), (3, 4)))
frame(u, "back", UX0, UX1, GZ + 0.18, UZ, posts_x, braces=((0, 1), (6, 5)))
frame(u, "left", UY0, UY1, GZ + 0.18, UZ, [UY0 + 0.1, -3.65, UY1 - 0.1], braces=((0, 1), (2, 1)))
frame(u, "right", UY0, UY1, GZ + 0.18, UZ, [UY0 + 0.1, -3.65, UY1 - 0.1], braces=((0, 1), (2, 1)))
for x in (1.9, 3.1, 6.9, 8.1):
    window(u, "front", x, 3.9)
for x in (3.1, 4.35, 5.65, 6.9):
    window(u, "back", x, 3.9)
for y in (-5.1, -2.2):
    window(u, "left", y, 3.9)
    window(u, "right", y, 3.9)

# Satteldach (First entlang x) mit Zwerchhaus nach vorn, Schornstein
body.gable(0.95, -6.95, 9.05, -0.35, UZ, 8.8, "dach", along="X", end="putz")
B((0.95, -3.75, 8.72), (9.05, -3.55, 8.9), "first")
body.loft([[(3.55, y, UZ), (6.45, y, UZ), (6.45, y, UZ + 0.05), (3.55, y, UZ + 0.05)] for y in (-6.6, -4.0)],
          ["putz"] * 4, cap0="putz", cap1="putz")
B((3.7, -6.6, UZ), (6.3, -4.0, 7.0), "putz")                      # Zwerchhaus: Wand bis zur Traufe
body.gable(3.4, -7.05, 6.6, -3.65, 7.0, 8.55, "dach", along="Y", end="putz")
z = wall_boxes(3.7, 6.3, -6.6, -4.0)
frame(z, "front", 3.7, 6.3, UZ, 7.0, [3.8, 5.0, 6.2])
B((4.6, -6.66, 7.2), (5.4, -6.6, 7.9), "glas")                    # Fenster im Giebel
B((4.97, -6.7, 7.2), (5.03, -6.6, 7.9), "fachwerk")
B((4.5, -6.72, 7.1), (5.5, -6.6, 7.2), "fachwerk")
for gx, gy in ((0.95, -3.65), (9.05, -3.65)):  # Giebel: Staender im Dreieck
    side = -1 if gx < 5 else 1
    for dy in (-1.2, 0.0, 1.2):
        top = 8.8 - abs(dy) * (3.2 / 3.3)
        B((gx + side * 0.03 - 0.035, gy + dy - 0.08, UZ), (gx + side * 0.03 + 0.035, gy + dy + 0.08, top - 0.15), "fachwerk")
B((7.1, -2.2, 7.4), (7.75, -1.55, 9.6), "ziegel")
B((7.0, -2.3, 9.6), (7.85, -1.45, 9.75), "sockel")

# Ausleger fuer das Schild an der linken Ecke, Laterne, Faesser und Saecke an den Seiten
body.beam((1.55, -6.5, 4.35), (1.55, -7.5, 4.35), 0.05, "eisen")
body.beam((1.55, -6.5, 3.8), (1.55, -7.2, 4.33), 0.03, "eisen")
B((8.9, -6.4, 2.2), (9.1, -6.2, 2.6), "licht")
for x, y, k in ((9.0, -4.6, 0), (9.05, -3.9, 0), (9.0, -4.25, 1)):
    body.prism((x, y, ZG + 0.42 + k * 0.84), "Z", 0.28, 0.42, 8, "fass")
    body.prism((x, y, ZG + 0.42 + k * 0.84), "Z", 0.3, 0.05, 8, "eisen")
for x, y in ((0.95, -4.6), (1.0, -3.9), (0.95, -3.2)):
    body.frustum((x, y, ZG), (0.24, 0.3), (x, y, ZG + 0.55), (0.15, 0.18), "sack")

# Marktstaende: Tisch, Pfosten, Waren; die Markise ist ein eigener, beweglicher Teil
STALLS = (2.1, 5.0, 7.9)
for i, xc in enumerate(STALLS):
    B((xc - 0.95, -9.0, 0.85), (xc + 0.95, -8.1, 0.95), "holz")
    B((xc - 0.9, -8.95, ZG), (xc + 0.9, -8.15, 0.85), "holz_dunkel")
    for px, py, top in ((-0.95, -9.25, 2.05), (0.95, -9.25, 2.05), (-0.95, -7.85, 2.45), (0.95, -7.85, 2.45)):
        B((xc + px - 0.05, py - 0.05, ZG), (xc + px + 0.05, py + 0.05, top), "holz_dunkel")
    if i == 0:   # Obst und Gemuese in Koerben
        for j, (dx, m) in enumerate(((-0.6, "apfel"), (-0.2, "birne"), (0.2, "kohl"), (0.6, "apfel"))):
            body.prism((xc + dx, -8.55, 1.03), "Z", 0.17, 0.08, 8, "holz")
            body.prism((xc + dx, -8.55, 1.15), "Z", 0.15, 0.06, 8, m, r1=0.08)
    elif i == 1:  # Stoffballen
        for j, (dz, m) in enumerate(((0, "tuch_rot"), (0, "tuch_blau"), (0, "tuch_gelb"), (0.24, "tuch_blau"))):
            y = -8.8 + j * 0.24 if j < 3 else -8.55
            body.prism((xc, y, 1.07 + dz), "X", 0.11, 0.7, 8, m)
    else:         # Toepfe und Kruege
        for dx in (-0.6, -0.2, 0.2, 0.6):
            body.prism((xc + dx, -8.55, 1.15), "Z", 0.14, 0.2, 8, "ton", r1=0.09)
            body.prism((xc + dx, -8.55, 1.39), "Z", 0.07, 0.04, 8, "ton")
    for dx in (-1.25, 1.25) if i == 1 else ():
        B((xc + dx - 0.3, -8.9, ZG), (xc + dx + 0.3, -8.3, 0.75), "kiste")

# Fahnenmast auf dem First ueber dem Zwerchhaus
body.prism((5.0, -3.65, 9.65), "Z", 0.06, 0.85, 8, "holz_dunkel", r1=0.04)
body.prism((5.0, -3.65, 10.55), "Z", 0.09, 0.06, 8, "licht")

# --- Ausbaustufen (Devlog 065) ------------------------------------------------------------------------------
if LEVEL >= 2:  # Markthaus II: Seitenstand links, Wimpelketten
    for y in (-2.2, -0.9):
        B((0.35, y - 0.05, ZG), (0.45, y + 0.05, 2.0), "holz_dunkel")
    body.loft([[(0.3, y, 1.95), (GX0, y, 2.55), (GX0, y, 2.65), (0.3, y, 2.05)] for y in (-2.45, -0.65)],
              ["holz"] * 4, cap0="holz", cap1="holz")
    B((0.45, -2.3, ZG), (1.3, -0.8, 0.85), "holz_dunkel")
    B((0.4, -2.35, 0.85), (1.35, -0.75, 0.93), "holz")
    for y, m in ((-2.0, "tuch_rot"), (-1.55, "tuch_gelb"), (-1.1, "tuch_blau")):
        body.prism((0.85, y, 1.05), "X", 0.11, 0.38, 8, m)
    for x0, x1 in ((1.15, 3.05), (3.05, 5.95), (5.95, 8.85)):  # Wimpelketten zwischen den hinteren Pfosten
        body.beam((x0, -7.85, 2.42), (x1, -7.85, 2.42), 0.012, "fachwerk")
        n = 4
        for k in range(n):
            xa = x0 + (x1 - x0) * (k + 0.2) / n
            xb = x0 + (x1 - x0) * (k + 0.8) / n
            body.frustum(((xa + xb) / 2, -7.85, 2.4), ((xb - xa) / 2, 0.012), ((xa + xb) / 2, -7.85, 2.12), (0.01, 0.012),
                         "party" if k % 2 == 0 else "tuch_gelb")
if LEVEL >= 3:  # Markthaus III: Dachreiter auf dem First, steinerne Arkade
    DX, DY = 2.7, -3.65
    B((DX - 0.5, DY - 0.5, 8.3), (DX + 0.5, DY + 0.5, 9.9), "putz")
    for sx in (-1, 1):
        B((DX + sx * 0.5 - 0.06, DY - 0.52, 8.3), (DX + sx * 0.5 + 0.06, DY + 0.52, 9.9), "fachwerk")
    B((DX - 0.2, DY - 0.53, 9.0), (DX + 0.2, DY - 0.5, 9.6), "glas")
    B((DX - 0.2, DY + 0.5, 9.0), (DX + 0.2, DY + 0.53, 9.6), "glas")
    B((DX - 0.58, DY - 0.58, 9.9), (DX + 0.58, DY + 0.58, 10.02), "fachwerk")
    body.frustum((DX, DY, 10.02), (0.62, 0.62), (DX, DY, 11.3), (0.05, 0.05), "party")
    body.prism((DX, DY, 11.42), "Z", 0.09, 0.09, 8, "licht")
    for x in (3.2, 5.0, 6.8):
        B((x - 0.24, -6.34, ZG), (x + 0.24, -5.86, GZ - 0.85), "sockel")
        B((x - 0.28, -6.38, GZ - 0.85), (x + 0.28, -5.82, GZ - 0.7), "putz")

root = empty("markthaus", (0, 0, 0), col)
body.finish("haus", (0, 0, 0), col, root)

# Markisen: Streifen abwechselnd Parteifarbe und Weiss, vorn ein Behang; Drehpunkt an der hinteren Kante
awnings = []
for i, xc in enumerate(STALLS):
    p = Part()
    n = 5
    for k in range(n):
        x0 = xc - 1.05 + 2.1 * k / n
        x1 = xc - 1.05 + 2.1 * (k + 1) / n
        m = "party" if k % 2 == 0 else "markise"
        p.sheet([(x0, -9.45, 2.05), (x1, -9.45, 2.05), (x1, -7.8, 2.5), (x0, -7.8, 2.5)], 1, 3, (0, 0, -0.08), m)
        p.box((x0, -9.47, 1.85), (x1, -9.43, 2.05), m)
    awnings.append(p.finish("markise.%d" % i, (xc, -7.8, 2.5), col, root))

# Wirtshausschild in Parteifarbe am Ausleger, schwingt um den Ausleger
p = Part()
p.beam((1.55, -7.25, 4.33), (1.55, -7.25, 4.05), 0.01, "eisen")
p.box((1.52, -7.65, 3.2), (1.58, -6.85, 4.05), "holz_dunkel")
p.box((1.5, -7.58, 3.28), (1.6, -6.92, 3.97), "party")
sign = p.finish("schild", (1.55, -7.25, 4.33), col, root)

# Wimpel am Mast: zwei Glieder
p = Part()
p.frustum((5.03, -3.65, 10.25), (0.01, 0.28), (5.85, -3.65, 10.25), (0.01, 0.18), "party", axis="X")
pen_a = p.finish("wimpel", (5.0, -3.65, 10.25), col, root)
p = Part()
p.frustum((5.85, -3.65, 10.25), (0.01, 0.18), (6.75, -3.65, 10.25), (0.01, 0.02), "party", axis="X")
pen_b = p.finish("wimpel.ende", (5.85, -3.65, 10.25), col, pen_a)

# Katze oben auf dem Fassstapel an der rechten Hausseite (gut 1,4-fach), schaut nach -y. Der Rumpf sitzt fest, Kopf
# und Schwanz bewegen sich.
KX, KY, KZ = 9.0, -4.25, ZG + 0.42 + 0.84 + 0.42
p = Part()
p.frustum((KX, KY + 0.04, KZ), (0.15, 0.2), (KX, KY - 0.02, KZ + 0.42), (0.1, 0.11), "katze")
p.frustum((KX, KY - 0.12, KZ), (0.1, 0.06), (KX, KY - 0.14, KZ + 0.3), (0.07, 0.04), "katze_hell")  # Brust
for sx in (-1, 1):
    p.box((KX + sx * 0.07 - 0.04, KY - 0.22, KZ), (KX + sx * 0.07 + 0.04, KY - 0.1, KZ + 0.06), "katze_hell")  # Pfoten
cat = p.finish("katze", (KX, KY, KZ), col, root)
p = Part()
p.box((KX - 0.13, KY - 0.2, KZ + 0.4), (KX + 0.13, KY + 0.04, KZ + 0.62), "katze")
p.box((KX - 0.07, KY - 0.24, KZ + 0.41), (KX + 0.07, KY - 0.18, KZ + 0.5), "katze_hell")
for sx in (-1, 1):
    p.frustum((KX + sx * 0.08, KY - 0.08, KZ + 0.62), (0.05, 0.05), (KX + sx * 0.09, KY - 0.08, KZ + 0.76), (0.005, 0.005), "katze")
cat_head = p.finish("katze.kopf", (KX, KY - 0.05, KZ + 0.42), col, root)
p = Part()
p.beam((KX, KY + 0.16, KZ + 0.05), (KX, KY + 0.28, KZ + 0.08), 0.035, "katze")
p.beam((KX, KY + 0.28, KZ + 0.06), (KX + 0.04, KY + 0.33, KZ + 0.5), 0.035, "katze")
p.box((KX + 0.0, KY + 0.29, KZ + 0.48), (KX + 0.08, KY + 0.37, KZ + 0.58), "katze_hell")
cat_tail = p.finish("katze.schwanz", (KX, KY + 0.16, KZ + 0.06), col, root)


def ease(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3 - 2 * t)


def window_(ph, a, b, edge=0.05):
    """1 in [a, b], weich ein- und ausgeblendet."""
    return ease((ph - a) / edge) * (1 - ease((ph - b + edge) / edge))


# Umlauf "wehen" (48 Bilder, im Spiel 6 s)
tau = 2 * math.pi
tracks = [
    (pen_a, "rotation_euler", 2, lambda ph: math.radians(14) * math.sin(tau * 4 * ph)),
    (pen_b, "rotation_euler", 2, lambda ph: math.radians(30) * math.sin(tau * 4 * ph - 1.4)),
    (sign, "rotation_euler", 1, lambda ph: math.radians(9) * math.sin(tau * 2 * ph)),
]
for i, a in enumerate(awnings):
    tracks.append((a, "rotation_euler", 0, (lambda off: lambda ph: math.radians(2.5) * math.sin(tau * 3 * ph + off))(i * 2.1)))
tracks += [
    (cat_tail, "rotation_euler", 2, lambda ph: 0.7 * math.sin(2 * math.pi * 3 * ph) * (1 - window_(ph, 0.36, 0.7))
     + 0.25 * math.sin(2 * math.pi * 12 * ph) * window_(ph, 0.4, 0.66)),          # schlagen, dann nur die Spitze zuckt
    (cat_head, "rotation_euler", 2, lambda ph: -0.9 * window_(ph, 0.38, 0.68, 0.08)),  # schaut zu den Staenden
    (cat_head, "rotation_euler", 1, lambda ph: 0.25 * math.sin(math.pi * (ph - 0.5) / 0.12) if 0.5 < ph < 0.62 else 0.0),
]
animate("wehen", 48, tracks)
bpy.context.scene.frame_set(0)
