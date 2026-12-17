# Parts the workshops of the tool chain share (devlog 084), on top of modelkit.py: round wood, heaps, smoke, a worker, and curves for
# the clips. Load both with exec; `setup(kit, col, root)` first for the functions that create objects.
import math

_K = {}


def setup(kit, col, root):
    _K.update(kit=kit, col=col, root=root)


def pole(part, a, b, r, mat, n=5, end=None, r1=None):
    """Round wood from a to b in any direction; `end` = material of both ends, r1 = radius at b."""
    d = [b[i] - a[i] for i in range(3)]
    l = math.sqrt(sum(v * v for v in d))
    d = [v / l for v in d]
    u = (0.0, 0.0, 1.0) if abs(d[2]) < 0.9 else (1.0, 0.0, 0.0)
    s = [d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0]]
    m = math.sqrt(sum(v * v for v in s))
    s = [v / m for v in s]
    t = [d[1] * s[2] - d[2] * s[1], d[2] * s[0] - d[0] * s[2], d[0] * s[1] - d[1] * s[0]]
    rings = [[tuple(p[i] + q * (math.cos(2 * math.pi * k / n) * s[i] + math.sin(2 * math.pi * k / n) * t[i]) for i in range(3)) for k in range(n)]
             for p, q in ((a, r), (b, r if r1 is None else r1))]
    part.loft(rings, [mat] * n, cap0=end or mat, cap1=end or mat)


def heap(part, rng, cx, cy, r, h, mats, z0=0.08, n=8):
    """A heap of loose stuff; `mats` = (material, weight) pairs."""
    names, weights = zip(*mats)
    rings = []
    for f, z in ((1.0, 0.0), (0.72, 0.5), (0.3, 0.95)):
        rings.append([part.bm.verts.new((cx + r * f * rng.uniform(0.82, 1.1) * math.cos(2 * math.pi * k / n), cy + r * f * rng.uniform(0.82, 1.1) * math.sin(2 * math.pi * k / n),
                                         z0 + h * z * rng.uniform(0.85, 1.1))) for k in range(n)])
    for lo, hi in zip(rings, rings[1:]):
        for k in range(n):
            j = (k + 1) % n
            for tri in ((lo[k], lo[j], hi[j]), (lo[k], hi[j], hi[k])):
                part.bm.faces.new(tri).material_index = part._mi(rng.choices(names, weights)[0])
    part.bm.faces.new(rings[-1]).material_index = part._mi(names[0])


def puff(name, at, r, mat, parent=None):
    """A soft ball of smoke whose origin is its middle: scale and move it."""
    q = _K["kit"]["Part"]()
    q.loft([[(s * r * math.cos(0.4 * math.pi * k), s * r * math.sin(0.4 * math.pi * k), z * r) for k in range(5)] for z, s in ((-0.75, 0.4), (-0.25, 1.0), (0.35, 1.0), (0.8, 0.45))],
           [mat] * 5, cap0=mat, cap1=mat)
    ob = q.finish(name, (0, 0, 0), _K["col"], parent or _K["root"])
    ob.location = at
    ob["pivot"] = list(at)
    return ob


def ring(name, at, r, thick, mat, n=10):
    """A smoke ring lying flat, origin in its middle."""
    q = _K["kit"]["Part"]()
    sect = [(1.0, 0.0), (0.0, 1.0), (-1.0, 0.0), (0.0, -1.0)]
    vs = [[q.bm.verts.new(((r + thick * c) * math.cos(2 * math.pi * k / n), (r + thick * c) * math.sin(2 * math.pi * k / n), thick * z)) for c, z in sect] for k in range(n)]
    for k in range(n):
        for m in range(4):
            a, b = vs[k], vs[(k + 1) % n]
            q.bm.faces.new((a[m], b[m], b[(m + 1) % 4], a[(m + 1) % 4])).material_index = q._mi(mat)
    ob = q.finish(name, (0, 0, 0), _K["col"], _K["root"])
    ob.location = at
    ob["pivot"] = list(at)
    return ob


def figure(part, x, y, shirt, trousers, skin, hat=None, apron=None):
    """A standing worker looking towards -y, 1.9 m with the hat; the arms are up to the caller."""
    for s in (-1, 1):
        part.frustum((x + s * 0.16, y, 0.08), (0.11, 0.13), (x + s * 0.13, y, 0.8), (0.13, 0.14), trousers)
    part.frustum((x, y, 0.75), (0.3, 0.2), (x, y, 1.45), (0.34, 0.21), shirt)
    if apron:
        part.frustum((x, y - 0.2, 0.45), (0.26, 0.03), (x, y - 0.215, 1.3), (0.2, 0.03), apron)
    part.prism((x, y, 1.66), "Z", 0.17, 0.17, 6, skin)
    if hat:
        part.prism((x, y, 1.84), "Z", 0.2, 0.07, 6, hat, r1=0.16)


# --- Curves over the phase t = 0..1 of a clip --------------------------------------------------------------------------------
def ease(a, b, t):
    u = min(max((t - a) / (b - a), 0.0), 1.0)
    return u * u * (3 - 2 * u)


def bump(t, c, w):
    """One half wave from c to c + w."""
    u = (t - c) / w
    return math.sin(math.pi * u) if 0.0 < u < 1.0 else 0.0


def age(t, start, life):
    """Share of its life something that begins at `start` has behind it, None = not there."""
    a = (t - start) / life
    return a if 0.0 < a < 1.0 else None


def swell(a, top):
    """Scale track of a puff: appears, grows to `top`, vanishes."""
    if a is None:
        return -0.99
    s = min(a / 0.2, 1.0) * (0.45 + 0.55 * a) if a < 0.65 else (0.45 + 0.55 * a) * (1.0 - (a - 0.65) / 0.35)
    return max(0.01, s * top) - 1.0
