# Trees (devlog 075, before that 066; those of the warm islands 104) for art/models/tree_<kind>.blend. Run in Blender:
#   exec(open("tools/blender/build_tree.py").read(), {"__name__": "build", "KIND": "oak"})
#
# Trees stand around the origin (foot at z = 0) and are baked into the terrain chunks by the ten thousand (turned, scaled,
# slightly recoloured; gfx::buildStatic takes all parts that do not move). Hence: at most 160 triangles each, no animation, a
# single mesh. Parts come from treekit.py.
#
# KIND (or NEULAND_KIND):                                                                        models.json
#   fir       broad fir with drooping branches and cones, ~5.2 m                                  tree
#   spruce    slender spruce, ~6.2 m                                                              tree#2
#   pine      Scots pine: long reddish trunk, flat crown in storeys, a dead stub, ~5.6 m          tree#3
#   sapling   young fir, ~2.6 m                                                                   tree#4
#   oak       gnarled trunk with roots and boughs, wide crown of several clumps, ~4.8 m           tree:leaf
#   birch     white trunk with dark marks, light airy crown, ~5.2 m                               tree:leaf#2
#   apple     low crown full of red apples, some on the ground, ~3.4 m                            tree:leaf#3
#   linden    tall oval crown, ~5.4 m                                                             tree:leaf#4
#   beech     copper beech with dark red leaves, ~5 m                                             tree:rare
#   snag      dead tree: bare boughs, a hollow, a bracket fungus, ~4 m                            tree:rare#2
#   palm        coconut palm: tall, bent trunk, nuts below the crown, ~6 m                        tree:palm
#   palm_date   date palm: thick trunk with the stubs of old fronds, dense crown, dates, ~4.6 m   tree:palm#2
#   palm_young  young palm, hardly a trunk yet, ~2.6 m                                            tree:palm#3
#   palm_lean   coconut palm that leans out over the beach, ~4.4 m                                tree:beachpalm
#   stone_pine  umbrella pine: bare reddish trunk, wide flat crown, ~5.2 m                        tree:dry
#   olive       olive tree: twisted, forked trunk, silvery clumps, ~3.4 m                         tree:dry#2
#   cypress     slender dark column, ~6 m                                                         tree:dry#3
# The random numbers depend only on the kind: the same run always builds the same tree.
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
KIND = str(globals().get("KIND", os.environ.get("NEULAND_KIND", "fir")))
KINDS = ("fir", "spruce", "pine", "sapling", "oak", "birch", "apple", "linden", "beech", "snag", "palm", "palm_date", "palm_young", "palm_lean", "stone_pine", "olive", "cypress")
if KIND not in KINDS:
    raise ValueError("KIND must be one of %s, not '%s'" % (", ".join(KINDS), KIND))
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
exec(open(ROOT + "/tools/blender/treekit.py").read(), kit)
Part, material, empty = kit["Part"], kit["material"], kit["empty"]
star_tier, blob, stem, roots = kit["star_tier"], kit["blob"], kit["stem"], kit["roots"]
palm_crown = kit["palm_crown"]

bpy.context.scene.name = "tree_" + KIND
col = kit["fresh_collection"]("modell")
LEAVES = {"fir": ("#24583a", "#2f6b3c", "#3f8246"), "spruce": ("#235a3a", "#2d6c44", "#42864e"), "pine": ("#3a6236", "#4d7c40", "#6a9a4c"),
          "sapling": ("#35723c", "#468a44", "#62a552"), "oak": ("#3c6a2e", "#4f8438", "#6da146"), "birch": ("#6a963c", "#86b048", "#a6c85a"),
          "apple": ("#44782f", "#5a933a", "#79ae49"), "linden": ("#3f7a35", "#55953f", "#78b34e"), "beech": ("#4a2028", "#5c2830", "#743840"),
          "snag": ("#5c6b3a", "#5c6b3a", "#5c6b3a"),
          "palm": ("#4c7a34", "#6a9a3e", "#8cb850"), "palm_lean": ("#4c7a34", "#6a9a3e", "#8cb850"), "palm_date": ("#54763c", "#70924a", "#93ae62"),
          "palm_young": ("#58883a", "#78a846", "#9cc45c"), "stone_pine": ("#3c5e30", "#50783a", "#6c944a"), "olive": ("#66784e", "#84966a", "#a6b48a"),
          "cypress": ("#2c4a30", "#38593a", "#4a6e44")}[KIND]
