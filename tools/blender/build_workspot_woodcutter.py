# Baum am Arbeitsplatz des Holzfaellers (Modell workspot:woodcutter) fuer art/models/workspot_woodcutter.blend.
# Ausfuehren in Blender, z.B. ueber das Blender-MCP:
#   exec(open("tools/blender/build_workspot_woodcutter.py").read(), {"__name__": "build"})
#
# Ein Nadelbaum wie Variante 1 aus build_tree.py (drei unregelmaessige Kegel-Stufen, ~4,6 m), aber mit hoeher
# angesetzter Krone: der Holzfaeller (worker:woodcutter) steht 1,5 m davor bei -x und schaut nach +x, seine Axt
# trifft den Stamm in ~0,7 m Hoehe. Der Baum steht um den Ursprung; Stumpf und Spaene bleiben, der Rest kippt um
# ein Scharnier an der +x-Seite des Schnitts.
#
# Umlauf "arbeit" (drive work, ein Umlauf je Produktionszyklus, im Takt mit dem Holzfaeller):
#   0.00-0.28  steht ruhig
#   Bild 14, 17, 20, 23, 26 (Phase 0.29/0.35/0.42/0.48/0.54): Treffer - der Baum zittert, Spaene spritzen
#   0.60-0.69  kippt beschleunigt nach +x, schlaegt auf und federt nach
#   0.69-0.75  liegt
#   0.75-0.79  der liegende Stamm schrumpft weg (der Holzfaeller traegt ihn nun)
#   Bild 47 -> 48: aus dem Stumpf waechst der neue Baum (Bild 48 == Bild 0)
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "workspot_woodcutter"
col = kit["fresh_collection"]("modell")
COLORS = {"stamm": "#5a4030", "hirnholz": "#d8ac70", "laub": "#2e6834", "laub_hell": "#357a3c", "spaene": "#f2d498"}
for name, hexc in COLORS.items():
    material(name, hexc)

FRAMES = 48
CUT = 0.66                     # Schnitthoehe (Oberkante des Stumpfs)
R0, R1 = 0.25, 0.22            # Stammradius am Boden und am Schnitt
HINGE = (R1 * 0.9, 0.0, CUT)   # Scharnier: der Baum kippt nach +x
HITS = (14, 17, 20, 23, 26)
tau = 2 * math.pi
rng = random.Random(1602)


def trunk(p, z0, z1, ra, rb, mat0, mat1, n=6):
    """Stammstueck als n-Eck von z0 bis z1 mit eigenen Materialien fuer Boden- und Deckflaeche."""
    rings = [[(rr * math.cos(tau * k / n + 0.3), rr * math.sin(tau * k / n + 0.3), z) for k in range(n)]
             for z, rr in ((z0, ra), (z1, rb))]
    p.loft(rings, ["stamm"] * n, cap0=mat0, cap1=mat1)


def tier(p, z0, z1, r, n, mat, droop=0.25, hollow=0.35, lean=(0.0, 0.0), phase=0.0):
    """Kegel-Stufe wie in build_tree.py: Rand aus n ungleich langen Spitzen, Spitze bei z1, Unterseite hohl."""
    bm = p.bm
    ring = []
    for k in range(n):
        a = phase + tau * (k + rng.uniform(-0.18, 0.18)) / n
        f = rng.uniform(0.72, 1.0) if k % 2 else rng.uniform(0.9, 1.08)
        z = z0 - droop * (f - 0.8) + rng.uniform(-0.06, 0.06)
        ring.append(bm.verts.new((r * f * math.cos(a), r * f * math.sin(a), z)))
    apex = bm.verts.new((lean[0], lean[1], z1))
    under = bm.verts.new((lean[0] * 0.3, lean[1] * 0.3, z0 + hollow))
    mi = p._mi(mat)
    for k in range(n):
        j = (k + 1) % n
        bm.faces.new((ring[k], ring[j], apex)).material_index = mi
        bm.faces.new((ring[j], ring[k], under)).material_index = mi


root = empty("workspot_woodcutter", (0, 0, 0), col)

# Stumpf (bleibt stehen), oben Hirnholz
p = Part()
trunk(p, 0.0, CUT, R0, R1, "stamm", "hirnholz")
p.finish("stumpf", (0, 0, 0), col, root)

