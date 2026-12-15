# Anleger (1x1 Tile = 5 x 5 m, auf Wasser) fuer art/models/pier.blend. Ausfuehren in Blender mit geoeffneter
# pier.blend, z.B. ueber das Blender-MCP:  exec(open("tools/blender/build_pier.py").read(), {"__name__": "build"})
#
# Weiterentwicklung des parts-Modells aus models.json: Bohlensteg auf sechs Pfaehlen, die wie bisher bis 2,1 m
# unter die Wasserlinie (z = 0) reichen, mit Tragbalken, Kreuzstreben und einem Poller an der hinteren Kante
# (Spiel -z). Ohne Bodenplatte; Budget 400 Dreiecke. Umlauf "spiel" (drive time): eine Moewe sitzt auf dem Poller,
# ruft, kreist einmal ueber dem Steg und landet wieder.
#
# Gebaeude-Konvention: der Footprint liegt bei x in [0, 5], y in [-5, 0].
import math
import os

import bpy

ROOT = os.environ.get("NEULAND_ROOT", "/home/rene/DEV/neuland")
kit = {}
exec(open(ROOT + "/tools/blender/modelkit.py").read(), kit)
Part, material, empty, animate = kit["Part"], kit["material"], kit["empty"], kit["animate"]

bpy.context.scene.name = "pier"
col = kit["fresh_collection"]("modell")
COLORS = {"pfahl": "#6b4a2b", "balken": "#5c4230", "bohle": "#a07f52", "bohle_dunkel": "#8a6a44",
          "poller": "#4a3a2a", "moewe": "#f4f2ec", "moewe_fluegel": "#a8b0b8",
          "schnabel": "#e0a020"}
for name, hexc in COLORS.items():
    material(name, hexc)

body = Part()
B = body.box
ZB, ZD = 0.36, 0.5  # Unterkante der Bohlen, Deckoberkante

# Pfaehle: vier an den Ecken, zwei in der Mitte der Seiten unter den Tragbalken
PIL = [(0.62, -0.62), (4.38, -0.62), (0.62, -4.38), (4.38, -4.38), (0.62, -2.5), (4.38, -2.5)]
for x, y in PIL:
    body.prism((x, y, (-2.1 + ZD + 0.1) / 2), "Z", 0.19, (ZD + 0.1 + 2.1) / 2, 6, "pfahl", r1=0.16)  # ragt ueber das Deck
# Tragbalken entlang y auf beiden Pfahlreihen, Kreuzstreben unter dem Deck an beiden Aussenseiten
for x in (0.62, 4.38):
    B((x - 0.14, -4.6, ZB - 0.28), (x + 0.14, -0.4, ZB), "balken")
for x in (0.62, 4.38):
    body.beam((x, -0.62, ZB - 0.3), (x, -2.5, -0.9), 0.05, "balken")
    body.beam((x, -4.38, ZB - 0.3), (x, -2.5, -0.9), 0.05, "balken")
# Bohlen quer (entlang x), abwechselnd hell und dunkel, mit Fugen
n = 8
for i in range(n):
    y0 = -0.4 - 4.2 * i / n
    y1 = -0.4 - 4.2 * (i + 1) / n + 0.04
    B((0.4, y1, ZB), (4.6, y0, ZD), "bohle" if i % 3 else "bohle_dunkel")
# Poller an der hinteren Kante (wie bisher) mit Kopf
body.prism((2.5, -0.9, ZD + 0.28), "Z", 0.17, 0.28, 6, "poller", r1=0.15)
body.prism((2.5, -0.9, ZD + 0.6), "Z", 0.22, 0.05, 6, "poller")

root = empty("pier", (0, 0, 0), col)
body.finish("steg", (0, 0, 0), col, root)

