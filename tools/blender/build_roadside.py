# Small things along the roads (devlog 072), for art/models/roadside_<kind>_<variant>.blend. Run in Blender:
#   exec(open("tools/blender/build_roadside.py").read(), {"__name__": "build", "KIND": "kerb", "VARIANT": 2})
#
# They are baked into the terrain chunks by the thousand along the edges of the roads (terrain3d.cpp, RoadDresser), like the
# trees: around the origin, foot at z = 0, a single mesh, no animation, hardly any triangles. Nothing has a bottom: nobody
# ever sees it.
#
# KIND (or NEULAND_KIND) and VARIANT 1..3 (or NEULAND_VARIANT):
#   tuft    a tuft of grass, single triangles as blades, ~0.4 m high                       <= 8 triangles
#   stone   a field stone with a faceted top, ~0.35 m across                               <= 16 triangles
#   kerb    a roughly hewn kerb stone, ~0.66 m long along x, rising ~0.13 m over the road  <= 12 triangles
# The random numbers depend only on kind and variant: the same run always builds the same model.
import math
import os
import random

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
KIND = str(globals().get("KIND", os.environ.get("NEULAND_KIND", "tuft")))
VARIANT = int(globals().get("VARIANT", os.environ.get("NEULAND_VARIANT", 1)))
if KIND not in ("tuft", "stone", "kerb"):
    raise ValueError("KIND must be tuft, stone or kerb, not '%s'" % KIND)
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty = kit["Part"], kit["material"], kit["empty"]

NAME = "roadside_%s_%d" % (KIND, VARIANT)
bpy.context.scene.name = NAME
col = kit["fresh_collection"]("modell")
for name, hexc in {"halm": "#6f9a3c", "halm_hell": "#93b552", "stein": "#9a948a", "stein_hell": "#b3ada1"}.items():
    material(name, hexc)

rng = random.Random("%s%d" % (KIND, VARIANT))
body = Part()
bm = body.bm


def face(points, mat):
    bm.faces.new([bm.verts.new(p) for p in points]).material_index = body._mi(mat)


if KIND == "tuft":
    # Blades lean outwards in all directions; each is one triangle with a broad foot, so it can be seen from above too.
    n = (7, 6, 8)[VARIANT - 1]
    for k in range(n):
        a = 2 * math.pi * (k + rng.uniform(-0.3, 0.3)) / n
        h = rng.uniform(0.26, 0.46)
        lean = rng.uniform(0.12, 0.30)
        d = (math.cos(a), math.sin(a))
        w = rng.uniform(0.05, 0.08)
        foot = (d[0] * 0.05, d[1] * 0.05)
        face([(foot[0] - d[1] * w, foot[1] + d[0] * w, 0.0), (foot[0] + d[1] * w, foot[1] - d[0] * w, 0.0),
              (foot[0] + d[0] * lean, foot[1] + d[1] * lean, h)], "halm_hell" if k % 3 == 0 else "halm")
elif KIND == "stone":
    n = (5, 6, 5)[VARIANT - 1]
    r, h = (0.17, 0.21, 0.14)[VARIANT - 1], (0.13, 0.16, 0.10)[VARIANT - 1]
    phase = rng.uniform(0, 1)
    low, high = [], []
    for k in range(n):
        a = 2 * math.pi * (k + phase + rng.uniform(-0.2, 0.2)) / n
        f = rng.uniform(0.82, 1.15)
        low.append(bm.verts.new((r * f * 1.15 * math.cos(a), r * f * 0.9 * math.sin(a), -0.04)))
        g = f * rng.uniform(0.5, 0.68)
        high.append(bm.verts.new((r * g * 1.15 * math.cos(a), r * g * 0.9 * math.sin(a), h * rng.uniform(0.78, 1.0))))
    for k in range(n):
        j = (k + 1) % n
        bm.faces.new((low[k], low[j], high[j], high[k])).material_index = body._mi("stein")
    bm.faces.new(high).material_index = body._mi("stein_hell")
else:
    # Half length, half width; the upper edges are set in, every corner is a little off: hewn, not cast.
    lx, ly, h = (0.33, 0.35, 0.31)[VARIANT - 1], 0.125, (0.13, 0.115, 0.145)[VARIANT - 1]

    def j(v, d):
        return v + rng.uniform(-d, d)
    low = [bm.verts.new((sx * j(lx, 0.02), sy * j(ly, 0.015), -0.22)) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    high = [bm.verts.new((sx * j(lx - 0.045, 0.018), sy * j(ly - 0.035, 0.012), j(h, 0.016))) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    for k in range(4):
        i = (k + 1) % 4
        bm.faces.new((low[k], low[i], high[i], high[k])).material_index = body._mi("stein")
    bm.faces.new((high[0], high[1], high[2])).material_index = body._mi("stein_hell")
    bm.faces.new((high[0], high[2], high[3])).material_index = body._mi("stein_hell")

root = empty("roadside", (0, 0, 0), col)
body.finish(KIND, (0, 0, 0), col, root)
