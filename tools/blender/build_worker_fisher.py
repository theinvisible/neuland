# Fischer-Arbeiter (Modell worker:fisher) fuer art/models/worker_fisher.blend. Ausfuehren in Blender, z.B. ueber das
# Blender-MCP:  exec(open("tools/blender/build_worker_fisher.py").read(), {"__name__": "build"})
#
# Ein Ruderboot (3,8 m, +x = Bug, z = 0 ist die Wasserlinie, der Rumpf taucht ~0,2 m ein) mit einem Fischer im Stil
# des Einwohners (art/models/walker.blend), 1,4-fach ueberzeichnet: Hemd in Parteifarbe, gelber Suedwester. Er sitzt
# auf der mittleren Ducht und schaut beim Rudern nach achtern (-x); im Bug steht ein Weidenkorb fuer den Fang.
# Das Spiel faehrt das Boot selbst den Weg entlang (Steg -> Fischgrund -> zurueck) und dreht es in Fahrtrichtung.
#
# Zwei Umlaeufe mit getrennten Objekten:
#   "rudern" (drive distance) nur die beiden Riemen: ein Schlag je Umlauf (Blatt im Wasser nach achtern, in der Luft
#            zurueck), Bild 0 = Riemen quer ab, Blaetter knapp ueber dem Wasser (dort haelt das Spiel an).
#   "arbeit" (drive work, ein Umlauf = ein Produktionszyklus) Boot, Rumpf und Arme des Fischers, Angel, Schnur,
#            Pose, Fisch, Fang:
#            durchgehend schaukelt das Boot (vier Schaukler je Umlauf, beim Anhieb legt es sich zur Fangseite)
#            0.00-0.25 Hinfahrt: er rudert (Arme an den Riemengriffen), die Angel liegt laengs im Boot
#            0.27-0.35 er dreht sich nach +y, nimmt die Angel, holt aus und wirft: die Pose fliegt 4,2 m hinaus
#            0.35-0.62 warten, die Pose wippt; bei 0.46 zuckt sie einmal falsch (die Rutenspitze nickt mit)
#            0.62-0.71 Biss: die Pose taucht ab, die Rutenspitze biegt sich, er reisst die Rute hoch, der Fisch
#                      zappelt an der Schnur aus dem Wasser
#            0.71-0.75 der Fisch fliegt in den Korb, die Angel kommt zurueck ins Boot, er dreht sich zurueck
#            0.75-1.00 Rueckfahrt, ueber dem Korbrand liegt der Fang
#            Bild 48 == Bild 0: der Fang ist wieder winzig (0.01) - harter Wechsel genau am Zyklusende.
import math
import os

import bpy
from mathutils import Euler, Matrix, Vector

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "worker_fisher"
col = kit["fresh_collection"]("modell")
COLORS = {
    "boot": "#7a4e2a", "boot_innen": "#5a3a22", "holz": "#b08a5a", "holz_dunkel": "#4a3424", "korb": "#c0a060",
    "party": "#c45446", "hose": "#5a4a3a", "leder": "#4a3626", "haut": "#e8c4a0", "haar": "#4a3020",
    "hut": "#e0b830", "rute": "#6a4a2a", "schnur": "#f0f0e8", "pose_rot": "#e03020", "pose_weiss": "#f4f4f0",
    "fisch": "#b8c8d0", "fisch_ruecken": "#4a6a80",
}
for name, hexc in COLORS.items():
    material(name, hexc)

S = 1.4
FRAMES = 48
tau = 2 * math.pi
r = math.radians
SEAT_X, SEAT_Z = -0.25, 0.4          # Ducht des Ruderers (Oberkante), Huefte darueber
HIP = Vector((SEAT_X, 0.0, SEAT_Z + 0.04))
SHOULDER = 0.48 * S                  # Schulter ueber der Huefte
ARM = 0.42 * S
OL_X, OL_Y, OL_Z = -0.62, 0.76, 0.56  # Dollen (Drehpunkt der Riemen)
BASKET = Vector((0.5, -0.3, 0.18))   # Korb im Vorschiff (Boden)
ROD_BASE, ROD_MAIN, ROD_TIP = 0.35, 2.05, 1.05  # Griff hinter der Hand, Rute bis zur Spitze, Spitze