BARK = {"pine": "#a8663c", "birch": "#f4f1ea", "snag": "#8c8274", "oak": "#5f4a36", "beech": "#7a7068", "palm": "#9a8468", "palm_lean": "#9a8468",
        "palm_date": "#86684a", "palm_young": "#86684a", "stone_pine": "#9c6444", "olive": "#80705c", "cypress": "#6a523c"}.get(KIND, "#5e4632")
for name, hexc in {"rinde": BARK, "rinde_dunkel": {"birch": "#3a3632", "snag": "#3a322a"}.get(KIND, "#4a3626"), "laub_dunkel": LEAVES[0], "laub": LEAVES[1],
                   "laub_hell": LEAVES[2], "zapfen": "#8a5a34", "apfel": "#cc3a2c", "nuss": "#7a5632", "dattel": "#c8762c", "pilz": "#d89a58"}.items():
    material(name, hexc)

rng = random.Random("tree " + KIND)
body = Part()
bm = body.bm
GREEN = ("laub_dunkel", "laub", "laub_hell")


def face(points, mat):
    bm.faces.new([bm.verts.new(p) for p in points]).material_index = body._mi(mat)


def drop(p, r, h, mat):
    """Small hanging thing (cone, apple): a pyramid upside down with a lid, 6 triangles."""
    ring = [(p[0] + r * math.cos(q * 2.094), p[1] + r * math.sin(q * 2.094), p[2]) for q in range(3)]
    for q in range(3):
        face([ring[q], ring[(q + 1) % 3], (p[0], p[1], p[2] - h)], mat)
        face([ring[q], ring[(q + 1) % 3], (p[0], p[1], p[2] + 0.5 * r)], mat)


if KIND in ("fir", "spruce", "sapling"):
    # (z of the tips, z at the trunk, radius, branches) from the bottom up; the upper tiers are lighter
    tiers = {"fir": [(0.85, 2.15, 1.42, 9), (1.55, 2.95, 1.22, 8), (2.35, 3.7, 1.0, 8), (3.1, 4.4, 0.76, 7), (3.85, 5.2, 0.5, 6)],
             "spruce": [(0.8, 1.95, 1.05, 8), (1.5, 2.7, 0.95, 7), (2.25, 3.45, 0.82, 7), (3.0, 4.2, 0.68, 6), (3.75, 4.95, 0.54, 6), (4.5, 6.2, 0.38, 5)],
             "sapling": [(0.35, 1.15, 0.78, 7), (0.85, 1.75, 0.6, 6), (1.4, 2.6, 0.4, 5)]}[KIND]
    r = {"fir": 0.24, "spruce": 0.2, "sapling": 0.09}[KIND]
    stem(body, [(0, 0, -0.05), (0, 0, tiers[1][0])], [r, r * 0.7], 5, "rinde")
    if KIND != "sapling":
        roots(body, rng, r, r * 2.1, 3, "rinde")
    for k, (z0, z1, rad, tips) in enumerate(tiers):
        f = k / (len(tiers) - 1)
        mats = ("laub", "laub_dunkel") if f < 0.45 else (("laub_hell", "laub") if f < 0.9 else ("laub_hell", "laub_hell"))
        star_tier(body, rng, z0, z1, rad, tips, mats, droop=0.30 - 0.14 * f, lean=(rng.uniform(-0.05, 0.05), rng.uniform(-0.05, 0.05)), phase=rng.uniform(0, 6.28))
    if KIND == "fir":
        for k in range(4):  # cones hang below the tips near the top
            a = 1.57 * k + 0.5
            drop((0.5 * math.cos(a), 0.5 * math.sin(a), 3.22 - 0.1 * (k % 2)), 0.055, 0.26, "zapfen")
