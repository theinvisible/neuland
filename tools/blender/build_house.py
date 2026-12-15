# Wohnhaus (2x2 Tiles = 10 x 10 m) fuer art/models/house_<stufe>.blend. Ausfuehren in Blender, z.B. ueber das
# Blender-MCP:  exec(open("tools/blender/build_house.py").read(), {"__name__": "build", "TIER": "settler"})
#
# Je Bevoelkerungsstufe ein Modell, uebergeben als {"TIER": ...} im exec-Namensraum oder ueber die Umgebungsvariable
# NEULAND_TIER (Vorgabe pioneer):
#   pioneer  schlichtes verputztes Haus, Ziegeldach, Fensterlaeden, Blumenkasten, Bank, Langholz, Beet und Zaun
#            -> art/models/house_pioneer.blend, assets/models/house_pioneer.glb  (models.json: tier:pioneer)
#   settler  Erdgeschoss aus Bruchstein mit Eckquadern, vorkragendes Fachwerk-Obergeschoss    -> house_settler
#   citizen  zwei Geschosse Backstein mit Gesimsen und Ecklisenen, Schieferdach mit Gaube, zwei Schornsteine,
#            Portal mit Treppe und Laternen, Hecke vorn                                       -> house_citizen
# Es gibt sehr viele Haeuser: Budget je Stufe <= 1500 Dreiecke, keine Parteifarbe.
#
# Umlauf "spiel" (48 Bilder, drive time), je Stufe eine verspielte Kleinigkeit mit hoechstens drei bewegten Teilen:
#   pioneer  ein Huhn vor dem Haus schaut sich um, trippelt nach links, pickt, schlaegt mit den Fluegeln, kehrt um
#   settler  die beiden Laeden des rechten Obergeschoss-Fensters klappern im Wind (Ruhe, dann Stoesse)
#   citizen  drei Rauchwoelkchen steigen aus dem rechten Schornstein, wachsen und vergehen
#
# Gebaeude-Konvention: der Footprint liegt bei x in [0, 10], y in [-10, 0]; die Vorderseite (Tuer) zeigt nach -y
# (im Spiel +z). Aufbau und Hoehen folgen dem frueheren parts-Modell der Stufe (1 Tile = 5 m).
import math
import os

import bpy
from mathutils import Vector

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
TIER = str(globals().get("TIER", os.environ.get("NEULAND_TIER", "pioneer")))
if TIER not in ("pioneer", "settler", "citizen"):
    raise ValueError("TIER muss pioneer, settler oder citizen sein, nicht '%s'" % TIER)
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "house_" + TIER
col = kit["fresh_collection"]("modell")
COLORS = {
    "gras": "#8fae5c", "sockel": "#9a8f80", "putz": "#e3d6bb", "dach": "#b0603a", "first": "#8a4a2e",
    "ziegel": "#7a6a5a", "tuer": "#5a3b25", "rahmen": "#6b4a2b", "glas": "#6f8fb0", "laden": "#5a7a4a",
    "holz": "#a07f52", "holz_dunkel": "#5c4230", "blumen": "#c8485a", "laub": "#5f8a3a", "fass": "#8a6238",
    "eisen": "#3a3632", "erde": "#6a5040", "brennholz": "#9a7448",
    "huhn": "#f4efe4", "kamm": "#c83a2a", "fuss": "#e0a030", "rauch": "#e4e2dc",
}
if TIER == "settler":
    COLORS.update({"putz": "#efe4c8", "stein": "#c9c2b4", "fachwerk": "#4a3020", "dach": "#9a4b32",
                   "first": "#6e3424", "ziegel": "#6e6258", "glas": "#7fa3c4", "tuer": "#4a3020",
                   "rahmen": "#4a3020", "laden": "#8a3a2a"})
elif TIER == "citizen":
    COLORS.update({"backstein": "#b8664a", "sims": "#d9c9b0", "dach": "#4d5566", "first": "#3a404c",
                   "ziegel": "#5e5248", "glas": "#8ab0d0", "tuer": "#3a2418", "rahmen": "#efe8da",
                   "laden": "#3f5f4a", "sockel": "#8f8678", "licht": "#f0c860"})
