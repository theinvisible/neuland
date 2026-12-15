# Baeckerei (2x2 Tiles = 10 x 10 m) fuer art/models/bakery.blend. Ausfuehren in Blender:
#   exec(open("tools/blender/build_bakery.py").read(), {"__name__": "build"})
#
# Konvention wie beim Kontor: Footprint x in [0, W], y in [-H, 0], die Vorderseite zeigt nach -y (im Spiel +z).
# Verputztes Haus nach dem heutigen Koerper-Modell: Satteldach (First entlang x) mit Gaube nach vorn, rechts hinten
# der grosse Ofenschornstein, dahinter der gemauerte Backofen mit Tonnengewoelbe. Vorn Tuer, Schaufenster mit
# Broten in der Auslage und am Ausleger links die goldene Brezel als Ladenschild. Rechts das Ofenholz unter einem
# Pultdach mit Hackklotz, links Mehlsaecke und ein Fass.
#
# Animation "schwingen" (48 Bilder): die Brezel schwingt am Ausleger (drive time in models.json).
# Animation "spiel" (48 Bilder, drive time): drei Rauchwoelkchen kurz hintereinander aus dem Ofenschornstein, dann Ruhe.
import math
import os
import random

import bpy
from mathutils import Vector

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "bakery"
col = kit["fresh_collection"]("modell")
COLORS = {
    "sand": "#b9a67a", "pflaster": "#b09870", "sockel": "#9a8a70", "putz": "#e8ceaa", "putz_giebel": "#c4a682",
    "dach": "#8c5a3c", "first": "#5c3a28", "ziegel": "#6a5a4a", "ziegel_dunkel": "#3a3028", "ofen": "#9a6448",
    "holz": "#a07f52", "holz_dunkel": "#5c4230", "tuer": "#5a3b25", "glas": "#6f8fb0", "laden": "#4f6a4a",
    "brot": "#b87a3a", "gold": "#d9a441", "eisen": "#3a3632", "scheit": "#8a6238", "sack": "#e0d6bc",
    "fass": "#8a6238",
}
for name, hexc in COLORS.items():
    material(name, hexc)

rng = random.Random(1602)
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


def window(wbox, wall, pc, zb, w=0.75, h=1.0, shutters=True):
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.03, zb, zb + h, "glas")
    wbox(wall, pc - 0.03, pc + 0.03, -0.02, 0.07, zb, zb + h, "holz_dunkel")
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.07, zb + h * 0.5 - 0.03, zb + h * 0.5 + 0.03, "holz_dunkel")
    wbox(wall, pc - w / 2 - 0.1, pc + w / 2 + 0.1, -0.02, 0.12, zb - 0.1, zb, "sockel")   # Sohlbank
    if shutters:
        wbox(wall, pc - w / 2 - w * 0.5, pc - w / 2 - 0.03, 0, 0.06, zb, zb + h, "laden")
        wbox(wall, pc + w / 2 + 0.03, pc + w / 2 + w * 0.5, 0, 0.06, zb, zb + h, "laden")


def gable_roof(x0, x1, yf, yb, ze, zr, over, ox, t, end):
    """Satteldach mit First entlang x ueber den Waenden x0..x1, yf..yb (Traufe ze, First zr): Giebeldreiecke in der
    Wandflucht, zwei Dachplatten mit Ueberstand `over` an der Traufe und `ox` am Giebel, Firstbalken."""
    body.gable(x0, yf, x1, yb, ze, zr - 0.02, end, along="X", end=end)
    ym = (yf + yb) / 2
    k = (zr - ze) / (ym - yf)
    for ye in (yf - over, yb + over):
        ze2 = ze - over * k
        body.loft([[(x, ye, ze2), (x, ym, zr), (x, ym, zr + t), (x, ye, ze2 + t)] for x in (x0 - ox, x1 + ox)],
                  ["dach"] * 4, cap0="dach", cap1="dach")
    B((x0 - ox - 0.02, ym - 0.14, zr + t - 0.08), (x1 + ox + 0.02, ym + 0.14, zr + t + 0.1), "first")
    return k


