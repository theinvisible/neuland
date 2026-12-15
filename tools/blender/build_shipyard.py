# Kleine Werft (3x2 Tiles = 15 x 10 m) fuer art/models/shipyard.blend. Ausfuehren in Blender mit geoeffneter
# shipyard.blend, z.B. ueber das Blender-MCP:  exec(open("tools/blender/build_shipyard.py").read(), {"__name__": "build"})
#
# Weiterentwicklung des parts-Modells aus models.json, Ausrichtung unveraendert: links die Bretterhalle mit
# Satteldach (First entlang x) und offenem Tor zur +x-Seite; davor die Helling mit zwei Gleitbahnen, auf
# Pallkloetzen ein Rumpf im Bau (Kiel, Steven, Spanten, unten schon beplankt, seitlich abgestuetzt); vorn an der
# Hellingseite der Kran, dessen Ausleger ueber den Rumpf reicht. Dazu Stamm- und Bohlenstapel vorn, Teerkessel und
# Faesser hinten. Umlauf "wehen" (drive time): der Ausleger schwenkt ein wenig, die Last pendelt, die Flagge in
# Parteifarbe auf dem Giebel weht. Umlauf "spiel" (drive time): der Werfthund auf dem Bohlenstapel wedelt, jagt
# seinen Schwanz und springt bellend zur Last hoch.
#
# Gebaeude-Konvention: der Footprint liegt bei x in [0, W], y in [-H, 0]; die Vorderseite zeigt nach -y.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "shipyard"
col = kit["fresh_collection"]("modell")
COLORS = {
    "sand": "#c9b27a", "bretter": "#a08050", "leiste": "#7a6040", "dach": "#5c4630", "giebel": "#6a5238",
    "balken": "#4a3a2a", "holz": "#a07f52", "holz_hell": "#c09a68", "innen": "#2a2018", "tor": "#5a3b25",
    "glas": "#6f8fb0", "rumpf": "#9a6a3a", "spant": "#b08050", "kiel": "#5a3e24", "bahn": "#8a7050",
    "stamm": "#7a5a3a", "hirnholz": "#c9a06a", "eisen": "#3a3632", "teer": "#1e1a18", "stein": "#8a8478",
    "tau": "#b8a078", "fass": "#8a6238", "party": "#3060c0",
    "hund": "#c08850", "hund_hell": "#e0c49a", "hund_dunkel": "#6a4428",
}
for name, hexc in COLORS.items():
    material(name, hexc)

body = Part()
B = body.box


def bar(points, r, mat):
    """Balkenzug durch die Punkte (je Abschnitt ein Balken)."""
    for a, b in zip(points, points[1:]):
        body.beam(a, b, r, mat)


def log(c, axis, r, half, bark="stamm", grain="hirnholz", n=6):
    rings = []
    for s in (-1, 1):
        ring = []
        for k in range(n):
            a = math.pi / 6 + 2 * math.pi * k / n
            if axis == "X":
                ring.append((c[0] + s * half, c[1] + r * math.cos(a), c[2] + r * math.sin(a)))
            else:
                ring.append((c[0] + r * math.cos(a), c[1] + s * half, c[2] + r * math.sin(a)))
        rings.append(ring)
    body.loft(rings, [bark] * n, cap0=grain, cap1=grain)


# Bodenplatte (Sand)
B((0.25, -9.75, -1.25), (14.75, -0.25, 0.1), "sand")

# --- Halle ---------------------------------------------------------------------------------------------------
XL, XR, YF, YB, ZT = 1.0, 8.5, -8.5, -1.5, 4.5
B((XL - 0.1, YF - 0.1, 0.0), (XR + 0.1, YB + 0.1, 0.3), "balken")       # Schwelle
B((XL, YF, 0.3), (XR, YB, ZT), "bretter")
for x, y in ((XL, YF), (XR, YF), (XL, YB), (XR, YB)):
    B((x - 0.14, y - 0.14, 0.0), (x + 0.14, y + 0.14, ZT), "balken")
B((XL - 0.12, YF - 0.12, ZT - 0.22), (XR + 0.12, YB + 0.12, ZT), "balken")  # Rahm