elif KIND == "pine":
    line = [(0, 0, -0.05), (0.10, 0.03, 1.6), (0.02, -0.06, 3.1), (0.16, 0.02, 4.4)]
    stem(body, line, [0.22, 0.16, 0.13, 0.07], 5, "rinde")
    roots(body, rng, 0.2, 0.42, 3, "rinde_dunkel")
    stem(body, [(0.06, 0.0, 2.2), (0.62, 0.22, 2.55)], [0.05, 0.015], 3, "rinde_dunkel")  # dead stub
    for p, q in (((0.04, -0.03, 2.8), (-0.85, 0.2, 3.5)), ((0.04, -0.03, 3.2), (0.85, -0.45, 3.85))):
        stem(body, [p, q], [0.07, 0.04], 3, "rinde")
    for c, s in (((-0.95, 0.22, 3.62), (0.75, 0.62, 0.36)), ((0.95, -0.5, 4.0), (0.72, 0.6, 0.36)), ((0.15, 0.35, 4.55), (1.0, 0.85, 0.46)), ((0.2, -0.05, 5.1), (0.62, 0.55, 0.5))):
        blob(body, rng, c, s, 6, GREEN, bottom=0.35)
elif KIND == "oak":
    stem(body, [(0, 0, -0.05), (0.06, 0.02, 0.75), (-0.02, 0.05, 1.7)], [0.36, 0.25, 0.22], 6, "rinde")
    roots(body, rng, 0.33, 0.75, 4, "rinde")
    for p, q in (((0, 0.05, 1.3), (0.95, 0.35, 2.3)), ((0, 0.02, 1.45), (-0.8, -0.35, 2.5))):
        stem(body, [p, q], [0.14, 0.08], 4, "rinde")
    for c, s in (((1.05, 0.4, 2.65), (0.85, 0.8, 0.68)), ((-0.95, -0.4, 2.8), (0.9, 0.8, 0.7)), ((0.05, 0.75, 3.1), (0.95, 0.8, 0.75)), ((0.1, -0.15, 3.85), (1.15, 1.05, 0.95))):
        blob(body, rng, c, s, 6, GREEN)
elif KIND == "birch":
    line = [(0, 0, -0.05), (0.07, 0.0, 1.5), (-0.03, 0.05, 3.2), (0.04, 0.02, 4.4)]
    radii = [0.15, 0.12, 0.085, 0.04]
    stem(body, line, radii, 5, "rinde")
    for k in range(7):  # dark marks around the trunk
        z = 0.15 + 0.36 * k
        a, r = 2.4 * k, 0.153 - 0.026 * z
        x, w = 0.047 * min(z, 1.5), 0.42
        face([(x + r * math.cos(a - w), r * math.sin(a - w), z), (x + r * math.cos(a + w), r * math.sin(a + w), z + 0.03), (x + 1.04 * r * math.cos(a), 1.04 * r * math.sin(a), z + 0.12)], "rinde_dunkel")
    for c, s in (((0.42, 0.18, 2.75), (0.6, 0.55, 0.72)), ((-0.45, -0.1, 3.2), (0.62, 0.55, 0.78)), ((0.2, -0.3, 3.75), (0.58, 0.55, 0.75)), ((0.0, 0.12, 4.5), (0.5, 0.48, 0.78))):
        blob(body, rng, c, s, 5, GREEN, bottom=0.9)
elif KIND == "apple":
    stem(body, [(0, 0, -0.05), (0.08, 0.02, 0.6), (0.0, 0.0, 1.25)], [0.2, 0.15, 0.13], 5, "rinde")
    stem(body, [(0.03, 0, 0.95), (0.6, 0.25, 1.6)], [0.08, 0.05], 3, "rinde")
    crown = [((0.62, 0.25, 1.95), (0.8, 0.75, 0.62)), ((-0.55, 0.15, 2.05), (0.85, 0.8, 0.66)), ((0.02, -0.25, 2.6), (0.9, 0.85, 0.72))]
    for c, s in crown:
        blob(body, rng, c, s, 6, GREEN)
    for k in range(8):  # apples on the outside of the clumps
        c, s = crown[k % 3]
        a = 2.4 * k + 0.4
        drop((c[0] + 0.93 * s[0] * math.cos(a), c[1] + 0.93 * s[1] * math.sin(a), c[2] + rng.uniform(-0.15, 0.2)), 0.085, 0.1, "apfel")
    for k in range(2):
        drop((0.75 * math.cos(2.2 + 2.6 * k), 0.75 * math.sin(2.2 + 2.6 * k), 0.07), 0.075, 0.08, "apfel")
