# Devlog 011 — M6: Schiff — Bewegung & Steuerung

**Datum:** 2026-08-28 · **Stand:** Schoner liegt am Anleger, Klick/Tab wählt aus, Rechtsklick auf Wasser (oder Land →
nächste Küste) lässt ihn losfahren, A* umfährt Inseln, 8-Richtungs-Sprite dreht schrittweise; 53/53 Tests grün

## Anlass

M6 aus PLAN.md: das erste bewegte Wasserfahrzeug als Basis für M7 (Laderaum, Transfer, `FoundKontor`). Vorhanden
waren die Bausteine aus M4/M5: gehashter Bewegungszustand (`World::carts`), Tick-Alpha-Interpolation im Renderer,
`gfx::entityDepth` + Boden-Layer (Wasser liegt auf `kGroundDepth`), Anleger aus `placeStartKontor`.

## Entscheidungen (Abweichungen zum PLAN.md-Text)

- **Festkomma statt f32.** `Ship::pos` in 1/1000 Tile (`kPosScale`), Geschwindigkeit `speedQ` in 1/1000 Tile je Tick,
  Distanzen per Integer-`isqrt` (Startwert `sqrt`, dann exakte Korrektur — plattformunabhängig). Regel 2
  (Determinismus über Win/Linux, `worldHash`) verträgt kein Float in der Sim; die Karren waren schon Integer.
- **8-Richtungs-A\* statt String-Pulling.** `sim/pathfind.cpp`: A\* 8-verbunden auf dem vollen Tile-Grid (25 k
  Zellen, ~0,1 ms), Kosten 10/14, Pfad zu Wegpunkten an Richtungswechseln verdichtet. Jedes Segment liegt exakt in einer
  von 8 Richtungen ⇒ Heading = Sprite-Index, keine Trigonometrie. Ein 2× gröberes Grid war unnötig.
- **Küstenabstand als Kosten.** Wasser mit Land-8-Nachbar (oder Kartenrand) kostet `coastPenalty`-fach (3): das
  Schiff hält sich in offenem Wasser, kann aber enge Kanäle und den Anleger anfahren — kein Retry, kein Sonderfall
  für Start/Ziel. Kein Eckenschneiden (Diagonale nur mit zwei Wasser-Orthogonalnachbarn), sonst klippt der Sprite
  durch den Strand. Zusätzlich **+1 je Richtungswechsel**: ohne das lieferte A\* bei gleichen Kosten Treppen
  (23 Wegpunkte für die Fahrt zur Südinsel), mit der Strafe 5.
- **Heading dreht schrittweise** (`turnTicks` je 45°, kürzerer Weg) — die einzige „Interpolation", die 8 Sprites
  zeigen können. Die Fahrt beginnt sofort, das Schiff dreht während der ersten Tiles ein.
- **Rechtsklick-Prioritäten** (offener Punkt aus PLAN.md): Baumodus aktiv → abbrechen; sonst Schiff gewählt →
  `MoveShip` auf das Tile (Land → nächstes Wasser, eigenes Tile = Stopp); sonst Auswahl aufheben. Rechtsdrag
  bleibt Kamera-Pan.

## Was entstand

- **`assets/defs/ships.json`**: `nav { coastPenalty }`, `ships[] { id, name, sprite (Präfix `_0..7`), speed (Tiles/s),
  turnTicks, holdSlots, slotCapacity }` — Laderaum wird geladen, genutzt ab M7. `buildings.json`: Anleger `pier: true`.
- **Zustand** (`world.h`, gehasht): `Ship { def, state Idle/Moving/Docked, pos, heading, targetHeading, turnAcc,
  noPath, path (Wegpunkte, Tile-Koordinaten), pathIdx, target, dockedAt }`, `World::ships` (Nr. + 1 in Commands).
- **`sim/pathfind.*`**: `findWaterPath` (A\*, Heap-Schlüssel `Kosten<<32 | Tile` für deterministische Tie-Breaks,
  Octile-Heuristik zulässig), `nearestWater` (Ring-Suche, im Ring euklidisch nächstes), `nearLand`, `kDir8`.
- **`sim/ship.*`**: `spawnShip`, `placeStartShip` (Anleger der Insel, Heading vom Kontor weg, `Docked`), `orderMove`
  (Pfad ab dem Tile unter dem Schiff; liegt das Schiff nicht auf der Linie zum ersten Wegpunkt, fährt es erst zur
  Tile-Mitte zurück — die direkte Linie könnte sonst Land berühren), `updateShips` (Rest-Distanz-Schleife: Ankunft
  exakt auf der Wegpunkt-Mitte, kein Overshoot ⇒ kein Oszillieren; am Ziel `Docked`, wenn ein Anleger im
  Chebyshev-Abstand ≤ 1 liegt). Tick: … → Wirtschaft → **Schiffe** → tick++.
