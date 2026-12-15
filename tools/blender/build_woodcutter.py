# Holzfaeller (2x2 Tiles = 10 x 10 m) fuer art/models/woodcutter.blend. Ausfuehren in Blender mit geoeffneter
# woodcutter.blend, z.B. ueber das Blender-MCP:  exec(open("tools/blender/build_woodcutter.py").read(), {"__name__": "build"})
#
# Weiterentwicklung des parts-Modells aus models.json (gleiche Aufteilung): Blockhuette hinten links mit Satteldach
# (First entlang x), Tuer vorn, Fenster zur +x-Seite; rechts hinten ein Brennholzstapel, rechts vorn der Hackklotz
# mit Axt. Dazu ein Saegebock mit Stamm vorn links und zwei gefaellte Staemme rechts. Umlauf "saegen" (drive work):
# die Buegelsaege auf dem Saegebock faehrt hin und her. Umlauf "spiel" (drive time): ein Eichhoernchen huepft auf
# dem gefaellten Stamm hin und her, macht Maennchen und schlaegt mit dem Schwanz.
#
# Gebaeude-Konvention: der Footprint liegt bei x in [0, W], y in [-H, 0]; die Vorderseite (Tuer) zeigt nach -y.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "woodcutter"
col = kit["fresh_collection"]("modell")
COLORS = {
    "gras": "#7f9a4e", "hof": "#8f7a55", "balken": "#b0855a", "hirnholz": "#c9a06a", "giebel": "#8a6540",
    "dach": "#5b4636", "holz_dunkel": "#5c4230", "tuer": "#3e2a1a", "glas": "#6f8fb0", "laden": "#5a6a40",
    "stein": "#8a8478", "rinde": "#7a5a3a", "scheit": "#a3763f", "scheit_dunkel": "#8f6636", "eisen": "#3a3632",
    "spaene": "#b89868", "fell": "#b5562a", "fell_hell": "#e0b080",
}
for name, hexc in COLORS.items():
    material(name, hexc)

body = Part()
B = body.box


def log(c, axis, r, half, bark="balken", grain="hirnholz", n=6, phase=math.pi / 6):
    """Rundholz entlang der Achse: Mantel in Rinde, beide Enden zeigen Hirnholz."""
    rings = []
    for s in (-1, 1):
        ring = []
        for k in range(n):
            a = phase + 2 * math.pi * k / n
            if axis == "X":
                ring.append((c[0] + s * half, c[1] + r * math.cos(a), c[2] + r * math.sin(a)))
            elif axis == "Y":
                ring.append((c[0] + r * math.cos(a), c[1] + s * half, c[2] + r * math.sin(a)))
            else:
                ring.append((c[0] + r * math.cos(a), c[1] + r * math.sin(a), c[2] + s * half))
        rings.append(ring)
    body.loft(rings, [bark] * n, cap0=grain, cap1=grain)


def roof(x0, x1, ye0, ye1, ze, zr, t, mat):
    """Satteldach als zwei Platten (Dicke t, lotrecht gemessen), First entlang x ueber der Mitte von ye0..ye1."""
    ym = (ye0 + ye1) / 2

    def ring(x):
        return [(x, ye0, ze), (x, ym, zr), (x, ye1, ze), (x, ye1, ze + t), (x, ym, zr + t), (x, ye0, ze + t)]
    body.loft([ring(x0), ring(x1)], [mat] * 6, cap0=mat, cap1=mat)


# Bodenplatte im Gelaende, festgetretener Arbeitsplatz rechts und vor dem Saegebock
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "gras")
B((6.7, -9.4, 0.1), (9.5, -4.2, 0.13), "hof")
B((0.6, -9.5, 0.1), (3.6, -7.4, 0.13), "hof")

