#!/usr/bin/env python3
"""Erzeugt die Einheiten-Sprites mit Blickrichtung und Animationsbildern (Devlog 045).

    py tools/gen-sprites/gen_units.py                  # schreibt cart_0..3(_a1.._a3) und walker_0..3(_a1.._a3)
    py tools/gen-sprites/gen_units.py --only walker
    py tools/gen-sprites/gen_units.py --out /tmp/x     # woanders hin

Konvention (README, gfx/iso.h): viewBox "0 0 64 48", Fusspunkt y = 32, *keine* Boden-Raute (das Terrain bleibt
sichtbar). Die unteren 16 Pixel liegen unter dem Fusspunkt und damit in der unteren Rautenhaelfte — dort darf
gezeichnet werden, solange es in der Raute bleibt. Nur Pfade und Formen, keine Filter, Masken oder Texte.

Dateinamen: <name>_<dir>[_a<frame>].svg — dir ist die *View*-Richtung (gfx::ViewRot::heading4, 0 = +x, dann im
Uhrzeigersinn), frame >= 1; Bild 0 ist die Datei ohne _a-Suffix.

Im Iso-Bild zeigt Welt-+x nach rechts unten und +y nach links unten. Die vier Richtungen sind deshalb zwei
Zeichnungen, jeweils einmal gespiegelt:

    0 (+x)  rechts unten  "auf den Betrachter zu", nach rechts   -> toward, ungespiegelt
    1 (+y)  links unten   dieselbe Zeichnung gespiegelt          -> toward, gespiegelt
    2 (-x)  links oben    "vom Betrachter weg", gespiegelt       -> away,   gespiegelt
    3 (-y)  rechts oben   "vom Betrachter weg", nach rechts      -> away,   ungespiegelt

Gezeichnet wird flach; die Iso-Neigung entsteht durch eine Scherung um die Sprite-Mitte:
y += s * (x - 32) * SLOPE mit s = +1 (zum Betrachter) bzw. -1 (weg). Weil *alles* dieselbe Scherung bekommt —
auch die Bodenlinie GROUND_Y — stehen Raeder und Fuesse immer auf derselben Ebene wie der Aufbau darauf.
SLOPE ist bewusst flacher als die echte Iso-Neigung (0,5): der Karren ist gezeichnet groesser als er in
Welt-Tiles misst, mit 0,5 haengte der Ochse zwei Kacheln tief.
"""
import argparse
import math
import os

TILE_W, TILE_H = 64, 48
FOOT_Y = 32.0      # Fusspunkt der 1x1-Konvention (Mitte des Sprites)
GROUND_Y = 31.5    # flache Standlinie, auf der Raeder und Fuesse aufsetzen
SLOPE = 0.18       # Iso-Neigung der Zeichnung
FRAMES = 4         # Bilder je Richtung (Bild 0 = Datei ohne Suffix)


def fmt(v):
    s = f"{v:.2f}".rstrip('0').rstrip('.')
    return '0' if s in ('-0', '') else s