def wbox(wall, p0, p1, o0, o1, z0, z1, mat):
    if wall == "front":
        B((p0, YF - o1, z0), (p1, YF - o0, z1), mat)
    elif wall == "back":
        B((p0, YB + o0, z0), (p1, YB + o1, z1), mat)
    elif wall == "left":
        B((XL - o1, p0, z0), (XL - o0, p1, z1), mat)
    else:
        B((XR + o0, p0, z0), (XR + o1, p1, z1), mat)


def posts(wall, p0, p1, n, skip=()):
    """Staender (Deckleisten) auf der Wand, ohne die Felder in skip."""
    for i in range(1, n):
        p = p0 + (p1 - p0) * i / n
        if not any(a - 0.1 < p < b + 0.1 for a, b in skip):
            wbox(wall, p - 0.07, p + 0.07, 0, 0.06, 0.3, ZT - 0.22, "leiste")


def window(wall, pc, z0=1.9, z1=3.1, w=1.1):
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.03, z0, z1, "glas")
    wbox(wall, pc - 0.03, pc + 0.03, -0.02, 0.07, z0, z1, "balken")
    wbox(wall, pc - w / 2, pc + w / 2, -0.02, 0.07, (z0 + z1) / 2 - 0.03, (z0 + z1) / 2 + 0.03, "balken")
    wbox(wall, pc - w / 2 - 0.1, pc + w / 2 + 0.1, 0, 0.12, z0 - 0.1, z0, "balken")
    wbox(wall, pc - w / 2 - 0.1, pc + w / 2 + 0.1, 0, 0.09, z1, z1 + 0.1, "balken")
    return (pc - w / 2 - 0.1, pc + w / 2 + 0.1)


wf = [window("front", 3.1), window("front", 5.0), (6.2, 7.3)]
posts("front", XL, XR, 8, wf)
posts("back", XL, XR, 8, [window("back", 3.1), window("back", 6.4)])
posts("left", YF, YB, 6, [window("left", -5.0)])
GATE = (-6.5, -3.5)
posts("right", YF, YB, 6, [GATE])
# Tuer vorn rechts
wbox("front", 6.3, 7.2, -0.03, 0.03, 0.3, 2.4, "tor")
wbox("front", 6.2, 7.3, 0, 0.1, 2.4, 2.52, "balken")
for p in (6.2, 7.2):
    wbox("front", p, p + 0.1, 0, 0.1, 0.0, 2.52, "balken")
# Tor zur +x-Seite: dunkle Oeffnung, Torrahmen, beide Fluegel aufgeschlagen an der Wand
wbox("right", GATE[0], GATE[1], -0.05, 0.01, 0.3, 3.4, "innen")
wbox("right", GATE[0] - 0.18, GATE[0], 0, 0.14, 0.0, 3.55, "balken")
wbox("right", GATE[1], GATE[1] + 0.18, 0, 0.14, 0.0, 3.55, "balken")
wbox("right", GATE[0] - 0.18, GATE[1] + 0.18, 0, 0.14, 3.4, 3.62, "balken")
for p0, p1 in ((GATE[0] - 1.58, GATE[0] - 0.2), (GATE[1] + 0.2, GATE[1] + 1.58)):
    wbox("right", p0, p1, 0.16, 0.24, 0.35, 3.3, "tor")
    for z in (0.8, 2.75):
        wbox("right", p0, p1, 0.24, 0.29, z, z + 0.14, "balken")
    body.loft([[(XR + 0.29, p0 if p0 < GATE[0] else p1, 0.95), (XR + 0.29, p0 if p0 < GATE[0] else p1, 1.1),
                (XR + 0.29, p1 if p0 < GATE[0] else p0, 2.75), (XR + 0.29, p1 if p0 < GATE[0] else p0, 2.6)],
               [(XR + 0.24, p0 if p0 < GATE[0] else p1, 0.95), (XR + 0.24, p0 if p0 < GATE[0] else p1, 1.1),
                (XR + 0.24, p1 if p0 < GATE[0] else p0, 2.75), (XR + 0.24, p1 if p0 < GATE[0] else p0, 2.6)]],
              ["balken"] * 4, cap0="balken", cap1="balken")  # Strebe (Z-Tor)

