# Felder und Weide (1x1 Tile = 5 x 5 m) fuer art/models/field_<art>.blend bzw. pasture.blend. Ausfuehren in Blender,
# z.B. ueber das Blender-MCP:  exec(open("tools/blender/build_field.py").read(), {"__name__": "build", "KIND": "grain"})
#
# KIND (exec-Namensraum oder NEULAND_KIND, Vorgabe grain) waehlt das Modell:
#   grain    Getreidereihen mit angedeuteten Aehren             -> field_grain.blend / field_grain.glb
#   tobacco  Tabakpflanzen mit breiten Blaettern                 -> field_tobacco
#   sugar    hohes Zuckerrohr                                    -> field_sugar
#   pasture  Weide mit Zaun und zwei Schafen                     -> pasture
#   alpaca   alpaca pasture with a fence and two alpacas           -> alpaca_pasture (devlog 088)
#   safflower rows of thistles with orange and yellow tufts           -> field_safflower (devlog 091)
# Wie im parts-Modell liegen vier Reihen entlang x. Felder gibt es sehr viele: hoechstens 400 Dreiecke (mit einem
# Tierchen 450, in every joined shape), hoechstens drei bewegte Objekte. Pflanzen und Schafe bauen dieselben Funktionen wie in den Hoefen
# (build_farm_tobacco.py: plant, build_farm_sugar.py: cane, build_farm_sheep.py: sheep, build_farm_alpaca.py: alpaca,
# build_farm_safflower.py: thistle) — wer
# dort etwas aendert, aendert es hier mit.
#
# Umlauf "spiel" (48 Bilder, verspielt):
#   grain    eine Kraehe auf dem Arm der Vogelscheuche kraechzt, fliegt eine Runde um die Scheuche und landet wieder
#   tobacco  zwei Schmetterlinge umtanzen einander und ziehen dabei eine Runde ueber das Feld
#   sugar    eine Windboe laeuft durch die Reihen, das Rohr wiegt sich (drei Reihengruppen)
#   pasture  ein Schaf grast, das andere macht zwei Bockspruenge
#   alpaca   one alpaca grazes, the other kneels down, rolls on its side and gets up again
#   safflower a bumblebee visits three flowers in turn, sits on each for a while and buzzes back to the first
#
# Konvention wie bei Gebaeuden: Footprint x in [0, 5], y in [-5, 0]; die Bodenplatte reicht von z = -1.25 bis 0.15.
#
# Joined fields (devlog 105): neighbouring fields of one kind are drawn as one field, neighbouring pastures as one pen. So the
# ground, the fence and the ends of the grain rows are pieces of their own, and the name of a node says when it is there
# (data/model_defs.h, ModelPartUse); n = -z = the side at y = 0, e = +x:
#   join:<condition>  only where these neighbours are there (+) or not (-), e.g. join:-n+e: the north side is open, but the field
#                     goes on in the east. A diagonal (ne, se, sw, nw) counts only where both sides beside it are joined.
#                     Without a condition always, but it does not turn with the animals ("turn" in models.json).
#   yard:<side>       a strip of ground that closes the gap to the yard of the farm on this side (its plate starts 0.25 m inside)
#   rare:<name>       only on some tiles of a large field: the scarecrow with its crow, butterflies, the bumblebee
# Everything else is on every tile. What crosses the edge of a tile repeats every 5 m: four rows 1.25 m apart, plants every 1.67 m.
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
KIND = str(globals().get("KIND", os.environ.get("NEULAND_KIND", "grain")))
if KIND not in ("grain", "tobacco", "sugar", "pasture", "alpaca", "safflower"):
    raise ValueError("KIND must be grain, tobacco, sugar, pasture, alpaca or safflower, not %r" % KIND)