# ----------------------------------------------------------------------------------------------------------------
# Zeichenflaeche: sammelt Primitive in *flachen* Koordinaten, schert und spiegelt sie beim Ausgeben.
# Gespiegelt wird in Zahlen, nicht per transform="" — so sehen die Dateien aus wie die handgeschriebenen.
# ----------------------------------------------------------------------------------------------------------------
class Canvas:
    def __init__(self, slope_sign, mirror):
        self.s = slope_sign
        self.m = mirror
        self.items = []

    def shear(self, x, y):
        return (x, y + self.s * (x - 32.0) * SLOPE)

    def ground(self, x):
        """Standlinie an der Stelle x — dieselbe Scherung wie alles andere."""
        return self.shear(x, GROUND_Y)[1]

    # --- Primitive (flache Koordinaten; flat=True laesst die Scherung weg, z.B. fuer den Schatten) ---
    def poly(self, pts, fill, opacity=None):
        self.items.append(('poly', [self.shear(*p) for p in pts], {'fill': fill, 'opacity': opacity}))

    def circle(self, cx, cy, r, fill, stroke=None, sw=1.0):
        self.items.append(('circle', [self.shear(cx, cy)], {'r': r, 'fill': fill, 'stroke': stroke, 'sw': sw}))

    def ellipse(self, cx, cy, rx, ry, fill, opacity=None, flat=False):
        p = (cx, cy) if flat else self.shear(cx, cy)
        self.items.append(('ellipse', [p], {'rx': rx, 'ry': ry, 'fill': fill, 'opacity': opacity}))

    def line(self, a, b, stroke, sw, cap=None):
        self.items.append(('line', [self.shear(*a), self.shear(*b)], {'stroke': stroke, 'sw': sw, 'cap': cap}))

    # --- Ausgabe ---
    def render(self):
        def X(x):
            return TILE_W - x if self.m else x

        out = []
        for kind, pts, a in self.items:
            p = [(X(x), y) for x, y in pts]
            op = f' opacity="{fmt(a["opacity"])}"' if a.get('opacity') is not None else ''
            if kind == 'poly':
                s = ' '.join(f"{fmt(x)},{fmt(y)}" for x, y in p)
                out.append(f'  <polygon points="{s}" fill="{a["fill"]}"{op}/>')
            elif kind == 'circle':
                st = f' stroke="{a["stroke"]}" stroke-width="{fmt(a["sw"])}"' if a.get('stroke') else ''
                out.append(f'  <circle cx="{fmt(p[0][0])}" cy="{fmt(p[0][1])}" r="{fmt(a["r"])}" '
                           f'fill="{a["fill"]}"{st}{op}/>')
            elif kind == 'ellipse':
                out.append(f'  <ellipse cx="{fmt(p[0][0])}" cy="{fmt(p[0][1])}" rx="{fmt(a["rx"])}" '
                           f'ry="{fmt(a["ry"])}" fill="{a["fill"]}"{op}/>')
            elif kind == 'line':
                cap = f' stroke-linecap="{a["cap"]}"' if a.get('cap') else ''
                out.append(f'  <line x1="{fmt(p[0][0])}" y1="{fmt(p[0][1])}" x2="{fmt(p[1][0])}" y2="{fmt(p[1][1])}" '
                           f'stroke="{a["stroke"]}" stroke-width="{fmt(a["sw"])}"{cap}/>')
        return out


# ----------------------------------------------------------------------------------------------------------------
# Marktkarren mit Ochse
# ----------------------------------------------------------------------------------------------------------------
def spoked_wheel(c, cx, angle, bob):
    """Rad mit vier Speichen, aufsitzend auf der Standlinie. Vier Speichen sind 4-zaehlig symmetrisch: eine
       Vierteldrehung ist ein voller Bildumlauf, deshalb decken die FRAMES Bilder 90 Grad ab — nahtlos."""
    r = 4.5
    cy = GROUND_Y - r + 0.4 + bob
    c.circle(cx, cy, r, '#5a3b25', stroke='#2e1d10', sw=1)
    for k in range(2):  # zwei Durchmesser = vier Speichen
        a = angle + k * math.pi / 2
        dx, dy = math.cos(a) * (r - 1.3), math.sin(a) * (r - 1.3)
        c.line((cx - dx, cy - dy), (cx + dx, cy + dy), '#8a6a4a', 1.0)
    c.circle(cx, cy, 1.1, '#2e1d10')