# Dach mit Ueberstand, Giebel aus Brettern, Firstbrett, Lueftungsluke im +x-Giebel, Fahnenstange
ZE, ZR, YE0, YE1 = 4.4, 6.65, -8.9, -1.1
ym = (YE0 + YE1) / 2
slope = (ZR - ZE) / (ym - YE0)


def roof(x0, x1, t, mat):
    def ring(x):
        return [(x, YE0, ZE), (x, ym, ZR), (x, YE1, ZE), (x, YE1, ZE + t), (x, ym, ZR + t), (x, YE0, ZE + t)]
    body.loft([ring(x0), ring(x1)], [mat] * 6, cap0=mat, cap1=mat)


body.gable(XL, YF, XR, YB, ZT, ZT + slope * (YB - YF) / 2 - 0.05, "giebel", along="X")
roof(0.6, 8.9, 0.2, "dach")
B((0.58, ym - 0.14, ZR + 0.1), (8.92, ym + 0.14, ZR + 0.32), "balken")
wbox("right", ym - 0.45, ym + 0.45, -0.02, 0.05, 4.75, 5.6, "innen")
for z in (4.95, 5.2, 5.45):
    wbox("right", ym - 0.45, ym + 0.45, 0.0, 0.08, z - 0.04, z + 0.04, "leiste")
body.prism((8.75, ym, ZR + 0.95), "Z", 0.06, 0.95, 6, "balken", r1=0.04)

# --- Helling -------------------------------------------------------------------------------------------------
HX0, HX1 = 8.75, 14.7


def zrail(x):
    """Oberkante der Gleitbahnen: faellt zur +x-Seite (zum Wasser) leicht ab."""
    return 0.6 - 0.35 * (x - HX0) / (HX1 - HX0)


for yc in (-3.9, -6.1):
    body.loft([[(x, yc + dy, z) for dy, z in ((-0.3, 0.1), (0.3, 0.1), (0.3, zrail(x)), (-0.3, zrail(x)))]
               for x in (HX0, HX1)], ["bahn"] * 4, cap0="bahn", cap1="bahn")
for x in (9.6, 11.2, 12.8, 14.3):
    B((x - 0.14, -6.6, 0.1), (x + 0.14, -3.4, zrail(x) - 0.12), "balken")  # Querschwellen unter den Bahnen

# Rumpf im Bau: Stationen (x, halbe Breite, Bordhoehe ueber Kiel)
YC = -5.0
STATIONS = [(9.6, 0.55, 1.75), (10.3, 0.82, 1.65), (11.0, 0.93, 1.6), (11.7, 0.95, 1.6), (12.4, 0.88, 1.62),
            (13.1, 0.7, 1.68), (13.7, 0.42, 1.78), (14.25, 0.06, 1.9)]
LOW = 0.42  # bis hierher (Anteil der Bordhoehe) ist schon beplankt


def zkeel(x):
    return zrail(x) + 0.3  # Oberkante der Pallkloetze = Unterkante des Kiels


def section(x, w, h, t):
    """Punkt auf der Spantkurve: t = 0 Kiel, 1 Schandeck; positiv = Steuerbordseite (+y)."""
    pts = [(0.0, 0.0), (0.72, 0.22), (0.95, LOW), (1.0, 0.68), (0.96, 1.0)]
    seg = min(int(t * (len(pts) - 1)), len(pts) - 2)
    f = t * (len(pts) - 1) - seg
    a, b = pts[seg], pts[seg + 1]
    return (a[0] + (b[0] - a[0]) * f) * w, (a[1] + (b[1] - a[1]) * f) * h + zkeel(x) + 0.18


# Kiel, Vor- und Achtersteven
body.loft([[(x, YC + dy, zkeel(x) + dz) for dy, dz in ((-0.11, 0.0), (0.11, 0.0), (0.11, 0.22), (-0.11, 0.22))]
           for x in (9.45, 14.3)], ["kiel"] * 4, cap0="kiel", cap1="kiel")