# Blockhuette: Kern, darauf die Rundhoelzer (vorn/hinten und die Giebelseiten um eine halbe Lage versetzt), an den
# Ecken ueberstehend; Tuer und Fenster schneiden die Lagen.
XL, XR, YF, YB = 1.65, 6.1, -6.6, -2.15  # Mittellinien der Waende
R, STEP, N = 0.17, 0.32, 8
OVER = 0.35
B((XL, YF, 0.0), (XR, YB, 2.6), "balken")
OPEN = {
    "front": [(3.25, 4.5, 0.0, 1.92), (2.05, 2.85, 1.0, 1.75)],  # Tuer, kleines Fenster links daneben
    "back": [],
    "left": [],
    "right": [(-4.85, -3.85, 0.95, 1.9)],  # Fenster zur +x-Seite
}


def course(wall, z):
    if wall in ("front", "back"):
        a0, a1, fixed = XL - OVER, XR + OVER, YF if wall == "front" else YB
    else:
        a0, a1, fixed = YF - OVER, YB + OVER, XL if wall == "left" else XR
    segs = [(a0, a1)]
    for p0, p1, z0, z1 in OPEN[wall]:
        if z + R * 0.5 > z0 and z - R * 0.5 < z1:
            nxt = []
            for s0, s1 in segs:
                if s1 <= p0 or s0 >= p1:
                    nxt.append((s0, s1))
                    continue
                if s0 < p0:
                    nxt.append((s0, p0))
                if s1 > p1:
                    nxt.append((p1, s1))
            segs = nxt
    for s0, s1 in segs:
        if wall in ("front", "back"):
            log(((s0 + s1) / 2, fixed, z), "X", R, (s1 - s0) / 2)
        else:
            log((fixed, (s0 + s1) / 2, z), "Y", R, (s1 - s0) / 2)


for k in range(N):
    z = R + STEP * k
    course("front", z)
    course("back", z)
    course("left", z + STEP / 2)
    course("right", z + STEP / 2)

# Tuer mit Rahmen, Querleisten und Trittstufe
B((3.25, YF - 0.08, 0.0), (4.5, YF + 0.02, 1.92), "tuer")
for x0, x1 in ((3.1, 3.27), (4.48, 4.65)):
    B((x0, YF - 0.22, 0.0), (x1, YF + 0.05, 2.0), "holz_dunkel")
B((3.1, YF - 0.22, 1.92), (4.65, YF + 0.05, 2.08), "holz_dunkel")
for z in (0.4, 1.45):
    B((3.3, YF - 0.12, z), (4.45, YF - 0.06, z + 0.12), "holz_dunkel")
log((3.875, YF - 0.45, 0.12), "X", 0.14, 0.75, bark="rinde")


def window(wall, p0, p1, z0, z1):
    if wall == "front":
        B((p0, YF - 0.05, z0), (p1, YF + 0.02, z1), "glas")
        B(((p0 + p1) / 2 - 0.03, YF - 0.09, z0), ((p0 + p1) / 2 + 0.03, YF, z1), "holz_dunkel")
        B((p0 - 0.1, YF - 0.25, z0 - 0.08), (p1 + 0.1, YF, z0), "holz_dunkel")
        B((p0 - 0.1, YF - 0.25, z1), (p1 + 0.1, YF, z1 + 0.08), "holz_dunkel")
        B((p0 - (p1 - p0) / 2 - 0.02, YF - 0.27, z0), (p0 - 0.02, YF - 0.2, z1), "laden")
        B((p1 + 0.02, YF - 0.27, z0), (p1 + (p1 - p0) / 2 + 0.02, YF - 0.2, z1), "laden")
    else:  # rechte Wand (+x)
        B((XR - 0.02, p0, z0), (XR + 0.05, p1, z1), "glas")
        B((XR, (p0 + p1) / 2 - 0.03, z0), (XR + 0.09, (p0 + p1) / 2 + 0.03, z1), "holz_dunkel")
        B((XR, p0, (z0 + z1) / 2 - 0.03), (XR + 0.09, p1, (z0 + z1) / 2 + 0.03), "holz_dunkel")
        B((XR, p0 - 0.1, z0 - 0.08), (XR + 0.25, p1 + 0.1, z0), "holz_dunkel")
        B((XR, p0 - 0.1, z1), (XR + 0.25, p1 + 0.1, z1 + 0.08), "holz_dunkel")
        B((XR + 0.2, p0 - (p1 - p0) / 2 - 0.02, z0), (XR + 0.27, p0 - 0.02, z1), "laden")
        B((XR + 0.2, p1 + 0.02, z0), (XR + 0.27, p1 + (p1 - p0) / 2 + 0.02, z1), "laden")