NAME = {"pasture": "pasture", "alpaca": "alpaca_pasture"}.get(KIND, "field_" + KIND)
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = NAME
col = kit["fresh_collection"]("modell")
COLORS = {
    "grain": {"erde": "#a8863c", "halm": "#d9b44a", "aehre": "#f0d070", "holz_dunkel": "#5c4230", "hemd": "#b04a30",
              "hut": "#c8a850", "kraehe": "#2a2a30", "schnabel": "#d8a030"},
    "tobacco": {"erde": "#7a5a34", "blatt": "#5f8a3a", "falter": "#f2d02a", "falter_weiss": "#f4f0e8",
                "falter_koerper": "#3a3028"},
    "sugar": {"erde": "#9a8a4a", "rohr": "#b8c95a", "blatt": "#8fae48"},
    "pasture": {"gras": "#7bb85a", "zaun": "#8b6b3e", "wolle": "#f4f1e8", "schaf_kopf": "#3a3a3a"},
    "alpaca": {"gras": "#7bb85a", "zaun": "#8b6b3e", "alpaka": "#ece0c6", "alpaka_braun": "#a5703f", "alpaka_dunkel": "#4e3626"},
    "safflower": {"erde": "#7a5a34", "blatt": "#6a9a3a", "bluete": "#e8701e", "bluete_gelb": "#f2b42a", "hummel": "#e8b828",
                  "hummel_dunkel": "#2a2420", "fluegel": "#e8eef0"},
}[KIND]
for name, hexc in COLORS.items():
    material(name, hexc)

body = Part()
B = body.box
ROWS = (-0.625, -1.875, -3.125, -4.375)   # Reihenmitten (y): the same distance across the edge to the next tile
PLANTS = (5 / 6, 2.5, 25 / 6)             # plants in a row (x), likewise
joins = {}                                # condition -> Part, finished as join:<condition>
yards = {}


def join(cond):
    return joins.setdefault(cond, Part())


def side_box(part, side, t, d, z, mat, faces="ztTdD", outer=None):
    """Box along one side of the tile: t = (from, to) along it (0 = west or north end), d = (from, to) inwards from the edge,
    z = (from, to). `faces`: z top, t / T the two ends, d / D the outer and the inner face, b bottom. What nobody sees is left out. `outer`: height of the top at its outer edge, for a slope."""
    def pt(tt, dd, zz):
        return part.bm.verts.new({"n": (tt, -dd, zz), "s": (tt, dd - 5, zz), "w": (dd, -tt, zz), "e": (5 - dd, -tt, zz)}[side])
    v = [[[pt(tt, dd, outer if outer is not None and k == 0 and zz == z[1] else zz) for zz in z] for k, dd in enumerate(d)] for tt in t]
    quads = {"z": (v[0][0][1], v[1][0][1], v[1][1][1], v[0][1][1]), "b": (v[0][0][0], v[1][0][0], v[1][1][0], v[0][1][0]),
             "t": (v[0][0][0], v[0][1][0], v[0][1][1], v[0][0][1]), "T": (v[1][0][0], v[1][1][0], v[1][1][1], v[1][0][1]),
             "d": (v[0][0][0], v[1][0][0], v[1][0][1], v[0][0][1]), "D": (v[0][1][0], v[1][1][0], v[1][1][1], v[0][1][1])}
    for f in faces:
        part.bm.faces.new(quads[f]).material_index = part._mi(mat)


SIDES = {"n": ("w", "e"), "s": ("w", "e"), "w": ("n", "s"), "e": ("n", "s")}   # side -> its neighbours at t = 0 and t = 5
RIM, TOP = 0.15, 0.15                                                       # margin of the plate of a single field, its height
YARD = 0.1                                                                  # height of the yard of a farm: the ground slopes down to it


def ground(mat):
    side_box(join(""), "n", (RIM, 5 - RIM), (RIM, 5 - RIM), (-1.25, TOP), mat)
    for s, ends in SIDES.items():
        side_box(join("+" + s), s, (RIM, 5 - RIM), (0, RIM), (-0.3, TOP), mat, "z")
        for k, b in enumerate(ends):
            side_box(join("+%s-%s" % (s, b)), s, (RIM, 5 - RIM), (0, RIM), (-0.3, TOP), mat, "tT"[k])
        side_box(yards.setdefault(s, Part()), s, (0, 5), (-0.25, 0), (-0.3, TOP), mat, "ztT", YARD)
        if s in "ns":
            for k, b in enumerate(ends):
                t = (0, RIM) if k == 0 else (5 - RIM, 5)
                side_box(join("+%s+%s" % (s, b)), s, t, (0, RIM), (-0.3, TOP), mat, "z")
                side_box(join("+%s+%s-%s%s" % (s, b, s, b)), s, t, (0, RIM), (-0.3, TOP), mat, "d" + "tT"[k])


