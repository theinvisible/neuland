# Windmuehle (2x2 Tiles = 10 x 10 m) fuer art/models/mill.blend. Ausfuehren in Blender:
#   exec(open("tools/blender/build_mill.py").read(), {"__name__": "build"})
#
# Konvention wie beim Kontor: Footprint x in [0, W], y in [-H, 0], die Vorderseite zeigt nach -y (im Spiel +z).
# Turmwindmuehle nach dem heutigen Koerper-Modell: achteckiger, leicht konischer Steinturm auf einem Sockel, darauf
# ein Holzkranz und eine bootsfoermige Haube mit Steert (dem Balken, mit dem der Mueller die Haube in den Wind dreht)
# nach hinten. Vorn das Fluegelkreuz: vier Ruten mit Gatter und Segeltuch, Nabe und Welle. Hinten links ein
# Bretterschuppen, an der Tuer Mehlsaecke, rechts lehnt ein Muehlstein.
#
# Animation "spiel" (48 Bilder, drive time): ein Huhn pickt vor den Mehlsaecken, stolziert hin und her und flattert.
# Animation "drehen" (48 Bilder, linear): das Fluegelkreuz dreht genau eine Umdrehung um die Welle (Achse -y, von
# vorn gesehen gegen den Uhrzeiger) um den Drehpunkt des alten Rotors, [1.125, 1.03, 1.52] Tiles. models.json
# treibt den Clip mit der Arbeit an (5 Umdrehungen je Produktionszyklus). Die Fluegel reichen 4,1 m weit, die Spitze
# kommt bis 1,05 m ueber den Boden und bleibt in jeder Stellung im Footprint; die Fluegelebene liegt 0,3 m vor dem
# Turm.
import math
import os

import bpy
from mathutils import Vector

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "mill"
col = kit["fresh_collection"]("modell")
COLORS = {
    "gras": "#9db35c", "weg": "#b09870", "sockel": "#a89c84", "stein": "#d8cdb4", "holz": "#a07f52",
    "holz_dunkel": "#5c4230", "tuer": "#3e2a1a", "glas": "#6f8fb0", "haube": "#5a4636", "schuppen": "#8a6a48",
    "dach": "#6e5a48", "nabe": "#3a2a1a", "segel": "#e8e2d0", "gatter": "#7a5a3a", "sack": "#e0d6bc",
    "muehlstein": "#8a8478", "eisen": "#3a3632",
}
for name, hexc in COLORS.items():
    material(name, hexc)

CX, CY = 5.625, -5.625            # Turmmitte (wie das alte Modell: Box 0.75..1.5 Tiles)
PIV = (5.625, -7.6, 5.15)         # Drehpunkt der Fluegel = alter Rotor-Pivot [1.125, 1.03, 1.52] Tiles
ZS, ZT = 0.35, 4.45               # Sockel bis ZS, Turm bis ZT
R0, R1 = 2.2, 1.72                # Eckradius des Achtecks unten/oben
COS8 = math.cos(math.pi / 8)

body = Part()
B = body.box


def apothem(z):
    """Abstand der Turm-Seitenflaeche von der Mitte in Hoehe z (Achteck, Flaechen nach +-x und +-y)."""
    return (R0 + (R1 - R0) * (z - ZS) / (ZT - ZS)) * COS8


def face_box(k, u0, u1, z0, z1, o0, o1, mat):
    """Quader auf der Turmflaeche k (0 = +x, 1 = +y, 2 = -x, 3 = -y, halbe Schritte = Schraegflaechen), der der
    Neigung des Turms folgt: u quer (von aussen gesehen nach rechts), o nach aussen (0 = Flaeche)."""
    a = k * math.pi / 2
    n, t = Vector((math.cos(a), math.sin(a), 0)), Vector((-math.sin(a), math.cos(a), 0))
    rings = []
    for z in (z0, z1):
        c = Vector((CX, CY, z)) + n * apothem(z)
        rings.append([c + t * u + n * o for u, o in ((u0, o0), (u1, o0), (u1, o1), (u0, o1))])
    body.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


def tower_window(k, zb, w=0.55, h=0.75):
    face_box(k, -w / 2, w / 2, zb, zb + h, -0.05, 0.03, "glas")
    face_box(k, -0.03, 0.03, zb, zb + h, -0.05, 0.06, "holz_dunkel")
    face_box(k, -w / 2 - 0.08, w / 2 + 0.08, zb - 0.1, zb, -0.05, 0.12, "sockel")       # Sohlbank
    face_box(k, -w / 2 - 0.08, w / 2 + 0.08, zb + h, zb + h + 0.12, -0.05, 0.08, "sockel")  # Sturz


