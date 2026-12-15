# Brennerei (2x2 Tiles = 10 x 10 m) fuer art/models/distillery.blend. Ausfuehren in Blender:
#   exec(open("tools/blender/build_distillery.py").read(), {"__name__": "build"})
#
# Konvention wie beim Kontor: Footprint x in [0, W], y in [-H, 0], die Vorderseite zeigt nach -y (im Spiel +z).
# Steinhaus nach dem heutigen Koerper-Modell: Satteldach (First entlang x), Eckquader, rechts hinten der hohe
# Schlot. Rechts (+x, wo heute Kupferblase und Faesser stehen) im Freien die Brennblase aus Kupfer auf gemauertem
# Feuerkasten (Glut in der Feuertuer), Geistrohr hinueber zum Kuehlfass; dahinter Brennholz unter einem Pultdach. Vorn rechts ein
# Fasslager auf Kanthoelzern, an der Tuer zwei stehende Faesser, links Kisten und Zuckersaecke.
#
# Animation "spiel" (48 Bilder, drive time): die Brennblase kocht -- erst klappert der Deckel auf dem Helm, dann
# springt er mit einer Drehung hoch und drei Dampfwoelkchen puffen heraus; danach wieder Ruhe.
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "distillery"
col = kit["fresh_collection"]("modell")
COLORS = {
    "sand": "#8c8474", "pflaster": "#a09070", "sockel": "#8a8274", "stein": "#b8b0a0", "eckstein": "#a39b8a",
    "stein_giebel": "#8d8474", "dach": "#5a3a30", "first": "#3e2820", "schlot": "#3a2a24", "schlot_kopf": "#2a1c18",
    "tor": "#3e2a1a", "fenster": "#2a1c18", "holz": "#a07f52", "holz_dunkel": "#5c4230", "eisen": "#3a3632",
    "ziegel": "#8a4a32", "glut": "#e8782a", "kupfer": "#c8783a", "fass": "#8a5a32", "fass_deckel": "#a6743f",
    "kiste": "#a07f52", "sack": "#e6dcc4",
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


def window(wbox, wall, pc, zb, w=0.7, h=1.0):
    """Kleines, dunkles Fenster mit Steinrahmen und zwei Gitterstaeben."""
    wbox(wall, pc - w / 2, pc + w / 2, -0.03, 0.02, zb, zb + h, "fenster")
    for d in (-w / 6, w / 6):
        wbox(wall, pc + d - 0.025, pc + d + 0.025, -0.03, 0.04, zb, zb + h, "eisen")
    wbox(wall, pc - w / 2 - 0.12, pc + w / 2 + 0.12, -0.02, 0.12, zb - 0.12, zb, "eckstein")
    wbox(wall, pc - w / 2 - 0.12, pc + w / 2 + 0.12, -0.02, 0.1, zb + h, zb + h + 0.18, "eckstein")


def barrel(c, axis, r, half, hoops=True):
    """Bauchiges Fass um c entlang der Achse: 8-Eck, Mitte dicker als die Boeden, zwei Reifen."""
    a, b, l = Part._AXES[axis]
    rings = []
    for t, rr in ((-1, r * 0.84), (0, r), (1, r * 0.84)):
        ring = []
        for k in range(8):
            ang = math.pi / 8 + 2 * math.pi * k / 8
            p = list(c)
            p[a] += rr * math.cos(ang)
            p[b] += rr * math.sin(ang)
            p[l] += t * half
            ring.append(tuple(p))
        rings.append(ring)
    body.loft(rings, ["fass"] * 8, cap0="fass_deckel", cap1="fass_deckel")
    if hoops:
        for t in (-0.62, 0.62):
            p = list(c)
            p[l] += t * half
            body.prism(tuple(p), axis, r * 0.95, 0.035, 8, "eisen", phase=math.pi / 8)


# Gelaende-Sockel, Pflaster vor Tor und Schuppen
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "sand")
B((3.3, -9.75, 0.05), (5.5, -7.8, 0.15), "pflaster")
B((7.4, -7.0, 0.05), (9.6, -1.6, 0.13), "pflaster")