def fence(mat):
    IN = 0.3   # the fence stands this far inside

    def post(part, s, t, half=0.07):
        side_box(part, s, (t - half, t + half), (IN - 0.07, IN + 0.07), (TOP, 0.95), mat)

    def rails(part, s, t):
        for z in (0.45, 0.78):
            side_box(part, s, t, (IN - 0.03, IN + 0.03), (z - 0.05, z + 0.05), mat, "zbdD")

    for s, ends in SIDES.items():
        rails(join("-" + s), s, (IN, 5 - IN))
        post(join("-" + s), s, 2.5)
        for k, b in enumerate(ends):
            t, edge = ((0, IN), 0.035) if k == 0 else ((5 - IN, 5), 4.965)
            on = join("-%s+%s" % (s, b))      # the fence goes on: up to the edge, where each of the two tiles sets half a post
            rails(on, s, t)
            post(on, s, edge, 0.035)
            ns, ew = (s, b) if s in "ns" else (b, s)
            rails(join("+%s+%s-%s%s" % (ns, ew, ns, ew)), s, t)   # the pen goes around a corner: its fence comes in from both neighbours
            if s in "ns":
                post(join("-%s-%s" % (s, b)), s, (IN, 5 - IN)[k])
                post(join("+%s+%s-%s%s" % (s, b, s, b)), s, (IN, 5 - IN)[k])


def sheep(part, x, y, facing, z0=0.1, head=None, size=1.0):
    """Schaf um (x, y), Kopf nach +x (facing=1) bzw. -x (facing=-1), Hufe auf z0. Rumpf 0.86 m lang, Ruecken auf
    z0 + 0.87, rund 100 Dreiecke; `size` verkleinert es (Lamm). Ohne `head` landet der Kopf im selben Teil, sonst im
    Part `head` (eigenes Objekt, Drehpunkt = Rueckgabewert, der Nacken)."""
    s = size
    part.prism((x, y, z0 + 0.58 * s), "X", 0.29 * s, 0.43 * s, 8, "wolle", phase=math.pi / 8)
    for dx in (-0.3, 0.3):
        for dy in (-0.14, 0.14):
            part.box((x + (dx - 0.05) * s, y + (dy - 0.05) * s, z0), (x + (dx + 0.05) * s, y + (dy + 0.05) * s, z0 + 0.36 * s),
                     "schaf_kopf")
    hx = x + facing * 0.46 * s
    hp = head if head is not None else part
    # Kopf: vom Hals schraeg nach vorn-oben, Ohren quer
    hp.frustum((hx, y, z0 + 0.62 * s), (0.13 * s, 0.13 * s), (hx + facing * 0.32 * s, y, z0 + 0.78 * s), (0.08 * s, 0.09 * s),
               "schaf_kopf", axis="X")
    hp.box((hx + facing * 0.06 * s - 0.04 * s, y - 0.22 * s, z0 + 0.78 * s), (hx + facing * 0.06 * s + 0.04 * s, y + 0.22 * s, z0 + 0.84 * s),
           "schaf_kopf")
    return (hx, y, z0 + 0.66 * s)   # Drehpunkt des Kopfes (Nacken)


def alpaca(part, x, y, facing, z0=0.1, head=None, size=1.0, coat="alpaka"):
    """Alpaca around (x, y), head towards +x (facing=1) or -x (facing=-1), hooves on z0. Body 0.84 m long, back at z0 + 1.06, the
    ears at z0 + 1.85; about 116 triangles. Without `head` neck and head go into the same part, else into the part `head` (its own
    object, pivot = the return value, the base of the neck). The same function is in build_farm_alpaca.py: change both."""
    s, f = size, facing
    part.prism((x, y, z0 + 0.8 * s), "X", 0.26 * s, 0.42 * s, 6, coat, phase=math.pi / 6)
    for dx in (-0.28, 0.28):
        for dy in (-0.12, 0.12):
            part.box((x + (dx - 0.05) * s, y + (dy - 0.05) * s, z0), (x + (dx + 0.05) * s, y + (dy + 0.05) * s, z0 + 0.62 * s), coat)
    nx = x + f * 0.34 * s
    hp = head if head is not None else part
    hp.frustum((nx, y, z0 + 0.82 * s), (0.14 * s, 0.13 * s), (nx + f * 0.08 * s, y, z0 + 1.6 * s), (0.1 * s, 0.1 * s), coat)
    hp.frustum((nx + f * 0.02 * s, y, z0 + 1.62 * s), (0.11 * s, 0.11 * s), (nx + f * 0.32 * s, y, z0 + 1.55 * s), (0.06 * s, 0.065 * s),
               coat, axis="X")
    for sy in (-1, 1):  # banana ears
        hp.frustum((nx + f * 0.05 * s, y + sy * 0.07 * s, z0 + 1.68 * s), (0.03 * s, 0.025 * s),
                   (nx + f * 0.08 * s, y + sy * 0.1 * s, z0 + 1.88 * s), (0.015 * s, 0.015 * s), "alpaka_dunkel")
    return (nx, y, z0 + 0.82 * s)