- **Command `MoveShip { ship, target }`**; `applyCommands` nimmt jetzt `SimDefs` (alte Überladung bleibt).
- **Game/UI**: `game/ships.*` (`ShipRenderer`: Position + `alpha·speedQ` Richtung Wegpunkt, gekappt; Sprite je Heading,
  Zielmarker `ui/move_marker`, Auswahl-Raute, Hit-Test im Sprite-Rechteck), `ui/ship_panel.*` („Schiff": Zustand,
  Position, Ziel/Wegpunkte, Tempo, Laderaum-Hinweis, Buttons Stopp / Zum Anleger / Schliessen), `game.cpp`
  (Linksklick trifft Schiffe vor Gebäuden, Rechtsklick wie oben, **Tab** wählt das nächste Schiff und zentriert die
  Kamera, Esc hebt beide Auswahlen auf, Render-Panel zählt Schiffe). `sim_headless --sail X,Y` schickt das Schiff bei
  Tick 1 los und druckt Zustand/Position/Wegpunkte.
- **SVGs**: `units/ship_0..7.svg` prozedural erzeugt (Rumpf-Polygon in der Bodenebene je Richtung projiziert, Segel,
  Wimpel; Wasserlinie auf der Rautenmitte wie `cart.svg`), `ui/move_marker.svg`.

## Sichtprüfung

![Schoner am Anleger, per Tab ausgewählt, Panel „Schiff"](img/011-schiff-anleger.png)

![Nach Rechtsklick aufs Wasser: Schiff unterwegs (Heading 1 = bildschirmabwärts), Zielmarker, Panel zeigt Ziel und offene Wegpunkte](img/011-schiff-faehrt.png)

![Rechtsklick auf Land (Berge, Cursor-Raute links): das Schiff fährt zum nächsten Wasser-Tile (69/29) und wartet](img/011-ziel-auf-land.png)

## Messwerte

- `sim_headless --minutes 5 --sail 120,120`: Ziel liegt auf Suedgold ⇒ nächstes Wasser 124/125; Fahrt vom Anleger
  71/33 über 5 Wegpunkte (ohne Abbiege-Strafe 23), Ankunft „Wartet bei 124/125", `worldHash 03e89a922c212bf7` bei zwei
  Läufen, ~27 k Ticks/s (unverändert; A\* nur je Command, Bewegung O(1) je Tick).
- Demo 30 min: Gold 6076 und Bevölkerung wie in Devlog 010, Hash jetzt `f8529fb16e015200` (Schiff ist Teil des Hashs).

## Tests (53 Fälle, 8 neu)

`defs: ships laden` · `pathfind: geradeaus, diagonal, um eine insel herum, binnensee, ziel auf land` (1 Wegpunkt für
gerade/diagonale Linien, Umweg um einen Block ohne Land-Tile und ohne Eckenschneiden (`walkPath`), eingeschlossenes
Wasser ⇒ `false`, Land-Ziel ⇒ Blockrand) · `pathfind: kuestenabstand` (Küstenstreifen: Umweg (3,3)→(37,3)→(37,2) statt
Linie entlang der Küste; ohne Penalty gerade; Kanal 3 breit → Mitte; Kanal 1 breit → befahrbar) · `ship: bewegung exakt`
(10 Tiles = 34 Ticks, Position linear 2800/5500/12400/12500, Diagonale 14142 = 48 Ticks auf der Diagonale, Heading
0→4 in 8 Ticks, 1→7 über den kürzeren Weg) · `ship: neues ziel unterwegs` (quer: Zwischenwegpunkt Tile-Mitte, Ankunft
Tick 50; in/gegen Fahrtrichtung: direkt; Stopp; kein Weg ⇒ `noPath`; ungültige Nr. ignoriert) · `ship: startschiff am
anleger, docking` · `ship: strandet nie` (echte Karte, `Rng(42)`, 200 Ziele inkl. Land: jeder Tick auf Wasser,
Ankunft innerhalb Pfadlänge/Tempo + 8 Ticks, Ziel = `nearestWater`) · `ship: determinismus und hash`.

## Stolpersteine

- Die Bedingung „direkt zum ersten Wegpunkt statt zurück zur Tile-Mitte" war zuerst über `dot > 0` formuliert —
  falsch: entscheidend ist nur, ob das Schiff **auf der Linie** liegt (`cross == 0`); die Richtung ist egal, weil
  die Linie dann dieselben Tiles überstreicht. Der Test „neues Ziel unterwegs" hat es gezeigt.
- `nearestWater` nahm im Chebyshev-Ring das erste Tile in Zeilenordnung — für den Spieler unintuitiv (Klick auf Land
  landete 3 Tiles seitlich). Jetzt im Ring das euklidisch nächste.
- Orthogonal in ein Penalty-Tile (30) ist billiger als diagonal (42) — die Testerwartung zum Küstenpfad musste das
  nachvollziehen.
- Property-Test-Schranke: Segmentlängen zuerst in Tiles gewurzelt (`isqrt(98) = 9` statt 9,9) ⇒ zu knapp; jetzt in
  1/1000 Tile.
- Zwei Perl-Mehrzeilen-Ersetzungen mit Gedankenstrich im Muster schlugen fehl bzw. schrieben an den Dateianfang —
  solche Edits besser mit dem Edit-Tool.
- Screenshots: Tab wird von ImGui geschluckt, solange ein Panel den Nav-Fokus hat (bekannter offener Punkt) — erst
  ins Spielfeld klicken, F1 (Debug-Panels aus), dann Tab.