def cart_ox(c, step, back):
    """Ochse vor der Deichsel. `back` zeichnet ihn von hinten (dunkler, Kopf halb verdeckt)."""
    hide, body, leg, horn = ('#6b4d31', '#7a5c3e', '#4e321e', '#d8d2c0') if back else \
                            ('#7a5a3a', '#8a6a4a', '#5a3b25', '#e8e2d0')
    if back:  # von hinten liegt der Kopf hinter dem Rumpf
        c.circle(55.5, 17.5, 3, hide)
        c.line((53.8, 15.2), (52.6, 12.6), horn, 1.2, cap='round')
        c.line((57.2, 15.2), (58.4, 12.6), horn, 1.2, cap='round')
    c.line((46.5, 23), (46.5 + step, GROUND_Y), leg, 2.0)
    c.line((51.5, 23), (51.5 - step, GROUND_Y), leg, 2.0)
    c.poly([(45, 16), (53, 16), (53, 24), (45, 24)], body)
    if not back:
        c.circle(55.5, 17.5, 3, hide)
        c.line((53.8, 15.2), (52.6, 12.6), horn, 1.2, cap='round')
        c.line((57.2, 15.2), (58.4, 12.6), horn, 1.2, cap='round')


def scene_cart(c, frame, back=False):
    p = frame / FRAMES
    bob = math.sin(p * 4.0 * math.pi) * 0.4     # der Kasten wippt zweimal je Radumlauf
    step = math.sin(p * 2.0 * math.pi) * 1.6    # Ochsenbeine im Gegentakt
    spin = p * math.pi / 2                      # Vierteldrehung ueber alle Bilder

    c.ellipse(35, FOOT_Y, 15, 3, '#000000', opacity=0.18, flat=True) # Schatten liegt flach auf dem Boden
    if back:
        cart_ox(c, step, back=True)             # von hinten steht der Ochse *hinter* dem Kasten
        c.line((40, 19 + bob), (47, 18 + bob), '#6b4d31', 1.6)
    spoked_wheel(c, 24, spin, bob)

    # Reihenfolge wie im handgezeichneten Vorgaenger: Seitenwand, darueber der Deckel, darauf die Ladung
    side, lid = ('#916a44', '#b08a5e') if back else ('#a97c50', '#c49a6a')
    c.poly([(18, 14 + bob), (40, 14 + bob), (40, 24 + bob), (18, 24 + bob)], side)
    c.poly([(18, 14 + bob), (40, 14 + bob), (44, 11 + bob), (22, 11 + bob)], lid)
    c.ellipse(27, 11.4 + bob, 4, 3, '#c9b57c' if back else '#d9c58c')  # Ladung (Saecke)
    c.ellipse(34, 12.1 + bob, 4, 3, '#bda663' if back else '#cdb673')

    spoked_wheel(c, 38, spin + 0.4, bob)
    if not back:
        c.line((40, 19 + bob), (47, 18 + bob), '#7a5a3a', 1.6)  # Deichsel
        cart_ox(c, step, back=False)


def scene_cart_away(c, frame):
    scene_cart(c, frame, back=True)


