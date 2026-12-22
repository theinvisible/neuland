# Tree at the workplace of the woodcutter (model workspot:woodcutter) for art/models/workspot_woodcutter.blend. Run in Blender, for
# example over the Blender MCP:
#   exec(open("tools/blender/build_workspot_woodcutter.py").read(), {"__name__": "build"})
#
# KIND (or NEULAND_KIND): fir (default) or palm (devlog 104, warm islands, workspot_woodcutter_palm.blend). Stump, cut and timing are the
# same for both, so the blows of the woodcutter fit either of them.
#
# A fir like the one of build_tree.py (tiers of treekit.py), but with a higher crown: the woodcutter (worker:woodcutter) stands
# 1.5 m in front of it at -x and looks towards +x, his axe hits the trunk about 0.7 m above the ground. The tree stands
# around the origin; stump and chips stay, the rest tips over a hinge on the +x side of the cut.
#
# Cycle "arbeit" (drive work, one cycle per production cycle, in time with the woodcutter):
#   0.00-0.28  stands still
#   frame 14, 17, 20, 23, 26 (phase 0.29/0.35/0.42/0.48/0.54): hits - the tree shakes, chips fly
#   0.60-0.69  tips over towards +x ever faster, hits the ground and bounces
#   0.69-0.75  lies there
#   0.75-0.79  the trunk on the ground shrinks away (the woodcutter carries it now)
#   frame 47 -> 48: the new tree grows from the stump (frame 48 == frame 0)
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
KIND = str(globals().get("KIND", os.environ.get("NEULAND_KIND", "fir")))
if KIND not in ("fir", "palm"):
    raise ValueError("KIND must be fir or palm, not '%s'" % KIND)
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
exec(open(ROOT + "/tools/blender/treekit.py").read(), kit)
star_tier, roots, stem, palm_crown = kit["star_tier"], kit["roots"], kit["stem"], kit["palm_crown"]
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

NAME = "workspot_woodcutter" + ("_palm" if KIND == "palm" else "")
bpy.context.scene.name = NAME
col = kit["fresh_collection"]("modell")
COLORS = {"stamm": "#5e4632", "hirnholz": "#d8ac70", "laub_dunkel": "#24583a", "laub": "#2f6b3c", "laub_hell": "#3f8246", "spaene": "#f2d498"}
if KIND == "palm":
    COLORS.update({"stamm": "#9a8468", "hirnholz": "#dcc08c", "laub_dunkel": "#4c7a34", "laub": "#6a9a3e", "laub_hell": "#8cb850"})
for name, hexc in COLORS.items():
    material(name, hexc)

FRAMES = 48
CUT = 0.66                     # height of the cut (top of the stump)
R0, R1 = 0.25, 0.22            # radius of the trunk at the ground and at the cut
HINGE = (R1 * 0.9, 0.0, CUT)   # hinge: the tree tips towards +x
HITS = (14, 17, 20, 23, 26)
tau = 2 * math.pi
rng = random.Random(1602)


def trunk(p, z0, z1, ra, rb, mat0, mat1, n=6):
    """Piece of trunk with n sides from z0 to z1, with materials of their own for the lower and upper face."""
    rings = [[(rr * math.cos(tau * k / n + 0.3), rr * math.sin(tau * k / n + 0.3), z) for k in range(n)]
             for z, rr in ((z0, ra), (z1, rb))]
    p.loft(rings, ["stamm"] * n, cap0=mat0, cap1=mat1)


root = empty(NAME, (0, 0, 0), col)

# Stump (stays), end grain on top
p = Part()
trunk(p, 0.0, CUT, R0, R1, "stamm", "hirnholz")
roots(p, rng, R0, 0.5, 3, "stamm")
p.finish("stumpf", (0, 0, 0), col, root)

# Tree above the cut. Fir: trunk (end grain below) and four tiers, the lowest one from 1.35 m
p = Part()
if KIND == "palm":
    trunk(p, CUT, 1.6, R1 * 0.98, 0.15, "hirnholz", "stamm", 5)
    line = [(0, 0, 1.6), (0.10, 0.03, 2.9), (0.08, 0.0, 4.3)]
    stem(p, line, [0.15, 0.125, 0.10], 5, "stamm")
    palm_crown(p, rng, line[-1], [(6, 1.7, 0.22, 1.0, 0.30), (5, 1.5, 0.70, 0.10, 0.27)], ("laub_dunkel", "laub", "laub_hell"))
else:
    trunk(p, CUT, 1.9, R1 * 0.98, 0.15, "hirnholz", "stamm")
    for k, (z0, z1, rad, tips) in enumerate(((1.6, 2.85, 1.2, 9), (2.25, 3.5, 1.0, 8), (2.95, 4.15, 0.78, 7), (3.6, 5.1, 0.5, 6))):
        star_tier(p, rng, z0, z1, rad, tips, ("laub", "laub_dunkel") if k < 2 else ("laub_hell", "laub"), droop=0.26 - 0.04 * k,
                  lean=(rng.uniform(-0.05, 0.05), rng.uniform(-0.05, 0.05)), phase=rng.uniform(0, 6.28))
# Angle when lying: so far that the lowest tip just digs into the ground (0.15 m)
best = 90
for deg in range(60, 91):
    a = math.radians(deg)
    zmin = min(HINGE[2] + (v.co.x - HINGE[0]) * -math.sin(a) + (v.co.z - HINGE[2]) * math.cos(a) for v in p.bm.verts)
    if zmin < -0.15:
        best = deg - 1
        break
FALL = math.radians(best)
tree = p.finish("baum", HINGE, col, root)

# Chips: four wedges at the notch (-x side), pivot in the notch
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
# Tree: (tipping about y, shaking about x, size) per frame
TREE = {0: (0, 0, 1), 28: (0, 0, 1)}
for f in HITS:
    TREE[f - 1] = TREE.get(f - 1, (0, 0, 1))
    TREE[f] = (r(4), r(2.5), 1)
    TREE[f + 1] = (r(-2), r(-1.5), 1)
    TREE[f + 2] = (0, 0, 1)
TREE.update({29: (0, 0, 1), 30: (r(9), 0, 1), 31: (r(26), 0, 1), 32: (r(52), 0, 1), 33: (FALL, 0, 1),
             34: (FALL - r(9), 0, 1), 35: (FALL, 0, 1), 36: (FALL, 0, 1), 37: (FALL, 0, 0.35), 38: (FALL, 0, 0.01),
             46: (FALL, 0, 0.01), 47: (0, 0, 0.01), 48: (0, 0, 1)})
# Chips: (x, z, y offset, size) - they fly past the woodcutter to the side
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
