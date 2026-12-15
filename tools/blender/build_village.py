# Eingeborenendorf (3x3 Tiles = 15 x 15 m) fuer art/models/village.blend; ein Modell fuer alle Dorf-Profile.
# Ausfuehren in Blender, z.B. ueber das Blender-MCP:  exec(open("tools/blender/build_village.py").read(), {"__name__": "build"})
#
# Aufbau wie das fruehere parts-Modell: drei Rundhuetten aus Lehm mit Strohkegel (gross hinten links, mittel rechts,
# klein vorn), dazwischen ein festgetretener Platz mit Feuerstelle, vorn rechts der Pfahl mit roter Spitze. Dazu:
# Kochgestell, Sitzstaemme, Trockengestell mit Fellen, Vorratsspeicher auf Stelzen, Beet, Einbaum, Toepfe, Buesche.
# Umlauf "wehen" (48 Bilder, im Spiel 6 s): der Wimpel am Pfahl weht, das Feuer flackert.
# Umlauf "spiel" (48 Bilder, im Spiel 8 s): ein Hund vor der rechten Huette wedelt, jagt zweimal im Kreis seinem
# Schwanz nach, legt dann den Kopf schief und schaut zum Feuer.
#
# Gebaeude-Konvention: der Footprint liegt bei x in [0, 15], y in [-15, 0]; die Vorderseite zeigt nach -y (im Spiel +z).
import math
import os

import bpy
from mathutils import Vector

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "village"
col = kit["fresh_collection"]("modell")
COLORS = {
    "sand": "#c9b27a", "platz": "#b39a68", "lehm": "#a9843f", "stroh": "#c39a4a", "stroh_hell": "#b89f66",
    "stroh_dunkel": "#8a6a30", "holz": "#a07f52", "holz_dunkel": "#6a4a2a", "dunkel": "#2a2018", "rot": "#8a2a2a",
    "ocker": "#c8862a", "weiss": "#e8e0cc", "stein": "#8a8478", "asche": "#5a4a3a", "feuer": "#e0742a",
    "glut": "#f0c040", "ton": "#b0643a", "erde": "#7a5a3a", "laub": "#5f8a3a", "fell": "#b08a60", "seil": "#6a5030",
    "topf": "#3a3632", "hund": "#9a6a3a", "hund_hell": "#e8d8b8",
}
for name, hexc in COLORS.items():
    material(name, hexc)

ZS = 0.1  # Oberkante der Sandplatte
body = Part()
B = body.box