window("front", 2.05, 2.85, 1.0, 1.75)
window("right", -4.85, -3.85, 0.95, 1.9)

# Dachstuhl: Giebeldreiecke aus Brettern, Pfetten (Rundholz) unter den Traufen und am First, Dach mit Ueberstand,
# Firstbrett; Schornstein aus Bruchstein im hinteren Dach
ZE, ZR, YE0, YE1 = 2.35, 4.75, -7.25, -1.5
SLOPE = (ZR - ZE) / ((YE1 - YE0) / 2)
body.gable(XL, YF, XR, YB, 2.58, 2.58 + SLOPE * (YB - YF) / 2, "giebel", along="X")
for y, z in ((YF, 2.75), (YB, 2.75), ((YF + YB) / 2, ZR - 0.2)):
    log(((XL + XR) / 2, y, z), "X", 0.15, (XR - XL) / 2 + 0.75)
roof(1.0, 6.75, YE0, YE1, ZE, ZR, 0.18, "dach")
B((0.98, -4.48, ZR + 0.08), (6.77, -4.27, ZR + 0.28), "holz_dunkel")
B((2.2, -3.4, 2.6), (2.85, -2.75, 5.3), "stein")
B((2.12, -3.48, 5.15), (2.93, -2.67, 5.35), "stein")

# Brennholzstapel hinten rechts: Scheite quer (Hirnholz nach vorn), zwischen Pfaehlen, auf zwei Unterlegern
for x in (7.5, 8.7):
    B((x - 0.06, -3.9, 0.1), (x + 0.06, -2.2, 0.22), "holz_dunkel")
for x in (7.13, 9.08):
    for y in (-3.7, -2.4):
        B((x - 0.06, y - 0.06, 0.1), (x + 0.06, y + 0.06, 1.55), "holz_dunkel")
for row, (n, x0) in enumerate(((6, 7.38), (5, 7.52), (5, 7.38), (4, 7.52))):
    for i in range(n):
        mat = "scheit" if (i + row) % 2 == 0 else "scheit_dunkel"
        log((x0 + i * 0.29, -3.05, 0.36 + row * 0.27), "Y", 0.15, 0.75, bark=mat, phase=0.0)

# Hackklotz mit Axt, gespaltene Scheite und Spaene drumherum
body.prism((8.0, -6.5, 0.13 + 0.36), "Z", 0.42, 0.36, 8, "rinde", r1=0.38)
body.prism((8.0, -6.5, 0.86), "Z", 0.38, 0.01, 8, "hirnholz")
body.beam((8.05, -6.45, 0.86), (8.45, -6.12, 1.55), 0.035, "holz_dunkel")  # Stiel schraeg nach hinten rechts
B((7.92, -6.6, 0.8), (8.15, -6.48, 0.98), "eisen")                       # Klinge steckt im Klotz
for x, y, rz in ((7.35, -7.15, 0.4), (7.6, -7.45, 1.2), (8.65, -7.1, 2.1), (8.45, -5.85, 0.9)):
    c, s = math.cos(rz), math.sin(rz)
    body.loft([[(x + c * dx - s * dy, y + s * dx + c * dy, z) for dx, dy in ((-0.28, -0.07), (0.28, -0.07),
                                                                            (0.28, 0.07), (-0.28, 0.07))]
               for z in (0.13, 0.25)], ["scheit"] * 4, cap0="hirnholz", cap1="scheit")