for name, hexc in COLORS.items():
    material(name, hexc)

body = Part()
B = body.box


def wall_boxes(xl, xr, yf, yb):
    """Quader an den Waenden eines Kastens: p entlang der Wand, o nach aussen (0 = Wandflaeche)."""
    def point(wall, p, o, z):
        if wall == "front":
            return (p, yf - o, z)
        if wall == "back":
            return (p, yb + o, z)
        if wall == "left":
            return (xl - o, p, z)
        return (xr + o, p, z)

    def wbox(wall, p0, p1, o0, o1, z0, z1, mat):
        a, b = point(wall, p0, o0, z0), point(wall, p1, o1, z1)
        B(tuple(min(a[i], b[i]) for i in range(3)), tuple(max(a[i], b[i]) for i in range(3)), mat)
    wbox.point = point
    return wbox


def rod(a, b, w, h, mat, up=(0, 0, 1)):
    """Balken von a nach b mit rechteckigem Querschnitt: w quer zur Achse waagerecht, h senkrecht dazu."""
    a, b = Vector(a), Vector(b)
    d = (b - a).normalized()
    s = d.cross(Vector(up))
    if s.length < 1e-6:
        s = d.cross(Vector((1, 0, 0)))
    s.normalize()
    u = s.cross(d).normalized()

    def ring(p):
        return [tuple(p + s * (w / 2) * i + u * (h / 2) * j) for i, j in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    body.loft([ring(a), ring(b)], [mat] * 4, cap0=mat, cap1=mat)


def roof(xl, xr, yf, yb, zw, zr, over_x, over_y, t, mat, gable_mat, verge="holz_dunkel"):
    """Satteldach (First entlang x) ueber dem Mauerkasten: Giebeldreiecke in `gable_mat` buendig mit den Mauern, die
    Dachplatte (Dicke t) steht um over_x an den Giebeln und over_y an den Traufen ueber; Firstbrett und Ortgaenge.
    zr = Unterkante der Platte am First. Gibt die Hoehe der Dachoberflaeche als Funktion von y zurueck."""
    ym = (yf + yb) / 2
    s = (zr - zw) / (ym - yf)
    body.gable(xl, yf, xr, yb, zw, zr, gable_mat, along="X")
    x0, x1 = xl - over_x, xr + over_x
    ye_f, ye_b = yf - over_y, yb + over_y
    ze = zw - s * over_y
    rings = [[(x, ye_f, ze), (x, ye_f, ze + t), (x, ym, zr + t), (x, ye_b, ze + t), (x, ye_b, ze), (x, ym, zr)]
             for x in (x0, x1)]
    body.loft(rings, [mat] * 6, cap0=mat, cap1=mat)
    B((x0 - 0.02, ym - 0.16, zr + t - 0.08), (x1 + 0.02, ym + 0.16, zr + t + 0.1), "first")
    if verge:
        for x in (x0 + 0.02, x1 - 0.02):
            for ye in (ye_f, ye_b):
                rod((x, ye, ze + t - 0.08), (x, ym, zr + t - 0.04), 0.08, 0.3, verge)

    def top(y):
        return zr + t - s * abs(y - ym)
    return top


LOOSE = []  # Fensterlaeden, die eigene Objekte werden: (lo, hi, Scharnier, Drehsinn)


def window(wb, wall, pc, zb, w=0.8, h=1.0, shutters=True, sill=True, flowers=False, frame="rahmen"):
    """Fenster mit Rahmen und Sprossenkreuz; wahlweise Sohlbank, offene Laeden, Blumenkasten. shutters="lose": die
    Laeden (nur an der Vorderwand) werden spaeter eigene, drehbare Objekte mit dem Scharnier am Fenster."""
    wb(wall, pc - w / 2 - 0.1, pc + w / 2 + 0.1, -0.02, 0.05, zb - 0.1, zb + h + 0.1, frame)
    wb(wall, pc - w / 2, pc + w / 2, -0.02, 0.06, zb, zb + h, "glas")
    wb(wall, pc - 0.035, pc + 0.035, -0.02, 0.08, zb, zb + h, frame)
    wb(wall, pc - w / 2, pc + w / 2, -0.02, 0.08, zb + h * 0.58 - 0.035, zb + h * 0.58 + 0.035, frame)
    if sill:
        wb(wall, pc - w / 2 - 0.16, pc + w / 2 + 0.16, 0, 0.17, zb - 0.17, zb - 0.07, frame)
    if shutters == "lose":
        for p0, p1, hinge, sign in ((pc - w / 2 - 0.1 - w * 0.5, pc - w / 2 - 0.12, pc - w / 2 - 0.12, 1),
                                    (pc + w / 2 + 0.12, pc + w / 2 + 0.1 + w * 0.5, pc + w / 2 + 0.12, -1)):
            a, b = wb.point(wall, p0, 0, zb - 0.05), wb.point(wall, p1, 0.06, zb + h + 0.05)
            lo = tuple(min(a[i], b[i]) for i in range(3))
            hi = tuple(max(a[i], b[i]) for i in range(3))
            LOOSE.append((lo, hi, wb.point(wall, hinge, 0.03, zb + h / 2), sign))
    elif shutters:
        wb(wall, pc - w / 2 - 0.1 - w * 0.5, pc - w / 2 - 0.12, 0, 0.06, zb - 0.05, zb + h + 0.05, "laden")
        wb(wall, pc + w / 2 + 0.12, pc + w / 2 + 0.1 + w * 0.5, 0, 0.06, zb - 0.05, zb + h + 0.05, "laden")
    if flowers:
        wb(wall, pc - w / 2 - 0.05, pc + w / 2 + 0.05, 0.04, 0.32, zb - 0.45, zb - 0.17, "holz")
        wb(wall, pc - w / 2, pc + w / 2, 0.07, 0.3, zb - 0.17, zb + 0.06, "blumen")


def door(wb, wall, pc, w, h, z0=0.1, step=True, frame="rahmen", step_mat="sockel"):
    wb(wall, pc - w / 2 - 0.14, pc + w / 2 + 0.14, -0.02, 0.06, z0, z0 + h + 0.14, frame)
    wb(wall, pc - w / 2, pc + w / 2, -0.02, 0.09, z0, z0 + h, "tuer")
    if step:
        wb(wall, pc - w / 2 - 0.25, pc + w / 2 + 0.25, 0, 0.5, 0, z0 + 0.15, step_mat)


def barrel(x, y, z=0.1, r=0.3, hh=0.42):
    body.prism((x, y, z + hh), "Z", r, hh, 8, "fass")
    body.prism((x, y, z + hh), "Z", r + 0.02, 0.05, 8, "eisen")


def bench(x0, x1, y_wall, side=-1, z=0.1):
    """Bank vor einer Wand (Vorderseite: side = -1, nach -y)."""
    ya, yb = sorted((y_wall + side * 0.08, y_wall + side * 0.5))
    B((x0, ya, z + 0.38), (x1, yb, z + 0.46), "holz")
    for x in (x0 + 0.1, x1 - 0.2):
        B((x, ya + 0.04, z), (x + 0.1, yb - 0.04, z + 0.38), "holz_dunkel")


def fence(x0, x1, y, posts, z=0.1, top=0.9, mat="holz"):
    for i in range(posts):
        x = x0 + (x1 - x0) * i / (posts - 1)
        B((x - 0.06, y - 0.06, z - 0.05), (x + 0.06, y + 0.06, z + top), "holz_dunkel")
    for zz in (0.35, top - 0.2):
        B((x0, y - 0.03, z + zz), (x1, y + 0.03, z + zz + 0.08), mat)


def ease(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3 - 2 * t)


def seg(ph, a, b):
    """0 vor a, 1 nach b, dazwischen weich."""
    return ease((ph - a) / (b - a))


def keys(ph, pts):
    """Wert aus Stuetzstellen [(phase, wert), ...], dazwischen weich; vor der ersten/nach der letzten konstant."""
    if ph <= pts[0][0]:
        return pts[0][1]
    for (a, va), (b, vb) in zip(pts, pts[1:]):
        if ph <= b:
            return va + (vb - va) * ease((ph - a) / (b - a))
    return pts[-1][1]


def puff(p, c, r, mat):
    """Rauchwoelkchen: zwei gegeneinander gedrehte Sechsecke mit Spitze oben und unten (24 Dreiecke)."""
    bm = p.bm
    cx, cy, cz = c
    lo = [bm.verts.new((cx + 0.87 * r * math.cos(k * math.pi / 3), cy + 0.87 * r * math.sin(k * math.pi / 3),
                        cz - 0.45 * r)) for k in range(6)]
    hi = [bm.verts.new((cx + 0.87 * r * math.cos(k * math.pi / 3 + math.pi / 6),
                        cy + 0.87 * r * math.sin(k * math.pi / 3 + math.pi / 6), cz + 0.45 * r)) for k in range(6)]
    bot, top = bm.verts.new((cx, cy, cz - r)), bm.verts.new((cx, cy, cz + r))
    mi = p._mi(mat)
    for k in range(6):
        j = (k + 1) % 6
        for f in ((bot, lo[j], lo[k]), (lo[k], lo[j], hi[k]), (hi[k], lo[j], hi[j]), (top, hi[k], hi[j])):
            bm.faces.new(f).material_index = mi


# Bodenplatte: verbindet das Haus mit dem Hang
B((0.25, -9.75, -1.25), (9.75, -0.25, 0.1), "gras")

if TIER == "pioneer":
    XL, XR, YF, YB, ZW = 1.6, 8.4, -8.2, -1.8, 2.8
    wb = wall_boxes(XL, XR, YF, YB)
    B((XL - 0.08, YF - 0.08, 0), (XR + 0.08, YB + 0.08, 0.45), "sockel")
    B((XL, YF, 0), (XR, YB, ZW), "putz")
    B((XL - 0.06, YF - 0.06, ZW - 0.18), (XR + 0.06, YB + 0.06, ZW), "holz_dunkel")   # Rahm unter der Traufe
    roof(XL, XR, YF, YB, ZW, 5.0, 0.45, 0.55, 0.2, "dach", "putz")
    B((6.4, -4.3, 3.6), (7.1, -3.6, 5.8), "ziegel")                                   # Schornstein
    B((6.32, -4.38, 5.8), (7.18, -3.52, 5.95), "sockel")
    door(wb, "front", 5.0, 1.0, 2.0)
    body.gable(4.3, -8.8, 5.7, -8.2, 2.3, 2.7, "dach", along="Y", end="holz_dunkel")   # kleines Vordach
    window(wb, "front", 2.95, 1.05, flowers=True)
    window(wb, "front", 7.05, 1.05)
    bench(6.25, 7.85, YF)
    window(wb, "back", 3.05, 1.05, shutters=False)
    window(wb, "back", 6.95, 1.05, shutters=False)
    window(wb, "left", -5.0, 1.05)
    window(wb, "right", -5.0, 1.05)
    barrel(1.05, -8.85)                                                               # Regentonne
    # Langholz an der rechten Giebelseite, davor ein Hackklotz
    for x, z in ((8.75, 0.3), (9.17, 0.3), (9.55, 0.3), (8.96, 0.66), (9.36, 0.66)):
        body.prism((min(x, 9.5), -5.0, z), "Y", 0.2, 1.6, 6, "brennholz")
    for y in (-6.7, -3.3):                                                            # Keile gegen das Wegrollen
        B((8.5, y - 0.08, 0.1), (8.6, y + 0.08, 0.6), "holz_dunkel")
    body.prism((9.0, -8.3, 0.4), "Z", 0.28, 0.3, 7, "brennholz")
    B((8.95, -8.32, 0.7), (9.05, -8.28, 1.0), "holz_dunkel")                          # Axtstiel
    # Beet und Flechtzaun hinterm Haus
    B((1.9, -1.5, 0.05), (5.6, -0.8, 0.22), "erde")
    for k, x in enumerate((2.3, 2.95, 3.6, 4.25, 4.9)):
        y = -1.15 + (0.12 if k % 2 else -0.12)
        body.frustum((x, y, 0.22), (0.18, 0.18), (x, y, 0.48), (0.1, 0.1), "laub")
    fence(0.6, 9.4, -0.5, 5)

elif TIER == "settler":
    XL, XR, YF, YB = 1.5, 8.5, -8.3, -1.7      # Erdgeschoss aus Bruchstein
    UL, UR, UF, UB = 1.3, 8.7, -8.5, -1.5      # vorkragendes Obergeschoss
    ZG, ZW = 2.05, 4.4
    g = wall_boxes(XL, XR, YF, YB)
    u = wall_boxes(UL, UR, UF, UB)
    B((XL, YF, 0), (XR, YB, ZG), "stein")
    B((UL, UF, ZG), (UR, UB, ZW), "putz")
    B((UL - 0.05, UF - 0.05, ZG), (UR + 0.05, UB + 0.05, ZG + 0.2), "fachwerk")      # Schwelle
    B((UL - 0.05, UF - 0.05, ZW - 0.2), (UR + 0.05, UB + 0.05, ZW), "fachwerk")      # Rahm
    for x in (2.0, 3.6, 5.0, 6.4, 8.0):                                               # Balkenkoepfe vorn
        B((x - 0.1, UF, ZG - 0.18), (x + 0.1, YF, ZG), "fachwerk")
    for cx, cy in ((UL, UF), (UR, UF), (UL, UB), (UR, UB)):                           # Eckstaender
        B((cx - 0.08, cy - 0.08, ZG), (cx + 0.08, cy + 0.08, ZW), "fachwerk")

    def frame(wall, posts, braces, riegel=2.75):
        z0, z1 = ZG + 0.2, ZW - 0.2
        for p in posts:
            u(wall, p - 0.08, p + 0.08, 0, 0.05, z0, z1, "fachwerk")
        p0, p1 = (UL, UR) if wall in ("front", "back") else (UF, UB)
        u(wall, p0, p1, 0, 0.05, riegel - 0.07, riegel + 0.07, "fachwerk")             # Brustriegel
        for pa, pb in braces:  # Strebe von unten bei pa nach oben bei pb, 4,5 cm vor der Wand
            a, b = u.point(wall, pa, 0.025, z0), u.point(wall, pb, 0.025, z1)
            n = Vector(u.point(wall, 0, 1, 0)) - Vector(u.point(wall, 0, 0, 0))     # Wandnormale
            rod(a, b, 0.15, 0.05, "fachwerk", up=n)                                  # 15 cm breit in der Wand

    frame("front", (3.75, 5.0, 6.25), ((3.75, 5.0), (6.25, 5.0)))
    frame("back", (3.75, 5.0, 6.25), ((3.75, 5.0), (6.25, 5.0)))
    frame("left", (-6.15, -3.85), ((-8.4, -6.15), (-1.6, -3.85)))
    frame("right", (-6.15, -3.85), ((-8.4, -6.15), (-1.6, -3.85)))
    roof(UL, UR, UF, UB, ZW, 6.65, 0.3, 0.5, 0.2, "dach", "putz")
    for x in (UL + 0.04, UR - 0.04):                                                  # Kehlbalken im Giebel
        B((x - 0.05, -6.2, 5.45), (x + 0.05, -3.8, 5.6), "fachwerk")
        B((x - 0.05, -5.08, ZW), (x + 0.05, -4.92, 6.5), "fachwerk")
    B((6.5, -4.4, 5.0), (7.2, -3.7, 7.35), "ziegel")
    B((6.42, -4.48, 7.35), (7.28, -3.62, 7.5), "stein")
    # Obergeschoss: Fenster, vorn mit Laeden und Blumenkaesten
    window(u, "front", 2.55, 2.85, flowers=True)
    window(u, "front", 7.45, 2.85, flowers=True, shutters="lose")
    window(u, "back", 2.55, 2.85, shutters=False, sill=False)
    window(u, "back", 7.45, 2.85, shutters=False, sill=False)
    window(u, "left", -5.0, 2.85, shutters=False, sill=False)
    window(u, "right", -5.0, 2.85, shutters=False, sill=False)
    # Erdgeschoss: Tuer mit Vordach, zwei kleine Fenster
    door(g, "front", 5.0, 1.05, 1.75, frame="fachwerk", step_mat="stein")
    window(g, "front", 2.55, 0.75, w=0.6, h=0.7, shutters=False, sill=False, frame="fachwerk")
    window(g, "front", 7.45, 0.75, w=0.6, h=0.7, shutters=False, sill=False, frame="fachwerk")
    for cx, cy, sx, sy in ((XL, YF, 1, 1), (XR, YF, -1, 1), (XL, YB, 1, -1), (XR, YB, -1, -1)):  # Eckquader
        for i, z in enumerate((0.0, 0.7, 1.4)):
            a, b = (0.55, 0.3) if i % 2 == 0 else (0.3, 0.55)
            x0, x1 = sorted((cx - sx * 0.05, cx + sx * a))
            y0, y1 = sorted((cy - sy * 0.05, cy + sy * b))
            B((x0, y0, z), (x1, y1, z + 0.62), "sockel")
    bench(1.75, 3.35, YF)
    barrel(8.05, -8.9)
    barrel(8.75, -8.85, r=0.26, hh=0.36)

else:  # citizen
    XL, XR, YF, YB, ZW = 1.4, 8.6, -8.4, -1.6, 5.4
    wb = wall_boxes(XL, XR, YF, YB)
    B((XL - 0.1, YF - 0.1, 0), (XR + 0.1, YB + 0.1, 0.6), "sockel")
    B((XL, YF, 0), (XR, YB, ZW), "backstein")
    B((XL - 0.07, YF - 0.07, 2.6), (XR + 0.07, YB + 0.07, 2.8), "sims")              # Gurtgesims
    B((XL - 0.15, YF - 0.15, ZW - 0.2), (XR + 0.15, YB + 0.15, ZW), "sims")          # Traufgesims
    for cx, cy, sx, sy in ((XL, YF, 1, 1), (XR, YF, -1, 1), (XL, YB, 1, -1), (XR, YB, -1, -1)):  # Ecklisenen
        x0, x1 = sorted((cx - sx * 0.05, cx + sx * 0.4))
        y0, y1 = sorted((cy - sy * 0.05, cy + sy * 0.4))
        B((x0, y0, 0.6), (x1, y1, ZW - 0.2), "sims")
    top = roof(XL, XR, YF, YB, ZW, 7.6, 0.3, 0.4, 0.2, "dach", "backstein", verge="sims")
    for x0 in (2.5, 6.8):                                                             # zwei Schornsteine
        B((x0, -5.35, 6.8), (x0 + 0.7, -4.65, 8.55), "ziegel")
        B((x0 - 0.08, -5.43, 8.55), (x0 + 0.78, -4.57, 8.7), "sims")
    # Gaube nach vorn
    B((4.35, -7.55, 5.6), (5.65, -5.6, 6.85), "backstein")
    body.gable(4.15, -7.8, 5.85, -5.6, 6.8, 7.45, "dach", along="Y", end="backstein")
    gw = wall_boxes(4.35, 5.65, -7.55, -5.6)
    window(gw, "front", 5.0, 6.0, w=0.6, h=0.65, shutters=False, sill=False)
    # Erdgeschoss vorn: Portal mit Oberlicht, Treppe, Laternen
    wb("front", 4.2, 5.8, -0.02, 0.12, 0.6, 3.0, "sims")
    wb("front", 4.5, 5.5, -0.02, 0.15, 0.6, 2.45, "tuer")
    wb("front", 4.55, 5.45, -0.02, 0.15, 2.55, 2.85, "glas")
    body.gable(4.05, YF - 0.25, 5.95, YF, 2.85, 3.3, "sims", along="Y")             # Giebelverdachung
    wb("front", 4.0, 6.0, 0, 0.9, 0, 0.35, "sockel")
    wb("front", 4.1, 5.9, 0, 0.55, 0.35, 0.6, "sockel")
    for x in (3.75, 6.25):
        wb("front", x - 0.1, x + 0.1, 0, 0.32, 2.1, 2.55, "licht")
        wb("front", x - 0.13, x + 0.13, 0, 0.35, 2.55, 2.65, "eisen")
    window(wb, "front", 2.6, 1.0, w=0.9, h=1.3, shutters=False)
    window(wb, "front", 7.4, 1.0, w=0.9, h=1.3, shutters=False)
    for x in (2.6, 5.0, 7.4):
        window(wb, "front", x, 3.3, w=0.9, h=1.35, shutters=False, flowers=True)
    for x in (3.0, 7.0):
        window(wb, "back", x, 1.0, w=0.9, h=1.3, shutters=False, sill=False)
        window(wb, "back", x, 3.3, w=0.9, h=1.35, shutters=False, sill=False)
    for wall in ("left", "right"):
        window(wb, wall, -5.0, 1.0, w=0.9, h=1.3, shutters=False, sill=False)
        window(wb, wall, -5.0, 3.3, w=0.9, h=1.35, shutters=False, sill=False)
    # Vorgarten: Hecken, Torpfeiler; hinten Bank und Fass
    for x0, x1 in ((0.55, 3.85), (6.15, 9.45)):
        body.frustum(((x0 + x1) / 2, -9.25, 0.05), ((x1 - x0) / 2, 0.3), ((x0 + x1) / 2, -9.25, 0.85),
                     ((x1 - x0) / 2 - 0.08, 0.22), "laub")
    for x in (3.95, 6.05):
        B((x - 0.2, -9.5, 0.05), (x + 0.2, -9.05, 1.1), "sims")
        B((x - 0.25, -9.55, 1.1), (x + 0.25, -9.0, 1.2), "sockel")
    bench(3.5, 5.1, YB, side=1)
    barrel(1.0, -1.0)

root = empty("house_" + TIER, (0, 0, 0), col)
body.finish("haus", (0, 0, 0), col, root)

# --- Umlauf "spiel" -------------------------------------------------------------------------------------------
tau = 2 * math.pi
tracks = []
if TIER == "pioneer":
    # Huhn (gut 1,3-fach vergroessert, damit man es aus der Spielkamera sieht), schaut nach -x. Drehpunkt an den Fuessen.
    S, HX, HY, HZ = 1.3, 3.9, -9.2, 0.1

    def P(x, y, z):
        return (HX + S * x, HY + S * y, HZ + S * z)
    p = Part()
    for y in (-0.06, 0.06):
        p.box(P(-0.02, y - 0.02, 0), P(0.02, y + 0.02, 0.16), "fuss")
    p.box(P(-0.18, -0.13, 0.14), P(0.2, 0.13, 0.4), "huhn")
    p.frustum(P(0.16, 0, 0.26), (S * 0.1, S * 0.1), P(0.32, 0, 0.56), (S * 0.03, S * 0.08), "huhn")  # Schwanz
    hen = p.finish("huhn", P(0, 0, 0), col, root)
    p = Part()
    p.box(P(-0.3, -0.07, 0.36), P(-0.12, 0.07, 0.56), "huhn")
    p.frustum(P(-0.3, 0, 0.47), (S * 0.035, S * 0.03), P(-0.4, 0, 0.45), (S * 0.008, S * 0.008), "fuss", axis="X")
    p.box(P(-0.27, -0.02, 0.56), P(-0.14, 0.02, 0.64), "kamm")
    p.box(P(-0.3, -0.02, 0.32), P(-0.26, 0.02, 0.4), "kamm")
    head = p.finish("huhn.kopf", P(-0.15, 0, 0.38), col, hen)
    p = Part()
    for s in (-1, 1):
        y0, y1 = sorted((s * 0.13, s * 0.17))
        p.box(P(-0.1, y0, 0.2), P(0.17, y1, 0.36), "huhn")
    wings = p.finish("huhn.fluegel", P(0.03, 0, 0.32), col, hen)

    def walk_bob(ph):
        w = (0.15 < ph < 0.35) or (0.68 < ph < 0.86)
        return 0.05 * abs(math.sin(tau * 10 * ph)) if w else 0.0

    def peck(ph):
        if 0.37 < ph < 0.55:
            return -1.0 * math.sin(math.pi * 3 * (ph - 0.37) / 0.18) ** 2
        if 0.88 < ph < 0.94:
            return -1.0 * math.sin(math.pi * (ph - 0.88) / 0.06) ** 2
        return 0.0

    def flap(ph):
        return 1.5 * abs(math.sin(math.pi * 4 * (ph - 0.56) / 0.08)) if 0.56 < ph < 0.64 else 0.0
    tracks = [
        (hen, "location", 0, lambda ph: -1.3 * (seg(ph, 0.15, 0.35) - seg(ph, 0.68, 0.86))),
        (hen, "location", 2, lambda ph: walk_bob(ph) + (0.22 * math.sin(math.pi * (ph - 0.56) / 0.08) if 0.56 < ph < 0.64 else 0.0)),
        (hen, "rotation_euler", 2, lambda ph: math.pi * (seg(ph, 0.62, 0.68) - seg(ph, 0.95, 1.0))),
        (head, "rotation_euler", 1, peck),
        (head, "rotation_euler", 2, lambda ph: 0.7 * math.sin(tau * ph / 0.12) if ph < 0.12 else 0.0),
        (wings, "scale", 1, flap),
    ]
elif TIER == "settler":
    # Laeden klappern: Ruhe, ein paar Stoesse, ausschwingen; beide Laeden gegeneinander versetzt.
    profiles = ([(0.0, 0), (0.08, 0), (0.16, 65), (0.21, 0), (0.25, 20), (0.28, 0), (0.52, 0), (0.6, 85),
                 (0.66, 0), (0.7, 25), (0.73, 0), (1.0, 0)],
                [(0.0, 0), (0.36, 0), (0.45, 100), (0.51, 0), (0.56, 40), (0.6, 0), (0.63, 12), (0.66, 0),
                 (0.82, 0), (0.88, 55), (0.93, 0), (1.0, 0)])
    for i, (lo, hi, hinge, sign) in enumerate(LOOSE):
        p = Part()
        p.box(lo, hi, "laden")
        p.box((lo[0] + 0.03, lo[1] - 0.015, lo[2] + 0.15), (hi[0] - 0.03, lo[1], lo[2] + 0.22), "fachwerk")  # Querleisten
        p.box((lo[0] + 0.03, lo[1] - 0.015, hi[2] - 0.22), (hi[0] - 0.03, lo[1], hi[2] - 0.15), "fachwerk")
        ob = p.finish("laden.%d" % i, hinge, col, root)
        prof = profiles[i % 2]
        tracks.append((ob, "rotation_euler", 2, (lambda pr, sg: lambda ph: sg * math.radians(keys(ph, pr)))(prof, sign)))
else:
    # Rauchwoelkchen aus dem rechten Schornstein: steigen auf, treiben nach +x, wachsen und vergehen.
    CX, CY, CZ = 7.15, -5.0, 9.0

    def puff_size(u):
        return 0.02 + math.sin(math.pi * u) ** 0.8 * (0.55 + 0.6 * u)
    for k in range(3):
        p = Part()
        puff(p, (CX, CY, CZ), 0.5, "rauch")
        ob = p.finish("rauch.%d" % k, (CX, CY, CZ), col, root)
        off = k / 3

        def u_of(ph, off=off):
            return (ph + off) % 1.0
        tracks += [
            (ob, "location", 2, lambda ph, u_of=u_of: 2.4 * u_of(ph)),
            (ob, "location", 0, lambda ph, u_of=u_of: 0.8 * u_of(ph) ** 1.3),
        ]
        for axis in range(3):
            tracks.append((ob, "scale", axis, lambda ph, u_of=u_of: puff_size(u_of(ph)) - 1.0))
animate("spiel", 48, tracks)
bpy.context.scene.frame_set(0)