elif KIND in ("linden", "beech"):
    tall = KIND == "linden"
    stem(body, [(0, 0, -0.05), (0.03, 0.02, 0.9), (0, 0, 2.0)], [0.27, 0.19, 0.15], 6, "rinde")
    roots(body, rng, 0.25, 0.55, 3, "rinde")
    clumps = [((0.45, 0.3, 2.1), (0.9, 0.85, 0.75)), ((-0.5, -0.2, 2.5), (0.9, 0.85, 0.85)), ((0.25, -0.35, 3.35), (0.95, 0.9, 0.9)), ((-0.05, 0.15, 4.35), (0.72, 0.7, 1.05))] if tall else \
             [((0.75, 0.1, 2.3), (0.95, 0.9, 0.7)), ((-0.65, 0.45, 2.45), (0.95, 0.9, 0.75)), ((-0.15, -0.65, 2.75), (0.95, 0.85, 0.75)), ((0.05, 0.05, 3.75), (1.1, 1.05, 1.15))]
    for c, s in clumps:
        blob(body, rng, c, s, 6, GREEN, bottom=0.7)
elif KIND in ("palm", "palm_lean"):
    # The trunk swells at the foot and bends; the one on the beach leans far out and rises again towards the light.
    line = [(0, 0, -0.05), (0.10, 0.02, 0.55), (0.34, 0.05, 2.2), (0.44, 0.02, 3.8), (0.40, 0.0, 5.0)] if KIND == "palm" else \
           [(-0.55, 0, -0.05), (-0.28, 0.02, 0.5), (0.38, 0.05, 1.5), (0.86, 0.02, 2.5), (1.10, 0.0, 3.6)]
    stem(body, line, [0.27, 0.17, 0.135, 0.12, 0.10], 5, "rinde")
    top = line[-1]
    palm_crown(body, rng, top, [(6, 1.75, 0.22, 1.05, 0.30), (5, 1.55, 0.72, 0.10, 0.27)], GREEN)
    for k in range(4):
        a = 1.57 * k + 0.4
        drop((top[0] + 0.19 * math.cos(a), top[1] + 0.19 * math.sin(a), top[2] - 0.12 - 0.05 * (k % 2)), 0.125, 0.14, "nuss")
elif KIND == "palm_date":
    # Rings of old stubs: the trunk widens at every other ring
    line = [(0, 0, -0.05), (0.02, 0, 0.7), (0.02, 0.02, 1.4), (0.0, 0.03, 2.1), (0.0, 0.0, 2.75), (0.0, 0.0, 3.15)]
    stem(body, line, [0.30, 0.21, 0.25, 0.19, 0.24, 0.17], 5, "rinde")
    palm_crown(body, rng, line[-1], [(6, 1.75, 0.35, 0.85, 0.24), (5, 1.45, 1.0, -0.35, 0.22)], GREEN)
    for k in range(3):  # bunches of dates
        a = 2.094 * k + 0.9
        drop((0.36 * math.cos(a), 0.36 * math.sin(a), 2.95), 0.13, 0.42, "dattel")
elif KIND == "palm_young":
    stem(body, [(0, 0, -0.05), (0.02, 0, 0.95)], [0.20, 0.15], 5, "rinde")
    palm_crown(body, rng, (0.02, 0, 0.9), [(5, 1.35, 0.50, 0.15, 0.23), (4, 0.95, 1.2, -1.3, 0.20)], GREEN)
elif KIND == "stone_pine":
    line = [(0, 0, -0.05), (0.08, 0.03, 1.3), (-0.04, 0.0, 2.7), (0.03, 0.02, 3.7)]
    stem(body, line, [0.24, 0.17, 0.14, 0.09], 5, "rinde")
    roots(body, rng, 0.21, 0.45, 3, "rinde")
    for q in ((1.0, 0.35, 3.95), (-0.95, 0.3, 4.0), (-0.05, -0.95, 4.0)):
        stem(body, [(-0.02, 0.0, 2.75), q], [0.09, 0.05], 3, "rinde")
    for c, s in (((0.95, 0.4, 4.2), (0.98, 0.9, 0.46)), ((-0.9, 0.42, 4.25), (0.98, 0.9, 0.46)), ((0.0, -0.95, 4.22), (0.98, 0.9, 0.46)), ((0.0, 0.0, 4.6), (1.15, 1.1, 0.55))):
        blob(body, rng, c, s, 6, GREEN, bottom=0.3)