# Moewe (ueberzeichnet gross), sitzt auf dem Poller; Fluegel sind eigene Kinder (Drehpunkt an der Schulter).
# Gebaut mit Blick nach +x um den Rumpfmittelpunkt.
GS = 1.4
p = Part()
p.frustum((-0.32 * GS, 0, 0.02 * GS), (0.07 * GS, 0.025 * GS), (0.18 * GS, 0, 0), (0.1 * GS, 0.11 * GS), "moewe", axis="X")
p.box((0.13 * GS, -0.07 * GS, 0.04 * GS), (0.31 * GS, 0.07 * GS, 0.2 * GS), "moewe")
p.frustum((0.31 * GS, 0, 0.1 * GS), (0.025 * GS, 0.025 * GS), (0.44 * GS, 0, 0.09 * GS), (0.008, 0.008), "schnabel", axis="X")
GZ0 = ZD + 0.65 + 0.11 * GS  # Rumpfmitte, wenn sie auf dem Poller sitzt
GX0, GY0 = 2.5, -0.9
gull = p.finish("moewe", (0, 0, 0), col, root)
gull.location = (GX0, GY0, GZ0)
gull.rotation_euler = (0.0, 0.0, math.pi)
gull["pivot"] = [GX0, GY0, GZ0]
FOLD = math.radians(86)
wings = []
for side in (1, -1):
    p = Part()
    y0, y1 = sorted((0.0, side * 0.6 * GS))
    p.box((-0.12 * GS, y0, -0.015 * GS), (0.1 * GS, y1, 0.015 * GS), "moewe_fluegel")
    w = p.finish("fluegel.%s" % ("l" if side > 0 else "r"), (0, 0, 0), col, gull)
    w.location = (0.0, side * 0.08 * GS, 0.05 * GS)
    w.rotation_euler = (0.0, 0.0, side * FOLD)
    wings.append((w, side))


def ease(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def keys(ph, ks):
    if ph <= ks[0][0]:
        return ks[0][1]
    for (t0, v0), (t1, v1) in zip(ks, ks[1:]):
        if ph <= t1:
            return v0 + (v1 - v0) * ease((ph - t0) / (t1 - t0))
    return ks[-1][1]


T0, T1 = 0.3, 0.86          # Abflug, Landung
CX, CY, CR = 2.5, -2.2, 1.3  # Kreis ueber dem Steg; der Poller liegt bei Winkel 90 Grad darauf


def flight(ph):
    """(x, y, z, roll, yaw) der Moewe."""
    if ph < T0 or ph > T1:
        return GX0, GY0, GZ0, 0.0, math.pi if ph < T0 else 3 * math.pi
    s = (ph - T0) / (T1 - T0)
    th = math.pi / 2 + 2 * math.pi * (0.5 * s + 0.5 * ease(s))
    return (CX + CR * math.cos(th), CY + CR * math.sin(th), GZ0 + 2.6 * math.sin(math.pi * s),
            -0.4 * math.sin(math.pi * s), th + math.pi / 2)


def flap_amp(ph):
    return keys(ph, [(0.30, 0.0), (0.32, 0.65), (0.46, 0.65), (0.5, 0.0), (0.62, 0.0), (0.65, 0.5), (0.71, 0.5),
                     (0.74, 0.0), (0.79, 0.0), (0.81, 0.7), (0.85, 0.7), (0.87, 0.0)])


def fold(ph):
    return keys(ph, [(0.29, 1.0), (0.32, 0.0), (0.86, 0.0), (0.9, 1.0)])


def peck(ph):  # sitzend: zweimal den Kopf hoch und rufen
    return keys(ph, [(0.06, 0.0), (0.08, -0.4), (0.13, -0.4), (0.15, 0.0), (0.18, 0.0), (0.2, -0.4), (0.24, -0.4),
                     (0.26, 0.0), (0.9, 0.0), (0.92, 0.25), (0.95, 0.25), (0.97, 0.0)])


tau = 2 * math.pi
tracks = [(gull, "location", i, (lambda i: lambda ph: flight(ph)[i] - (GX0, GY0, GZ0)[i])(i)) for i in range(3)]
tracks += [(gull, "rotation_euler", 0, lambda ph: flight(ph)[3]),
           (gull, "rotation_euler", 1, peck),
           (gull, "rotation_euler", 2, lambda ph: flight(ph)[4] - math.pi)]
for w, side in wings:
    tracks.append((w, "rotation_euler", 0, (lambda side: lambda ph: side * ((1 - fold(ph)) * 0.12
                                                                             + flap_amp(ph) * math.sin(tau * 12 * ph)))(side)))
    tracks.append((w, "rotation_euler", 2, (lambda side: lambda ph: side * FOLD * (fold(ph) - 1.0))(side)))
# Umlauf "spiel" (48 Bilder, drive time): die Moewe sitzt und ruft, fliegt auf, kreist einmal ueber dem Steg und
# landet wieder auf dem Poller
animate("spiel", 48, tracks)
bpy.context.scene.frame_set(0)
