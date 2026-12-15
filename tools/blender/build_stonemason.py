# Steinmetz (2x2 Tiles = 10 x 10 m) fuer art/models/stonemason.blend. Ausfuehren in Blender mit geoeffneter
# stonemason.blend, z.B. ueber das Blender-MCP:  exec(open("tools/blender/build_stonemason.py").read(), {"__name__": "build"})
#
# Weiterentwicklung des parts-Modells aus models.json (Devlog 065), gleiche Aufteilung: Bruchsteinhuette hinten
# links mit Ziegeldach (First entlang x), Tuer vorn, Fenster zu beiden Giebelseiten, Ziegelschornstein; rechts
# hinten der offene Werkschuppen mit Pultdach, Werkbank und Werkstueck, daneben ein Schleifstein; vorn links der
# Quaderstapel, vorn rechts die fertigen Ziegel auf Paletten. Umlauf "schleifen" (drive work): der Schleifstein dreht.
# Umlauf "spiel" (drive time): drei Rauchwoelkchen puffen nacheinander aus dem Schornstein, dann Pause.
#
# Gebaeude-Konvention: der Footprint liegt bei x in [0, W], y in [-H, 0]; die Vorderseite (Tuer) zeigt nach -y.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "stonemason"
col = kit["fresh_collection"]("modell")
COLORS = {
    "sand": "#9a9480", "splitt": "#a8a290", "stein": "#b8b0a0", "stein_hell": "#d0c8b6", "quader": "#d6ceb8",
    "quader_dunkel": "#c4bca6", "sockel": "#8a8272", "dach": "#a4553a", "first": "#7a3a28", "ziegel": "#9a5a40",
    "ziegel_hell": "#a8644a", "holz": "#a07f52", "holz_dunkel": "#6b4a2b", "balken": "#4a3a2a", "tuer": "#3e2a1a",
    "glas": "#6f8fb0", "laden": "#6a4a30", "eisen": "#3a3632", "schleifstein": "#a8a090", "wasser": "#5a7a90",
    "rauch": "#e4e2dc",
}
for name, hexc in COLORS.items():
    material(name, hexc)

body = Part()
B = body.box

# Bodenplatte, Splittflaeche unter Schuppen und vor dem Quaderstapel
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "sand")
B((6.1, -6.2, 0.1), (9.6, -0.9, 0.13), "splitt")
B((1.2, -9.3, 0.1), (5.3, -6.9, 0.13), "splitt")

# Huette: Sockel, Bruchsteinmauern, hellere Eckquader im Wechsel, Traufgesims
XL, XR, YF, YB, ZT = 1.25, 5.75, -6.25, -1.5, 2.8
B((XL - 0.1, YF - 0.1, 0.0), (XR + 0.1, YB + 0.1, 0.45), "sockel")
B((XL, YF, 0.45), (XR, YB, ZT), "stein")
for cx, cy, sx, sy in ((XL, YF, 1, 1), (XR, YF, -1, 1), (XL, YB, 1, -1), (XR, YB, -1, -1)):
    z, i = 0.45, 0
    while z < ZT - 0.1:
        a, b = (0.55, 0.3) if i % 2 == 0 else (0.3, 0.55)
        x0, x1 = sorted((cx - sx * 0.06, cx + sx * a))
        y0, y1 = sorted((cy - sy * 0.06, cy + sy * b))
        B((x0, y0, z), (x1, y1, min(z + 0.42, ZT)), "stein_hell")
        z += 0.47
        i += 1


def wbox(wall, p0, p1, o0, o1, z0, z1, mat):
    """Quader an einer Wand der Huette: p entlang der Wand, o nach aussen (0 = Wandflaeche)."""
    if wall == "front":
        B((p0, YF - o1, z0), (p1, YF - o0, z1), mat)
    elif wall == "left":
        B((XL - o1, p0, z0), (XL - o0, p1, z1), mat)
    else:
        B((XR + o0, p0, z0), (XR + o1, p1, z1), mat)


def window(wall, pc, z0=1.15, z1=2.05, w=0.8):
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.03, z0, z1, "glas")
    wbox(wall, pc - 0.03, pc + 0.03, -0.02, 0.07, z0, z1, "balken")
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.07, (z0 + z1) / 2 - 0.03, (z0 + z1) / 2 + 0.03, "balken")
    wbox(wall, pc - w / 2 - 0.12, pc + w / 2 + 0.12, 0, 0.14, z0 - 0.12, z0, "stein_hell")   # Sohlbank
    wbox(wall, pc - w / 2 - 0.12, pc + w / 2 + 0.12, 0, 0.08, z1, z1 + 0.22, "stein_hell")   # Sturz
    wbox(wall, pc - w / 2 - w * 0.5, pc - w / 2 - 0.02, 0, 0.06, z0, z1, "laden")
    wbox(wall, pc + w / 2 + 0.02, pc + w / 2 + w * 0.5, 0, 0.06, z0, z1, "laden")