for x, y in ((7.3, -6.0), (8.7, -6.8), (7.9, -7.6)):
    B((x - 0.2, y - 0.15, 0.13), (x + 0.2, y + 0.15, 0.16), "spaene")

# Zwei gefaellte Staemme auf Unterlegern rechts in der Mitte
for x in (7.2, 9.0):
    B((x - 0.1, -5.6, 0.13), (x + 0.1, -4.4, 0.28), "holz_dunkel")
log((8.1, -4.75, 0.5), "X", 0.23, 1.35, bark="rinde")
log((8.05, -5.25, 0.5), "X", 0.21, 1.3, bark="rinde")

# Saegebock vorn links: zwei Boecke (Kreuze), darauf ein Stamm
for x in (1.25, 2.85):
    for s in (-1, 1):
        body.loft([[(x + dx, -8.4 + s * 0.42 + dy, 0.13) for dx, dy in ((-0.05, -0.05), (0.05, -0.05), (0.05, 0.05), (-0.05, 0.05))],
                   [(x + dx, -8.4 - s * 0.2 + dy, 1.15) for dx, dy in ((-0.05, -0.05), (0.05, -0.05), (0.05, 0.05), (-0.05, 0.05))]],
                  ["holz_dunkel"] * 4, cap0="holz_dunkel", cap1="holz_dunkel")
    B((x - 0.06, -8.65, 0.45), (x + 0.06, -8.15, 0.53), "holz_dunkel")
log((2.05, -8.4, 1.0), "X", 0.2, 1.25, bark="rinde")
B((2.05 - 0.02, -8.62, 0.13), (2.05 + 0.25, -8.18, 0.17), "spaene")      # Saegemehl unter dem Schnitt

root = empty("woodcutter", (0, 0, 0), col)
body.finish("haus", (0, 0, 0), col, root)

# Buegelsaege im Schnitt quer zum Stamm: Blatt, Buegel aus drei Stuecken, Griff
p = Part()
SX, SY, SZ = 2.15, -8.4, 1.12
p.box((SX - 0.012, SY - 0.55, SZ - 0.05), (SX + 0.012, SY + 0.55, SZ + 0.03), "eisen")
p.beam((SX, SY - 0.55, SZ - 0.04), (SX, SY - 0.42, SZ + 0.5), 0.025, "holz_dunkel")
p.beam((SX, SY + 0.55, SZ - 0.04), (SX, SY + 0.42, SZ + 0.5), 0.025, "holz_dunkel")
p.box((SX - 0.025, SY - 0.45, SZ + 0.47), (SX + 0.025, SY + 0.45, SZ + 0.53), "holz_dunkel")
p.box((SX - 0.03, SY - 0.75, SZ - 0.06), (SX + 0.03, SY - 0.55, SZ + 0.04), "holz_dunkel")
saw = p.finish("saege", (SX, SY, SZ), col, root)

# Eichhoernchen auf dem vorderen gefaellten Stamm (ueberzeichnet gross): Rumpf mit Kopf und Ohren, der buschige
# Schwanz ist ein eigenes Kind und wedelt. Gebaut mit Blick nach +x, Fuesse bei z = 0.
SQ = 1.4  # Ueberzeichnung


def sq(v):
    return tuple(c * SQ for c in v)


p = Part()
p.frustum(sq((-0.17, 0, 0.17)), sq((0.09, 0.1)), sq((0.12, 0, 0.2)), sq((0.07, 0.08)), "fell", axis="X")
p.box(sq((0.1, -0.065, 0.2)), sq((0.26, 0.065, 0.33)), "fell")
p.box(sq((0.255, -0.02, 0.24)), sq((0.28, 0.02, 0.27)), "holz_dunkel")          # Nase
for yy in (-0.045, 0.045):
    p.frustum(sq((0.15, yy, 0.32)), sq((0.025, 0.02)), sq((0.14, yy, 0.42)), sq((0.008, 0.008)), "fell")