# ----------------------------------------------------------------------------------------------------------------
# Einwohner (Laeufer) mit Korb
# ----------------------------------------------------------------------------------------------------------------
def walker_body(c, frame, away):
    p = frame / FRAMES
    swing = math.sin(p * 2.0 * math.pi) * 3.0        # Schrittweite der Fuesse
    bob = -abs(math.cos(p * 2.0 * math.pi)) * 0.8    # zweimal je Schrittpaar auf und ab
    smock = '#6b7ea3' if away else '#7a8fb5'
    skin = '#d9bc9b' if away else '#e8c9a8'

    c.ellipse(32, FOOT_Y, 6, 2, '#000000', opacity=0.18, flat=True)

    # Beine als schmale Keile von der Huefte zum Fuss — so laesst sich der Schritt sauber schwingen. Die
    # Hueften stehen 2 px auseinander, damit die beiden Beine auch im Stand (swing == 0) zwei Beine bleiben.
    for sgn in (1, -1):
        hip = 32 + sgn * 1.0
        foot = 32 + sgn * swing
        c.poly([(hip - 1.2, 24 + bob), (hip + 1.2, 24 + bob), (foot + 1.1, GROUND_Y), (foot - 1.1, GROUND_Y)],
               '#4a3a2a' if sgn > 0 else '#3d3023')

    c.poly([(27, 25 + bob), (37, 25 + bob), (36, 14 + bob), (28, 14 + bob)], smock)

    # Arme im Gegentakt zu den Beinen
    for sgn, x0 in ((-1, 26.6), (1, 37.4)):
        hand = x0 - sgn * swing * 0.45
        c.poly([(x0 - 1.1, 15 + bob), (x0 + 1.1, 15 + bob), (hand + 1.1, 23 + bob), (hand - 1.1, 23 + bob)], skin)

    c.circle(32, 10.5 + bob, 3.6, skin)
    if away:
        # Von hinten: die Krempe verdeckt den Nacken, kein Gesicht
        c.poly([(28.2, 11.2 + bob), (35.8, 11.2 + bob), (35.2, 7.4 + bob), (28.8, 7.4 + bob)], '#7a4e28')
        c.poly([(27.5, 11.6 + bob), (36.5, 11.6 + bob), (36.5, 10.2 + bob), (27.5, 10.2 + bob)], '#8a5a30')
    else:
        c.poly([(27.5, 9 + bob), (36.5, 9 + bob), (35.3, 6 + bob), (28.7, 6 + bob)], '#8a5a30')

    # Korb in der rechten Hand (beim Spiegeln wandert er von selbst auf die andere Seite)
    bx = 37.4 - swing * 0.45
    c.poly([(bx - 0.4, 20 + bob), (bx + 5.6, 20 + bob), (bx + 4.6, 26 + bob), (bx + 0.6, 26 + bob)], '#b08a50')
    c.line((bx + 1.1, 20 + bob), (bx + 4.1, 20 + bob), '#6e5230', 0.8)


def scene_walker(c, frame):
    walker_body(c, frame, away=False)


def scene_walker_away(c, frame):
    walker_body(c, frame, away=True)


# ----------------------------------------------------------------------------------------------------------------
UNITS = {
    'cart': (scene_cart, scene_cart_away, 'Marktkarren mit Ochse'),
    'walker': (scene_walker, scene_walker_away, 'Einwohner mit Korb'),
}

# View-Richtung -> (Zeichnung, Neigung, gespiegelt). Siehe Kopfkommentar.
DIRS = [
    (0, 'toward', +1, False),  # +x, rechts unten
    (1, 'toward', +1, True),   # +y, links unten
    (2, 'away', -1, True),     # -x, links oben
    (3, 'away', -1, False),    # -y, rechts oben
]


def render(name, d, frame):
    toward, away, note = UNITS[name]
    _, kind, slope, mirror = DIRS[d]
    c = Canvas(slope, mirror)
    (toward if kind == 'toward' else away)(c, frame)
    head = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {TILE_W} {TILE_H}">\n'
            f'  <!-- {name} Richtung {d} ({kind}), Bild {frame}: {note}. 1x1-Konvention: Fusspunkt y = {int(FOOT_Y)},\n'
            f'       keine Boden-Raute. Erzeugt von tools/gen-sprites/gen_units.py (Animationen, Devlog 045) -->')
    return head + '\n' + '\n'.join(c.render()) + '\n</svg>\n'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--only', nargs='*', default=list(UNITS))
    ap.add_argument('--out', default=os.path.join(os.path.dirname(__file__), '..', '..', 'assets', 'svg', 'units'))
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    for name in args.only:
        if name not in UNITS:
            raise SystemExit(f"unbekannte Einheit: {name} (bekannt: {', '.join(UNITS)})")
        for d, _, _, _ in DIRS:
            for f in range(FRAMES):
                fn = f'{name}_{d}.svg' if f == 0 else f'{name}_{d}_a{f}.svg'
                path = os.path.join(args.out, fn)
                with open(path, 'w', encoding='utf-8', newline='\n') as fh:
                    fh.write(render(name, d, f))
                print(path)


if __name__ == '__main__':
    main()
