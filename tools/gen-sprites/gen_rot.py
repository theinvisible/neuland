#!/usr/bin/env python3
"""Erzeugt die vier Blickvarianten (Kartendrehung, Devlog 034) der asymmetrischen Gebaeude-Sprites.

    py tools/gen-sprites/gen_rot.py            # schreibt <name>.svg, <name>_r1.svg, _r2, _r3 nach assets/svg/buildings
    py tools/gen-sprites/gen_rot.py --only pier shipyard
    py tools/gen-sprites/gen_rot.py --out /tmp/x   # woanders hin

Jedes Gebaeude ist hier als kleine 3D-Szene in *Footprint-Koordinaten* beschrieben (x entlang w, y entlang h,
z in Welt-Pixeln nach oben) und wird fuer r = 0..3 in die Iso-Ansicht projiziert. Konvention (README, gfx/iso.h):
viewBox "0 0 (w+h)*32 H", Boden-Raute buendig unten, untere Ecke bei x = w'*32 (w' = Footprint-Breite *in der
Ansicht*, bei ungeradem r also h). Sichtbar sind in der Ansicht immer die Waende Richtung +x (rechts, dunkel) und
+y (links, hell) — welche *Welt*-Flaeche das ist, entscheidet die Drehung; Tueren, Fenster, Slip und Steg wandern
so auf die richtige Seite, statt gespiegelt zu werden.

Nur Standardbibliothek. Die Ausgabe ist absichtlich schlicht (Polygone, Rechtecke, Linien) wie die uebrigen SVGs.
"""
import argparse
import math
import os

TILE_W, TILE_H = 64, 32


# ----------------------------------------------------------------------------------------------------------------
# Geometrie
# ----------------------------------------------------------------------------------------------------------------
def rot_local(p, r, w, h):
    """Footprint-lokaler Punkt (x, y) -> Ansicht (gleiche Formeln wie gfx::ViewRot::toViewF, kontinuierlich)."""
    x, y = p
    r &= 3
    if r == 1:
        return (y, w - x)
    if r == 2:
        return (w - x, h - y)
    if r == 3:
        return (h - y, x)
    return (x, y)


def rot_dir(d, r):
    dx, dy = d
    r &= 3
    if r == 1:
        return (dy, -dx)
    if r == 2:
        return (-dx, -dy)
    if r == 3:
        return (-dy, dx)
    return (dx, dy)