root = empty("worker_fisher", (0, 0, 0), col)

# ---- Boot: offener Rumpf (U-Querschnitt mit Duennen Bordwaenden), Duchten, Dollen, Korb, Beine des Fischers ----------
boat = Part()
T = 0.07  # Bordwand
# (x, halbe Breite oben, Bordhoehe, Kielhoehe, Bodenhoehe innen)
STATIONS = [(-1.9, 0.52, 0.5, -0.06, 0.2), (-1.15, 0.74, 0.46, -0.18, 0.12), (0.0, 0.8, 0.45, -0.22, 0.1),
            (1.05, 0.64, 0.5, -0.17, 0.14), (1.9, 0.06, 0.78, 0.12, 0.7)]
rings = []
for x, w, h, k, f in STATIONS:
    wi = max(w - T, 0.02)
    rings.append([(x, -0.12 * w, k), (x, -0.9 * w, k + 0.32 * (h - k)), (x, -w, h), (x, -wi, h), (x, -0.85 * wi, f),
                  (x, 0.85 * wi, f), (x, wi, h), (x, w, h), (x, 0.9 * w, k + 0.32 * (h - k)), (x, 0.12 * w, k)])
boat.loft(rings, ["boot", "boot", "holz", "boot_innen", "boot_innen", "boot_innen", "holz", "boot", "boot", "boot"],
          cap0="boot", cap1="boot")
for x, hw in ((SEAT_X, 0.74), (1.05, 0.58)):                                       # Duchten
    boat.box((x - 0.15, -hw, SEAT_Z - 0.06), (x + 0.15, hw, SEAT_Z), "holz")
for s in (-1, 1):                                                                 # Dollen
    boat.box((OL_X - 0.05, s * OL_Y - 0.05, 0.4), (OL_X + 0.05, s * OL_Y + 0.05, OL_Z + 0.06), "holz_dunkel")
boat.prism((BASKET.x, BASKET.y, BASKET.z + 0.17), "Z", 0.24, 0.17, 7, "korb", r1=0.3)  # Weidenkorb
# Beine des sitzenden Fischers (zeigen nach achtern): Oberschenkel waagrecht, Unterschenkel, Stiefel
for y in (-0.115 * S, 0.115 * S):
    boat.frustum((HIP.x + 0.05, y, HIP.z), (0.09 * S, 0.085 * S), (HIP.x - 0.5, y, HIP.z), (0.075 * S, 0.072 * S),
                 "hose", axis="X")
    boat.frustum((HIP.x - 0.52, y, HIP.z + 0.05), (0.075 * S, 0.072 * S), (HIP.x - 0.55, y, 0.2), (0.065 * S, 0.065 * S),
                 "hose")
    boat.box((HIP.x - 0.85, y - 0.08 * S, 0.1), (HIP.x - 0.45, y + 0.08 * S, 0.24), "leder")
boat_ob = boat.finish("boot", (0, 0, 0), col, root)


# ---- Fischer: Rumpf (Drehpunkt Huefte, gebaut mit Blick nach +x) und beide Arme als ein Objekt --------------------------
def tz(z):
    return HIP.z + z * S


p = Part()
X0 = HIP.x
p.box((X0 - 0.155 * S, -0.255 * S, tz(0.0)), (X0 + 0.155 * S, 0.255 * S, tz(0.07)), "leder")
p.frustum((X0, 0, tz(0.07)), (0.152 * S, 0.25 * S), (X0, 0, tz(0.48)), (0.125 * S, 0.25 * S), "party")
p.frustum((X0 + 0.01 * S, 0, tz(0.48)), (0.105 * S, 0.11 * S), (X0 + 0.01 * S, 0, tz(0.74)), (0.115 * S, 0.12 * S), "haut")
p.box((X0 - 0.125 * S, -0.128 * S, tz(0.58)), (X0 - 0.05 * S, 0.128 * S, tz(0.74)), "haar")
# Suedwester: Krempe vorn schmal, hinten tief heruntergezogen, runde Kappe
p.frustum((X0 - 0.03 * S, 0, tz(0.66)), (0.27 * S, 0.22 * S), (X0 + 0.0, 0, tz(0.74)), (0.2 * S, 0.19 * S), "hut")
p.frustum((X0 + 0.01 * S, 0, tz(0.74)), (0.13 * S, 0.13 * S), (X0 + 0.0, 0, tz(0.88)), (0.08 * S, 0.08 * S), "hut")
torso = p.finish("rumpf", tuple(HIP), col, boat_ob)