elif KIND == "olive":
    # Two trunks wound around each other from one broad foot
    stem(body, [(0.0, 0.02, -0.05), (0.14, 0.08, 0.5), (-0.05, 0.12, 1.0), (0.45, 0.25, 1.75)], [0.32, 0.19, 0.16, 0.08], 5, "rinde")
    stem(body, [(-0.05, -0.04, -0.05), (-0.12, -0.10, 0.55), (0.02, -0.12, 1.0), (-0.5, -0.25, 1.8)], [0.24, 0.16, 0.14, 0.07], 4, "rinde")
    roots(body, rng, 0.3, 0.65, 3, "rinde")
    for c, s in (((0.68, 0.3, 2.1), (0.78, 0.72, 0.52)), ((-0.7, -0.3, 2.15), (0.8, 0.72, 0.55)), ((0.0, 0.6, 2.4), (0.72, 0.66, 0.5)), ((0.1, -0.35, 2.7), (0.8, 0.72, 0.6))):
        blob(body, rng, c, s, 5, GREEN, jitter=0.2)
elif KIND == "cypress":
    stem(body, [(0, 0, -0.05), (0, 0, 0.7)], [0.15, 0.12], 5, "rinde")
    # A flame: rings that swell and close again, every other rib set back
    rings = []
    n = 8
    for z, r in ((0.45, 0.30), (1.3, 0.58), (2.7, 0.62), (4.2, 0.42)):
        turn = rng.uniform(-0.12, 0.12)
        rings.append([bm.verts.new(((r * (0.80 if k % 2 else 1.08)) * math.cos(6.283 * k / n + turn), (r * (0.80 if k % 2 else 1.08)) * math.sin(6.283 * k / n + turn),
                                    z + rng.uniform(-0.14, 0.14))) for k in range(n)])
    tip, low = bm.verts.new((0.05, 0.03, 6.0)), bm.verts.new((0, 0, 0.6))
    for q in range(len(rings) - 1):
        for k in range(n):
            j = (k + 1) % n
            bm.faces.new((rings[q][k], rings[q][j], rings[q + 1][j], rings[q + 1][k])).material_index = body._mi(GREEN[1 if (k + q) % 2 else 0])
    for k in range(n):
        j = (k + 1) % n
        bm.faces.new((rings[-1][k], rings[-1][j], tip)).material_index = body._mi(GREEN[2 if k % 2 else 1])
        bm.faces.new((rings[0][k], rings[0][j], low)).material_index = body._mi(GREEN[0])
else:
    stem(body, [(0, 0, -0.05), (0.08, 0.0, 1.1), (-0.05, 0.08, 2.3), (0.12, 0.02, 3.3)], [0.3, 0.21, 0.16, 0.10], 5, "rinde", cap="rinde_dunkel")
    roots(body, rng, 0.28, 0.65, 4, "rinde")
    for p, m, q in (((0.0, 0.05, 1.7), (0.6, 0.35, 2.3), (0.75, 0.5, 3.1)), ((0.0, 0.05, 2.1), (-0.65, -0.1, 2.6), (-1.15, 0.1, 2.75)), ((0.05, 0.04, 2.7), (0.1, -0.5, 3.2), (0.0, -0.75, 3.95))):
        stem(body, [p, m, q], [0.10, 0.06, 0.015], 3, "rinde")
    # a hollow, a bracket fungus on each side, a piece of hanging moss
    face([(0.21, -0.09, 1.15), (0.215, 0.07, 1.2), (0.20, 0.03, 1.48), (0.205, -0.06, 1.42)], "rinde_dunkel")
    for z, a in ((0.75, 1.6), (0.95, 1.9), (0.6, 4.4)):
        c, s = math.cos(a), math.sin(a)
        face([(0.06 + 0.2 * c - 0.11 * s, 0.2 * s + 0.11 * c, z), (0.06 + 0.2 * c + 0.11 * s, 0.2 * s - 0.11 * c, z), (0.06 + 0.4 * c, 0.4 * s, z - 0.03)], "pilz")
    face([(-0.55, -0.08, 2.5), (-0.8, 0.0, 2.64), (-0.68, -0.03, 2.1)], "laub")

root = empty("tree", (0, 0, 0), col)
body.finish("baum", (0, 0, 0), col, root)
