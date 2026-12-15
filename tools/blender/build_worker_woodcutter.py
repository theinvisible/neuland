# Holzfaeller-Arbeiter (Modell worker:woodcutter) fuer art/models/worker_woodcutter.blend. Ausfuehren in Blender, z.B.
# ueber das Blender-MCP:  exec(open("tools/blender/build_worker_woodcutter.py").read(), {"__name__": "build"})
#
# Eine Figur im Stil des Einwohners (art/models/walker.blend), 1,4-fach ueberzeichnet, damit man sie aus der
# Spielkamera erkennt: Hemd in Parteifarbe, gruener Filzhut, Vollbart, Axt mit langem Stiel. Sie steht um den
# Ursprung (Fuesse bei z = 0) und schaut nach +x; das Spiel fuehrt sie selbst den Weg entlang und dreht sie.
#
# Zwei Umlaeufe mit getrennten Objekten:
#   "gehen"  (drive distance) nur die Beine; ein Umlauf = zwei Schritte, Bild 0 = Beine nebeneinander (dort haelt das
#            Spiel am Ziel an). Strecke je Umlauf = 4 * Beinlaenge * sin(Ausschlag), siehe STRIDE unten.
#   "arbeit" (drive work, ein Umlauf = ein Produktionszyklus) Rumpf, Arme, Axt, Stamm:
#            0.00-0.25 Hinweg, Axt auf der rechten Schulter
#            0.25-0.58 am Ziel (der Baum steht 1,5 m vor ihm in +x, Modell workspot:woodcutter): fuenf Hiebe, die
#                      Axt trifft auf den Bildern 14, 17, 20, 23, 26 (Phase 0.29/0.35/0.42/0.48/0.54 - das Spiel tastet
#                      einen Umlauf an 48 Stellen ab, die Treffer liegen auf diesen Stuetzstellen)
#            0.60-0.69 der Baum faellt: er lehnt sich zurueck und reisst beide Arme samt Axt hoch
#            0.69-0.75 er buegt sich, ein Stamm erscheint vor seinen Fuessen, er wuchtet ihn auf die linke Schulter
#            0.75-1.00 Rueckweg mit dem Stamm, die Axt haengt schraeg in der rechten Hand
#            Bild 48 == Bild 0: der Stamm ist wieder winzig (0.01), die Axt liegt wieder auf der Schulter - der harte
#            Wechsel faellt genau auf das Zyklusende.
import math
import os

import bpy
from mathutils import Euler, Matrix, Vector

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "worker_woodcutter"
col = kit["fresh_collection"]("modell")
COLORS = {
    "party": "#c45446", "hose": "#5a4a3a", "leder": "#4a3626", "haut": "#e8c4a0", "haar": "#6a4028",
    "hut": "#4f6a3a", "stiel": "#b08458", "eisen": "#9aa0a8", "rinde": "#6a4a32", "hirnholz": "#d8ac70",
}
for name, hexc in COLORS.items():
    material(name, hexc)

S = 1.4                      # Ueberzeichnung gegenueber dem Einwohner
HIP = 0.86 * S               # Hueftgelenk
SH = 1.34 * S                # Schultergelenk
SHY = 0.31 * S               # Schulter seitlich
LEGY = 0.115 * S             # Bein seitlich
ARM = 0.42 * S               # Schulter bis Handmitte
LEG = 0.86 * S               # Hueftgelenk bis Sohle
SWING = 0.454                # Beinausschlag beim Gehen (wie der Einwohner)
STRIDE = 4 * LEG * math.sin(SWING)  # Strecke je Umlauf "gehen" in m (models.json: period = STRIDE * 0.2)
AXE = 1.12                   # Axtstiel ab der Hand bis zum Kopf
FRAMES = 48
TREE_X = 1.5                 # dort steht der Baum (workspot) beim Hacken
tau = 2 * math.pi
r = math.radians


def sz(z):
    return HIP + z * S


root = empty("worker_woodcutter", (0, 0, 0), col)

