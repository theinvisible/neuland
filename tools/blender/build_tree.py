# Baeume fuer art/models/tree.blend, tree_2.blend, tree_3.blend. Ausfuehren in Blender:
#   exec(open("tools/blender/build_tree.py").read(), {"__name__": "build", "VARIANT": 2})
#
# Baeume stehen um den Ursprung (Fuss bei z = 0) und werden zu Zehntausenden in die Gelaende-Chunks gebacken
# (gedreht, skaliert, leicht umgefaerbt; gfx::buildStatic nimmt alle stillen Netzteile). Darum: hart hoechstens
# 70 Dreiecke je Baum, keine Animation, ein einziges Netz.
#
# Varianten: VARIANT 1..3, uebergeben als {"VARIANT": n} im exec-Namensraum oder ueber NEULAND_VARIANT (Vorgabe 1):
#   1  Nadelbaum mit drei Kegel-Stufen, ~4,6 m hoch, Krone ~1,25 m Radius   -> tree.blend/.glb
#   2  schlanke Fichte mit vier Stufen, ~5,8 m hoch                         -> tree_2
#   3  Laubbaum: Stamm und rundliche, unregelmaessige Krone, ~4 m hoch      -> tree_3
# Die Stufen sind keine glatten Kegel: der Rand jeder Stufe hat ungleich lange Spitzen, die etwas haengen, die
# Unterseite ist hohl nach oben gewoelbt, die Spitze sitzt nicht genau mittig. Die Zufallszahlen haengen nur von
# der Variante ab: derselbe Lauf baut immer denselben Baum.
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
VARIANT = int(globals().get("VARIANT", os.environ.get("NEULAND_VARIANT", 1)))
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty = kit["Part"], kit["material"], kit["empty"]

bpy.context.scene.name = "tree" if VARIANT == 1 else "tree_%d" % VARIANT
col = kit["fresh_collection"]("modell")
COLORS = {
    1: {"stamm": "#5a4030", "laub": "#2e6834", "laub_hell": "#357a3c"},
    2: {"stamm": "#55402f", "laub": "#2a6030", "laub_hell": "#3d8444"},
    3: {"stamm": "#5a4030", "laub": "#3f7f38", "laub_hell": "#4a8f40"},
}[VARIANT]
for name, hexc in COLORS.items():
    material(name, hexc)

rng = random.Random(1602 + VARIANT)
body = Part()
bm = body.bm


def tri(a, b, c, mat):
    bm.faces.new((a, b, c)).material_index = body._mi(mat)


def tier(z0, z1, r, n, mat, droop=0.25, hollow=0.35, lean=(0.0, 0.0), phase=0.0):
    """Eine Kegel-Stufe der Nadelbaeume: Rand aus n Spitzen (ungleich lang, die langen haengen tiefer), Spitze bei
    z1 (um `lean` versetzt), Unterseite hohl bis z0 + hollow. 2n Dreiecke."""
    ring = []
    for k in range(n):
        a = phase + 2 * math.pi * (k + rng.uniform(-0.18, 0.18)) / n
        f = rng.uniform(0.72, 1.0) if k % 2 else rng.uniform(0.9, 1.08)
        z = z0 - droop * (f - 0.8) + rng.uniform(-0.06, 0.06)
        ring.append(bm.verts.new((r * f * math.cos(a), r * f * math.sin(a), z)))
    apex = bm.verts.new((lean[0], lean[1], z1))
    under = bm.verts.new((lean[0] * 0.3, lean[1] * 0.3, z0 + hollow))
    for k in range(n):
        j = (k + 1) % n
        tri(ring[k], ring[j], apex, mat)
        tri(ring[j], ring[k], under, mat)