def rod(a, b, w, h, mat, up=(0, 0, 1), part=None):
    """Balken von a nach b mit rechteckigem Querschnitt: w quer zur Achse (senkrecht zu `up`), h senkrecht dazu."""
    p = part or body
    a, b = Vector(a), Vector(b)
    d = (b - a).normalized()
    s = d.cross(Vector(up))
    if s.length < 1e-6:
        s = d.cross(Vector((1, 0, 0)))
    s.normalize()
    u = s.cross(d).normalized()

    def ring(c):
        return [tuple(c + s * (w / 2) * i + u * (h / 2) * j) for i, j in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    p.loft([ring(a), ring(b)], [mat] * 4, cap0=mat, cap1=mat)


def cone(c, z0, z1, r0, r1, mat, n=12, phase=0.0):
    """Kegelstumpf um die senkrechte Achse durch c von z0 (Radius r0) bis z1 (Radius r1)."""
    body.prism((c[0], c[1], (z0 + z1) / 2), "Z", r0, (z1 - z0) / 2, n, mat, r1=r1, phase=phase)


def log(a, b, r, mat, z=ZS):
    """Liegender Stamm (Sechskant) von a nach b, Unterkante auf Hoehe z."""
    a, b = Vector((a[0], a[1], z + r)), Vector((b[0], b[1], z + r))
    s = (b - a).normalized().cross(Vector((0, 0, 1)))
    rings = [[tuple(c + s * r * math.cos(t) + Vector((0, 0, r * math.sin(t)))) for t in
              [2 * math.pi * k / 6 for k in range(6)]] for c in (a, b)]
    body.loft(rings, [mat] * 6, cap0=mat, cap1=mat)


def hut(cx, cy, rw, hw, rr, z0, z1, door_to, thatch, band="ocker"):
    """Rundhuette: Lehmwand (Radius rw, Hoehe hw) mit bemaltem Band, Tuer in Richtung door_to, Strohkegel von der
    Traufe z0 (Radius rr) bis zur Spitze z1, gebaucht in drei Lagen, mit Seilband, Schopf und Spitzstab."""
    n = 12
    ang = math.atan2(door_to[1] - cy, door_to[0] - cx)
    k = round((ang - math.pi / n) / (2 * math.pi / n))
    ang = math.pi / n + k * 2 * math.pi / n            # Tuer genau auf eine Wandflaeche
    cone((cx, cy), 0, hw, rw, rw * 0.96, "lehm")
    cone((cx, cy), 0.75, 1.0, rw * 0.99 + 0.03, rw * 0.985 + 0.03, band)
    cone((cx, cy), 0, 0.3, rw + 0.08, rw + 0.05, "erde")              # Sockel aus festgestampfter Erde
    nrm, tan = Vector((math.cos(ang), math.sin(ang), 0)), Vector((-math.sin(ang), math.cos(ang), 0))
    fc = Vector((cx, cy, 0)) + nrm * (rw * math.cos(math.pi / n) - 0.02)
    dh = min(1.75, hw - 0.25)
    rod(fc + Vector((0, 0, ZS)), fc + Vector((0, 0, dh)), 0.9, 0.2, "dunkel", up=nrm)
    for s in (-1, 1):
        p = fc + nrm * 0.06 + tan * s * 0.55
        rod(p + Vector((0, 0, ZS)), p + Vector((0, 0, dh + 0.1)), 0.14, 0.14, "holz_dunkel", up=nrm)
    p = fc + nrm * 0.06 + Vector((0, 0, dh + 0.12))
    rod(p - tan * 0.75, p + tan * 0.75, 0.16, 0.14, "holz_dunkel")
    # Strohdach: Traufwulst, zwei gebauchte Lagen, Seilband, Schopf, Spitzstab
    h = z1 - z0
    za, zb = z0 + 0.3, z0 + h * 0.55
    ra, rb = rr, rr * 0.5
    cone((cx, cy), z0 - 0.15, za, rr + 0.05, ra, thatch)
    cone((cx, cy), za, zb, ra, rb, thatch, phase=math.pi / n)
    cone((cx, cy), zb, z1, rb, 0.18, thatch)
    zm = za + (zb - za) * 0.62
    rm = ra + (rb - ra) * 0.62
    sl = (ra - rb) / (zb - za)
    cone((cx, cy), zm - 0.12, zm + 0.12, rm + 0.12 * sl + 0.05, rm - 0.12 * sl + 0.05, "stroh_dunkel", phase=math.pi / n)
    cone((cx, cy), z1 - 0.35, z1 + 0.3, 0.3, 0.08, "stroh_dunkel", n=6)
    body.prism((cx, cy, z1 + 0.65), "Z", 0.05, 0.4, 4, "holz_dunkel")
    return ang


# Sandplatte im Gelaende, festgetretener Dorfplatz um die Feuerstelle
B((0.25, -14.75, -1.25), (14.75, -0.25, ZS), "sand")
FX, FY = 7.75, -7.75
cone((FX, FY), ZS - 0.05, ZS + 0.03, 3.1, 3.0, "platz", n=14)

# Huetten: gross hinten links, mittel rechts, klein vorn (Tueren zum Platz)
hut(4.25, -4.5, 2.1, 2.5, 2.8, 2.3, 6.1, (FX, FY), "stroh")
hut(10.5, -5.5, 1.9, 2.3, 2.5, 2.1, 5.5, (FX, FY), "stroh", band="rot")
hut(6.25, -10.75, 1.8, 2.2, 2.4, 2.0, 5.2, (9.0, -9.2), "stroh_hell", band="weiss")

# Feuerstelle: Steinring, Asche, Scheite; Kochgestell mit Topf; Sitzstaemme
for k in range(9):
    a = 2 * math.pi * k / 9
    body.prism((FX + 0.62 * math.cos(a), FY + 0.62 * math.sin(a), ZS + 0.1), "Z", 0.17, 0.12, 5, "stein",
               r1=0.11, phase=a)
cone((FX, FY), ZS, ZS + 0.07, 0.5, 0.45, "asche", n=8)
for a in (0.3, 2.4, 4.4):
    d = Vector((math.cos(a), math.sin(a), 0))
    rod(Vector((FX, FY, ZS + 0.35)) - d * 0.05, Vector((FX, FY, ZS + 0.12)) + d * 0.55, 0.11, 0.11, "holz_dunkel")
TOP = Vector((FX, FY, 2.15))
for a in (0.9, 3.0, 5.1):
    rod(Vector((FX + 1.0 * math.cos(a), FY + 1.0 * math.sin(a), ZS)), TOP + Vector((0, 0, 0.1)), 0.07, 0.07, "holz")
rod(TOP, TOP - Vector((0, 0, 0.45)), 0.02, 0.02, "seil")
body.prism((FX, FY, 1.53), "Z", 0.21, 0.17, 8, "topf", r1=0.17)
log((5.95, -6.4), (6.4, -8.6), 0.2, "holz")                                         # Sitzstaemme
log((9.3, -8.9), (7.6, -9.7), 0.2, "holz")

# Pfahl vorn rechts: geschnitzte Lagen, Fluegel, Schnabel, rote Spitze; der Wimpel ist ein eigener Teil
PX, PY = 11.8, -11.8
cone((PX, PY), 0, 0.3, 0.55, 0.45, "stein", n=8)
cone((PX, PY), 0.3, 1.6, 0.34, 0.3, "holz", n=8)
cone((PX, PY), 1.6, 2.5, 0.38, 0.36, "ocker", n=8)
cone((PX, PY), 2.5, 3.6, 0.32, 0.3, "holz", n=8)
cone((PX, PY), 3.6, 4.4, 0.36, 0.3, "rot", n=8)
for z, m in ((2.05, "weiss"), (3.05, "weiss"), (0.95, "dunkel")):                # Augen nach vorn
    for s in (-1, 1):
        B((PX + s * 0.14 - 0.07, PY - 0.39, z), (PX + s * 0.14 + 0.07, PY - 0.3, z + 0.12), m)
body.frustum((PX, PY - 0.3, 2.85), (0.12, 0.1), (PX, PY - 0.75, 2.75), (0.02, 0.03), "ocker", axis="Y")
B((PX - 1.25, PY - 0.08, 3.45), (PX + 1.25, PY + 0.08, 3.6), "rot")               # Fluegel
for s in (-1, 1):
    body.frustum((PX + s * 0.8, PY, 3.6), (0.45, 0.08), (PX + s * 1.0, PY, 3.95), (0.25, 0.06), "ocker")
body.prism((PX, PY, 5.2), "Z", 0.06, 0.8, 6, "holz_dunkel", r1=0.04)            # Wimpelstange

# Trockengestell links vorn mit Fellen
for y in (-12.6, -9.4):
    B((1.5, y - 0.08, ZS), (1.66, y + 0.08, 2.05), "holz_dunkel")
B((1.46, -12.75, 1.9), (1.7, -9.25, 2.05), "holz")
for y0, y1, z0, m in ((-12.4, -11.5, 0.9, "fell"), (-11.3, -10.5, 1.1, "ocker"), (-10.3, -9.6, 0.8, "fell")):
    B((1.55, y0, z0), (1.61, y1, 1.9), m)

# Vorratsspeicher auf Stelzen hinten rechts, mit Leiter
SX, SY = 13.15, -1.95
for dx, dy in ((-0.6, -0.6), (0.6, -0.6), (-0.6, 0.6), (0.6, 0.6)):
    B((SX + dx - 0.07, SY + dy - 0.07, ZS), (SX + dx + 0.07, SY + dy + 0.07, 1.3), "holz_dunkel")
B((SX - 0.85, SY - 0.85, 1.2), (SX + 0.85, SY + 0.85, 1.35), "holz")
cone((SX, SY), 1.35, 2.5, 0.75, 0.7, "lehm", n=8)
cone((SX, SY), 2.35, 3.95, 1.15, 0.08, "stroh", n=8, phase=math.pi / 8)
B((SX - 0.3, SY - 0.75, 1.4), (SX + 0.3, SY - 0.68, 2.1), "dunkel")
for s in (-1, 1):
    rod((SX + s * 0.25, SY - 1.6, ZS), (SX + s * 0.25, SY - 0.9, 1.35), 0.06, 0.06, "holz", up=(0, 1, 0))
for t in (0.3, 0.55, 0.8):
    y, z = SY - 1.6 + 0.7 * t, ZS + (1.35 - ZS) * t
    B((SX - 0.28, y - 0.03, z - 0.03), (SX + 0.28, y + 0.03, z + 0.03), "holz")

# Beet hinter der grossen Huette, Maispflanzen
B((7.6, -2.35, 0.03), (11.2, -0.9, 0.17), "erde")
for i, x in enumerate((8.0, 8.6, 9.2, 9.8, 10.4, 11.0)):
    for y in (-2.0, -1.25):
        if (i + (y < -1.5)) % 2:
            continue
        body.prism((x, y, 0.75), "Z", 0.16, 0.6, 4, "laub", r1=0.02, phase=i * 0.7)

# Flechtzaun vor dem Beet, Brennholzstapel an der rechten Huette
for i in range(5):
    x = 7.4 + i * 0.95
    B((x - 0.06, -2.66, ZS - 0.05), (x + 0.06, -2.54, 1.0), "holz_dunkel")
for z in (0.35, 0.7):
    B((7.4, -2.63, z), (11.2, -2.57, z + 0.16), "stroh_dunkel")
for y, z in ((13.3, ZS), (13.72, ZS), (14.14, ZS), (13.51, ZS + 0.36), (13.93, ZS + 0.36)):
    log((y, -6.6), (y, -4.6), 0.19, "holz", z=z)
# Matten auf dem Platz, Speere am Trockengestell
B((5.6, -9.0, ZS), (6.6, -8.5, ZS + 0.06), "fell")
B((8.4, -6.3, ZS), (9.5, -5.75, ZS + 0.06), "ocker")
for k, y in enumerate((-8.45, -8.25, -8.05)):
    rod((1.15 + 0.25 * k, y, ZS), (1.5 + 0.06 * k, -9.27, 2.3 - 0.15 * k), 0.05, 0.05, "holz_dunkel")

# Einbaum vorn mit Paddel
body.loft([[(x, -13.85 + w * math.cos(t), ZS + 0.22 + d * math.sin(t)) for t in (0.0, 1.2, math.pi / 2, 1.94, math.pi)]
           for x, w, d in ((8.8, 0.02, 0.0), (9.4, 0.3, -0.2), (11.0, 0.38, -0.24), (12.6, 0.3, -0.2), (13.2, 0.02, 0.0))],
          ["holz_dunkel"] * 4 + ["holz"], cap0="holz_dunkel", cap1="holz_dunkel")
rod((9.4, -13.2, ZS + 0.04), (11.2, -13.05, ZS + 0.04), 0.06, 0.04, "holz")
B((11.2, -13.25, ZS), (11.8, -12.85, ZS + 0.06), "holz")

# Toepfe und Koerbe an den Huetten, Buesche am Rand
for x, y, r, h, m in ((2.5, -7.0, 0.26, 0.5, "ton"), (2.95, -7.35, 0.2, 0.36, "ton"), (12.3, -7.9, 0.3, 0.35, "stroh_dunkel"),
                      (12.8, -7.4, 0.24, 0.5, "ton"), (4.6, -13.4, 0.28, 0.3, "stroh_dunkel")):
    body.prism((x, y, ZS + h / 2), "Z", r, h / 2, 8, m, r1=r * 0.75)
for x, y, r in ((0.95, -1.05, 0.7), (14.0, -9.0, 0.65), (0.95, -14.0, 0.6), (3.0, -14.2, 0.5)):
    cone((x, y), ZS - 0.05, ZS + r * 0.9, r, r * 0.8, "laub", n=6)
    cone((x, y), ZS + r * 0.9, ZS + r * 1.6, r * 0.8, r * 0.2, "laub", n=6, phase=0.5)

root = empty("village", (0, 0, 0), col)
body.finish("dorf", (0, 0, 0), col, root)

# Feuer: zwei Flammenkegel, flackert (Drehpunkt am Boden der Glut)
p = Part()
p.prism((FX, FY, ZS + 0.55), "Z", 0.32, 0.45, 5, "feuer", r1=0.02)
p.prism((FX + 0.08, FY - 0.05, ZS + 0.4), "Z", 0.18, 0.32, 5, "glut", r1=0.02, phase=0.6)
fire = p.finish("feuer", (FX, FY, ZS + 0.1), col, root)

# Wimpel am Pfahl: zwei Glieder
p = Part()
p.frustum((PX + 0.04, PY, 5.65), (0.01, 0.3), (PX + 0.95, PY, 5.65), (0.01, 0.2), "rot", axis="X")
pen_a = p.finish("wimpel", (PX, PY, 5.65), col, root)
p = Part()
p.frustum((PX + 0.95, PY, 5.65), (0.01, 0.2), (PX + 1.85, PY, 5.65), (0.01, 0.03), "ocker", axis="X")
pen_b = p.finish("wimpel.ende", (PX + 0.95, PY, 5.65), col, pen_a)

# Hund (gut 1,5-fach, damit man ihn aus der Spielkamera sieht), schaut nach -y; Drehpunkt mitten unter dem Bauch
DX, DY = 10.2, -9.4


def D(x, y, z):
    return (DX + x, DY + y, ZS + z)


p = Part()
for x in (-0.12, 0.12):
    for y in (-0.25, 0.25):
        p.box(D(x - 0.045, y - 0.045, 0), D(x + 0.045, y + 0.045, 0.34), "hund")
p.box(D(-0.15, -0.34, 0.3), D(0.15, 0.34, 0.6), "hund")
p.box(D(-0.12, -0.37, 0.32), D(0.12, -0.2, 0.56), "hund_hell")
dog = p.finish("hund", D(0, 0, 0), col, root)
p = Part()
p.box(D(-0.13, -0.58, 0.55), D(0.13, -0.3, 0.83), "hund")
p.box(D(-0.075, -0.76, 0.56), D(0.075, -0.56, 0.69), "hund_hell")
p.box(D(-0.035, -0.79, 0.64), D(0.035, -0.75, 0.7), "dunkel")
for sx in (-1, 1):
    x0, x1 = sorted((sx * 0.1, sx * 0.17))
    p.box(D(x0, -0.46, 0.6), D(x1, -0.37, 0.87), "holz_dunkel")                    # Schlappohren
dog_head = p.finish("hund.kopf", D(0, -0.33, 0.62), col, dog)
p = Part()
p.beam(D(0, 0.32, 0.52), D(0, 0.56, 0.86), 0.04, "hund")
p.box(D(-0.035, 0.53, 0.82), D(0.035, 0.6, 0.9), "hund_hell")                    # helle Schwanzspitze
dog_tail = p.finish("hund.schwanz", D(0, 0.33, 0.54), col, dog)

tau = 2 * math.pi


def ease(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3 - 2 * t)


def seg(ph, a, b):
    return ease((ph - a) / (b - a))


def window(ph, a, b, edge=0.03):
    """1 in [a, b], weich ein- und ausgeblendet."""
    return seg(ph, a, a + edge) * (1 - seg(ph, b - edge, b))


animate("spiel", 48, [
    (dog_tail, "rotation_euler", 1, lambda ph: 0.75 * math.sin(tau * 12 * ph) * (window(ph, 0.02, 0.3) + window(ph, 0.66, 0.96))),
    (dog, "rotation_euler", 2, lambda ph: 2 * tau * seg(ph, 0.35, 0.6)),
    (dog, "location", 2, lambda ph: 0.08 * abs(math.sin(tau * 4 * (ph - 0.35) / 0.25)) if 0.35 < ph < 0.6 else 0.0),
    (dog_head, "rotation_euler", 1, lambda ph: 0.4 * math.sin(math.pi * (ph - 0.66) / 0.14) if 0.66 < ph < 0.8 else 0.0),
    (dog_head, "rotation_euler", 2, lambda ph: -0.8 * window(ph, 0.06, 0.26, 0.06)),
])

animate("wehen", 48, [
    (pen_a, "rotation_euler", 2, lambda ph: math.radians(14) * math.sin(tau * 4 * ph)),
    (pen_b, "rotation_euler", 2, lambda ph: math.radians(30) * math.sin(tau * 4 * ph - 1.4)),
    (fire, "scale", 2, lambda ph: 0.22 * math.sin(tau * 6 * ph) + 0.1 * math.sin(tau * 11 * ph + 0.7)),
    (fire, "rotation_euler", 2, lambda ph: math.radians(25) * math.sin(tau * 3 * ph)),
])
bpy.context.scene.frame_set(0)