# Gelaende-Sockel, Kiesplatz um den Turm und Weg zur Tuer
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "gras")
body.prism((CX, CY, 0.11), "Z", 3.05, 0.05, 8, "weg", phase=math.pi / 8)
B((CX - 0.75, -9.75, 0.06), (CX + 0.75, -8.0, 0.16), "weg")

# Turm: Sockel, Achteck-Stumpf, Gesims, Holzkranz
body.prism((CX, CY, ZS / 2), "Z", R0 + 0.2, ZS / 2, 8, "sockel", phase=math.pi / 8)
body.prism((CX, CY, (ZS + ZT) / 2), "Z", R0, (ZT - ZS) / 2, 8, "stein", phase=math.pi / 8, r1=R1)
body.prism((CX, CY, 2.55), "Z", R0 + (R1 - R0) * (2.55 - ZS) / (ZT - ZS) + 0.1, 0.08, 8, "sockel",
           phase=math.pi / 8)  # Gurtgesims
body.prism((CX, CY, ZT + 0.1), "Z", R1 + 0.18, 0.1, 8, "holz_dunkel", phase=math.pi / 8)
# Tuer vorn mit Steinrahmen, Fenster rundum versetzt
face_box(3, -0.5, 0.5, ZS, 2.15, -0.15, 0.04, "tuer")
face_box(3, -0.62, 0.62, 2.15, 2.32, -0.1, 0.1, "sockel")
for u in (-0.62, 0.5):
    face_box(3, u, u + 0.12, ZS, 2.15, -0.1, 0.08, "sockel")
B((CX - 0.7, -8.15, 0.1), (CX + 0.7, -7.6, ZS - 0.02), "sockel")  # Stufe
tower_window(0, 1.2)
tower_window(1, 2.9)
tower_window(2, 1.6)
tower_window(2.5, 3.1)
tower_window(0.5, 3.2)
tower_window(3, 3.2, w=0.45, h=0.6)  # ueber der Tuer, hinter den Fluegeln

# Haube: Bootsform aus Querschnitten entlang y (vorn ueber die Welle gezogen), Firstbrett, Stirnbrett vorn
ZH = ZT + 0.2


def hood_ring(y, s, dz=0.0):
    w, h = 1.82 * s, 2.0 * s
    pts = [(-1.0, 0.0), (1.0, 0.0), (0.98, 0.42), (0.82, 0.78), (0.45, 0.97), (-0.45, 0.97), (-0.82, 0.78),
           (-0.98, 0.42)]
    return [(CX + px * w, y, ZH + dz + pz * h) for px, pz in pts]


hood = [hood_ring(-3.45, 0.55, 0.12), hood_ring(-4.15, 0.92), hood_ring(-6.7, 1.0), hood_ring(-7.3, 0.9)]
body.loft(hood, ["haube"] * 8, cap0="holz_dunkel", cap1="holz_dunkel")
B((CX - 1.7, -7.38, ZH - 0.05), (CX + 1.7, -7.25, ZH + 0.12), "holz_dunkel")    # Schwelle vorn
body.prism((CX, -7.45, PIV[2]), "Y", 0.32, 0.1, 8, "holz_dunkel")             # Wellenlager
# Steert: vom Haubenende schraeg zum Boden, mit zwei Streben; unten das Kruerad
body.beam((CX, -3.6, ZH + 0.35), (CX, -1.1, 0.75), 0.11, "holz_dunkel")
for s in (-1, 1):
    body.beam((CX + s * 1.1, -3.75, ZH + 0.25), (CX + s * 0.1, -2.15, 2.65), 0.06, "holz_dunkel")
body.prism((CX, -1.05, 0.75), "X", 0.5, 0.06, 8, "holz")
body.prism((CX, -1.05, 0.75), "X", 0.12, 0.18, 8, "nabe")
B((CX - 0.1, -1.15, 0.1), (CX + 0.1, -0.95, 0.5), "holz_dunkel")

# Schuppen hinten links: Bretter, Pultdach, Tuer zur Seite
SX0, SX1, SY0, SY1 = 0.75, 3.35, -3.15, -0.75
B((SX0, SY0, 0.1), (SX1, SY1, 2.0), "schuppen")
body.loft([[(x, SY0, 1.9), (x, SY1, 1.9), (x, SY1, 2.55), (x, SY0, 2.15)] for x in (SX0, SX1)],
          ["schuppen"] * 4, cap0="schuppen", cap1="schuppen")  # Giebelkeil unter dem Pultdach