def crown(rings, bottom, top, mats):
    """Laubkrone als Folge von Ringen (je ein Kreis aus Punkten, gleich viele) zwischen einem Punkt unten und einem
    oben; mats = Material je Band (Faecher unten, Baender, Faecher oben)."""
    vs = [[bm.verts.new(p) for p in ring] for ring in rings]
    b, t = bm.verts.new(bottom), bm.verts.new(top)
    n = len(rings[0])
    for k in range(n):
        j = (k + 1) % n
        tri(vs[0][j], vs[0][k], b, mats[0])
        for i in range(len(vs) - 1):
            lo, hi = vs[i], vs[i + 1]
            # zwei Dreiecke je Viereck (die Ringe sind gegeneinander verdreht: die Krone wirkt facettiert)
            tri(lo[k], lo[j], hi[j], mats[i + 1])
            tri(lo[k], hi[j], hi[k], mats[i + 1])
        tri(vs[-1][k], vs[-1][j], t, mats[-1])


def ring(z, r, n, phase, jr=0.12, jz=0.12, c=(0.0, 0.0)):
    out = []
    for k in range(n):
        a = phase + 2 * math.pi * (k + rng.uniform(-0.12, 0.12)) / n
        rr = r * rng.uniform(1 - jr, 1 + jr)
        out.append((c[0] + rr * math.cos(a), c[1] + rr * math.sin(a), z + rng.uniform(-jz, jz)))
    return out


if VARIANT == 1:
    # Stamm (5-Eck, 16 Dreiecke) und drei Stufen zu 8 Spitzen (je 16): 64
    body.prism((0, 0, 0.6), "Z", 0.2, 0.6, 5, "stamm", r1=0.15)
    tier(0.75, 2.65, 1.25, 8, "laub", lean=(0.05, -0.04))
    tier(1.75, 3.7, 0.95, 8, "laub", lean=(-0.06, 0.05), phase=0.4)
    tier(2.85, 4.6, 0.62, 8, "laub_hell", droop=0.18, hollow=0.3, lean=(0.08, 0.04), phase=0.9)
elif VARIANT == 2:
    # schlanke Fichte: Stamm 16, Stufen 7/7/6/5 Spitzen = 14+14+12+10: 66
    body.prism((0, 0, 0.65), "Z", 0.19, 0.65, 5, "stamm", r1=0.14)
    tier(0.8, 2.7, 1.02, 7, "laub", droop=0.3, lean=(0.04, 0.03))
    tier(1.95, 3.85, 0.8, 7, "laub", lean=(-0.05, 0.02), phase=0.5)
    tier(3.1, 4.85, 0.6, 6, "laub_hell", droop=0.2, hollow=0.3, lean=(0.03, -0.05), phase=0.2)
    tier(4.2, 5.8, 0.4, 5, "laub_hell", droop=0.15, hollow=0.25, lean=(0.06, 0.02), phase=0.8)
else:
    # Laubbaum: Stamm 16, Krone aus 3 Ringen zu 7 Punkten (7 + 14 + 14 + 7 = 42), seitlicher Buckel (10): 68
    body.prism((0, 0, 0.8), "Z", 0.25, 0.8, 5, "stamm", r1=0.18)
    rings = [ring(1.55, 0.95, 7, 0.0, jz=0.08), ring(2.45, 1.28, 7, 0.45), ring(3.35, 1.0, 7, 0.9, jr=0.15)]
    crown(rings, (0.05, -0.05, 1.3), (0.12, 0.08, 4.0), ["laub", "laub", "laub_hell", "laub_hell"])
    # Buckel: Doppelpyramide ueber einem 5-Eck, halb in der Krone
    cx, cy, cz = 0.62, 0.42, 2.8
    r5 = ring(cz, 0.6, 5, 0.3, jr=0.1, jz=0.1, c=(cx, cy))
    vs = [bm.verts.new(p) for p in r5]
    top, bot = bm.verts.new((cx * 0.8, cy * 0.8, cz + 0.55)), bm.verts.new((cx * 0.7, cy * 0.7, cz - 0.45))
    for k in range(5):
        j = (k + 1) % 5
        tri(vs[k], vs[j], top, "laub_hell")
        tri(vs[j], vs[k], bot, "laub")

root = empty("tree", (0, 0, 0), col)
body.finish("baum", (0, 0, 0), col, root)