window("left", -3.9)
window("right", -3.9)
window("front", 1.95)
# Tuer mit steinernem Gewaende und Sturz, Stufe davor
wbox("front", 2.85, 4.0, -0.04, 0.03, 0.45, 2.3, "tuer")
for p in (3.2, 3.65):
    wbox("front", p - 0.03, p + 0.03, -0.04, 0.06, 0.45, 2.3, "balken")
wbox("front", 2.65, 2.85, 0, 0.12, 0.45, 2.5, "stein_hell")
wbox("front", 4.0, 4.2, 0, 0.12, 0.45, 2.5, "stein_hell")
wbox("front", 2.65, 4.2, 0, 0.14, 2.3, 2.58, "stein_hell")
wbox("front", 2.7, 4.15, 0, 0.45, 0.0, 0.3, "sockel")
# Schild: Hammer und Meissel gekreuzt auf einem Brett neben der Tuer
wbox("front", 4.5, 5.2, 0, 0.05, 1.5, 2.1, "holz")
body.beam((4.6, YF - 0.07, 1.6), (5.1, YF - 0.07, 2.0), 0.025, "eisen")
body.beam((5.1, YF - 0.07, 1.6), (4.6, YF - 0.07, 2.0), 0.025, "balken")

# Ziegeldach mit Ueberstand, steinerne Giebeldreiecke, Firstziegel, Schornstein
ZE, ZR, YE0, YE1 = 2.7, 4.9, -6.65, -1.1
ym = (YE0 + YE1) / 2
slope = (ZR - ZE) / (ym - YE0)


def roof(x0, x1, t, mat):
    def ring(x):
        return [(x, YE0, ZE), (x, ym, ZR), (x, YE1, ZE), (x, YE1, ZE + t), (x, ym, ZR + t), (x, YE0, ZE + t)]
    body.loft([ring(x0), ring(x1)], [mat] * 6, cap0=mat, cap1=mat)


body.gable(XL, YF, XR, YB, ZT, ZT + slope * (YB - YF) / 2 - 0.05, "stein", along="X")
roof(0.85, 6.15, 0.2, "dach")
body.prism((3.5, ym, ZR + 0.22), "X", 0.16, 2.68, 6, "first")
B((4.6, -3.15, 3.5), (5.0, -2.75, 5.5), "ziegel")
B((4.53, -3.22, 5.5), (5.07, -2.68, 5.62), "stein_hell")

# Werkschuppen: vier Pfosten mit Kopfbaendern, Pultdach mit Ziegeln (hoch an der Huettenseite), Rueckwand
SX0, SX1, SY0, SY1 = 6.65, 9.35, -5.15, -1.65
RX0, RX1, RZ0, RZ1 = 6.25, 9.7, 3.05, 2.3  # Dachplatte: Unterkante von RZ0 (an der Huette) auf RZ1 (+x)


def zroof(x):
    return RZ0 + (RZ1 - RZ0) * (x - RX0) / (RX1 - RX0)


for x in (SX0, SX1):
    for y in (SY0, SY1):
        B((x - 0.12, y - 0.12, 0.1), (x + 0.12, y + 0.12, zroof(x) - 0.2), "balken")
        B((x - 0.18, y - 0.18, 0.1), (x + 0.18, y + 0.18, 0.3), "sockel")
for y in (SY0, SY1):  # Pfetten
    body.loft([[(x, y + dy, zroof(x) + dz) for dy, dz in ((-0.12, -0.22), (0.12, -0.22), (0.12, 0.0), (-0.12, 0.0))]
               for x in (SX0 - 0.2, SX1 + 0.2)], ["balken"] * 4, cap0="balken", cap1="balken")
body.loft([[(x, y, z) for y, z in ((-5.6, zroof(x)), (-1.2, zroof(x)), (-1.2, zroof(x) + 0.12), (-5.6, zroof(x) + 0.12))]
           for x in (RX0, RX1)], ["dach"] * 4, cap0="dach", cap1="dach")