# Haus
HX0, HX1, HY0, HY1, EZ, RZ = 1.4, 7.4, -7.8, -1.9, 3.5, 6.0
B((HX0 - 0.08, HY0 - 0.08, 0.05), (HX1 + 0.08, HY1 + 0.08, 0.45), "sockel")
B((HX0, HY0, 0.05), (HX1, HY1, EZ), "stein")
for x in (HX0, HX1):  # Eckquader, abwechselnd lang und kurz
    for y in (HY0, HY1):
        for i in range(4):
            z0 = 0.45 + i * 0.75
            l = 0.5 if i % 2 == 0 else 0.3
            sx = 1 if x == HX0 else -1
            sy = 1 if y == HY0 else -1
            B((min(x - 0.05 * sx, x + l * sx), min(y - 0.05 * sy, y + 0.3 * sy), z0),
              (max(x - 0.05 * sx, x + l * sx), max(y - 0.05 * sy, y + 0.3 * sy), z0 + 0.62), "eckstein")
            B((min(x - 0.05 * sx, x + 0.3 * sx), min(y - 0.05 * sy, y + l * sy), z0),
              (max(x - 0.05 * sx, x + 0.3 * sx), max(y - 0.05 * sy, y + l * sy), z0 + 0.62), "eckstein")
B((HX0 - 0.1, HY0 - 0.1, EZ - 0.2), (HX1 + 0.1, HY1 + 0.1, EZ), "eckstein")  # Traufgesims

# Satteldach: Giebel in der Wandflucht, Dachplatten mit Ueberstand, Firstbalken
YM = (HY0 + HY1) / 2
K = (RZ - EZ) / (YM - HY0)
body.gable(HX0, HY0, HX1, HY1, EZ, RZ - 0.02, "stein_giebel", along="X", end="stein_giebel")
for ye in (HY0 - 0.45, HY1 + 0.45):
    ze = EZ - 0.45 * K
    body.loft([[(x, ye, ze), (x, YM, RZ), (x, YM, RZ + 0.2), (x, ye, ze + 0.2)] for x in (HX0 - 0.35, HX1 + 0.35)],
              ["dach"] * 4, cap0="dach", cap1="dach")
B((HX0 - 0.37, YM - 0.14, RZ + 0.12), (HX1 + 0.37, YM + 0.14, RZ + 0.3), "first")

# Hoher Schlot rechts hinten, mit Band und Kopf
body.frustum((6.45, -3.05, 3.0), (0.6, 0.6), (6.45, -3.05, 8.0), (0.46, 0.46), "schlot")
B((5.95, -3.55, 6.4), (6.95, -2.55, 6.55), "schlot_kopf")
B((5.92, -3.58, 8.0), (6.98, -2.52, 8.22), "schlot_kopf")

w = wall_boxes(HX0, HX1, HY0, HY1)
# Vorn: zweifluegeliges Tor mit Steinbogen-Andeutung, Fenster links und rechts
w("front", 3.7, 5.1, -0.03, 0.04, 0.45, 2.7, "tor")
w("front", 4.38, 4.42, -0.03, 0.07, 0.45, 2.7, "eisen")
for z in (1.0, 2.1):
    w("front", 3.75, 5.05, -0.03, 0.07, z, z + 0.06, "eisen")
w("front", 3.5, 5.3, -0.02, 0.14, 2.7, 3.0, "eckstein")
for p in (3.5, 5.1):
    w("front", p, p + 0.2, -0.02, 0.12, 0.45, 2.7, "eckstein")
window(w, "front", 2.4, 1.4)
window(w, "front", 6.4, 1.4)
window(w, "back", 2.6, 1.4)
window(w, "back", 4.4, 1.4)
window(w, "left", -6.2, 1.4)
window(w, "left", -3.6, 1.4)
window(w, "right", -6.9, 1.4)
for x, s in ((HX0, -1), (HX1, 1)):  # Luke im Giebel
    B((min(x, x + s * 0.05), YM - 0.3, 4.3), (max(x, x + s * 0.05), YM + 0.3, 5.0), "fenster")
    B((min(x, x + s * 0.1), YM - 0.42, 4.18), (max(x, x + s * 0.1), YM + 0.42, 4.3), "eckstein")

