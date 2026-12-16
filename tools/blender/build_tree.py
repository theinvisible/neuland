# Trees (devlog 075, before that 066) for art/models/tree_<kind>.blend. Run in Blender:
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
# The random numbers depend only on the kind: the same run always builds the same tree.
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
KIND = str(globals().get("KIND", os.environ.get("NEULAND_KIND", "fir")))
KINDS = ("fir", "spruce", "pine", "sapling", "oak", "birch", "apple", "linden", "beech", "snag")
if KIND not in KINDS:
    raise ValueError("KIND must be one of %s, not '%s'" % (", ".join(KINDS), KIND))
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
exec(open(ROOT + "/tools/blender/treekit.py").read(), kit)
Part, material, empty = kit["Part"], kit["material"], kit["empty"]
star_tier, blob, stem, roots = kit["star_tier"], kit["blob"], kit["stem"], kit["roots"]

bpy.context.scene.name = "tree_" + KIND
col = kit["fresh_collection"]("modell")
LEAVES = {"fir": ("#24583a", "#2f6b3c", "#3f8246"), "spruce": ("#235a3a", "#2d6c44", "#42864e"), "pine": ("#3a6236", "#4d7c40", "#6a9a4c"),
          "sapling": ("#35723c", "#468a44", "#62a552"), "oak": ("#3c6a2e", "#4f8438", "#6da146"), "birch": ("#6a963c", "#86b048", "#a6c85a"),
          "apple": ("#44782f", "#5a933a", "#79ae49"), "linden": ("#3f7a35", "#55953f", "#78b34e"), "beech": ("#4a2028", "#5c2830", "#743840"),
          "snag": ("#5c6b3a", "#5c6b3a", "#5c6b3a")}[KIND]
BARK = {"pine": "#a8663c", "birch": "#f4f1ea", "snag": "#8c8274", "oak": "#5f4a36", "beech": "#7a7068"}.get(KIND, "#5e4632")
for name, hexc in {"rinde": BARK, "rinde_dunkel": {"birch": "#3a3632", "snag": "#3a322a"}.get(KIND, "#4a3626"), "laub_dunkel": LEAVES[0], "laub": LEAVES[1],
                   "laub_hell": LEAVES[2], "zapfen": "#8a5a34", "apfel": "#cc3a2c", "pilz": "#d89a58"}.items():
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