body.loft([[(SX0 - 0.3, SY0 - 0.35, 2.09), (SX1 + 0.3, SY0 - 0.35, 2.09), (SX1 + 0.3, SY0 - 0.35, 2.24),
            (SX0 - 0.3, SY0 - 0.35, 2.24)],
           [(SX0 - 0.3, SY1 + 0.3, 2.6), (SX1 + 0.3, SY1 + 0.3, 2.6), (SX1 + 0.3, SY1 + 0.3, 2.75),
            (SX0 - 0.3, SY1 + 0.3, 2.75)]], ["dach"] * 4, cap0="dach", cap1="dach")
for x in (SX0, SX1):
    for y in (SY0, SY1):
        B((x - 0.08, y - 0.08, 0.1), (x + 0.08, y + 0.08, 2.05), "holz_dunkel")
B((1.4, SY0 - 0.05, 0.1), (2.5, SY0 + 0.02, 1.75), "tuer")
B((1.35, SY0 - 0.07, 1.75), (2.55, SY0, 1.85), "holz_dunkel")

# Mehlsaecke links neben der Tuer, ein Fass, rechts der Muehlstein am Turm
for x, y, z in ((3.05, -8.15, 0.1), (3.6, -8.25, 0.1), (3.3, -8.2, 0.55), (2.95, -7.55, 0.1)):
    body.frustum((x, y, z), (0.26, 0.2), (x, y, z + 0.45), (0.16, 0.12), "sack")
body.prism((2.6, -6.3, 0.55), "Z", 0.32, 0.45, 8, "holz")
body.prism((2.6, -6.3, 0.55), "Z", 0.34, 0.04, 8, "eisen")
body.prism((8.2, -6.0, 0.8), "X", 0.68, 0.12, 8, "muehlstein")
body.prism((8.2, -6.0, 0.8), "X", 0.12, 0.15, 8, "holz_dunkel")

root = empty("mill", (0, 0, 0), col)
body.finish("turm", (0, 0, 0), col, root)

# --- Fluegelkreuz: eigenes Objekt, Ursprung im Drehpunkt -------------------------------------------------------
rot = Part()
YF0, YF1 = -8.12, -7.94           # Fluegelebene (Dicke der Ruten und Gatter)
L, RIN, W = 4.0, 0.85, 0.86       # Rutenlaenge, Gatter ab RIN, Gatterbreite


def obox(r0, r1, p0, p1, ang, y0, y1, mat):
    """Quader in der Fluegelebene: entlang der Rute von r0 bis r1, quer von p0 bis p1 (Winkel ang in der x-z-Ebene)."""
    d = Vector((math.cos(ang), 0, math.sin(ang)))
    p = Vector((-math.sin(ang), 0, math.cos(ang)))
    c = Vector(PIV)
    rings = []
    for y in (y0, y1):
        ring = []
        for r, q in ((r0, p0), (r1, p0), (r1, p1), (r0, p1)):
            v = c + d * r + p * q
            ring.append((v.x, y, v.z))
        rings.append(ring)
    rot.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


for k in range(4):
    a = math.radians(45 + 90 * k)
    obox(0.0, L, -0.1, 0.1, a, YF0 - 0.02, YF1, "gatter")                 # Rute
    obox(RIN, L, W - 0.07, W, a, YF0, YF1 - 0.02, "gatter")               # Aussenlatte
    for i in range(8):                                                    # Hecklatten
        r = RIN + (L - 0.05 - RIN) * i / 7
        obox(r - 0.04, r + 0.04, 0.1, W - 0.07, a, YF0 + 0.02, YF1 - 0.04, "gatter")
    obox(RIN + 0.12, L - 0.62, 0.1, W - 0.07, a, YF0 - 0.005, YF0 + 0.015, "segel")  # Segeltuch vor dem Gatter
rot.prism((PIV[0], -8.02, PIV[2]), "Y", 0.34, 0.2, 8, "nabe")              # Nabe (Wellkopf)
rot.prism((PIV[0], -8.25, PIV[2]), "Y", 0.2, 0.05, 8, "eisen")
rot.prism((PIV[0], -7.3, PIV[2]), "Y", 0.18, 0.55, 8, "nabe")              # Welle bis in die Haube
fluegel = rot.finish("fluegel", PIV, col, root)

# Umlauf "drehen": eine volle Umdrehung, linear (positive Drehung um -y = negative um +y)
animate("drehen", 48, [(fluegel, "rotation_euler", 1, lambda ph: -2 * math.pi * ph)])