SH = Vector((X0, 0, HIP.z + SHOULDER))
p = Part()
for s in (-1, 1):
    y = s * 0.31 * S
    p.frustum((X0, y, SH.z + 0.04 * S), (0.075 * S, 0.065 * S), (X0, s * 0.06, SH.z - ARM + 0.06), (0.06 * S, 0.055 * S),
              "party")
    p.box((X0 - 0.05 * S, s * 0.06 - 0.05 * S, SH.z - ARM - 0.06), (X0 + 0.05 * S, s * 0.06 + 0.05 * S, SH.z - ARM + 0.08),
          "haut")
arms = p.finish("arme", tuple(SH), col, torso)
HAND = Vector((0, 0, -ARM))  # Handmitte relativ zum Schultergelenk


def hands_in_boat(tau_z, lean, phi):
    """Handmitte in Bootskoordinaten fuer Drehung/Neigung des Rumpfs und Heben der Arme."""
    m_t = Matrix.Translation(HIP) @ Euler((0, lean, tau_z), "XYZ").to_matrix().to_4x4()
    m_a = Matrix.Translation(SH - HIP) @ Euler((0, phi, 0), "XYZ").to_matrix().to_4x4()
    return (m_t @ m_a @ HAND.to_4d()).to_3d()


# ---- Angel: Griff, Rute (entlang +y ab der Hand), Rolle; Spitze als eigenes Kind, das sich biegt ------------------------
p = Part()
p.box((-0.05, -ROD_BASE, -0.05), (0.05, 0.1, 0.05), "holz_dunkel")
p.prism((0, ROD_MAIN / 2, 0), "Y", 0.05, ROD_MAIN / 2, 5, "rute", r1=0.035)
p.box((-0.08, 0.05, -0.12), (0.08, 0.2, -0.04), "holz_dunkel")                    # Rolle
rod = p.finish("angel", (0, 0, 0), col, boat_ob)
p = Part()
p.prism((0, ROD_TIP / 2, 0), "Y", 0.035, ROD_TIP / 2, 5, "rute", r1=0.02)
rod_tip = p.finish("rutenspitze", (0, 0, 0), col, rod)
rod_tip.location = (0, ROD_MAIN, 0)
rod_tip["pivot"] = [0, ROD_MAIN, 0]
TIP_LOCAL = Vector((0, ROD_TIP, 0))

# ---- Schnur (Einheitslaenge entlang +y, gestreckt per Groesse), Pose, Fisch, Fang -----------------------------------------
p = Part()
p.box((-0.025, 0.0, -0.025), (0.025, 1.0, 0.025), "schnur")
line = p.finish("schnur", (0, 0, 0), col, root)
p = Part()
p.prism((0, 0, 0.09), "Z", 0.18, 0.09, 6, "pose_rot", r1=0.04)
p.prism((0, 0, -0.09), "Z", 0.04, 0.09, 6, "pose_weiss", r1=0.18)
p.box((-0.02, -0.02, 0.17), (0.02, 0.02, 0.4), "pose_rot")
bobber = p.finish("pose", (0, 0, 0), col, root)


