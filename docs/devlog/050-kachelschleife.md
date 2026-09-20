# 050 — Die Kachelschleife läuft über das Sichtband, nicht über die Box

**Auftrag (2026-09-20):** M23 Punkt 3 aus PLAN.md — „Kachelschleife exakt statt AABB … das `tx`-Intervall je Zeile ist
geschlossen ausrechenbar. Dazu `drawRect` inlinebar machen." Geplant zusammen mit Punkt 1 ([Devlog 049](049-sprite-sort.md)).

## Ausgangslage

`Game::prepare` bestimmte den Kachelbereich, indem es die vier Bildschirmecken nach Tile-Koordinaten zurückrechnete und
die achsenparallele Box darum nahm, ±2 Kacheln Zuschlag. Ein isometrisches Sichtfeld ist im Tile-Gitter aber eine um
45° gedrehte Raute — die Box um eine Raute ist doppelt so groß wie die Raute. Der Kachel-Cull warf die Hälfte wieder weg,
nachdem für jede Kachel schon `fromView`, der Welt-Lesezugriff und `worldToScreen` bezahlt waren. Der neue Zähler im
F1-Panel („durchlaufen") machte es sichtbar: **13 871 durchlaufen für 7857 sichtbare** Kacheln bei Zoom 0, 2862 für
1239 bei Zoom 4.

## Die Herleitung

Die Schleife läuft seit der Kartendrehung (Devlog 034) in View-Koordinaten; die Drehung passiert *vor* der
Iso-Transformation, die Transformation selbst ist unrotiert. Für die View-Kachel (vx, vy) mit u = vx − vy und
v = vx + vy liegt die Rauten-Oberkante bei

    top = org + (A·u, B·v),   A = 32·s (= Kachelhöhe = halbe Kachelbreite), B = 16·s.

Der Cull in der Schleife, für ein Sprite (w, h) mit Anker Rauten-Unterkante, nach `top` aufgelöst:

    sichtbar  ⇔  top.x ∈ [A − w, vw + A]  und  top.y ∈ [−A, vh − A + h].

Links hängt die Grenze an w, unten an h, rechts und oben an nichts. Mit den größten Maßen aller Terrain-Sprites (64 × 48,
`forest.svg`/`mountain.svg`) wird daraus ein **Rechteck in (u, v)** — im (vx, vy)-Gitter ein um 45° gedrehtes Band. Zeilen
und Spalten stehen geschlossen da: 2·vy = v − u liefert die Zeilen, und in Zeile vy ist vx = vy + u und vx = v − vy,
beide Fenster geschnitten. Das sind `gfx::visibleBand`, `bandRows` und `rowSpan` in `iso.h`, SDL-frei.

**Rundung.** Untere Grenzen `ceil`, obere `floor` — das ist exakt die Menge, die der Cull durchlässt. Bei Zoom × DPI
in Viertelschritten sind A und B ganze Zahlen, `org` ist gerundet, alle Quotienten sind exakt darstellbar; ein Epsilon von
1e−4 rundet nur dann nach außen, wenn der Quotient auf einer Ganzzahl steht und die Division bei krummer DPI um ein ulp
danebenliegen könnte — lieber eine Kachel zu viel, die der Cull verwirft, als eine sichtbare zu wenig. (Der erste Wurf
hatte hier `floor`/`ceil` „nach außen" und fiel prompt im Orakel-Test: eine Kachel mit `top.y + A = −2` war im Band,
aber nicht sichtbar. Der Test hat seine Arbeit getan.)

**Der Kachel-Cull bleibt.** Er kostet vier Vergleiche auf Werten, die ohnehin da sind, und er macht die Änderung
**bitgleich**: das Band ist mit dem größten Sprite gerechnet, flache Kacheln im unteren Rand, den nur Wald und Berg
füllen, fallen weiter im Cull heraus statt in den Batch zu wandern. Deshalb 7907 durchlaufene statt genau 7857 — die 50
sind dieser Rand. Sprite-Zahl vorher/nachher: 9458 in beiden Fällen, Draw-Calls 13.

Die Ecken-AABB lebt weiter, aber nur noch für `visibleWorld` — das Welt-Rechteck fürs Karren-Culling und den Ton.
Karren sind keine Kachel-Sprites; ihr Filter soll grob bleiben und nicht an Terrain-Maßen hängen.

## `drawRect` inline

`drawRect` und `draw` liegen jetzt im Header (inline), gegen das neue Batch-Layout aus Devlog 049 — der Kachelkörper
ruft sie rund 10 000-mal je Frame über die TU-Grenze mit acht Parametern. PLAN.md hatte LTCG auf MSVC gemessen und
verworfen (0,52 gegen 0,505 ms), deshalb der Header statt `INTERPROCEDURAL_OPTIMIZATION`.

**Ehrliches Ergebnis: auf GCC ohne messbaren Effekt.** `Tiles` blieb bei 0,15 ms, `Prepare` im Rauschen (0,30–0,32).
Der Kachelkörper — `fromView`, Welt-Lesezugriff, Region, Cull, Straßen-/Schaum-Abfragen — dominiert, der Aufruf war nie
der Engpass. Es bleibt drin, weil es nichts kostet und auf MSVC der einzige Weg zum Inlining ist; die Messung dort steht aus.

## Messung

Release, Linux/GCC 15, 2560×1600, DPI 1,25, `--demo --skip 600 --novsync --nosound --speed 0 --debug`, Ablesung nach
16 s:

| Zoom 0 | AABB | Sichtband | + inline `drawRect` |
|---|---|---|---|
| durchlaufen / sichtbar | 13 871 / 7857 | **7907** / 7857 | 7907 / 7857 |
| `Tiles` | 0,16–0,18 ms | **0,15 ms** | 0,15 ms |
| `Prepare` | 0,34–0,36 ms | 0,30–0,32 ms | 0,32 ms |

| Zoom 4 | AABB | Sichtband |
|---|---|---|
| durchlaufen / sichtbar | 2862 / 1239 | **1260** / 1239 |
| `Tiles` | 0,04–0,06 ms | 0,04–0,06 ms |

`Tiles` enthält auch `prepareBuildings`, Karren und Schiffe; die reine Schleifenersparnis liegt also bei ~0,02–0,03 ms
von 0,17 — genau die Größenordnung, die der Plan vorhergesagt hatte. Der eigentliche Ertrag ist die **Exaktheit**: das
Band gilt für jede Sprite-Höhe (der alte ±2-Zuschlag war eine Näherung, die nur hält, solange kein Terrain-Sprite mehr
als zwei Zeilen, also 32·s px, über die Raute ragt — heute sind es 16·s, ein höheres Sprite hätte am unteren Rand
gepoppt), und der Zähler zeigt seit heute, was die Schleife wirklich tut.

## Tests

- `m23: kachelband ist genau die menge der sichtbaren kacheln (orakel)`: 4 Drehungen (View-Karte (W,H)/(H,W)) × 8 Zoom
  × 5 DPI × 3 Viewports (1600×900, 400×300, 3840×2160) × 4 Kamerapositionen; Orakel ist der Kachel-Cull aus `prepare`
  mit dem Maximal-Sprite; Behauptung **„genau dann, wenn"** für jede Kachel in [−4, vs+4)², plus gleiche Anzahl. Über
  eine Million Kacheln geprüft.
- Krumme DPI (0,9 / 1,1 / 1,37): sichtbar ⇒ im Band, und alles Überzählige liegt am Rand des Bands.
- `floorDiv`/`ceilDiv` für negative Zähler; Kamera weit außerhalb ⇒ nach dem Klemmen auf [0, vs) leer.

Keine Behauptung „nie breiter als AABB+2" — das wäre kein Satz, sondern die alte Näherung als Test verkleidet.

`worldHash` und Save-Format unberührt. `ctest` grün (280 Fälle).
