# Parts of trees (devlog 075, palms 104), shared by build_tree.py and build_workspot_woodcutter.py. Loaded with exec() like modelkit.py; needs
# a Part of it and a random.Random. Metres, z up.
#
# The game draws faces from both sides and derives the light from their slope. So tiers and crowns need no inner side, and
# every edge between two faces is visible: shape comes from few, well-placed edges.
import math

TAU = 2 * math.pi


def star_tier(part, rng, z0, z1, r, tips, mats, droop=0.22, notch=0.58, lean=(0.0, 0.0), phase=0.0, base=(0.0, 0.0)):
    """One tier of a conifer: branches from the trunk at z1 out to drooping tips, with deep notches between them. Each branch is
    a ridge of two faces, mats = (one side, other side). 2 * tips triangles."""
    bm = part.bm
    apex = bm.verts.new((base[0] + lean[0], base[1] + lean[1], z1))
    ring = []
    for k in range(tips):
        a = phase + TAU * (k + rng.uniform(-0.16, 0.16)) / tips
        f = r * rng.uniform(0.82, 1.12)
        ring.append(bm.verts.new((base[0] + f * math.cos(a), base[1] + f * math.sin(a), z0 - droop * f / r + rng.uniform(-0.05, 0.05))))
        b = phase + TAU * (k + 0.5 + rng.uniform(-0.1, 0.1)) / tips
        g = r * notch * rng.uniform(0.9, 1.1)
        ring.append(bm.verts.new((base[0] + g * math.cos(b), base[1] + g * math.sin(b), z0 + 0.10 * (z1 - z0) - 0.06)))
    n = len(ring)
    for k in range(n):
        bm.faces.new((ring[k], ring[(k + 1) % n], apex)).material_index = part._mi(mats[k % 2])


def blob(part, rng, c, r, n, mats, jitter=0.14, bottom=0.55):
    """A clump of leaves: two rings and two poles, mats = (below, middle, top). r = (x, y, z); `bottom` flattens the lower side.
    4 * n triangles."""
    bm = part.bm
    phase = rng.uniform(0, 1)
    rings = []
    for q, (k_r, k_z) in enumerate(((0.92, -0.38 * bottom), (0.84, 0.42))):
        ring = []
        for k in range(n):
            a = TAU * (k + phase + 0.5 * q + rng.uniform(-0.12, 0.12)) / n
            f = k_r * rng.uniform(1 - jitter, 1 + jitter)
            ring.append(bm.verts.new((c[0] + r[0] * f * math.cos(a), c[1] + r[1] * f * math.sin(a), c[2] + r[2] * (k_z + rng.uniform(-0.1, 0.1)))))
        rings.append(ring)
    low = bm.verts.new((c[0], c[1], c[2] - r[2] * bottom))
    top = bm.verts.new((c[0] + r[0] * rng.uniform(-0.2, 0.2), c[1] + r[1] * rng.uniform(-0.2, 0.2), c[2] + r[2]))
    for k in range(n):
        j = (k + 1) % n
        bm.faces.new((rings[0][k], rings[0][j], low)).material_index = part._mi(mats[0])
        bm.faces.new((rings[0][k], rings[0][j], rings[1][k])).material_index = part._mi(mats[1])
        bm.faces.new((rings[0][j], rings[1][j], rings[1][k])).material_index = part._mi(mats[1])
        bm.faces.new((rings[1][k], rings[1][j], top)).material_index = part._mi(mats[2])


def stem(part, points, radii, n, mat, cap=None):
    """Trunk or bough through `points` as an n-sided tube, open at both ends (the ends are in the ground or among leaves) unless
    `cap` names a material for the upper one. 2 * n triangles per piece."""
    rings = []
    for p, r in zip(points, radii):
        rings.append([(p[0] + r * math.cos(TAU * k / n + 0.3), p[1] + r * math.sin(TAU * k / n + 0.3), p[2]) for k in range(n)])
    part.loft(rings, [mat] * n, cap1=cap)


def roots(part, rng, r, length, count, mat):
    """Roots running out from the foot of the trunk: a ridge of two faces each."""
    phase = rng.uniform(0, 1)
    for k in range(count):
        a = TAU * (k + phase + rng.uniform(-0.15, 0.15)) / count
        c, s = math.cos(a), math.sin(a)
        w, l = r * 0.55, length * rng.uniform(0.8, 1.2)
        top, tip = (c * r * 0.8, s * r * 0.8, r * 1.5), (c * l, s * l, -0.03)
        for side in (-1, 1):
            foot = (c * r - side * s * w, s * r + side * c * w, -0.03)
            part.bm.faces.new([part.bm.verts.new(p) for p in (top, tip, foot)]).material_index = part._mi(mat)


def frond(part, c, a, length, rise, drop, width, mats):
    """A palm frond from the top of the trunk at c towards the angle a: it climbs by `rise`, arches over and ends `drop` below c.
    Across it is a roof of two halves, mats = (one half, other half). 8 triangles."""
    bm = part.bm
    d, side = (math.cos(a), math.sin(a)), (-math.sin(a), math.cos(a))

    def at(along, across, z):
        return bm.verts.new((c[0] + d[0] * along * length + side[0] * across, c[1] + d[1] * along * length + side[1] * across, c[2] + z))

    base, tip = at(0.0, 0.0, 0.0), at(1.0, 0.0, -drop)
    rows = []
    for along, w, z in ((0.36, 0.85, rise), (0.74, 1.0, rise * 0.75 - drop * 0.32)):
        rows.append((at(along, width * w, z - 0.55 * width * w), at(along, 0.0, z), at(along + 0.02, -width * w, z - 0.55 * width * w)))
    for k in (0, 1):
        mat = part._mi(mats[k])
        for f in ((base, rows[0][k], rows[0][k + 1]), (rows[0][k], rows[1][k], rows[1][k + 1], rows[0][k + 1]), (rows[1][k], tip, rows[1][k + 1])):
            bm.faces.new(f).material_index = mat


def palm_crown(part, rng, c, tiers, mats):
    """Tiers of fronds around c, tiers = [(count, length, rise, drop, width)] from the drooping ones at the bottom to the upright ones in
    the middle; mats = (dark, middle, light)."""
    phase = rng.uniform(0, 1)
    for t, (count, length, rise, drop, width) in enumerate(tiers):
        pair = (mats[1], mats[0]) if t == 0 else (mats[2], mats[1])
        for k in range(count):
            a = TAU * (k + phase + 0.5 * t + rng.uniform(-0.14, 0.14)) / count
            frond(part, c, a, length * rng.uniform(0.9, 1.08), rise * rng.uniform(0.85, 1.15), drop * rng.uniform(0.8, 1.2), width, pair)