# Rechts hinten ein Holzschuppen mit Pultdach; davor im Freien die Brennblase
SY0, SY1 = -2.95, -1.6
body.loft([[(HX1, y, 3.3), (9.75, y, 2.6), (9.75, y, 2.75), (HX1, y, 3.45)] for y in (SY0, SY1)],
          ["dach"] * 4, cap0="dach", cap1="dach")
for y in (SY0 + 0.15, SY1 - 0.15):
    B((9.42, y - 0.08, 0.1), (9.58, y + 0.08, 2.75), "holz_dunkel")
BX, BY = 8.45, -4.1
B((BX - 0.7, BY - 0.7, 0.1), (BX + 0.7, BY + 0.7, 0.8), "ziegel")             # Feuerkasten
B((BX - 0.3, BY - 0.74, 0.2), (BX + 0.3, BY - 0.68, 0.6), "glut")
B((BX - 0.36, BY - 0.76, 0.14), (BX + 0.36, BY - 0.7, 0.2), "eisen")
body.loft([[(BX + r * math.cos(math.pi / 8 + k * math.pi / 4), BY + r * math.sin(math.pi / 8 + k * math.pi / 4), z)
            for k in range(8)] for z, r in ((0.8, 0.5), (1.15, 0.66), (1.55, 0.6), (1.8, 0.32))],
          ["kupfer"] * 8, cap0="kupfer", cap1="kupfer")                          # Blase