class View:
    def __init__(self, w, h, height, r):
        self.w, self.h, self.r = w, h, r
        self.vw, self.vh = (h, w) if (r & 1) else (w, h)
        self.width = (w + h) * (TILE_W // 2)
        self.height = height
        # Oberer Rautenpunkt (Tile-Ursprung der Ansicht)
        self.top_x = self.vh * (TILE_W // 2)
        self.top_y = height - (self.vw + self.vh) * (TILE_H // 2)

    def to_view(self, p):
        return rot_local(p, self.r, self.w, self.h)

    def project(self, p, z=0.0):
        vx, vy = self.to_view(p)
        return (self.top_x + (vx - vy) * (TILE_W // 2), self.top_y + (vx + vy) * (TILE_H // 2) - z)

    def depth(self, p):
        vx, vy = self.to_view(p)
        return vx + vy

    def face_visible(self, normal):
        """Welt-Flaechennormale (+-1, 0) / (0, +-1) -> in der Ansicht sichtbar (rechts = +x, links = +y)?"""
        return rot_dir(normal, self.r) in ((1, 0), (0, 1))

    def face_side(self, normal):
        d = rot_dir(normal, self.r)
        return 'right' if d == (1, 0) else 'left' if d == (0, 1) else None


def fmt(v):
    s = f"{v:.2f}".rstrip('0').rstrip('.')
    return '0' if s in ('-0', '') else s


def poly(points, fill, extra=''):
    pts = ' '.join(f"{fmt(x)},{fmt(y)}" for x, y in points)
    return f'  <polygon points="{pts}" fill="{fill}"{extra}/>'


def line(a, b, stroke, width, extra=''):
    return f'  <line x1="{fmt(a[0])}" y1="{fmt(a[1])}" x2="{fmt(b[0])}" y2="{fmt(b[1])}" stroke="{stroke}" stroke-width="{fmt(width)}"{extra}/>'


# ----------------------------------------------------------------------------------------------------------------
# Primitive: jede liefert (Tiefe, [svg-Zeilen]); gezeichnet wird nach Tiefe aufsteigend (Maler-Algorithmus)
# ----------------------------------------------------------------------------------------------------------------
def ground_polygon(view, pts, fill, z=0.0, extra=''):
    """Flaeche in der Bodenebene (oder auf Hoehe z), Punkte in Footprint-Koordinaten."""
    return (-1e6 if z == 0.0 else min(view.depth(p) for p in pts), [poly([view.project(p, z) for p in pts], fill, extra)])


def base_diamond(view, fill):
    """Boden-Raute mit 0.75 Anti-Seam ueber den Rand (wie alle Tile-Sprites)."""
    w, h = view.vw, view.vh # Footprint *in der Ansicht*
    # direkt in Ansichtskoordinaten: oben (0,0), rechts (w,0), unten (w,h), links (0,h)
    tx, ty = view.top_x, view.top_y
    pts = [(tx, ty - 0.75), (tx + w * 32 + 0.75, ty + w * 16), (tx + (w - h) * 32, ty + (w + h) * 16 + 0.75), (tx - h * 32 - 0.75, ty + h * 16)]
    return (-2e6, [poly(pts, fill)])


def box(view, x0, y0, x1, y1, z0, z1, left, right, top=None, taper=0.0):
    """Quader auf dem Footprint-Rechteck [x0,x1]x[y0,y1] von z0 bis z1. taper zieht die Oberkante nach innen (Muehle)."""
    corners = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    vc = [view.to_view(c) for c in corners]
    X0, X1 = min(v[0] for v in vc), max(v[0] for v in vc)
    Y0, Y1 = min(v[1] for v in vc), max(v[1] for v in vc)
    t = taper

    def P(vx, vy, z):
        return (view.top_x + (vx - vy) * 32, view.top_y + (vx + vy) * 16 - z)

    out = []
    # Linke Wand (Flaeche vy = Y1), hell
    out.append(poly([P(X0, Y1, z0), P(X1, Y1, z0), P(X1 - t, Y1 - t, z1), P(X0 + t, Y1 - t, z1)], left))
    # Rechte Wand (Flaeche vx = X1), dunkel
    out.append(poly([P(X1, Y1, z0), P(X1, Y0, z0), P(X1 - t, Y0 + t, z1), P(X1 - t, Y1 - t, z1)], right))
    if top:
        out.append(poly([P(X0 + t, Y0 + t, z1), P(X1 - t, Y0 + t, z1), P(X1 - t, Y1 - t, z1), P(X0 + t, Y1 - t, z1)], top))
    return (X1 + Y1, out)


def roof2(view, x0, y0, x1, y1, z, light, dark):
    """Flaches Dach in zwei Toenen: hintere Haelfte hell, vordere dunkel (Muster von house/kontor/fisher)."""
    corners = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    vc = [view.to_view(c) for c in corners]
    X0, X1 = min(v[0] for v in vc), max(v[0] for v in vc)
    Y0, Y1 = min(v[1] for v in vc), max(v[1] for v in vc)

    def P(vx, vy):
        return (view.top_x + (vx - vy) * 32, view.top_y + (vx + vy) * 16 - z)

    far, right, near, left = P(X0, Y0), P(X1, Y0), P(X1, Y1), P(X0, Y1)
    return (X1 + Y1 + 0.01, [poly([far, right, left], light), poly([left, right, near], dark)])


def gable_roof(view, x0, y0, x1, y1, z_wall, z_ridge, axis, slope_light, slope_dark, gable):
    """Satteldach, First entlang `axis` ('x' oder 'y') in Footprint-Koordinaten, mit Giebeldreiecken."""
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    if axis == 'x':
        ridge = [(x0, cy), (x1, cy)]
        slopes = [([(x0, y0), (x1, y0)], (0, -1)), ([(x0, y1), (x1, y1)], (0, 1))]
        gables = [((x0, y0), (x0, y1), (x0, cy), (-1, 0)), ((x1, y0), (x1, y1), (x1, cy), (1, 0))]
    else:
        ridge = [(cx, y0), (cx, y1)]
        slopes = [([(x0, y0), (x0, y1)], (-1, 0)), ([(x1, y0), (x1, y1)], (1, 0))]
        gables = [((x0, y0), (x1, y0), (cx, y0), (0, -1)), ((x0, y1), (x1, y1), (cx, y1), (0, 1))]
    pieces = []
    for (a, b), normal in slopes:
        pts = [view.project(a, z_wall), view.project(b, z_wall), view.project(ridge[1], z_ridge), view.project(ridge[0], z_ridge)]
        side = view.face_side(normal)
        fill = slope_dark if side == 'right' else slope_light
        d = max(view.depth(a), view.depth(b)) if side else min(view.depth(a), view.depth(b)) - 0.5
        pieces.append((d, poly(pts, fill)))
    for a, b, apex, normal in gables:
        if not view.face_visible(normal):
            continue
        pts = [view.project(a, z_wall), view.project(b, z_wall), view.project(apex, z_ridge)]
        pieces.append((max(view.depth(a), view.depth(b)) + 0.02, poly(pts, gable)))
    pieces.sort(key=lambda p: p[0])
    return (max(p[0] for p in pieces) + 0.01, [p[1] for p in pieces])


def wall_feature(view, normal, at, u0, u1, z0, z1, fill, box_depth):
    """Tuer/Fenster auf der Welt-Flaeche mit Normale `normal` (Flaeche bei x=at bzw. y=at), u entlang der Wand."""
    if not view.face_visible(normal):
        return None
    if normal[0] != 0:
        pts3 = [(at, u0, z0), (at, u1, z0), (at, u1, z1), (at, u0, z1)]
    else:
        pts3 = [(u0, at, z0), (u1, at, z0), (u1, at, z1), (u0, at, z1)]
    pts = [view.project((x, y), z) for x, y, z in pts3]
    return (box_depth + 0.005, [poly(pts, fill)])


def post(view, p, z0, z1, width, fill, depth=None):
    """Senkrechter Pfosten als Rechteck (Breite in px), Fuss bei p. `depth` erzwingt die Malreihenfolge (z.B. auf einem Dach)."""
    x, y = view.project(p, z0)
    top_y = view.project(p, z1)[1]
    return (view.depth(p) if depth is None else depth, [f'  <rect x="{fmt(x - width / 2)}" y="{fmt(top_y)}" width="{fmt(width)}" height="{fmt(y - top_y)}" fill="{fill}"/>'])


def seg3(view, a, b, stroke, width, extra='', depth=None):
    """Linie zwischen zwei 3D-Punkten (x, y, z)."""
    pa, pb = view.project((a[0], a[1]), a[2]), view.project((b[0], b[1]), b[2])
    return (max(view.depth((a[0], a[1])), view.depth((b[0], b[1]))) if depth is None else depth, [line(pa, pb, stroke, width, extra)])


def quad3(view, pts3, fill, extra='', depth=None):
    """Beliebiges Viereck/Polygon aus 3D-Punkten."""
    return (max(view.depth((x, y)) for x, y, _ in pts3) if depth is None else depth, [poly([view.project((x, y), z) for x, y, z in pts3], fill, extra)])


def billboard(view, p, z, lines):
    """Bildschirmfestes Detail (Muehlenfluegel): `lines(cx, cy)` liefert SVG-Zeilen um den projizierten Punkt."""
    cx, cy = view.project(p, z)
    return (1e5, lines(cx, cy)) # immer zuletzt: liegt vor allem


# ----------------------------------------------------------------------------------------------------------------
# Gebaeude
# ----------------------------------------------------------------------------------------------------------------
def scene_kontor(v):
    items = [base_diamond(v, '#c9b48a')]
    i = 0.1875
    items.append(ground_polygon(v, [(i, i), (3 - i, i), (3 - i, 3 - i), (i, 3 - i)], '#d3c09a', extra=' opacity="0.6"'))
    x0, y0, x1, y1, zt = 0.375, 0.375, 2.625, 2.625, 56
    d, out = box(v, x0, y0, x1, y1, 0, zt, '#d8c7a6', '#b39d78')
    items.append((d, out))
    items.append(roof2(v, x0, y0, x1, y1, zt, '#9a4536', '#7c3629'))
    # Tor auf der +y-Flaeche (bei r=0 links), Fenster ringsum im Obergeschoss
    items.append(wall_feature(v, (0, 1), y1, 1.25, 1.6875, 0, 24, '#5a3b25', d))
    for u0, u1 in ((0.6875, 0.9375), (2.0, 2.25)):
        items.append(wall_feature(v, (0, 1), y1, u0, u1, 25, 37, '#6f8fb0', d))
    for u0, u1 in ((0.6875, 0.9375), (1.1875, 1.4375), (1.875, 2.125)):
        items.append(wall_feature(v, (1, 0), x1, u0, u1, 24, 36, '#6f8fb0', d))
    # Rueckseiten: schlichter — je zwei Fenster, kein Tor
    for u0, u1 in ((0.9, 1.15), (1.85, 2.1)):
        items.append(wall_feature(v, (0, -1), y0, u0, u1, 25, 37, '#6f8fb0', d))
        items.append(wall_feature(v, (-1, 0), x0, u0, u1, 24, 36, '#6f8fb0', d))
    # Fahne auf der Dachmitte
    items.append(post(v, (1.5, 1.5), zt, zt + 18, 2, '#4a3a2a', depth=d + 0.6))
    fx, fy = v.project((1.5, 1.5), zt + 17)
    items.append((d + 0.7, [poly([(fx + 1, fy), (fx + 17, fy + 4), (fx + 1, fy + 8)], '#c8362e')]))
    return items


def scene_fisher(v):
    items = [base_diamond(v, '#d9c58c')]
    # Huette (1x1) in der hinteren Haelfte, Tuer zur +y-Seite
    x0, y0, x1, y1, zt = 0.1875, 0.8125, 1.1875, 1.8125, 32
    d, out = box(v, x0, y0, x1, y1, 0, zt, '#d4dde0', '#a9b6bc')
    items.append((d, out))
    items.append(roof2(v, x0, y0, x1, y1, zt, '#3f6f8f', '#2f5570'))
    items.append(wall_feature(v, (0, 1), y1, 0.5, 0.75, 0, 16, '#4a3a2a', d))
    items.append(wall_feature(v, (1, 0), x1, 1.1, 1.3, 14, 24, '#6f8fb0', d))
    items.append(wall_feature(v, (0, -1), y0, 0.35, 0.55, 14, 24, '#6f8fb0', d))
    items.append(wall_feature(v, (-1, 0), x0, 1.2, 1.4, 14, 24, '#6f8fb0', d))
    # Netz zum Trocknen zwischen zwei Pfosten auf der +x-Seite
    a, b = (1.45, 0.95), (1.9, 0.45)
    f = d + 0.1 # steht neben der Huette auf der +x-Seite: nach ihr malen
    items.append(post(v, a, 0, 30, 2, '#5a3b25', depth=f))
    items.append(post(v, b, 0, 30, 2, '#5a3b25', depth=f))
    items.append(quad3(v, [(a[0], a[1], 8), (b[0], b[1], 8), (b[0], b[1], 26), (a[0], a[1], 26)], '#8fa8b8', ' opacity="0.5"', depth=f + 0.01))
    for z in (14, 20):
        items.append(seg3(v, (a[0], a[1], z), (b[0], b[1], z), '#5f7a8a', 0.8, ' opacity="0.8"', depth=f + 0.02))
    for t in (0.25, 0.5, 0.75):
        p = (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)
        items.append(seg3(v, (p[0], p[1], 8), (p[0], p[1], 26), '#5f7a8a', 0.8, ' opacity="0.8"', depth=f + 0.02))
    # Boot vor der Huette (vordere Ecke)
    boat = [(1.35, 1.95), (1.95, 1.35), (1.85, 1.2), (1.2, 1.85)]
    items.append(ground_polygon(v, boat, '#7a4e2a', z=1.5))
    items.append(post(v, (1.6, 1.6), 1.5, 11.5, 1.5, '#4a3a2a'))
    return items


def scene_mill(v, sails=False):
    items = [base_diamond(v, '#9db35c')]
    x0, y0, x1, y1, zt = 0.75, 0.75, 1.5, 1.5, 46
    d, out = box(v, x0, y0, x1, y1, 0, zt, '#d8cdb4', '#b0a48a', top='#7a5a3a', taper=0.0625)
    items.append((d, out))
    items.append(wall_feature(v, (0, 1), y1, 0.95, 1.2, 0, 14, '#3e2a1a', d))
    items.append(wall_feature(v, (1, 0), x1, 0.95, 1.2, 20, 30, '#6f8fb0', d))
    # Kappe (Kegel) ueber der Turmmitte
    c = ((x0 + x1) / 2, (y0 + y1) / 2)
    apex = v.project(c, zt + 16)
    l = v.project((x0, y1), zt + 2)
    r = v.project((x1, y0), zt + 2)
    items.append((d + 0.3, [poly([apex, (r[0] + 2, r[1]), (l[0] - 2, l[1])], '#5a4636')]))

    # Das Fluegelkreuz ist seit Devlog 045 *kein* Teil des Gebaeude-Sprites mehr, sondern ein eigenes,
    # animiertes Overlay (mill_sails, s. u.): acht Bilder einer Vierteldrehung statt eines starren Kreuzes.
    # Fuer das Bau-Menue gibt es mill_icon.svg, das beides zusammen zeigt.
    if sails:
        items.append(billboard(v, c, zt - 6, lambda cx, cy: mill_wheel(cx, cy, 0.0)))
    return items


# Fluegelkreuz der Muehle in Bildschirmkoordinaten um (cx, cy), um `angle` (Bogenmass) gedreht.
# Vier Arme im 90-Grad-Raster: das Kreuz ist 4-zaehlig symmetrisch, eine Vierteldrehung ist also ein voller
# Bildumlauf. Deshalb decken die acht Bilder von mill_sails 90 Grad ab (11,25 Grad je Bild) und laufen nahtlos.
SAIL_R = 31.0        # Armlaenge; mit Segeltuch und Strich bleibt das in einer 80x80-Box
SAIL_PHASE = -0.9506 # Startwinkel des ersten Arms (wie im handgezeichneten Vorgaenger: atan2(-28, 20))


def mill_wheel(cx, cy, angle):
    arms = [(math.cos(angle + SAIL_PHASE + k * math.pi / 2) * SAIL_R,
             math.sin(angle + SAIL_PHASE + k * math.pi / 2) * SAIL_R) for k in range(4)]
    out = ['  <g stroke="#4a3a2a" stroke-width="2" fill="none">']
    for dx, dy in arms:
        out.append(f'    <path d="M{fmt(cx)} {fmt(cy)} L{fmt(cx + dx)} {fmt(cy + dy)}"/>')
    out.append('  </g>')
    out.append('  <g fill="#e8e2d0" opacity="0.9">')
    for dx, dy in arms:
        nx, ny = -dy / math.hypot(dx, dy) * 2.5, dx / math.hypot(dx, dy) * 2.5
        p0 = (cx + dx * 0.1 + nx, cy + dy * 0.1 + ny)
        p1 = (cx + dx + nx, cy + dy + ny)
        p2 = (cx + dx + nx * 2.2, cy + dy + ny * 2.2)
        p3 = (cx + dx * 0.1 + nx * 2.2, cy + dy * 0.1 + ny * 2.2)
        out.append(poly([p0, p1, p2, p3], '#e8e2d0')[2:])
    out.append('  </g>')
    out.append(f'  <circle cx="{fmt(cx)}" cy="{fmt(cy)}" r="2.5" fill="#3a2a1a"/>')
    return out


def scene_shipyard(v):
    items = [base_diamond(v, '#c9b27a')]
    # Halle mit Satteldach (First entlang x), Tor zur +x-Seite (zum Slip)
    x0, y0, x1, y1, zw, zr = 0.2, 0.3, 1.7, 1.7, 36, 52
    d, out = box(v, x0, y0, x1, y1, 0, zw, '#a08050', '#7a5c36')
    items.append((d, out))
    items.append(gable_roof(v, x0, y0, x1, y1, zw, zr, 'x', '#5c4630', '#4a3826', '#6a5238'))
    items.append(wall_feature(v, (1, 0), x1, 0.75, 1.25, 0, 22, '#3a2a1a', d))
    items.append(wall_feature(v, (0, 1), y1, 0.5, 0.75, 14, 26, '#6f8fb0', d))
    items.append(wall_feature(v, (0, -1), y0, 0.5, 0.75, 14, 26, '#6f8fb0', d))
    items.append(wall_feature(v, (-1, 0), x0, 0.75, 1.0, 14, 26, '#6f8fb0', d))
    # Slipanlage: zwei Plankenbahnen von der Halle zur +x-Kante
    # Alles auf der +x-Seite steht vor der Halle (x > x1): Malreihenfolge ueber die Tiefe der Halle erzwingen
    f = d + 0.1
    for x in (1.95, 2.25, 2.55, 2.85):
        items.append(post(v, (x, 0.775), 0, 4, 1.5, '#5a4a3a', depth=f))
        items.append(post(v, (x, 1.225), 0, 4, 1.5, '#5a4a3a', depth=f))
    items.append(quad3(v, [(1.8, 0.7, 4), (3.0, 0.7, 4), (3.0, 0.85, 4), (1.8, 0.85, 4)], '#8a7050', depth=f + 0.01))
    items.append(quad3(v, [(1.8, 1.15, 4), (3.0, 1.15, 4), (3.0, 1.3, 4), (1.8, 1.3, 4)], '#7a6040', depth=f + 0.01))
    # Rumpf im Bau auf dem Slip
    hull = [(1.95, 0.9, 6), (2.85, 0.9, 6), (2.95, 1.0, 10), (2.85, 1.1, 6), (1.95, 1.1, 6), (1.85, 1.0, 10)]
    items.append(quad3(v, hull, '#9a6a3a', depth=f + 0.02))
    for x in (2.1, 2.3, 2.5, 2.7):
        items.append(seg3(v, (x, 0.92, 6), (x, 1.08, 6), '#5a3a1a', 1.2, depth=f + 0.03))
    items.append(post(v, (2.45, 1.0), 6, 26, 2, '#4a3a2a', depth=f + 0.04))
    # Kran neben dem Tor, Ausleger ueber den Slip
    items.append(post(v, (1.85, 1.45), 0, 34, 3, '#5a3b25', depth=f + 0.05))
    items.append(seg3(v, (1.85, 1.45, 34), (2.5, 1.1, 30), '#5a3b25', 2.5, depth=f + 0.06))
    items.append(seg3(v, (2.5, 1.1, 30), (2.5, 1.1, 18), '#3a2a1a', 1, depth=f + 0.07))
    return items


def scene_pier(v):
    # Anleger auf einem Wasser-Tile (Wasser wird darunter gezeichnet): keine Boden-Raute, Steg erhoeht
    items = []
    for p in ((0.12, 0.12), (0.88, 0.12), (0.88, 0.88), (0.12, 0.88)):
        items.append(post(v, p, -6, 4, 3, '#6b4a2b'))
    deck = [(0.08, 0.08), (0.92, 0.08), (0.92, 0.92), (0.08, 0.92)]
    items.append(ground_polygon(v, deck, '#a07f52', z=4))
    # Planken laufen entlang der Welt-y-Achse, Fugen alle 1/7 Tile in x
    for k in range(1, 7):
        x = 0.08 + (0.92 - 0.08) * k / 7
        items.append(seg3(v, (x, 0.1, 4.01), (x, 0.9, 4.01), '#7d5f3a', 0.8, ' opacity="0.8"'))
    # Poller an der -y-Kante
    items.append(post(v, (0.5, 0.18), 4, 10, 3, '#4a3a2a'))
    return items


BUILDINGS = {
    'kontor': (3, 3, 160, scene_kontor, '3x3-Footprint: Boden-Raute 192x96 buendig unten, Tor zur +y-Seite'),
    'fisher': (2, 2, 112, scene_fisher, '2x2: Huette hinten, Netze zur +x-Seite, Boot an der vorderen Ecke'),
    'mill': (2, 2, 112, scene_mill, '2x2: Turm mit Kegelkappe; die Fluegel sind ein eigenes Overlay (mill_sails)'),
    'shipyard': (3, 2, 112, scene_shipyard, '3x2: Halle, Slip und Kran zur +x-Seite'),
    'pier': (1, 1, 48, scene_pier, 'Anleger auf einem Wasser-Tile, Planken entlang y, Poller an der -y-Kante'),
}


# Animierte Anbauten: mittenverankerte Billboards ohne Boden-Raute und ohne _r-Varianten (sie stehen in
# jeder Ansicht frontal). Kantenlaenge als Vielfaches von 16, damit sie bei Zoom x DPI ganzzahlig bleibt.
# (Name, Kantenlaenge, Zeichenfunktion(cx, cy, angle), Bilder, Winkel je Bildumlauf, Notiz)
OVERLAYS = {
    'mill_sails': (80, mill_wheel, 8, math.pi / 2, 'Muehlenfluegel, Vierteldrehung ueber acht Bilder'),
}

# Statische Bau-Menue-Bilder fuer Gebaeude, deren Sprite ohne seinen Anbau unvollstaendig aussieht.
ICONS = {
    'mill_icon': ('mill', 'Muehle mit Fluegeln — nur fuer die Bau-Kachel, im Spiel zeichnet das Overlay'),
}


def render_overlay(name, frame):
    size, draw, frames, span, note = OVERLAYS[name]
    c = size / 2.0
    lines = draw(c, c, span * frame / frames)
    return ('\n'.join([f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {size} {size}">',
                       f'  <!-- {name} Bild {frame}/{frames}: {note}. Mittenverankertes Overlay (gfx::drawAnchored),',
                       '       keine Boden-Raute, keine _r-Varianten. Erzeugt von tools/gen-sprites/gen_rot.py -->']
                      + lines + ['</svg>']) + '\n')


def render_icon(name):
    src, note = ICONS[name]
    w, h, height, _, _ = BUILDINGS[src]
    v = View(w, h, height, 0)
    items = [it for it in scene_mill(v, sails=True) if it is not None]
    items.sort(key=lambda it: it[0])
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {v.width} {height}">',
           f'  <!-- {name}: {note}. Erzeugt von tools/gen-sprites/gen_rot.py -->']
    for _, lines in items:
        out.extend(lines)
    out.append('</svg>')
    return '\n'.join(out) + '\n'


def render(name, r):
    w, h, height, scene, note = BUILDINGS[name]
    v = View(w, h, height, r)
    items = [it for it in scene(v) if it is not None]
    items.sort(key=lambda it: it[0])
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {v.width} {height}">',
           f'  <!-- {name} r{r}: {note}. Erzeugt von tools/gen-sprites/gen_rot.py (Kartendrehung, Devlog 034) -->']
    for _, lines in items:
        out.extend(lines)
    out.append('</svg>')
    return '\n'.join(out) + '\n'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--only', nargs='*', default=list(BUILDINGS) + list(OVERLAYS) + list(ICONS))
    ap.add_argument('--out', default=os.path.join(os.path.dirname(__file__), '..', '..', 'assets', 'svg', 'buildings'))
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    def write(fn, text):
        path = os.path.join(args.out, fn)
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
        print(path)

    for name in args.only:
        if name in OVERLAYS:
            for frame in range(OVERLAYS[name][2]):
                write(f'{name}.svg' if frame == 0 else f'{name}_a{frame}.svg', render_overlay(name, frame))
        elif name in ICONS:
            write(f'{name}.svg', render_icon(name))
        elif name in BUILDINGS:
            for r in range(4):
                write(f'{name}.svg' if r == 0 else f'{name}_r{r}.svg', render(name, r))
        else:
            raise SystemExit(f"unbekannt: {name}")


if __name__ == '__main__':
    main()
