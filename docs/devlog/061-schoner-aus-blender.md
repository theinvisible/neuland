# 061 — Der Schoner aus Blender

**Auftrag (2026-11-22):** „Auch für das Schiff noch ein Modell mit Blender erstellen."

![Der Schoner der gelben Partei auf See](img/061-auf-see.png)

## Ergebnis

`ship:schooner` ist jetzt ein Netz aus Blender (`art/models/schooner.blend` → `assets/models/schooner.glb`), auf
demselben Weg wie Karren und Einwohner in [Devlog 060](060-modelle-aus-blender.md):

- **Rumpf** als Loft durch sieben Spanten: Kimm, Kiel, Schanzkleid mit Deck darin, Spiegelheck, spitzer Bug.
  Dazu Kiel, Ruder, Kajüte achtern mit Heckfenstern und Laterne, Ladeluke, Kisten und Fässer an Deck.
- **Takelage:** Fock- und Großmast mit je Unter- und Toppsegel (gewölbt), Klüver am Klüverbaum, Rahen, Wanten, Stage.
- **Parteifarbe:** ein Bergholz rundum und die Flagge am Großtopp. Vorher trug nur die Flagge sie.
- **Texturen:** Planken an Bordwand und Deck, Holz an der Kajüte, Tuch an den Segeln (über `colors`).
- 904 Dreiecke, 8 bewegte Teile, `schooner.glb` 33 kB.

Länge 8,4 m mit Klüverbaum (1,7 Tiles, vorher 1,4), Breite über die Rahen 4,5 m, Masthöhe 7,9 m. Das Schiff liegt
damit noch im Auswahlring (Radius 0,85 Tiles).

![In Blender: schräg, von der Seite, von oben](img/061-blender-schoner.png)

## Animation

Umlauf `segeln`, 48 Bilder, im Spiel `drive: time` mit 6 s je Umlauf:

- der ganze Rumpf rollt ±2,5° und stampft ±1°. Das Auf und Ab aus `shipInstances3d` kommt wie bisher dazu.
- die Segel atmen: sie werden in Fahrtrichtung um ±14 % gestreckt, jedes mit eigener Phase; der Klüver seitlich.
- die Flagge schlägt viermal je Umlauf, aus zwei Gliedern, das hintere schlägt nach.

Weil der Antrieb die Zeit ist, schaukelt das Schiff auch am Anleger.

## Eine Korrektur am Netz-Weg aus Devlog 060

Bewegte Teile lagen bisher in Metern, nur ihre Matrizen skalierten auf Tiles. Die Szene legt die Texturen aber nach
den Koordinaten der Ecken (`kMatAuto`). Bei Karren und Einwohner fiel das nicht auf, weil sie keine Textur tragen.
Beim Schiff, das als Ganzes rollt, wären die Planken fünfmal zu fein gewesen. Jetzt liegen die Ecken immer in Tiles;
die Matrizen drehen und verschieben nur noch. Ein Test prüft das am Rumpf.

## Geprüft

- 311 Testfälle grün; neu: „models: der Schoner aus Blender — Wasserlinie, Länge, Parteifarbe, Texturen in Tiles".
  Der Test „jedes Gebäude trägt eine Textur" zählt jetzt auch Materialien an Netz-Teilen.
- Im Spiel gesehen: auf See (oben) und am Anleger der KI (unten), beide in ihrer Parteifarbe, mit Schatten.

![Am Anleger der roten Partei](img/061-am-anleger.png)

## Offen

- **Am Anleger stehen alle Segel.** Ein Schiff, das liegt, hätte sie eingeholt. Das bräuchte einen zweiten Clip
  (oder Teile, die je nach Zustand fehlen) — die Engine kennt bisher nur einen Clip je Modell.
- **Anleger und Rumpf überschneiden sich**, der Steg läuft durch die Bordwand. Das war beim alten Schiff genauso
  (der Liegeplatz ist eine Kachel), fällt beim größeren Modell aber mehr auf.
- Windows/MSVC ist weiter nicht gebaut.