body.prism((BX, BY, 2.15), "Z", 0.3, 0.35, 8, "kupfer", r1=0.12, phase=math.pi / 8)   # Helm
body.beam((BX, BY - 0.05, 2.45), (BX + 0.12, -5.9, 1.62), 0.05, "kupfer")       # Geistrohr
barrel((BX + 0.12, -6.0, 0.85), "Z", 0.5, 0.75)                                # Kuehlfass
body.beam((BX + 0.12, -6.52, 0.35), (BX + 0.12, -6.78, 0.35), 0.03, "kupfer")  # Auslauf
body.prism((BX + 0.12, -6.88, 0.25), "Z", 0.17, 0.12, 8, "holz", r1=0.2)
for i, z in enumerate((0.25, 0.55, 0.85)):                                     # Holz fuer das Feuer
    for j in range(4 - i // 2):
        body.prism((7.95 + j * 0.3 + (0.15 if i % 2 else 0.0), -2.2, z), "Y", 0.14, 0.5, 5, "holz")

# Fasslager vorn rechts: drei liegende Faesser, zwei darueber, auf zwei Kanthoelzern
for y in (-8.65, -7.65):
    B((7.5, y - 0.08, 0.1), (9.75, y + 0.08, 0.27), "holz_dunkel")
for x in (7.92, 8.7, 9.37):
    barrel((x, -8.15, 0.65), "Y", 0.38, 0.47)
for x in (8.31, 9.03):
    barrel((x, -8.15, 1.3), "Y", 0.38, 0.47)
for x, y in ((6.3, -8.55), (5.8, -9.2)):
    barrel((x, y, 0.55), "Z", 0.34, 0.45, hoops=False)

# Links: Kisten und Zuckersaecke
B((0.45, -6.2, 0.1), (1.25, -5.4, 0.8), "kiste")
B((0.5, -5.3, 0.1), (1.2, -4.6, 0.7), "kiste")
B((0.55, -6.05, 0.8), (1.15, -5.5, 1.3), "kiste")
for x, y, z in ((0.85, -4.0, 0.1), (0.85, -3.45, 0.1), (0.85, -3.72, 0.55), (0.9, -2.9, 0.1)):
    body.frustum((x, y, z), (0.24, 0.28), (x, y, z + 0.45), (0.14, 0.17), "sack")

root = empty("distillery", (0, 0, 0), col)
body.finish("haus", (0, 0, 0), col, root)

# --- Deckel auf dem Helm und Dampfwoelkchen (Clip "spiel") ------------------------------------------------------
material("dampf", "#f4f2ee")
p = Part()
p.prism((BX, BY, 2.53), "Z", 0.18, 0.03, 8, "kupfer")
p.prism((BX, BY, 2.61), "Z", 0.06, 0.05, 6, "eisen")
deckel = p.finish("deckel", (BX, BY, 2.5), col, root)

SX, SY, SZ = BX, BY, 2.42      # Woelkchen warten winzig im Helm


def puff(part, r, seed):
    """Rundliches Woelkchen um (SX, SY, SZ): Spitze unten, zwei versetzte 5-Ecke, Spitze oben (20 Dreiecke)."""
    rr = random.Random(seed)
    bm = part.bm
    rings = []
    for z, f, ph in ((-0.35, 0.95, 0.0), (0.3, 0.85, 0.6)):
        ring = []
        for k in range(5):
            a = ph + 2 * math.pi * k / 5
            q = r * f * rr.uniform(0.85, 1.1)
            ring.append(bm.verts.new((SX + q * math.cos(a), SY + q * math.sin(a), SZ + z * r)))
        rings.append(ring)
    bot, top = bm.verts.new((SX, SY, SZ - 0.85 * r)), bm.verts.new((SX, SY + 0.1 * r, SZ + 0.9 * r))
    mi = part._mi("dampf")
    for k in range(5):
        j = (k + 1) % 5
        lo, hi = rings
        for f in ((lo[j], lo[k], bot), (lo[k], lo[j], hi[j]), (lo[k], hi[j], hi[k]), (hi[k], hi[j], top)):
            bm.faces.new(f).material_index = mi


PUFFS = ((0.5, 0.34, 1.0), (0.56, 0.34, 0.8), (0.62, 0.34, 1.1))   # (Start, Lebensdauer, Groesse)
dampf = []
for i, (_, _, size) in enumerate(PUFFS):
    p = Part()
    puff(p, 0.42 * size, 90 + i)
    dampf.append(p.finish("dampf.%d" % i, (SX, SY, SZ), col, root))


def win(ph, a, b):
    return min(1.0, max(0.0, (ph - a) / (b - a)))


def ease(t):
    return t * t * (3 - 2 * t)


def hump(ph, a, b):
    return math.sin(math.pi * win(ph, a, b))


def rattle(ph):
    """Im Fenster 0.3..0.5 jedes zweite Bild oben: der Deckel klappert."""
    f = int(round(ph * 48))
    return 1.0 if 0.3 <= ph <= 0.5 and f % 2 else 0.0


def life(ph, start, dur):
    t = (ph - start) % 1.0
    return t / dur if t < dur else None


def puff_tracks(ob, start, dur):
    def off(axis):
        def f(ph):
            t = life(ph, start, dur)
            if t is None:
                return 0.0
            return (0.5 * t ** 1.3, -0.2 * t, 2.2 * (1 - (1 - t) ** 1.8))[axis]
        return f

    def scale(ph):
        t = life(ph, start, dur)
        return (0.05 if t is None else max(0.05, 1.3 * math.sin(math.pi * t) ** 0.6)) - 1.0
    return [(ob, "location", a, off(a)) for a in range(3)] + [(ob, "scale", a, scale) for a in range(3)]


tracks = [
    (deckel, "location", 2, lambda ph: 0.05 * rattle(ph) + 0.75 * hump(ph, 0.5, 0.62) + 0.08 * hump(ph, 0.62, 0.67)),
    (deckel, "rotation_euler", 0, lambda ph: math.radians(8) * (rattle(ph) * 2 - 1) * (0.3 <= ph <= 0.5)
     + math.radians(20) * hump(ph, 0.5, 0.62)),
    (deckel, "rotation_euler", 2, lambda ph: 2 * math.pi * ease(win(ph, 0.5, 0.62))),
]
for ob, (start, dur, _) in zip(dampf, PUFFS):
    tracks += puff_tracks(ob, start, dur)
animate("spiel", 48, tracks)
bpy.context.scene.frame_set(0)