# Rumpf (Drehpunkt in der Huefte): Kittel mit Schoss, Guertel, Brust, Kopf mit Bart, Haar hinten, Filzhut
p = Part()
p.frustum((0, 0, sz(-0.24)), (0.155 * S, 0.235 * S), (0, 0, sz(0.07)), (0.152 * S, 0.25 * S), "party")
p.box((-0.155 * S, -0.255 * S, sz(0.07)), (0.155 * S, 0.255 * S, sz(0.14)), "leder")
p.frustum((0, 0, sz(0.14)), (0.152 * S, 0.25 * S), (0, 0, sz(0.54)), (0.125 * S, 0.25 * S), "party")
p.frustum((0.01 * S, 0, sz(0.54)), (0.105 * S, 0.11 * S), (0.01 * S, 0, sz(0.8)), (0.115 * S, 0.12 * S), "haut")
p.box((-0.125 * S, -0.128 * S, sz(0.62)), (-0.05 * S, 0.128 * S, sz(0.8)), "haar")
p.frustum((0.1 * S, 0, sz(0.47)), (0.05 * S, 0.09 * S), (0.1 * S, 0, sz(0.67)), (0.045 * S, 0.125 * S), "haar")  # Bart
p.box((-0.21 * S, -0.21 * S, sz(0.785)), (0.23 * S, 0.21 * S, sz(0.82)), "hut")
p.frustum((0.01 * S, 0, sz(0.82)), (0.125 * S, 0.125 * S), (0.0, 0, sz(1.0)), (0.07 * S, 0.08 * S), "hut")
p.box((-0.12 * S, -0.128 * S, sz(0.82)), (0.13 * S, 0.128 * S, sz(0.86)), "leder")                       # Hutband
torso = p.finish("rumpf", (0, 0, HIP), col, root)


def arm(name, y):
    p = Part()
    p.frustum((0, y, SH + 0.04 * S), (0.075 * S, 0.065 * S), (0, y, SH - 0.36 * S), (0.06 * S, 0.055 * S), "party")
    p.box((-0.05 * S, y - 0.05 * S, SH - 0.48 * S), (0.05 * S, y + 0.05 * S, SH - 0.36 * S), "haut")
    return p.finish(name, (0, y, SH), col, torso)


def leg(name, y):
    p = Part()
    p.frustum((0, y, HIP + 0.02 * S), (0.085 * S, 0.09 * S), (0, y, HIP - 0.76 * S), (0.07 * S, 0.075 * S), "hose")
    p.box((-0.09 * S, y - 0.08 * S, 0.0), (0.16 * S, y + 0.08 * S, 0.11 * S), "leder")
    return p.finish(name, (0, y, HIP), col, root)


arm_l, arm_r = arm("arm.L", SHY), arm("arm.R", -SHY)
leg_l, leg_r = leg("bein.L", LEGY), leg("bein.R", -LEGY)

# ---- Posen des Umlaufs "arbeit" -------------------------------------------------------------------------------------
# Rumpf: (Neigung um y, Drehung um z); Arme: Euler XYZ = (Einwaertskippen, Heben nach vorn/oben, Schwenk).
# Haengender Arm = (0, 0, 0); Heben um -90 Grad zeigt nach vorn, um -180 nach oben. Positives Kippen holt die Hand zu
# +y: der rechte Arm (y < 0) kippt positiv nach innen, der linke negativ.
CARRY_T, CARRY_R, CARRY_L = (0, 0), (0.25, r(-38), r(8)), (-0.08, r(6), 0)
TOP_T, TOP_A = (r(-5), r(-22)), (r(-115), r(-60))       # ausgeholt: Axt hoch ueber der rechten Schulter
MID_T, MID_A = (r(0), r(-10)), (r(-80), r(-45))         # auf halbem Weg nach oben, seitlich am Baum vorbei
HIT_T, HIT_A = (r(6), r(0)), (r(-38), r(-16))           # Treffer: Axtkopf bei (1.22, 0, 0.68)
GRIP = r(28)                                            # Kippen beim Hacken: beide Haende am Stiel
HITS = (14, 17, 20, 23, 26)


def arms(a, grip=GRIP):
    return (grip, a[0], a[1]), (-grip, a[0], a[1])


KEYS = {}  # Bild -> (rumpf, arm.R, arm.L, axt-modus)


def key(f, t, ar, al, mode):
    KEYS[f] = (t, ar, al, mode)


key(0, CARRY_T, CARRY_R, CARRY_L, "schulter")
key(12, CARRY_T, CARRY_R, CARRY_L, "schulter")
key(13, TOP_T, *arms(TOP_A), "hieb")
for i, f in enumerate(HITS):
    key(f, HIT_T, *arms(HIT_A), "hieb")
    if i + 1 < len(HITS):
        key(f + 1, MID_T, *arms(MID_A), "hieb")
        key(f + 2, TOP_T, *arms(TOP_A), "hieb")