# --- Huhn vor den Mehlsaecken (Clip "spiel", drive time): pickt, stolziert hin, dreht um, flattert mit einem
# Hopser, pickt wieder und stolziert zurueck. Etwa doppelt so gross wie ein echtes Huhn, damit man es aus der
# Spielkamera sieht. Rumpf, Kopf und zwei Fluegel sind eigene Objekte; Kopf und Fluegel haengen am Rumpf.
material("huhn", "#f2eee4")
material("kamm", "#c83a2a")
material("schnabel", "#e0a030")
HX, HY = 1.9, -9.05               # Fuesse in Ruhe; das Huhn schaut nach +x
p = Part()
for s in (-1, 1):
    p.beam((HX, HY + s * 0.07, 0.1), (HX, HY + s * 0.07, 0.4), 0.025, "schnabel")
    p.box((HX - 0.02, HY + s * 0.07 - 0.04, 0.1), (HX + 0.1, HY + s * 0.07 + 0.04, 0.13), "schnabel")
p.frustum((HX - 0.3, HY, 0.6), (0.12, 0.13), (HX + 0.2, HY, 0.58), (0.17, 0.18), "huhn", axis="X")
p.frustum((HX - 0.1, HY, 0.38), (0.24, 0.14), (HX - 0.1, HY, 0.5), (0.3, 0.17), "huhn")      # Bauch
p.frustum((HX - 0.3, HY, 0.62), (0.08, 0.1), (HX - 0.44, HY, 0.98), (0.03, 0.09), "huhn")    # Schwanz
huhn = p.finish("huhn", (HX, HY, 0.1), col, root)
p = Part()
p.frustum((HX + 0.18, HY, 0.6), (0.08, 0.08), (HX + 0.22, HY, 0.9), (0.06, 0.06), "huhn")    # Hals
p.box((HX + 0.12, HY - 0.075, 0.88), (HX + 0.34, HY + 0.075, 1.04), "huhn")
p.frustum((HX + 0.34, HY, 0.95), (0.035, 0.03), (HX + 0.45, HY, 0.94), (0.008, 0.008), "schnabel", axis="X")
p.box((HX + 0.15, HY - 0.025, 1.04), (HX + 0.31, HY + 0.025, 1.13), "kamm")
p.box((HX + 0.28, HY - 0.025, 0.82), (HX + 0.34, HY + 0.025, 0.9), "kamm")
kopf = p.finish("huhn.kopf", (HX + 0.18, HY, 0.66), col, huhn)
fl = []
for s in (-1, 1):
    p = Part()
    p.frustum((HX - 0.24, HY + s * 0.19, 0.6), (0.025, 0.08), (HX + 0.12, HY + s * 0.19, 0.6), (0.025, 0.12), "huhn",
              axis="X")
    fl.append(p.finish("huhn.fluegel.%s" % ("R" if s < 0 else "L"), (HX + 0.05, HY + s * 0.17, 0.7), col, huhn))


def win(ph, a, b):
    return min(1.0, max(0.0, (ph - a) / (b - a)))


def ease(t):
    return t * t * (3 - 2 * t)


def walk_x(ph):
    return 0.9 * ease(win(ph, 0.3, 0.45)) - 0.9 * ease(win(ph, 0.78, 0.93))


def turn(ph):
    return math.pi * ease(win(ph, 0.47, 0.53)) + math.pi * ease(win(ph, 0.94, 1.0))


def bob(ph):
    z = 0.0
    for a, b in ((0.3, 0.45), (0.78, 0.93)):
        t = win(ph, a, b)
        if 0 < t < 1:
            z += 0.06 * abs(math.sin(4 * math.pi * t))
    return z + 0.28 * math.sin(math.pi * win(ph, 0.56, 0.64))   # Hopser beim Flattern


def peck(ph):
    a = 0.0
    for a0, b0, n in ((0.08, 0.26, 3), (0.66, 0.76, 2)):
        t = win(ph, a0, b0)
        if 0 < t < 1:
            a = abs(math.sin(n * math.pi * t))
    return math.radians(80) * a


def flap(ph):
    t = win(ph, 0.53, 0.69)
    return math.radians(75) * abs(math.sin(2 * math.pi * t)) if 0 < t < 1 else 0.0


animate("spiel", 48, [
    (huhn, "location", 0, walk_x),
    (huhn, "location", 2, bob),
    (huhn, "rotation_euler", 2, turn),
    (kopf, "rotation_euler", 1, peck),
    (fl[0], "rotation_euler", 0, lambda ph: -flap(ph)),
    (fl[1], "rotation_euler", 0, flap),
])
bpy.context.scene.frame_set(0)