p.box(sq((0.12, -0.05, 0.0)), sq((0.2, 0.05, 0.08)), "fell_hell")             # Vorderpfoten
SQX, SQY, SQZ = 7.25, -4.75, 0.72
squirrel = p.finish("eichhoernchen", (0, 0, 0), col, root)
squirrel.location = (SQX, SQY, SQZ)
squirrel["pivot"] = [SQX, SQY, SQZ]
p = Part()
p.frustum(sq((-0.16, 0, 0.14)), sq((0.06, 0.06)), sq((-0.34, 0, 0.45)), sq((0.11, 0.09)), "fell")
p.frustum(sq((-0.34, 0, 0.45)), sq((0.11, 0.09)), sq((-0.22, 0, 0.7)), sq((0.07, 0.06)), "fell")
p.frustum(sq((-0.22, 0, 0.7)), sq((0.07, 0.06)), sq((-0.12, 0, 0.66)), sq((0.03, 0.03)), "fell_hell")
tail = p.finish("schwanz", (0, 0, 0), col, squirrel)
tail.location = sq((-0.16, 0, 0.14))
for v in tail.data.vertices:  # Ecken relativ zum Drehpunkt an der Schwanzwurzel
    v.co.x -= -0.16 * SQ
    v.co.z -= 0.14 * SQ

tau = 2 * math.pi


def ease(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def keys(ph, ks):
    """Weicher Verlauf durch (phase, wert)-Paare."""
    if ph <= ks[0][0]:
        return ks[0][1]
    for (t0, v0), (t1, v1) in zip(ks, ks[1:]):
        if ph <= t1:
            return v0 + (v1 - v0) * ease((ph - t0) / (t1 - t0))
    return ks[-1][1]


HOPS = [(0.16, 0.42, 7.25, 8.55), (0.64, 0.88, 8.55, 7.25)]  # (von, bis, x von, x nach), je drei Spruenge


def sq_x(ph):
    for t0, t1, x0, x1 in HOPS:
        if t0 <= ph <= t1:
            return x0 + (x1 - x0) * (ph - t0) / (t1 - t0)
    return 8.55 if HOPS[0][1] < ph < HOPS[1][0] else 7.25


def sq_z(ph):
    for t0, t1, _, _ in HOPS:
        if t0 <= ph <= t1:
            return 0.32 * abs(math.sin(3 * math.pi * (ph - t0) / (t1 - t0)))
    return 0.0


# Umlauf "saegen" (48 Bilder, drive work): ein Zug hin und zurueck, dabei senkt sich die Saege kaum merklich
animate("saegen", 48, [
    (saw, "location", 1, lambda ph: 0.22 * math.sin(tau * ph)),
    (saw, "location", 2, lambda ph: -0.015 * (1 - math.cos(tau * ph))),
])
# Umlauf "spiel" (48 Bilder, drive time): das Eichhoernchen sitzt, macht Maennchen und schlaegt mit dem Schwanz,
# huepft den Stamm entlang, dreht um, macht wieder Maennchen und huepft zurueck
animate("spiel", 48, [
    (squirrel, "location", 0, lambda ph: sq_x(ph) - SQX),
    (squirrel, "location", 2, sq_z),
    (squirrel, "rotation_euler", 2, lambda ph: keys(ph, [(0.44, 0.0), (0.52, math.pi), (0.9, math.pi), (0.98, tau)])),
    (squirrel, "rotation_euler", 1, lambda ph: keys(ph, [(0.02, 0.0), (0.05, -0.45), (0.12, -0.45), (0.15, 0.0),
                                                          (0.52, 0.0), (0.55, -0.45), (0.61, -0.45), (0.64, 0.0)])),
    (tail, "rotation_euler", 1, lambda ph: (0.12 + 0.3 * keys(ph, [(0.02, 0.0), (0.05, 1.0), (0.13, 1.0), (0.16, 0.0),
                                                                     (0.52, 0.0), (0.55, 1.0), (0.62, 1.0), (0.65, 0.0)]))
     * math.sin(tau * 12 * ph)),
])
bpy.context.scene.frame_set(0)