def plant(part, x, y, z0, h, ang, mat="blatt"):
    """Tabakpflanze: schmaler Stiel, ein Kranz grosser Blaetter unten, ein kleinerer versetzt darueber, Spitze."""
    s = h / 1.4
    rings = []
    for r, z, a in ((0.06, 0.0, 45), (0.58, 0.4, 0), (0.48, 0.92, 45), (0.14, 1.4, 0)):
        aa = math.radians(a) + ang
        rings.append([(x + r * s * math.cos(aa + k * math.pi / 2), y + r * s * math.sin(aa + k * math.pi / 2), z0 + z * s)
                      for k in range(4)])
    part.loft(rings, [mat] * 4, cap0=mat, cap1=mat)


def thistle(part, x, y, z0, h, ang, heads=2, first=0):
    """Safflower: a bushy green stem widening upwards, with `heads` orange or yellow tufts on top (about 18 triangles for the
    bush, 12 per head); `first` = 1 starts with a yellow one. The same function is in build_farm_safflower.py."""
    def ring(r, z, a):
        return [(x + r * math.cos(a + k * math.pi / 2), y + r * math.sin(a + k * math.pi / 2), z) for k in range(4)]
    part.loft([ring(0.07 * h, z0, ang), ring(0.3 * h, z0 + 0.5 * h, ang + math.pi / 4), ring(0.14 * h, z0 + 0.82 * h, ang)],
              ["blatt"] * 4, cap1="blatt")
    for k in range(heads):
        a = ang + k * math.pi + math.pi / 4
        hx, hy = x + (0.13 * h * math.cos(a) if heads > 1 else 0.0), y + (0.13 * h * math.sin(a) if heads > 1 else 0.0)
        zt = z0 + (0.78 + 0.1 * k) * h
        part.frustum((hx, hy, zt), (0.05 * h, 0.05 * h), (hx, hy, zt + 0.16 * h), (0.14 * h, 0.14 * h),
                     "bluete" if (k + first) % 2 == 0 else "bluete_gelb")


def cane(part, x, y, z0, h, ang, stretch=1.0):
    """Zuckerrohr-Horst: ein Buendel Halme (unten schmal, oben breiter), darueber ein gedrehter, spitz zulaufender
    Blattschopf. `stretch` zieht den Horst entlang x, damit die Horste einer Feldreihe zusammenwachsen."""
    def ring(r, z, a):
        return [(x + stretch * r * math.cos(a + k * math.pi / 2), y + r * math.sin(a + k * math.pi / 2), z)
                for k in range(4)]
    part.loft([ring(0.17, z0, ang), ring(0.3, z0 + h * 0.6, ang)], ["rohr"] * 4, cap0="rohr", cap1="rohr")
    part.loft([ring(0.26, z0 + h * 0.48, ang + math.pi / 4), ring(0.42, z0 + h * 0.78, ang),
               ring(0.04, z0 + h, ang + math.pi / 4)], ["blatt"] * 4, cap0="blatt", cap1="blatt")




def bump(t, a, b):
    """0 ausserhalb [a, b], dazwischen ein Sinusbogen 0 -> 1 -> 0."""
    return math.sin(math.pi * (t - a) / (b - a)) if a < t < b else 0.0