zb = zkeel(14.25) + 0.18
bar([(14.25, YC, zb), (14.5, YC, zb + 0.7), (14.62, YC, zb + 1.3), (14.66, YC, zb + 2.0)], 0.08, "kiel")
za = zkeel(9.6) + 0.18
bar([(9.55, YC, za), (9.4, YC, za + 1.9)], 0.08, "kiel")
B((9.33, YC - 0.6, za + 1.45), (9.47, YC + 0.6, za + 1.6), "kiel")              # Querholz am Heck
for x in (10.2, 11.7, 13.2):  # Pallkloetze
    B((x - 0.25, YC - 0.3, zrail(x) - 0.2), (x + 0.25, YC + 0.3, zkeel(x)), "balken")

# Beplankter Unterteil: geschlossener Koerper bis LOW, oben mit dunklem Boden
rings = []
for x, w, h in STATIONS:
    ring = []
    for t in (0.0, 0.25, 0.5):
        yy, zz = section(x, w, h, t)
        ring.append((x, YC + yy, zz))
    for t in (0.5, 0.25, 0.0):
        yy, zz = section(x, w, h, t)
        ring.append((x, YC - yy, zz))
    rings.append(ring)
body.loft(rings, ["rumpf", "rumpf", "kiel", "rumpf", "rumpf", "rumpf"], cap0="rumpf", cap1="rumpf")

# Spanten oberhalb der Beplankung und Senten (Laengslatten) an Kimm und Schandeck
for x, w, h in STATIONS[1:-1]:
    for s in (-1, 1):
        pts = []
        for t in (0.5, 0.75, 1.0):
            yy, zz = section(x, w, h, t)
            pts.append((x, YC + s * yy, zz))
        bar(pts, 0.06, "spant")
for t in (0.75, 1.0):
    for s in (-1, 1):
        pts = []
        for x, w, h in STATIONS:
            yy, zz = section(x, w, h, t)
            pts.append((x, YC + s * (yy + 0.06), zz))
        bar(pts, 0.045, "holz_hell")

# Stuetzen von den Gleitbahnen an die Bordwand
for x, w, h in (STATIONS[2], STATIONS[4], STATIONS[5]):
    for s in (-1, 1):
        yy, zz = section(x, w, h, 0.5)
        body.beam((x, YC + s * 1.1, zrail(x)), (x, YC + s * (yy + 0.05), zz), 0.06, "balken")
# Leiter an der Backbordseite
for dx in (-0.22, 0.22):
    body.beam((12.0 + dx, YC - 1.65, 0.45), (12.0 + dx, YC - 1.0, 2.5), 0.04, "holz")
for k in range(5):
    f = (k + 0.5) / 5
    B((11.78, YC - 1.65 + 0.65 * f - 0.03, 0.45 + 2.05 * f - 0.03), (12.22, YC - 1.65 + 0.65 * f + 0.03, 0.45 + 2.05 * f + 0.03), "holz")

# --- Hof ------------------------------------------------------------------------------------------------------
# Stammstapel vorn: drei Staemme, zwei darauf, einer oben
for x in (10.6, 13.8):
    B((x - 0.12, -9.5, 0.1), (x + 0.12, -8.3, 0.25), "balken")
for i, (n, z) in enumerate(((3, 0.5), (2, 0.92), (1, 1.34))):
    for k in range(n):
        log((12.2, -8.9 + (k - (n - 1) / 2) * 0.46, z), "X", 0.24, 1.9 - 0.1 * i)
# Bohlenstapel zwischen Kran und Stammstapel: Lagen mit Zwischenhoelzern
for k in range(4):
    z0 = 0.13 + k * 0.2
    for x in (10.6, 12.0, 13.4):
        B((x - 0.06, -7.75, z0), (x + 0.06, -6.95, z0 + 0.06), "balken")
    B((10.2, -7.75, z0 + 0.06), (13.8 - 0.4 * k, -6.95, z0 + 0.2), "holz_hell" if k % 2 else "holz")

# Teerkessel auf Feldsteinen und zwei Faesser hinten, Taurolle
for a in range(5):
    ang = 2 * math.pi * a / 5
    B((10.4 + 0.4 * math.cos(ang) - 0.13, -2.0 + 0.4 * math.sin(ang) - 0.13, 0.1),
      (10.4 + 0.4 * math.cos(ang) + 0.13, -2.0 + 0.4 * math.sin(ang) + 0.13, 0.36), "stein")