# Gelaende-Sockel und Pflaster vor dem Laden
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "sand")
B((1.1, -9.6, 0.05), (7.6, -7.6, 0.15), "pflaster")

# Haus
HX0, HX1, HY0, HY1, EZ, RZ = 1.5, 7.6, -7.6, -2.4, 3.3, 5.8
B((HX0 - 0.06, HY0 - 0.06, 0.05), (HX1 + 0.06, HY1 + 0.06, 0.5), "sockel")
B((HX0, HY0, 0.05), (HX1, HY1, EZ), "putz")
K = gable_roof(HX0, HX1, HY0, HY1, EZ, RZ, 0.45, 0.4, 0.2, "putz_giebel")
for x in (HX0, HX1):  # Ecklisenen
    for y in (HY0, HY1):
        B((x - 0.1, y - 0.1, 0.5), (x + 0.1, y + 0.1, EZ), "putz_giebel")
w = wall_boxes(HX0, HX1, HY0, HY1)

# Vorn: Tuer mit Stufe und Oberlicht, Schaufenster mit Auslage
w("front", 2.5, 3.6, -0.03, 0.04, 0.5, 2.55, "tuer")
w("front", 2.38, 3.72, 0, 0.1, 2.55, 2.75, "holz_dunkel")
for p in (2.38, 3.6):
    w("front", p, p + 0.12, 0, 0.1, 0.5, 2.55, "holz_dunkel")
w("front", 2.75, 3.35, -0.03, 0.06, 1.7, 2.25, "glas")
B((2.35, -8.0, 0.1), (3.75, -7.6, 0.42), "sockel")
w("front", 4.2, 6.9, -0.02, 0.03, 0.95, 2.35, "glas")
w("front", 4.1, 7.0, 0, 0.1, 2.35, 2.5, "holz_dunkel")
for p in (4.1, 5.0, 5.95, 6.88):
    w("front", p, p + 0.12, 0, 0.08, 0.95, 2.35, "holz_dunkel")
w("front", 4.05, 7.05, 0, 0.42, 0.82, 0.95, "holz")          # Auslage
w("front", 4.15, 6.95, 0, 0.3, 0.5, 0.82, "holz_dunkel")
for i, x in enumerate((4.4, 4.85, 5.35, 5.85, 6.3, 6.7)):
    y = HY0 - 0.2 - (0.05 if i % 2 else 0.0)
    if i % 3 == 2:   # Laib
        body.prism((x, y, 1.03), "Z", 0.17, 0.08, 6, "brot", r1=0.1)
    else:            # Wecken, quer
        body.frustum((x, y, 0.95), (0.18, 0.1), (x, y, 1.12), (0.12, 0.05), "brot")
w("front", 4.0, 7.1, 0, 0.18, 2.58, 3.05, "gold")             # Ladenbrett
w("front", 4.08, 7.02, 0, 0.22, 2.64, 2.99, "holz_dunkel")

# Fenster an den Seiten und hinten
window(w, "left", -6.0, 1.2)
window(w, "left", -3.6, 1.2)
window(w, "right", -3.4, 1.2)
window(w, "back", 2.8, 1.2)
window(w, "back", 4.3, 1.2)

# Gaube auf der vorderen Dachflaeche
B((2.45, -7.2, 3.85), (3.75, -5.4, 5.0), "putz")
body.gable(2.25, -7.45, 3.95, -5.3, 4.95, 5.6, "dach", along="Y", end="putz_giebel")
g = wall_boxes(2.45, 3.75, -7.2, -5.4)
g("front", 2.8, 3.4, -0.02, 0.03, 4.1, 4.75, "glas")
g("front", 3.07, 3.13, -0.02, 0.06, 4.1, 4.75, "holz_dunkel")
g("front", 2.7, 3.5, -0.02, 0.1, 4.0, 4.1, "holz_dunkel")