B((RX1 - 0.08, -5.62, zroof(RX1) - 0.12), (RX1 + 0.02, -1.18, zroof(RX1) + 0.1), "holz_dunkel")  # Stirnbrett
B((SX0 + 0.1, -1.6, 0.1), (SX1 - 0.1, -1.5, 2.2), "holz")                 # Rueckwand aus Brettern
for x in (7.3, 8.0, 8.7):
    B((x - 0.04, -1.66, 0.1), (x + 0.04, -1.6, 2.2), "holz_dunkel")
# Werkzeug an der Rueckwand: Hammer, Meissel, Winkel
body.beam((7.0, -1.7, 1.3), (7.0, -1.7, 1.75), 0.025, "holz_dunkel")
B((6.92, -1.74, 1.75), (7.08, -1.66, 1.85), "eisen")
body.beam((7.4, -1.7, 1.35), (7.4, -1.7, 1.75), 0.015, "eisen")
B((7.75, -1.72, 1.3), (7.8, -1.66, 1.8), "holz_dunkel")
B((7.75, -1.72, 1.3), (8.05, -1.66, 1.35), "holz_dunkel")

# Werkbank (schwerer Bohlentisch auf Steinboecken) mit einem halbfertigen Werkstueck und Spaenen
B((7.0, -3.65, 0.1), (7.4, -2.45, 0.95), "quader_dunkel")
B((8.6, -3.65, 0.1), (9.0, -2.45, 0.95), "quader_dunkel")
B((6.95, -3.7, 0.95), (9.05, -2.4, 1.15), "holz")
B((7.5, -3.35, 1.15), (8.5, -2.75, 1.55), "quader")
body.frustum((8.0, -3.05, 1.55), (0.5, 0.3), (8.0, -3.05, 1.8), (0.38, 0.2), "quader")  # angeschraegte Kante
B((8.62, -3.3, 1.15), (8.92, -3.15, 1.25), "eisen")                       # Meissel
B((7.05, -3.5, 1.15), (7.25, -3.3, 1.3), "holz_dunkel")                   # Klopfholz
for x, y in ((7.6, -4.05), (8.4, -4.2), (8.9, -3.95), (7.1, -4.25)):
    B((x - 0.12, y - 0.1, 0.13), (x + 0.12, y + 0.1, 0.22), "stein_hell")

# Schleifstein-Gestell vorn im Schuppen (der Stein selbst dreht sich, s.u.) mit Wassertrog
GX, GY, GZ = 8.0, -4.75, 0.85
for x in (GX - 0.25, GX + 0.25):
    B((x - 0.06, GY - 0.45, 0.1), (x + 0.06, GY - 0.33, 0.95), "balken")
    B((x - 0.06, GY + 0.33, 0.1), (x + 0.06, GY + 0.45, 0.95), "balken")
    B((x - 0.07, GY - 0.5, 0.85), (x + 0.07, GY + 0.5, 0.95), "balken")
B((GX - 0.2, GY - 0.4, 0.1), (GX + 0.2, GY + 0.4, 0.42), "holz_dunkel")
B((GX - 0.17, GY - 0.37, 0.38), (GX + 0.17, GY + 0.37, 0.43), "wasser")
body.beam((GX + 0.25, GY, GZ), (GX + 0.55, GY, GZ), 0.03, "eisen")       # Kurbel
B((GX + 0.5, GY - 0.03, GZ - 0.3), (GX + 0.56, GY + 0.03, GZ), "eisen")

# Quaderstapel vorn links: Kanthoelzer, zwei Lagen Bloecke versetzt, oben zwei
for y in (-8.5, -7.5):
    B((1.4, y - 0.1, 0.13), (5.0, y + 0.1, 0.28), "holz_dunkel")
for i in range(4):
    x0 = 1.5 + i * 0.86
    B((x0, -8.75, 0.28), (x0 + 0.82, -7.25, 0.8), "quader" if i % 2 == 0 else "quader_dunkel")
for i in range(3):
    x0 = 1.93 + i * 0.86
    B((x0, -8.7, 0.8), (x0 + 0.82, -7.3, 1.32), "quader_dunkel" if i % 2 == 0 else "quader")
B((2.35, -8.6, 1.32), (3.6, -7.95, 1.82), "quader")
B((2.35, -7.9, 1.32), (3.6, -7.4, 1.72), "quader_dunkel")
B((4.1, -8.8, 0.13), (4.95, -7.95, 0.13 + 0.01), "splitt")
B((4.25, -6.95, 0.13), (5.0, -6.35, 0.55), "quader")                       # Rohblock vor der Huette