# Baum oberhalb des Schnitts: Stamm (unten Hirnholz) und drei Stufen, die unterste erst ab 1,35 m
p = Part()
trunk(p, CUT, 1.9, R1 * 0.98, 0.15, "hirnholz", "stamm")
tier(p, 1.35, 3.0, 1.08, 8, "laub", lean=(0.05, -0.04))
tier(p, 2.25, 3.85, 0.86, 8, "laub", lean=(-0.06, 0.05), phase=0.4)
tier(p, 3.15, 4.6, 0.58, 8, "laub_hell", droop=0.18, hollow=0.3, lean=(0.08, 0.04), phase=0.9)
# Liegewinkel: so weit, dass die unterste Spitze knapp (0,15 m) in den Boden greift
best = 90
for deg in range(60, 91):
    a = math.radians(deg)
    zmin = min(HINGE[2] + (v.co.x - HINGE[0]) * -math.sin(a) + (v.co.z - HINGE[2]) * math.cos(a) for v in p.bm.verts)
    if zmin < -0.15:
        best = deg - 1
        break
FALL = math.radians(best)
tree = p.finish("baum", HINGE, col, root)

# Spaene: vier keilfoermige Splitter an der Kerbe (-x-Seite), Drehpunkt in der Kerbe
p = Part()
for (x, y, z, s) in ((-0.2, 0.3, 0.12, 1.0), (-0.45, -0.22, 0.3, 0.85), (-0.12, -0.42, 0.42, 0.9), (-0.5, 0.12, -0.02, 0.8)):
    p.prism((x, y, z), "Y", 0.2 * s, 0.05 * s, 3, "spaene", phase=rng.uniform(0, tau))
CHIP = (-R1, 0.0, CUT + 0.02)
chips = p.finish("spaene", (0, 0, 0), col, root)
chips.location = CHIP
chips["pivot"] = list(CHIP)


def lin(table, f):
    ks = sorted(table)
    if f <= ks[0]:
        return table[ks[0]]
    for a, b in zip(ks, ks[1:]):
        if f <= b:
            u = (f - a) / (b - a)
            return tuple(x + (y - x) * u for x, y in zip(table[a], table[b]))
    return table[ks[-1]]


r = math.radians
# Baum: (Kippen um y, Zittern um x, Groesse) je Bild
TREE = {0: (0, 0, 1), 28: (0, 0, 1)}
for f in HITS:
    TREE[f - 1] = TREE.get(f - 1, (0, 0, 1))
    TREE[f] = (r(4), r(2.5), 1)
    TREE[f + 1] = (r(-2), r(-1.5), 1)
    TREE[f + 2] = (0, 0, 1)
TREE.update({29: (0, 0, 1), 30: (r(9), 0, 1), 31: (r(26), 0, 1), 32: (r(52), 0, 1), 33: (FALL, 0, 1),
             34: (FALL - r(9), 0, 1), 35: (FALL, 0, 1), 36: (FALL, 0, 1), 37: (FALL, 0, 0.35), 38: (FALL, 0, 0.01),
             46: (FALL, 0, 0.01), 47: (0, 0, 0.01), 48: (0, 0, 1)})
# Spaene: (x, z, y versetzt, Groesse) - sie spritzen seitlich am Holzfaeller vorbei
CHIPS = {0: (0, 0, 0, 0.01)}
for f in HITS:
    CHIPS[f - 1] = (0, 0, 0, 0.01)
    CHIPS[f] = (0, 0, 0, 0.8)
    CHIPS[f + 1] = (-0.3, 0.35, -0.5, 1.4)
    CHIPS[f + 2] = (-0.4, 0.1, -0.7, 0.01)
CHIPS[48] = (0, 0, 0, 0.01)


def fr(ph):
    return ph * FRAMES


tracks = [
    (tree, "rotation_euler", 1, lambda ph: lin(TREE, fr(ph))[0]),
    (tree, "rotation_euler", 0, lambda ph: lin(TREE, fr(ph))[1]),
    (chips, "location", 0, lambda ph: lin(CHIPS, fr(ph))[0]),
    (chips, "location", 2, lambda ph: lin(CHIPS, fr(ph))[1]),
    (chips, "location", 1, lambda ph: lin(CHIPS, fr(ph))[2]),
]
for i in range(3):
    tracks.append((tree, "scale", i, lambda ph: lin(TREE, fr(ph))[2] - 1.0))
    tracks.append((chips, "scale", i, lambda ph: lin(CHIPS, fr(ph))[3] - 1.0))
animate("arbeit", FRAMES, tracks)
bpy.context.scene.frame_set(0)