# Ofenschornstein rechts hinten (durch die hintere Dachflaeche), oben auskragend
body.frustum((6.45, -3.0, 3.0), (0.6, 0.55), (6.45, -3.0, 7.0), (0.5, 0.46), "ziegel")
B((5.88, -3.57, 6.75), (7.02, -2.43, 6.95), "ziegel_dunkel")
B((5.82, -3.63, 6.95), (7.08, -2.37, 7.15), "ziegel_dunkel")
# Backofen hinter dem Haus: gemauerter Block mit Tonnengewoelbe, Aschentuer
B((4.85, HY1 - 0.05, 0.05), (7.35, -0.95, 1.55), "ofen")
body.prism((6.1, -1.65, 1.55), "X", 0.74, 1.25, 8, "ofen", phase=math.pi / 8)
B((5.75, -0.97, 0.45), (6.45, -0.88, 1.05), "eisen")

# Ofenholz rechts: Scheite vor der Wand, Pultdach auf zwei Pfosten, Hackklotz mit Beil
for row in range(4):
    for i in range(4):
        x = HX1 + 0.27 + i * 0.36 + (0.0 if row % 2 == 0 else 0.05)
        z = 0.27 + row * 0.33
        body.prism((x, -5.95, z), "Y", 0.17, 1.05 - 0.04 * (i % 2), 5, "scheit", phase=rng.uniform(0, 1.2))
for y in (-7.15, -4.75):
    B((9.3, y - 0.07, 0.1), (9.44, y + 0.07, 2.1), "holz_dunkel")
body.loft([[(HX1, y, 2.6), (9.6, y, 1.95), (9.6, y, 2.1), (HX1, y, 2.75)] for y in (-7.35, -4.55)],
          ["holz"] * 4, cap0="holz", cap1="holz")
body.prism((8.75, -8.3, 0.35), "Z", 0.3, 0.25, 7, "scheit")
body.beam((8.75, -8.3, 0.6), (8.95, -8.3, 1.05), 0.025, "holz")
B((8.6, -8.33, 0.55), (8.8, -8.27, 0.68), "eisen")

# Links: Mehlsaecke und ein Fass
for x, y, z in ((0.85, -6.7, 0.1), (0.9, -7.25, 0.1), (0.88, -6.98, 0.55), (0.85, -4.9, 0.1)):
    body.frustum((x, y, z), (0.22, 0.27), (x, y, z + 0.45), (0.13, 0.17), "sack")
body.prism((0.95, -4.1, 0.55), "Z", 0.32, 0.45, 8, "fass")
body.prism((0.95, -4.1, 0.55), "Z", 0.34, 0.04, 8, "eisen")

# Ausleger fuer die Brezel links vom Eingang
SX = 1.95
body.beam((SX, HY0, 2.72), (SX, -8.65, 2.72), 0.035, "eisen")
body.beam((SX, HY0, 2.2), (SX, -8.25, 2.69), 0.025, "eisen")
B((SX - 0.12, HY0 - 0.04, 2.1), (SX + 0.12, HY0, 2.8), "eisen")

root = empty("bakery", (0, 0, 0), col)
body.finish("haus", (0, 0, 0), col, root)

# --- Brezel: eigenes Objekt, haengt an zwei Staeben, Drehpunkt am Ausleger --------------------------------------
PZ = (SX, -8.4, 2.69)
br = Part()
CZ, S, YB = 2.0, 0.5, (-8.44, -8.36)


def seg(a, b, r, mat):
    """Gerades Stueck des Brezelstrangs in der x-z-Ebene von a nach b (u, v in Brezel-Einheiten), halbe Breite r."""
    pa = Vector((SX + a[0] * S, 0, CZ + a[1] * S))
    pb = Vector((SX + b[0] * S, 0, CZ + b[1] * S))
    d = (pb - pa).normalized()
    q = Vector((-d.z, 0, d.x)) * r
    pa, pb = pa - d * r * 0.8, pb + d * r * 0.8
    rings = [[(p.x, y, p.z) for p in (pa - q, pb - q, pb + q, pa + q)] for y in YB]
    br.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