key(27, (r(4), 0), *arms((r(-55), r(-10))), "hieb")
key(28, (r(2), 0), *arms((r(-60), r(-6)), grip=r(24)), "hieb")
key(29, (r(-4), 0), (r(-10), r(-120), 0), (r(10), r(-120), 0), "hieb")            # der Baum kippt: Arme hoch
key(30, (r(-10), r(4)), (r(-22), r(-168), 0), (r(22), r(-168), 0), "hieb")
key(31, (r(-12), r(-4)), (r(-28), r(-150), 0), (r(28), r(-176), 0), "hieb")      # jubeln, abwechselnd
key(32, (r(-12), r(4)), (r(-22), r(-174), 0), (r(22), r(-150), 0), "hieb")
key(33, (r(-6), 0), (r(-10), r(-140), 0), (r(10), r(-140), 0), "hieb")
key(34, (r(30), r(10)), (r(20), r(-30), 0), (r(12), r(-40), r(10)), "haengt")    # buegt sich zum Stamm
key(35, (r(14), 0), (0.15, r(-25), 0), (r(-12), r(-120), 0), "vorn")              # wuchtet ihn hoch
key(36, (0, 0), (0.15, r(-12), 0), (r(-14), r(-168), 0), "vorn")                   # Stamm auf der Schulter
key(47, (0, 0), (0.15, r(-12), 0), (r(-14), r(-168), 0), "vorn")
key(48, CARRY_T, CARRY_R, CARRY_L, "schulter")