body.prism((10.4, -2.0, 0.65), "Z", 0.36, 0.3, 8, "eisen", r1=0.42)
body.prism((10.4, -2.0, 0.96), "Z", 0.38, 0.01, 8, "teer")
for x, y in ((13.6, -1.2), (14.2, -1.35), (13.9, -1.85)):
    body.prism((x, y, 0.55), "Z", 0.3, 0.45, 8, "fass")
    body.prism((x, y, 0.55), "Z", 0.32, 0.05, 8, "eisen")
body.prism((11.9, -1.4, 0.22), "Z", 0.38, 0.1, 10, "tau")
body.prism((11.9, -1.4, 0.33), "Z", 0.14, 0.02, 8, "balken")

# Kranfuss: Pfosten mit Kreuzfuessen und zwei Streben
CX, CY, CZ = 9.25, -7.25, 4.35
B((CX - 0.45, CY - 0.12, 0.1), (CX + 0.8, CY + 0.12, 0.35), "balken")   # Kreuzfuesse (kurz zur Halle hin)
B((CX - 0.12, CY - 0.8, 0.1), (CX + 0.12, CY + 0.8, 0.35), "balken")
B((CX - 0.16, CY - 0.16, 0.1), (CX + 0.16, CY + 0.16, CZ), "balken")
body.beam((CX + 0.72, CY, 0.35), (CX + 0.1, CY, 1.6), 0.06, "balken")
body.beam((CX, CY - 0.72, 0.35), (CX, CY - 0.1, 1.6), 0.06, "balken")

root = empty("shipyard", (0, 0, 0), col)
body.finish("halle", (0, 0, 0), col, root)

# Ausleger: dreht um den Pfosten, zeigt ueber den Rumpf; Strebe, Gegengewicht, Rolle
TX, TY = 12.45, -5.55
ang = math.atan2(TY - CY, TX - CX)
L = math.hypot(TX - CX, TY - CY)
p = Part()
p.box((-0.5, -0.11, 0.0), (L + 0.15, 0.11, 0.24), "balken")
p.beam((0.0, 0.0, -1.5), (1.6, 0.0, 0.0), 0.07, "balken")
p.box((-0.48, -0.17, -0.12), (-0.18, 0.17, 0.3), "stein")
p.prism((L, 0.0, -0.08), "Y", 0.12, 0.08, 8, "eisen")
p.prism((0.0, 0.0, 0.3), "Z", 0.2, 0.06, 8, "balken")
boom = p.finish("ausleger", (0, 0, 0), col, root)
boom.location = (CX, CY, CZ)
boom.rotation_euler = (0.0, 0.0, ang)
boom["pivot"] = [CX, CY, CZ]

# Last am Seil: ein Bund Planken, quer zum Ausleger gehaengt
p = Part()
p.beam((0.0, 0.0, -0.12), (0.0, 0.0, -1.1), 0.012, "tau")
p.beam((-0.55, 0.0, -1.1), (0.0, 0.0, -0.12), 0.01, "tau")
p.beam((0.55, 0.0, -1.1), (0.0, 0.0, -0.12), 0.01, "tau")
for k, dz in enumerate((0.0, 0.1, 0.2)):
    p.box((-0.8 + 0.05 * k, -0.22, -1.42 + dz), (0.8 - 0.05 * k, 0.22, -1.33 + dz), "holz_hell" if k % 2 else "holz")
load = p.finish("last", (0, 0, 0), col, boom)
load.location = (L, 0.0, -0.08)
load["pivot"] = [TX, TY, CZ - 0.08]

# Flagge in Parteifarbe an der Stange auf dem +x-Giebel
p = Part()
p.frustum((8.78, ym, ZR + 1.7), (0.01, 0.3), (9.85, ym, ZR + 1.7), (0.01, 0.18), "party", axis="X")
flag = p.finish("flagge", (8.75, ym, ZR + 1.7), col, root)