def fish_part(p, m, k=1.0):
    """Fisch (ueberzeichnet, 0,7 m mal k), Maul im Ursprung, Koerper nach -z, Seiten zu +-y; m bildet die Punkte ab."""
    def tr(v):
        return tuple(m @ Vector(v))
    rings = []
    for z, h, w in ((-0.02, 0.025, 0.012), (-0.16, 0.12, 0.055), (-0.4, 0.1, 0.05), (-0.54, 0.025, 0.012)):
        rings.append([tr((-h * k, 0, z * k)), tr((0, -w * k, z * k)), tr((h * k, 0, z * k)), tr((0, w * k, z * k))])
    p.loft(rings, ["fisch_ruecken", "fisch", "fisch", "fisch_ruecken"], cap0="fisch", cap1="fisch")
    tail = [[tr((-0.02 * k, -0.012 * k, -0.52 * k)), tr((0.02 * k, -0.012 * k, -0.52 * k)),
             tr((0.02 * k, 0.012 * k, -0.52 * k)), tr((-0.02 * k, 0.012 * k, -0.52 * k))],
            [tr((-0.15 * k, -0.012 * k, -0.7 * k)), tr((0.15 * k, -0.012 * k, -0.7 * k)),
             tr((0.15 * k, 0.012 * k, -0.7 * k)), tr((-0.15 * k, 0.012 * k, -0.7 * k))]]
    p.loft(tail, ["fisch_ruecken"] * 4, cap0="fisch_ruecken", cap1="fisch_ruecken")


p = Part()
fish_part(p, Matrix.Identity(3), k=1.3)
fish = p.finish("fisch", (0, 0, 0), col, root)

# Fang: zwei Fische ueber dem Korbrand, Kopf nach innen
p = Part()
for ang, tilt in ((0.4, 1.2), (3.0, 1.3)):
    m = Matrix.Rotation(ang, 3, "Z") @ Matrix.Rotation(tilt, 3, "Y")
    fish_part(p, m, k=1.0)
CATCH_C = Vector((BASKET.x, BASKET.y, BASKET.z + 0.42))
import bmesh  # noqa: E402

bmesh.ops.translate(p.bm, verts=p.bm.verts[:], vec=CATCH_C)
catch = p.finish("fang", tuple(CATCH_C), col, boat_ob)

# ---- Riemen: am Dollen drehbar, Blatt knapp ueber dem Wasser --------------------------------------------------------------
oars = []
for s, name in ((1, "riemen.L"), (-1, "riemen.R")):
    p = Part()
    y0, y1, yb = s * 0.12, s * 2.0, s * 2.55
    slope = (OL_Z - 0.08) / (2.3 - OL_Y)

    def zat(y):
        return OL_Z - slope * (abs(y) - OL_Y)
    p.frustum((OL_X, y0, zat(y0)), (0.035, 0.035), (OL_X, y1, zat(y1)), (0.03, 0.03), "holz", axis="Y")
    p.frustum((OL_X, y1, zat(y1)), (0.02, 0.07), (OL_X, yb, zat(yb)), (0.02, 0.11), "holz", axis="Y")
    oars.append(p.finish(name, (OL_X, s * OL_Y, OL_Z), col, root))