def ease(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def pose_at(table, f):
    """Wert der Tabelle {Bild: Tupel} bei Bild f: zwischen benachbarten Bildern linear, ueber laengere Luecken weich."""
    ks = sorted(table)
    if f <= ks[0]:
        return table[ks[0]]
    for a, b in zip(ks, ks[1:]):
        if f <= b:
            u = (f - a) / (b - a)
            if b - a > 1:
                u = ease(u)
            va, vb = table[a], table[b]
            return tuple(x + (y - x) * u for x, y in zip(va, vb))
    return table[ks[-1]]


def euler_t(t):
    return Euler((0.0, t[0], t[1]), "XYZ")


# ---- Axt: Stiel entlang -z ab der Hand, Kopf am Ende, Schneide im Hieb zum Baum (+x) ------------------------------------
HAND = Vector((0, -SHY, SH - ARM))
# Schneide: im Treffer zeigt sie in Weltrichtung +x; in Axt-Koordinaten (= Arm-Koordinaten im Hieb) wird daraus:
R_hit = euler_t(HIT_T).to_matrix() @ Euler(arms(HIT_A)[0], "XYZ").to_matrix()
bl = R_hit.inverted() @ Vector((1, 0, 0))
GAMMA = math.atan2(bl.y, bl.x)
p = Part()
p.prism((0, 0, -AXE / 2 + 0.08), "Z", 0.045, AXE / 2 + 0.08, 6, "stiel")
p.box((-0.07, -0.07, -AXE - 0.12), (0.07, 0.07, -AXE + 0.14), "eisen")            # Haus der Axt
p.loft([[(0.07, -0.05, -AXE - 0.1), (0.07, 0.05, -AXE - 0.1), (0.07, 0.05, -AXE + 0.12), (0.07, -0.05, -AXE + 0.12)],
        [(0.42, -0.02, -AXE - 0.24), (0.42, 0.02, -AXE - 0.24), (0.42, 0.02, -AXE + 0.24), (0.42, -0.02, -AXE + 0.24)]],
       ["eisen"] * 4, cap0="eisen", cap1="eisen")                                     # Blatt, breiter zur Schneide
import bmesh  # noqa: E402

bmesh.ops.rotate(p.bm, verts=p.bm.verts[:], cent=(0, 0, 0), matrix=Matrix.Rotation(GAMMA, 3, "Z"))
bmesh.ops.translate(p.bm, verts=p.bm.verts[:], vec=HAND)
axe = p.finish("axt", tuple(HAND), col, arm_r)


def axe_world(d, up):
    """Drehung der Axt (Welt), deren Stiel von der Hand in Richtung d zeigt und deren Schneide moeglichst nach up."""
    d = Vector(d).normalized()
    u = (Vector(up) - Vector(up).dot(d) * d).normalized()
    zl = -d
    bw = Matrix((u, zl.cross(u), zl)).transposed()
    b0 = Vector((math.cos(GAMMA), math.sin(GAMMA), 0))
    z0 = Vector((0, 0, 1))
    bloc = Matrix((b0, z0.cross(b0), z0)).transposed()
    return bw @ bloc.inverted()


def axe_local(t, ar, d, up, prev):
    R_arm = euler_t(t).to_matrix() @ Euler(ar, "XYZ").to_matrix()
    return tuple((R_arm.inverted() @ axe_world(d, up)).to_euler("XYZ", prev))


# Axt-Drehung je Schluesselbild aus dem Modus: "schulter" = Stiel ueber die rechte Schulter nach hinten oben, Schneide
# nach oben; "hieb" = Verlaengerung des Arms; "haengt" = schraeg nach vorn unten; "vorn" = in der haengenden Hand schraeg nach vorn unten
prev = Euler((0, 0, 0), "XYZ")
AXE_KEYS = {}
for f in sorted(KEYS):
    t, ar, al, mode = KEYS[f]
    if mode == "hieb":
        e = (0.0, 0.0, 0.0)
    elif mode == "schulter":
        e = axe_local(t, ar, (-0.42, -0.08, 1.0), (0, 0, 1), prev)
    elif mode == "haengt":
        e = axe_local(t, ar, (0.75, 0.15, -0.65), (0, 0, 1), prev)
    else:
        e = axe_local(t, ar, (0.75, -0.12, -0.65), (-1, 0, 0), prev)
    prev = Euler(e, "XYZ")
    AXE_KEYS[f] = e
AXE_KEYS[0] = AXE_KEYS[48] = axe_local(CARRY_T, CARRY_R, (-0.42, -0.08, 1.0), (0, 0, 1), Euler((0, 0, 0), "XYZ"))

# ---- Stamm: auf der linken Schulter, laengs (x), hinten etwas laenger ------------------------------------------------
LOG_C = Vector((-0.25, 0.3 * S, SH + 0.22))
p = Part()
n = 7
rings = []
for x in (-1.25, 1.0):
    rings.append([(LOG_C.x + x, LOG_C.y + 0.21 * math.cos(tau * k / n), LOG_C.z + 0.21 * math.sin(tau * k / n))
                  for k in range(n)])
p.loft(rings, ["rinde"] * n, cap0="hirnholz", cap1="hirnholz")
p.box((LOG_C.x - 0.5, LOG_C.y - 0.05, LOG_C.z + 0.15), (LOG_C.x - 0.3, LOG_C.y + 0.05, LOG_C.z + 0.38), "rinde")  # Aststummel
log = p.finish("stamm", tuple(LOG_C), col, root)
LOG_GROUND = Vector((0.35, 0.9, 0.22)) - LOG_C  # liegt beim Aufheben links vor seinen Fuessen
LOG_KEYS = {0: (0, 0, 0, 0.01), 33: (*LOG_GROUND, 0.01), 34: (*LOG_GROUND, 1.0),
            35: (LOG_GROUND.x * 0.45, LOG_GROUND.y * 0.4, LOG_GROUND.z * 0.35, 1.0), 36: (0, 0, 0, 1.0),
            47: (0, 0, 0, 1.0), 48: (0, 0, 0, 0.01)}


def lin_at(table, f):
    """Wie pose_at, aber immer linear (fuer Spruenge der Groesse)."""
    ks = sorted(table)
    for a, b in zip(ks, ks[1:]):
        if f <= b:
            u = (f - a) / (b - a)
            return tuple(x + (y - x) * u for x, y in zip(table[a], table[b]))
    return table[ks[-1]]


def fr(ph):
    return ph * FRAMES


KEYS_T = {f: v[0] for f, v in KEYS.items()}
KEYS_R = {f: v[1] for f, v in KEYS.items()}
KEYS_L = {f: v[2] for f, v in KEYS.items()}
tracks = [
    (torso, "rotation_euler", 1, lambda ph: pose_at(KEYS_T, fr(ph))[0]),
    (torso, "rotation_euler", 2, lambda ph: pose_at(KEYS_T, fr(ph))[1]),
]
for ob, tab in ((arm_r, KEYS_R), (arm_l, KEYS_L), (axe, AXE_KEYS)):
    for i in range(3):
        tracks.append((ob, "rotation_euler", i, lambda ph, tab=tab, i=i: pose_at(tab, fr(ph))[i]))
for i in range(3):
    tracks.append((log, "location", i, lambda ph, i=i: lin_at(LOG_KEYS, fr(ph))[i]))
for i in range(3):
    tracks.append((log, "scale", i, lambda ph: lin_at(LOG_KEYS, fr(ph))[3] - 1.0))

# Umlauf "gehen" (drive distance): zwei Schritte, Bild 0 = Beine nebeneinander
animate("gehen", FRAMES, [
    (leg_l, "rotation_euler", 1, lambda ph: -SWING * math.sin(tau * ph)),
    (leg_r, "rotation_euler", 1, lambda ph: SWING * math.sin(tau * ph)),
])
# Umlauf "arbeit" (drive work, ein Umlauf je Produktionszyklus)
animate("arbeit", FRAMES, tracks)
bpy.context.scene.frame_set(0)