# Fertige Ziegel vorn rechts: zwei Stapel auf Paletten, ein niedriger dritter, lose Ziegel
for x0, x1, y0, y1, h, m in ((6.35, 7.65, -9.05, -7.85, 1.0, "ziegel"), (7.85, 9.15, -9.05, -7.85, 0.8, "ziegel_hell"),
                             (6.35, 7.65, -7.65, -6.95, 0.55, "ziegel_hell")):
    B((x0 - 0.05, y0 - 0.05, 0.13), (x1 + 0.05, y1 + 0.05, 0.28), "holz")
    for k in range(3):
        xa = x0 - 0.05 + (x1 - x0 + 0.1) * (k + 0.5) / 3
        B((xa - 0.08, y0 - 0.06, 0.12), (xa + 0.08, y1 + 0.06, 0.2), "holz_dunkel")
    B((x0, y0, 0.28), (x1, y1, 0.28 + h), m)
    B((x0 + 0.1, y0 + 0.1, 0.28 + h), (x0 + (x1 - x0) * 0.55, y1 - 0.1, 0.28 + h + 0.12), m)
for x, y, rz in ((8.3, -7.4, 0.2), (8.75, -7.2, 1.1), (8.5, -6.95, 2.6)):
    c, s = math.cos(rz), math.sin(rz)
    body.loft([[(x + c * dx - s * dy, y + s * dx + c * dy, z) for dx, dy in ((-0.14, -0.07), (0.14, -0.07), (0.14, 0.07), (-0.14, 0.07))]
               for z in (0.13, 0.2)], ["ziegel"] * 4, cap0="ziegel", cap1="ziegel")

root = empty("stonemason", (0, 0, 0), col)
body.finish("haus", (0, 0, 0), col, root)

# Schleifstein: Scheibe um die x-Achse, mit Nabe
p = Part()
p.prism((GX, GY, GZ), "X", 0.45, 0.09, 12, "schleifstein")
p.prism((GX, GY, GZ), "X", 0.08, 0.25, 6, "eisen")
wheel = p.finish("schleifstein", (GX, GY, GZ), col, root)

# Rauchwoelkchen aus dem Schornstein: drei weiche Ballen, die nacheinander herauspuffen, wachsen, nach +x
# abtreiben und oben verschwinden; danach eine Pause
CHX, CHY, CHZ = 4.8, -2.95, 5.45
puffs = []
for i in range(3):
    p = Part()
    p.loft([[(r * math.cos(math.pi / 6 + k * math.pi / 3), r * math.sin(math.pi / 6 + k * math.pi / 3), z)
             for k in range(6)] for z, r in ((-0.24, 0.12), (-0.1, 0.33), (0.1, 0.35), (0.25, 0.14))],
           ["rauch"] * 6, cap0="rauch", cap1="rauch")
    ob = p.finish("rauch.%d" % i, (0, 0, 0), col, root)
    ob.location = (CHX, CHY, CHZ)
    ob["pivot"] = [CHX, CHY, CHZ]
    puffs.append(ob)

PUFF_START, PUFF_LIFE = (0.0, 0.13, 0.26), 0.55


def puff_age(ph, i):
    a = ((ph - PUFF_START[i]) % 1.0) / PUFF_LIFE
    return a if a <= 1.0 else None


def puff_scale(ph, i):
    a = puff_age(ph, i)
    if a is None:
        return 0.01
    if a < 0.12:
        return 0.01 + 0.6 * a / 0.12
    if a < 0.65:
        return 0.61 + 1.0 * (a - 0.12) / 0.53
    return 1.6 * (1.0 - (a - 0.65) / 0.35) + 0.01


def puff_off(ph, i, axis):
    a = puff_age(ph, i)
    if a is None:
        return 0.0
    if axis == 0:
        return 1.0 * a ** 1.5
    if axis == 1:
        return 0.15 * math.sin(2 * math.pi * a + i)
    return 2.8 * a


# Umlauf "schleifen" (48 Bilder, drive work): eine Umdrehung
animate("schleifen", 48, [(wheel, "rotation_euler", 0, lambda ph: -2 * math.pi * ph)])
# Umlauf "spiel" (48 Bilder, drive time): puff - puff - puff, Pause
tracks = []
for i, ob in enumerate(puffs):
    for ax in range(3):
        tracks.append((ob, "location", ax, (lambda i, ax: lambda ph: puff_off(ph, i, ax))(i, ax)))
        tracks.append((ob, "scale", ax, (lambda i: lambda ph: puff_scale(ph, i) - 1.0)(i)))
animate("spiel", 48, tracks)
bpy.context.scene.frame_set(0)