def ramp(t, a, b):
    """Weich von 0 (vor a) nach 1 (ab b)."""
    if t <= a:
        return 0.0
    if t >= b:
        return 1.0
    return 0.5 - 0.5 * math.cos(math.pi * (t - a) / (b - a))


def flap(t, a, b, beats):
    return abs(math.sin(math.pi * beats * (t - a) / (b - a))) if a < t < b else 0.0


def table(values):
    """Werte je Bild 0..48 als Funktion der Phase (fuer Bahnen, die man vorab ausrechnet)."""
    return lambda ph: values[min(48, int(round(ph * 48)))]


FRAMES = 48
root = empty(NAME, (0, 0, 0), col)
tracks = []
if KIND in ("pasture", "alpaca"):
    ground("gras")
    fence("zaun")
if KIND == "pasture":
    hp = Part()
    neck = sheep(body, 1.8, -2.0, 1, z0=0.15, head=hp)
    body.finish("feld", (0, 0, 0), col, root)
    head = hp.finish("schaf_kopf", neck, col, root)
    p = Part()
    sheep(p, 3.35, -3.4, -1, z0=0.15)
    jumper = p.finish("schaf", (3.35, -3.4, 0.15), col, root)
    J1, J2 = (0.45, 0.58), (0.62, 0.75)
    tracks = [
        (head, "rotation_euler", 1, lambda t: math.radians(68) * (1 - ramp(t, 0.4, 0.46) + ramp(t, 0.84, 0.92))),
        (jumper, "location", 2, lambda t: 0.5 * bump(t, *J1) + 0.42 * bump(t, *J2)),
        (jumper, "rotation_euler", 1, lambda t: 0.4 * (math.sin(2 * math.pi * (t - J1[0]) / (J1[1] - J1[0])) if J1[0] < t < J1[1] else 0)
         + 0.4 * (math.sin(2 * math.pi * (t - J2[0]) / (J2[1] - J2[0])) if J2[0] < t < J2[1] else 0)),
        (jumper, "rotation_euler", 2, lambda t: -0.5 * bump(t, *J1) + 0.5 * bump(t, *J2)),
        (jumper, "rotation_euler", 0, lambda t: 0.3 * bump(t, *J2)),
    ]
elif KIND == "alpaca":
    hp = Part()
    neck = alpaca(body, 1.6, -1.6, 1, z0=0.15, head=hp, coat="alpaka_braun")
    body.finish("feld", (0, 0, 0), col, root)
    head = hp.finish("alpaka_hals", neck, col, root)
    # The roller: pivot in the middle of its body, so it can sink and roll about its long axis
    RX, RY, RZ = 3.0, -3.4, 0.15 + 0.8
    p = Part()
    alpaca(p, RX, RY, -1, z0=0.15)
    roller = p.finish("alpaka", (RX, RY, RZ), col, root)
    DOWN, UP = (0.3, 0.42), (0.82, 0.94)
    lying = lambda t: ramp(t, *DOWN) * (1 - ramp(t, *UP))  # noqa: E731
    tracks = [
        (head, "rotation_euler", 1, lambda t: math.radians(100) * (1 - ramp(t, 0.36, 0.44) + ramp(t, 0.8, 0.9))),
        (roller, "location", 2, lambda t: -0.5 * lying(t)),
        (roller, "rotation_euler", 0, lambda t: 1.25 * (bump(t, 0.46, 0.62) - 0.7 * bump(t, 0.62, 0.78)) * lying(t)),
    ]