# Umlauf "wehen" (48 Bilder, im Spiel 8 s): Ausleger schwenkt einmal hin und her, die Last pendelt nach,
# die Flagge schlaegt viermal
tau = 2 * math.pi
animate("wehen", 48, [
    (boom, "rotation_euler", 2, lambda ph: math.radians(7) * math.sin(tau * ph)),
    (load, "rotation_euler", 0, lambda ph: math.radians(5) * math.sin(tau * 2 * ph + 0.6)),
    (load, "rotation_euler", 1, lambda ph: math.radians(4) * math.sin(tau * ph - 1.0)),
    (flag, "rotation_euler", 2, lambda ph: math.radians(18) * math.sin(tau * 4 * ph)),
])
# Werfthund (ueberzeichnet gross) oben auf dem Bohlenstapel, schaut zur Last am Kran; der Schwanz ist ein eigenes
# Kind.
# Gebaut mit Blick nach +x, Pfoten bei z = 0.
DS = 1.3


def ds(v):
    return tuple(c * DS for c in v)


p = Part()
p.box(ds((-0.32, -0.13, 0.32)), ds((0.25, 0.13, 0.6)), "hund")
for x in (-0.24, 0.17):
    for y in (-0.08, 0.08):
        p.box(ds((x - 0.045, y - 0.045, 0.0)), ds((x + 0.045, y + 0.045, 0.36)), "hund")
p.box(ds((0.2, -0.1, 0.5)), ds((0.42, 0.1, 0.78)), "hund")
p.box(ds((0.4, -0.06, 0.54)), ds((0.56, 0.06, 0.67)), "hund_hell")
p.box(ds((0.55, -0.03, 0.62)), ds((0.58, 0.03, 0.67)), "teer")
for y in (-0.12, 0.1):
    p.box(ds((0.25, y, 0.56)), ds((0.34, y + 0.02, 0.8)), "hund_dunkel")      # Schlappohren
p.box(ds((-0.2, -0.135, 0.42)), ds((0.0, 0.135, 0.61)), "hund_dunkel")       # Fleck auf dem Ruecken
DX, DY, DZ = 11.6, -7.35, 0.93
dog = p.finish("hund", (0, 0, 0), col, root)
dog.location = (DX, DY, DZ)
dog.rotation_euler = (0.0, 0.0, math.atan2(TY - DY, TX - DX))
dog["pivot"] = [DX, DY, DZ]
p = Part()
p.frustum((0.0, 0.0, 0.0), (0.04 * DS, 0.04 * DS), (-0.2 * DS, 0.0, 0.32 * DS), (0.025 * DS, 0.025 * DS), "hund")
wag = p.finish("hund.schwanz", (0, 0, 0), col, dog)
wag.location = ds((-0.32, 0.0, 0.56))


def ease(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def keys(ph, ks):
    if ph <= ks[0][0]:
        return ks[0][1]
    for (t0, v0), (t1, v1) in zip(ks, ks[1:]):
        if ph <= t1:
            return v0 + (v1 - v0) * ease((ph - t0) / (t1 - t0))
    return ks[-1][1]


def hop(ph, t0, t1, n, h):
    if t0 <= ph <= t1:
        return h * abs(math.sin(n * math.pi * (ph - t0) / (t1 - t0)))
    return 0.0


# Umlauf "spiel" (48 Bilder, drive time): der Hund wedelt die ganze Zeit, jagt einmal seinen Schwanz im Kreis und
# springt zweimal bellend zur Last am Kran hoch
animate("spiel", 48, [
    (dog, "rotation_euler", 2, lambda ph: keys(ph, [(0.35, 0.0), (0.6, tau)])),
    (dog, "location", 2, lambda ph: hop(ph, 0.37, 0.58, 4, 0.12) + hop(ph, 0.72, 0.9, 2, 0.55)),
    (dog, "rotation_euler", 1, lambda ph: keys(ph, [(0.72, 0.0), (0.75, -0.35), (0.87, -0.35), (0.9, 0.0)])),
    (wag, "rotation_euler", 2, lambda ph: math.radians(40) * math.sin(tau * 10 * ph)),
])
bpy.context.scene.frame_set(0)