def ease(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def table_at(table, f, smooth=False):
    ks = sorted(table)
    if f <= ks[0]:
        return table[ks[0]]
    for a, b in zip(ks, ks[1:]):
        if f <= b:
            u = (f - a) / (b - a)
            if smooth and b - a > 1:
                u = ease(u)
            return tuple(x + (y - x) * u for x, y in zip(table[a], table[b]))
    return table[ks[-1]]


# ---- Posen ---------------------------------------------------------------------------------------------------------------
# Rumpf (Drehung um z, Neigung um y), Arme (Heben um y), Angel: Erhebung e (None = liegt im Boot), Spitze biegen
ROW = (r(180), r(0), r(-50))
POSE = {0: ROW, 12: ROW, 13: (r(90), r(4), None), 36: (r(90), r(0), None), 37: ROW, 48: ROW}
LEAN = {13: r(4), 14: r(-8), 15: r(8), 16: r(10), 17: r(6), 29: r(6), 30: r(10), 31: r(4), 32: r(-12), 33: r(-14),
        34: r(-10), 35: r(-4), 36: r(0)}
ROD_E = {13: r(70), 14: r(102), 15: r(55), 16: r(24), 17: r(28), 29: r(30), 30: r(24), 31: r(32), 32: r(70),
         33: r(80), 34: r(82), 35: r(70), 36: r(45)}
BEND = {0: 0.0, 21: 0.0, 22: r(-14), 23: r(4), 24: 0.0, 29: 0.0, 30: r(-30), 31: r(-22), 32: r(-14), 33: r(-18),
        34: r(-10), 35: r(0), 48: 0.0}
LIE_LOC = Vector((-1.35, 0.42, 0.3))
LIE_ROT = (r(8), 0.0, r(-90))


def fishing(f):
    return 13 <= f <= 36


def torso_pose(f):
    t = table_at({k: v[:1] for k, v in POSE.items()}, f)[0]
    if 13 <= f <= 36:
        lean = table_at({k: (v,) for k, v in LEAN.items()}, f, smooth=True)[0]
    else:
        lean = 0.0
    return t, lean


def rod_e(f):
    return table_at({k: (v,) for k, v in ROD_E.items()}, f, smooth=True)[0]


def arm_phi(f):
    if 13 <= f <= 36:
        return -r(55) - 0.5 * (rod_e(f) - r(30))
    return ROW[2]


ROD_KEYS = {}  # Schluesselbild -> (x, y, z, rx, ry, rz)
for f in range(FRAMES + 1):
    if fishing(f):
        t, lean = torso_pose(f)
        h = hands_in_boat(t, lean, arm_phi(f))
        ROD_KEYS[f] = (h.x, h.y, h.z, rod_e(f), 0.0, 0.0)
    else:
        ROD_KEYS[f] = (*LIE_LOC, *LIE_ROT)


def keyed(tab, i):
    return lambda ph: tab[min(FRAMES, max(0, round(ph * FRAMES)))][i]


def roll(ph):
    bump = 0.0
    f = ph * FRAMES
    bump = r(5) * table_at({30: (0.0,), 32: (1.0,), 34: (0.6,), 36: (0.0,)}, f, smooth=True)[0] if 30 <= f <= 36 else 0.0
    return r(3) * math.sin(4 * tau * ph) + bump


tracks = [
    (boat_ob, "rotation_euler", 0, roll),
    (boat_ob, "location", 2, lambda ph: 0.025 * math.sin(4 * tau * ph + 1.2)),
    (torso, "rotation_euler", 2, lambda ph: torso_pose(ph * FRAMES)[0]),
    (torso, "rotation_euler", 1, lambda ph: torso_pose(ph * FRAMES)[1]),
    (arms, "rotation_euler", 1, lambda ph: arm_phi(ph * FRAMES)),
    (rod_tip, "rotation_euler", 0, lambda ph: table_at({k: (v,) for k, v in BEND.items()}, ph * FRAMES)[0]),
]
for i in range(3):
    tracks.append((rod, "location", i, keyed(ROD_KEYS, i)))
    tracks.append((rod, "rotation_euler", i, keyed(ROD_KEYS, 3 + i)))
for i in range(3):
    tracks.append((catch, "scale", i, lambda ph: (1.0 if 36 <= round(ph * FRAMES) <= 47 else 0.01) - 1.0))

# Erster Durchgang: Boot, Fischer und Angel stehen; daraus die Lage der Rutenspitze je Bild
animate("arbeit", FRAMES, tracks)
scene = bpy.context.scene
TIP = []
for f in range(FRAMES + 1):
    scene.frame_set(f)
    TIP.append((rod_tip.matrix_world @ TIP_LOCAL.to_4d()).to_3d())
scene.frame_set(0)
BASKET_W = Vector((BASKET.x, BASKET.y, BASKET.z + 0.5))

# Ende der Schnur (= Pose) je Bild: am liegenden Rutenende, baumelnd, fliegend, auf dem Wasser, mit dem Fisch
FLOAT = Vector((0, 4.2, 0.03))
END = {}
for f in range(FRAMES + 1):
    t = TIP[f]
    if not fishing(f):
        END[f] = t + Vector((0, 0, -0.12))
    elif f == 13:
        END[f] = t + Vector((0, 0.05, -0.6))
    elif f == 14:
        END[f] = t + Vector((0, -0.35, -0.45))
    elif f == 15:
        END[f] = t + Vector((0, 0.55, 0.25))
    elif f == 16:
        END[f] = Vector((t.x, 3.0, 1.6))
    elif 17 <= f <= 29:
        bob = 0.035 * math.sin(tau * (f - 17) / 4)
        dip = {22: (-0.06, -0.16), 23: (-0.03, 0.03)}.get(f, (0.0, 0.0))
        END[f] = Vector((t.x, FLOAT.y + dip[0], FLOAT.z + bob + dip[1]))
    elif f == 30:
        END[f] = Vector((t.x, FLOAT.y - 0.05, -0.3))
    elif f == 31:
        END[f] = Vector((t.x, FLOAT.y - 0.25, -0.22))
    elif f == 32:
        END[f] = Vector((t.x, 3.3, 0.55))
    elif f == 33:
        END[f] = Vector((t.x, 2.3, 1.55))
    elif f == 34:
        END[f] = t + Vector((0, 0.25, -1.25))
    elif f == 35:
        END[f] = t + Vector((0, -0.2, -0.9))
    else:
        END[f] = t + Vector((0, 0, -0.55))
    END[f].x = t.x

LINE = {}
prev = None
for f in range(FRAMES + 1):
    d = END[f] - TIP[f]
    a = math.atan2(d.z, d.y)
    if prev is not None:
        while a - prev > math.pi:
            a -= tau
        while a - prev < -math.pi:
            a += tau
    prev = a
    LINE[f] = (*TIP[f], a, max(d.length, 0.05))

# Fisch: an der Schnur unter der Pose (ab Bild 31 unter Wasser, 32-34 zappelnd in der Luft), 35 im Flug, 36 im Korb
FISH = {}
for f in range(FRAMES + 1):
    e = END[f]
    if 31 <= f <= 34:
        wig = (1, -1, 1, -1)[f - 31]
        FISH[f] = (e.x, e.y, e.z - 0.1, r(25) * wig, r(18) * wig, r(50) * wig, 1.0)
    elif f == 35:
        m = (END[34] + BASKET_W) / 2
        FISH[f] = (m.x, m.y, m.z + 0.9, r(70), r(40), r(160), 1.0)
    elif f == 36:
        FISH[f] = (*BASKET_W, r(90), 0.0, r(200), 0.01)
    else:
        FISH[f] = (e.x, e.y, e.z - 0.1, 0.0, 0.0, 0.0, 0.01)

for i in range(3):
    tracks.append((line, "location", i, keyed(LINE, i)))
    tracks.append((bobber, "location", i, lambda ph, i=i: END[min(FRAMES, max(0, round(ph * FRAMES)))][i]))
    tracks.append((fish, "location", i, keyed(FISH, i)))
    tracks.append((fish, "rotation_euler", i, keyed(FISH, 3 + i)))
    tracks.append((fish, "scale", i, lambda ph: FISH[min(FRAMES, max(0, round(ph * FRAMES)))][6] - 1.0))
tracks.append((line, "rotation_euler", 0, keyed(LINE, 3)))
tracks.append((line, "scale", 1, lambda ph: LINE[min(FRAMES, max(0, round(ph * FRAMES)))][4] - 1.0))

# Zweiter Durchgang: alles in die Action "arbeit" (drive work)
animate("arbeit", FRAMES, tracks)

# Umlauf "rudern" (drive distance): ein Schlag. Phase 0 = Mitte des Rueckholens (Blaetter oben, quer ab), 0.25 Einsatz
# vorn, 0.5 Mitte des Durchzugs (Blaetter im Wasser), 0.75 Aushub achtern
SWEEP, LIFT = r(30), r(9)
animate("rudern", FRAMES, [
    (oars[0], "rotation_euler", 2, lambda ph: -SWEEP * math.sin(tau * ph)),
    (oars[0], "rotation_euler", 0, lambda ph: LIFT * math.cos(tau * ph)),
    (oars[1], "rotation_euler", 2, lambda ph: SWEEP * math.sin(tau * ph)),
    (oars[1], "rotation_euler", 0, lambda ph: -LIFT * math.cos(tau * ph)),
])
scene.frame_set(0)