else:
    ground("erde")
    rows = {}
    tops = []
    for i, y in enumerate(ROWS):
        if KIND == "grain":
            # Stalks as one strip through the field, over it six pointed, twisted bunches of ears. The outermost bunches and the
            # ends of the strip belong to the edge: cut short on the last tile, up to the next one on a joined side.
            def ears(part, k, x0, x1):
                x, top = (0.5 + k) * 5 / 6, 0.92 + 0.06 * ((i + 2 * k) % 3 - 1)
                x = min(max(x, x0 + 0.13), x1 - 0.13)
                lo = [(x0, y - 0.27, 0.5), (x1, y - 0.27, 0.5), (x1, y + 0.27, 0.5), (x0, y + 0.27, 0.5)]
                hi = [(x, y - 0.14, top), (x + 0.13, y, top), (x, y + 0.14, top), (x - 0.13, y, top)]
                part.loft([lo, hi], ["aehre"] * 4, cap1="aehre")

            END = 0.35
            side_box(body, "n", (END, 5 - END), (-y - 0.27, -y + 0.27), (0.15, 0.58), "halm", "zdD")
            for k in range(1, 5):
                ears(body, k, k * 5 / 6 + 0.03, (k + 1) * 5 / 6 - 0.03)
            for b, k, t, end in (("w", 0, (0, END), "T"), ("e", 5, (5 - END, 5), "t")):
                side_box(join("+" + b), "n", t, (-y - 0.27, -y + 0.27), (0.15, 0.58), "halm", "zdD")
                side_box(join("-" + b), "n", t, (-y - 0.27, -y + 0.27), (0.15, 0.58), "halm", end)
                x0, x1 = k * 5 / 6 + 0.03, (k + 1) * 5 / 6 - 0.03
                ears(join("+" + b), k, x0, x1)
                ears(join("-" + b), k, max(x0, END), min(x1, 5 - END))
        elif KIND == "safflower":
            for k, x in enumerate(PLANTS):
                px, h = x + 0.12 * ((i % 2) * 2 - 1), 1.05 + 0.1 * ((i + k) % 2)
                thistle(body, px, y, 0.15, h, math.radians(25 * i + 40 * k), heads=1, first=(i + 2 * k) % 3 == 1)
                tops.append((px, y, 0.15 + 0.94 * h))
        elif KIND == "tobacco":
            for k, x in enumerate(PLANTS):
                plant(body, x + 0.1 * ((i % 2) * 2 - 1), y, 0.15, 1.15 + 0.1 * ((i + k) % 2),
                      math.radians(25 * i + 40 * k))
        else:
            g = min(i, 2)   # Reihengruppen fuer die Boe: 0, 1, 2+3
            part = rows.setdefault(g, Part())
            for k, x in enumerate(PLANTS):
                cane(part, x + 0.15 * ((i % 2) * 2 - 1), y, 0.15, 2.1 + 0.2 * ((i + 2 * k) % 3 - 1),
                     math.radians(20 * i + 35 * k), stretch=1.6)
    if KIND == "grain":
        # Vogelscheuche zwischen der zweiten und dritten Reihe
        SX, SY = 2.5, -2.5
        scare = Part()
        side_box(scare, "n", (SX - 0.04, SX + 0.04), (-SY - 0.04, -SY + 0.04), (0.15, 0.82), "holz_dunkel", "tTdD")
        scare.box((SX - 0.65, SY - 0.03, 1.33), (SX + 0.65, SY + 0.03, 1.4), "holz_dunkel")
        scare.frustum((SX, SY, 0.82), (0.17, 0.1), (SX, SY, 1.44), (0.3, 0.13), "hemd")
        scare.frustum((SX, SY, 1.42), (0.24, 0.24), (SX, SY, 1.82), (0.05, 0.05), "hut")
        scare.finish("rare:scheuche", (0, 0, 0), col, root)
    if KIND != "sugar":   # there every plant bends in the wind, they are in the groups of rows
        body.finish("feld", (0, 0, 0), col, root)

    if KIND == "grain":
        # Kraehe auf dem rechten Arm, Blick nach +x; Fluegel als Kind, in Ruhe per Skalierung angelegt
        K = 1.4
        CX, CY, CZ = SX + 0.5, SY, 1.4
        p = Part()
        p.frustum((CX - 0.24 * K, CY, CZ + 0.13 * K), (0.05 * K, 0.012 * K), (CX + 0.06 * K, CY, CZ + 0.1 * K),
                  (0.065 * K, 0.075 * K), "kraehe", axis="X")
        p.box((CX + 0.04 * K, CY - 0.045 * K, CZ + 0.1 * K), (CX + 0.14 * K, CY + 0.045 * K, CZ + 0.21 * K), "kraehe")
        p.frustum((CX + 0.14 * K, CY, CZ + 0.16 * K), (0.022 * K, 0.02 * K), (CX + 0.23 * K, CY, CZ + 0.15 * K),
                  (0.004 * K, 0.004 * K), "schnabel", axis="X")
        crow = p.finish("rare:kraehe", (CX, CY, CZ), col, root)
        w = Part()
        w.box((CX - 0.12 * K, CY - 0.32 * K, CZ + 0.15 * K), (CX + 0.04 * K, CY + 0.32 * K, CZ + 0.17 * K), "kraehe")
        wings = w.finish("rare:kraehe.fluegel", (CX, CY, CZ + 0.16 * K), col, crow)
        # Runde um die Scheuche: Abstand von der Stange 0.5 -> 1.0 -> 0.5, Blick entlang der Bahn
        F0, F1 = 0.42, 0.86
        loc, yaw = [], []
        for f in range(FRAMES + 1):
            t = f / FRAMES
            u = ramp(t, F0, F1)
            r = 0.5 + 0.5 * math.sin(math.pi * u)
            th = 2 * math.pi * u
            loc.append((SX + r * math.cos(th) - CX, r * math.sin(th), 0.75 * math.sin(math.pi * u)))
            yaw.append(th + (math.pi / 2) * math.sin(math.pi * u))
        tracks = [
            (crow, "location", 0, table([v[0] for v in loc])),
            (crow, "location", 1, table([v[1] for v in loc])),
            (crow, "location", 2, table([v[2] for v in loc])),
            (crow, "rotation_euler", 2, table(yaw)),
            (crow, "rotation_euler", 1, lambda t: -0.45 * (bump(t, 0.06, 0.12) + bump(t, 0.16, 0.22)) - 0.25 * bump(t, 0.9, 0.97)),
            (wings, "scale", 1, lambda t: -0.7 + 0.7 * (flap(t, F0 - 0.02, F1 + 0.02, 9) + 0.5 * flap(t, 0.9, 0.97, 2))),
        ]
    elif KIND == "tobacco":
        # Zwei Schmetterlinge (je ein Objekt; Fluegelschlag = Skalierung quer zur Flugrichtung)
        def butterfly(name, mat, pivot):
            x, y, z = pivot
            p = Part()
            k = 1.4
            p.box((x - 0.08 * k, y - 0.015 * k, z - 0.015 * k), (x + 0.08 * k, y + 0.015 * k, z + 0.015 * k), "falter_koerper")
            for side in (-1, 1):
                p.frustum((x + 0.01 * k, y + side * 0.015 * k, z), (0.006 * k, 0.06 * k),
                          (x - 0.01 * k, y + side * 0.24 * k, z + 0.04 * k), (0.006 * k, 0.13 * k), mat, axis="Y")
            return p.finish(name, pivot, col, root)

        CEN = (2.5, -2.5, 1.65)

        def pos(t, phase, sign):
            cx = 2.5 + 1.3 * math.cos(2 * math.pi * t)
            cy = -2.5 + 0.9 * math.sin(2 * math.pi * t)
            a = 2 * math.pi * 3 * t + phase
            return (cx + 0.35 * math.cos(a), cy + 0.35 * math.sin(a),
                    1.65 + 0.15 * math.sin(4 * math.pi * t) + sign * 0.12 * math.sin(a))

        for i, (mat, phase) in enumerate((("falter", 0.0), ("falter_weiss", math.pi))):
            ob = butterfly("rare:falter.%d" % i, mat, CEN)
            pts = [pos(f / FRAMES, phase, 1 - 2 * i) for f in range(FRAMES + 1)]
            yaw, prev = [], None
            for f in range(FRAMES + 1):
                a, b = pts[(f - 1) % FRAMES], pts[(f + 1) % FRAMES]
                ang = math.atan2(b[1] - a[1], b[0] - a[0])
                if prev is not None:
                    while ang - prev > math.pi:
                        ang -= 2 * math.pi
                    while ang - prev < -math.pi:
                        ang += 2 * math.pi
                yaw.append(ang)
                prev = ang
            ob.rotation_euler[2] = yaw[0]
            tracks += [
                (ob, "location", 0, table([q[0] - CEN[0] for q in pts])),
                (ob, "location", 1, table([q[1] - CEN[1] for q in pts])),
                (ob, "location", 2, table([q[2] - CEN[2] for q in pts])),
                (ob, "rotation_euler", 2, table([v - yaw[0] for v in yaw])),
                (ob, "scale", 1, (lambda i: lambda t: -0.75 * abs(math.sin(math.pi * (24 * t + 0.5 * i))))(i)),
            ]
    elif KIND == "safflower":
        # A bumblebee: body with a dark band, the wings a child that beats (scale across the body)
        A, Bt, C = tops[1], tops[6], tops[10]
        K = 1.5
        p = Part()
        p.frustum((A[0] - 0.07 * K, A[1], A[2] + 0.06 * K), (0.035 * K, 0.04 * K), (A[0] + 0.07 * K, A[1], A[2] + 0.06 * K), (0.05 * K, 0.05 * K),
                  "hummel", axis="X")
        p.box((A[0] - 0.01 * K, A[1] - 0.055 * K, A[2] + 0.005 * K), (A[0] + 0.025 * K, A[1] + 0.055 * K, A[2] + 0.115 * K), "hummel_dunkel")
        bee = p.finish("rare:hummel", (A[0], A[1], A[2] + 0.02), col, root)
        p = Part()
        p.box((A[0] - 0.05 * K, A[1] - 0.16 * K, A[2] + 0.115 * K), (A[0] + 0.03 * K, A[1] + 0.16 * K, A[2] + 0.125 * K), "fluegel")
        wings = p.finish("rare:hummel.fluegel", (A[0], A[1], A[2] + 0.12 * K), col, bee)
        stops = [(0.0, A), (0.2, A), (0.33, Bt), (0.53, Bt), (0.66, C), (0.84, C), (1.0, A)]

        def where(t):
            for (a, pa), (b, pb) in zip(stops, stops[1:]):
                if t <= b:
                    if pa == pb:  # sitting: a little wobble
                        return pa[0], pa[1], pa[2] + 0.02 * math.sin(2 * math.pi * 6 * t), True
                    u = ramp(t, a, b)
                    return (pa[0] + (pb[0] - pa[0]) * u, pa[1] + (pb[1] - pa[1]) * u,
                            pa[2] + (pb[2] - pa[2]) * u + 0.7 * math.sin(math.pi * u) + 0.06 * math.sin(2 * math.pi * 7 * u), False)
            return A[0], A[1], A[2], True

        pts = [where(f / FRAMES) for f in range(FRAMES + 1)]
        yaw, prev = [], math.atan2(A[1] - C[1], A[0] - C[0])  # at the start it sits as it came from C
        for f in range(FRAMES + 1):
            if pts[f][3]:   # sitting: keeps the heading it came with
                yaw.append(prev)
                continue
            a, b = pts[max(0, f - 1)], pts[min(FRAMES, f + 1)]
            ang = math.atan2(b[1] - a[1], b[0] - a[0])
            while ang - prev > math.pi:
                ang -= 2 * math.pi
            while ang - prev < -math.pi:
                ang += 2 * math.pi
            yaw.append(ang)
            prev = ang
        tracks = [
            (bee, "location", 0, table([q[0] - A[0] for q in pts])),
            (bee, "location", 1, table([q[1] - A[1] for q in pts])),
            (bee, "location", 2, table([q[2] - A[2] for q in pts])),
            (bee, "rotation_euler", 2, table(yaw)),
            (wings, "scale", 1, lambda t: -0.8 * abs(math.sin(math.pi * 40 * t))),
        ]
    else:
        # Boe: jede Reihengruppe neigt sich um ihren Fuss (Achse entlang x), die Welle laeuft von hinten nach vorn
        for g in sorted(rows):
            ys = [ROWS[i] for i in range(len(ROWS)) if min(i, 2) == g]
            ob = rows[g].finish("rohr.%d" % g, (2.5, sum(ys) / len(ys), 0.15), col, root)
            d = 0.07 * (2.5 - (0, 1, 2.5)[g])   # 0.07 of a turn per row: "sweep" in models.json carries it on over the next tiles (4 rows = 0.28)
            tracks.append((ob, "rotation_euler", 0, (lambda d: lambda t: 0.025 * math.sin(2 * math.pi * 2 * (t - d))
                                                     + 0.15 * bump(t, 0.3 + d, 0.58 + d))(d)))
for cond, part in joins.items():
    part.finish("join:" + cond, (0, 0, 0), col, root)
for side, part in yards.items():
    part.finish("yard:" + side, (0, 0, 0), col, root)
animate("spiel", FRAMES, tracks)
bpy.context.scene.frame_set(0)