PRETZEL = [(-0.18, -0.02), (0.22, 0.42), (0.45, 0.72), (0.78, 0.68), (0.93, 0.38), (0.82, 0.02), (0.5, -0.22),
           (0.0, -0.3), (-0.5, -0.22), (-0.82, 0.02), (-0.93, 0.38), (-0.78, 0.68), (-0.45, 0.72), (-0.22, 0.42),
           (0.18, -0.02)]
for a, b in zip(PRETZEL, PRETZEL[1:]):
    seg(a, b, 0.085, "gold")
for s in (-1, 1):  # Haltestaebe
    br.beam((SX + s * 0.27, -8.4, CZ + 0.7 * S), (SX + s * 0.27, -8.4, 2.7), 0.015, "eisen")
schild = br.finish("brezel", PZ, col, root)

animate("schwingen", 48, [(schild, "rotation_euler", 0, lambda ph: math.radians(7) * math.sin(2 * math.pi * 2 * ph))])

# --- Rauchwoelkchen aus dem Ofenschornstein (Clip "spiel", drive time): der Baecker legt nach -- drei dicke
# Woelkchen kurz hintereinander, sie steigen, treiben mit dem Wind nach +x, wachsen und vergehen oben; danach ist
# eine Weile Ruhe. In Ruhe sitzen sie winzig im Schornsteinkopf.
material("rauch", "#d8d4cc")
CHX, CHY, CHZ = 6.45, -3.0, 6.95


def puff(part, r, seed):
    """Rundliches Woelkchen um (CHX, CHY, CHZ): Spitze unten, zwei versetzte 5-Ecke, Spitze oben (20 Dreiecke)."""
    rr = random.Random(seed)
    bm = part.bm
    rings = []
    for z, f, ph in ((-0.35, 0.95, 0.0), (0.3, 0.85, 0.6)):
        ring = []
        for k in range(5):
            a = ph + 2 * math.pi * k / 5
            q = r * f * rr.uniform(0.85, 1.1)
            ring.append(bm.verts.new((CHX + q * math.cos(a), CHY + q * math.sin(a), CHZ + z * r)))
        rings.append(ring)
    bot, top = bm.verts.new((CHX, CHY, CHZ - 0.85 * r)), bm.verts.new((CHX + 0.1 * r, CHY, CHZ + 0.9 * r))
    mi = part._mi("rauch")
    for k in range(5):
        j = (k + 1) % 5
        lo, hi = rings
        for f in ((lo[j], lo[k], bot), (lo[k], lo[j], hi[j]), (lo[k], hi[j], hi[k]), (hi[k], hi[j], top)):
            bm.faces.new(f).material_index = mi


PUFFS = ((0.0, 0.62, 1.0), (0.11, 0.6, 0.8), (0.22, 0.6, 1.15))   # (Start, Lebensdauer, Groesse)
woelkchen = []
for i, (_, _, size) in enumerate(PUFFS):
    p = Part()
    puff(p, 0.7 * size, 60 + i)
    woelkchen.append(p.finish("rauch.%d" % i, (CHX, CHY, CHZ), col, root))


def life(ph, start, dur):
    t = (ph - start) % 1.0
    return t / dur if t < dur else None


def puff_tracks(ob, start, dur):
    def off(axis):
        def f(ph):
            t = life(ph, start, dur)
            if t is None:
                return 0.0
            return (1.6 * t ** 1.4, 0.3 * t, 3.6 * (1 - (1 - t) ** 1.7))[axis]
        return f

    def scale(ph):
        t = life(ph, start, dur)
        return (0.05 if t is None else max(0.05, 1.35 * math.sin(math.pi * t) ** 0.6)) - 1.0
    tr = [(ob, "location", a, off(a)) for a in range(3)]
    return tr + [(ob, "scale", a, scale) for a in range(3)]


tracks = []
for ob, (start, dur, _) in zip(woelkchen, PUFFS):
    tracks += puff_tracks(ob, start, dur)
animate("spiel", 48, tracks)
bpy.context.scene.frame_set(0)
