# 029 — Flüsse und Brücken

*Stand: 2026-09-03. Vorher: [028 M21 Handel & Preise](028-m21-handel-und-preise.md) · Zwischenschritt, kein Meilenstein*

Der Mapgen kannte sechs Terrains und kein Wasser im Landesinneren: Berge lagen als Rausch-Blobs im inneren 45 % des
Inselradius, alles Wasser war Meer, und alles Meer war schiffbar (`isNavigable = isWater`). Dieser Schritt bringt
**Flüsse**: sie entspringen einem Berg, laufen zur Küste und münden ins Meer. Straßen dürfen sie als **Brücke** queren.
Später sollen Gebäude dazukommen, die Flüsse nutzen — dafür reicht ab jetzt `terrain: ["river"]` bzw.
`resource.terrain: ["river"]` in `buildings.json`, die Sim braucht nichts Neues.

![Demo-Siedlung auf Nordland: der Fluss mündet neben dem Kontor, zwei Brücken tragen die Straße zu den Fischern](img/029-fluss-bruecke.png)

## Entscheidungen (Rückfrage 2026-09-03)

1. **Breite 1–2 Tiles**, zum Meer hin breiter: der Oberlauf ist ein Tile breit, die untere Hälfte des Laufs zwei.
2. **Brücken nur über das Straßenwerkzeug**: wer eine Straße über den Fluss zieht, baut auf den Flusstiles Brücken,
   die mehr kosten (40 Gold + 3 Holz statt 5 Gold). Kein eigener Menüeintrag.
3. **Die KI darf auf jeder Stufe Brücken bauen.**
4. **Große Inseln zwei Flüsse, kleine einen**: Datenregel `twoRiversRadius` (25) in der Kartendatei, je Insel mit
   `rivers` überschreibbar.

Eigene Festlegungen: Flüsse sind **nicht schiffbar** und kein Küstenersatz (`isWater(River) == false`, Fischer und Kontor
brauchen weiterhin Meer); Flusstiles tragen die Insel-ID (`isLand(River) == true`, Territorium und `islandAt` gelten);
**kein Save-Bump** — Terrain steht als Namens-RLE im Save, `"river"` kommt dazu, alte Spielstände laden unverändert und
bleiben flusslos.

## Was entstand

### Terrain und Mapgen (`neuland_core`)

- **`Terrain::River`** als siebter Wert, **hinten** angehängt: `isLand`/`isWater` sind ordinale Vergleiche auf dem Enum,
  ein Wert in der Mitte hätte Land und Wasser überall umdefiniert. Neu `isRiver(t)`. Bit 6 in `terrainMask` — die
  Default-Maske Gras|Strand schließt Fluss aus, kein Gebäude steht je auf einem Fluss.
- **`carveRivers`** (`sim/mapgen.cpp`) direkt nach der Terrain-Schleife jeder Insel. Kein Höhenfeld, keine Hydrologie:
  Quelle ist das Berg-Tile mit dem höchsten Relief (dasselbe Rauschen, das die Berge setzt; weitere Flüsse nehmen den
  Berg mit dem größten Abstand zu den bisherigen Quellen). Der Lauf wählt in jedem Schritt unter den vier Nachbarn,
  deren radialer Abstand zum Inselzentrum strikt wächst — davon gibt es immer mindestens einen, deshalb terminiert er —
  den mit dem kleinsten Mäander-Rauschwert, und endet am Wasser (Mündung), an einem bestehenden Fluss (Zufluss) oder am
  Inselrand. Der führende Berg-Abschnitt bleibt Berg, alles danach wird Fluss; die untere Hälfte wird zur festen Seite um
  ein Tile verbreitert. Alles lattice-hash, kein RNG. Hat eine Insel keinen Berg, entsteht an der reliefhöchsten
  Innenstelle ein 3×3-Massiv als Quelle.
- `IslandGenDef::rivers` (Struct-Default 0, damit handgebaute Configs unverändert bleiben; der Loader setzt ohne Feld
  `radius >= twoRiversRadius ? 2 : 1`), `MapGenConfig::twoRiversRadius`, `Defs::disableRivers()` für die Kontrollkarte.
- Standardkarte 160²: Nordland 2 Flüsse (65 Tiles), Suedgold und Ostwacht je einer (23 und 22 Tiles); 512²: alle sechs
  Inseln, 48–111 Tiles.

### Brücke

- **Kein eigener Def, kein neuer Zustand**: eine Brücke ist eine Straße (`Tile::roadOwner`) auf einem Fluss-Tile. Die
  Straßen-Def trägt `"bridge": {"money": 40, "wood": 3}` → `BuildingDef::bridge`/`bridgeCost`; der Loader setzt dafür
  das River-Bit in die `terrainMask`. Erreichbarkeit, Karrenpfad, Save, Minimap-Klasse „Straße" und der Arm-Autotiler
  laufen unverändert — `isBridgeAt` ist nur ein Lesehelfer für Renderer, Textmodell und Report.
- **Ufer-Regel** `hasBank` (`sim/buildings.h`): Brücke nur auf ein Fluss-Tile mit einem Land-4-Nachbarn derselben Insel
  (weder Fluss noch Wasser) oder mit einem Fluss-Nachbarn, der so ein Ufer hat. Rein terrainbasiert — Ghost und Sim
  urteilen gleich, egal in welcher Reihenfolge eine gezogene Linie gesetzt wird. Bei Breite ≤ 3 ist jedes Fluss-Tile
  brückbar; ein Test hält die Regel für jedes Fluss-Tile der Standardkarte fest. Neuer `PlaceError::NoBank` („Brücke
  braucht ein Ufer").
- **Kosten am Ursprung**: `costAt(w, d, origin)` wählt `bridgeCost` auf Fluss, sonst `cost`; `hasMaterials`/`payCost`
  bekommen den Ursprung (Default `{-1,-1}` = `cost`). Command, KI-Sandkasten und Szenario zahlen über denselben Pfad.
- **Abriss**: `Demolish` auf eigenem Straßen-Tile entfernt auch Brücken (Terrain bleibt Fluss). Dabei fiel die Lücke aus
  Devlog 027: das HUD reichte Straßenabriss nie ein (`buildingAt`-Filter). Jetzt akzeptieren `BuildMode::leftUp`, der
  Abriss-Ghost und `buildFeedback` eigene Straßen und Brücken.

### Wegsuche und KI (`sim/layout.cpp`)

`roadRouteImpl` bekommt `allowBridge` neben `allowForest`; Reihenfolge in `findRoadRoute` und `findBuildSpot`:
(Wald nein/Brücke nein) → (ja/nein) → (nein/ja) → (ja/ja). Die Brückendurchgänge laufen nur, wenn ein Fluss-Tile
tatsächlich im Weg stand (`LayoutScratch::hitRiver`) — ohne Fluss auf der Karte ist die Suche mit der von M21 identisch,
das ist das Gate für `--no-rivers`. Die KI braucht keinen neuen Schalter: ihre Straßen laufen durch dieselbe Suche,
Brücken zahlt sie mit `bridgeCost`, und sie baut sie nur, wenn es ohne keinen Weg gibt.

### Kontorplatz meidet Mündungen (`hubSpot`)

Flüsse laufen zur **nächsten** Küste, und genau dort — küstennächster Punkt zur Inselmitte — setzte `kontorSpot` das
Kontor. Auf der Standardkarte lagen deshalb das Demo-Kontor **und** das Koloniekontor exakt an einer Mündung: die
Siedlung war von der ersten Minute geteilt, jede zweite Straße eine Brücke, und die Brücken fraßen das Holz, das die
Kolonie für die Brennerei brauchte. `hubSpot` sortiert Kandidaten jetzt in vier Klassen (Bit 0: Wald unter dem Footprint,
Bit 1: Fluss im Umkreis `kRiverKeepOut = 5`), niedrigste Klasse gewinnt. Ohne Fluss ändert die Regel nichts. Größere
Abstände (6–10) schoben das Demo-Kontor an die waldlose Südwestküste (`34/62`, Holz 0 nach 30 Minuten) — 5 hält es
nahe am alten Platz (`62/26` statt `68/33`).

### Spiel und Textmodell

- `tiles/river.svg` (flache Raute, heller als Meer) läuft in der **Wasser-Pipeline** mit (animiert, eigenes Band). Die
  **Ufer** kommen gratis aus den Schaum-Sprites: dieselbe Kantenschleife wie am Meer, nur gegen Land-Nachbarn, die weder
  Fluss noch Wasser sind — Meer gegen Fluss bekommt keinen Schaum, sonst stünde an der Mündung eine Kante im Wasser.
- `buildings/bridge_base.svg` (Planken) ersetzt `road_base` auf Fluss-Tiles, die vier Straßenarme bleiben.

![Straßenwerkzeug über dem Fluss: Ghost auf dem Flusstile, Statuszeile „Brücke möglich · 40 Gold, 3 Holz"](img/029-bruecke-ghost.png)

- Minimap: eigene Klasse `River` (blau) mit Dominanz **River > Mountain > Forest > Grass > Beach** — ein Flusstile im
  512²-Block bleibt sichtbar; eine Brücke zählt als Straße.
- Textmodell: „Fluss" in der Tile-Zeile, „Brücke von Partei 1" / „Straße von Partei 1" unter der Tile-Zeile (bisher
  sagte der Hover über einer Straße nichts), Statuszeile „Brücke möglich · 40 Gold, 3 Holz" beim Straßenwerkzeug.
- CLI `--no-rivers` (Spiel und Headless, gilt auch für Karten aus dem Menü); `--report` zählt je Insel Fluss-Tiles und
  Brücken.

## Kennzahlen und Hashes

| Lauf | M21 | Flüsse und Brücken |
|---|---|---|
| 160² demo 30 min | `666513704a7ecbb1` | **`a842243a1ecb0c9a`** (nur Flüsse, vor Brücken: `232da2cd325fda8b`) |
| 160² demo 15 min (= Spiel `--demo --skip 9000`) | `b78bf50b72a28f2b` | **`04064303312fd940`** |
| 160² `--no-ai` 30 min | `a1bc926d145a534d` | **`7c36550235d6c541`** |
| 512² 4 Gegner 60 min | `aff2f7c7678f8d59` | **`24742b3e7ab3d393`** |
| erster Bürger (demo / `--no-ai`) | 5731 / 5723 | 5751 / 5753 |
| `--no-rivers` (160² alle drei, 512²) | — | identisch mit M21 |

Alle Werte dreifach gemessen, Debug = Release. Die Kontrollkarte `--no-rivers` reproduziert jede M21-Referenz — auch
nach dem Brückenschritt, weil ohne Fluss weder `hasBank` noch die Brückendurchgänge je greifen.

| Messung (Release) | M21 | Flüsse und Brücken |
|---|---|---|
| 160² demo, Ticks/s | 109 549 | 104 865 |
| 160² `--no-ai`, Ticks/s | 231 537 | 234 170 |
| 512² 4 Gegner, Ticks/s | ~27 060 | 26 258 |
| 512² teuerster Tick | 3,0 ms | 4,4 ms (Tick 1081, Aufbau) |
| Peak Working Set 512² | — | 22,8 MiB |

Demo nach 30 Minuten: 4 Bürgerhäuser, 100 Einwohner wie in M21; das Szenario setzt im 21×19-Fenster um das Kontor nur
noch 4 von 5 Fischern und 11 von 12 Weiden (der Fluss nimmt den Platz), 2 Brücken. In der 512²-Partie baute die KI eine
Brücke (Mittland). Tests: 192/192, davon 8 neue mit Präfix `fluss:` (Mapgen-Invarianten, Massiv ohne Berg, Schiffe,
Brücke, Karren, Wegsuche, KI-Brücke, Textmodell/Minimap/Save).

## Stolpersteine

- **Fluss und Kontor wollen dieselbe Küste** (siehe oben). Der erste Lauf mit Brücken verlor zwei der vier Demo-Häuser
  (0 Einwohner) und die Kolonie-Brennerei — nicht durch einen Fehler, sondern weil 2 von 5 Fischern, ein Kontor am
  Flussufer und 3 Brücken die Holzbilanz kippten. Der Keep-out in `hubSpot` und Brückenholz 3 statt 4 stellen die Demo
  wieder her.
- **Zwei alte Tests hatten latente Fehler**, die der Fluss sichtbar machte: der Replay-Test setzte seine „sicheren"
  Straßen mit `place1` (= `placeBuilding`, das Straßen-Defs seit M19 ablehnt), sodass der Fischer auf die Straßen-Tiles
  fiel; der Kostentest suchte einen Straßenplatz und erwartete dort ein Haus (`OutOfReach`, weil ein 1×1 weiter vom
  Kontor weg liegt als ein 2×2). Beide suchen jetzt korrekt.
- Die Ufer-Regel erlaubt bei Breite 3 auch die Mitte (Fluss-Nachbar mit Ufer) — der Test musste auf 5 Tiles Breite,
  um ein Tile ohne Ufer zu haben.
- Der KI-Test brauchte `kKontor.radius = 12`: `makeSmallRadiusDefs` stutzt auf 3, und so lag kein Bauland im Radius.
- `scenario.cpp`, `ai.cpp` und `commands.cpp` zahlen mit Ursprung; wer `payCost` ohne Ursprung ruft, zahlt den
  Straßenpreis auch auf dem Fluss — der Default ist bewusst `cost`, damit bestehende Aufrufer (Startkontor, Tests)
  unverändert bleiben.
- Der `printf` im Headless-Report bekam durch einen Perl-Ersatz einen echten Zeilenumbruch statt `\n` — Edit-Tool.
- Für Balancing-Iterationen ohne Vollbuild: `cmake --build build\windows-msvc-debug --target sim_headless` nach
  `vcvarsall` (Skript im Scratch), Daten-Änderungen (`buildings.json`, `demo.json`) brauchen gar keinen Build.

## Abweichungen vom Plan

- Brückenholz **3** statt 4 (Demo-Holzbilanz, siehe Stolpersteine).
- **`hubSpot` meidet Mündungen** — im Plan als Risiko notiert („Startkontor auf kleiner Uferzunge"), nicht als Maßnahme.
- Kein HUD-Test für den Straßenabriss: `BuildMode` hängt an `gfx` und ist nicht in `sim_tests`; die Sim-Seite
  (`Demolish` auf Straße/Brücke) ist getestet.
- `firstCitizenTick` `--no-ai` liegt jetzt 2 Ticks **hinter** dem KI-Lauf (M21: 8 davor) — Platzwahl, kein Fehler.

## Offen geblieben

- Gebäude, die Flüsse nutzen (Mühle am Wasser, Fischer am Fluss): Def mit `terrain`/`resource.terrain` `river`.
- Das Demo-Szenario setzt 4/5 Fischer und 11/12 Weiden; ein größeres Fenster verschlechterte die Siedlung (längere
  Wege, Kolonie ohne Holz) — bleibt so, bis das Szenario ohnehin neu geschnitten wird.
- Fluss-Ambiente im Ton (`audio.json` kennt kein `river`).
- Brücken haben keine Längenbegrenzung außer der Ufer-Regel; eine Straße *entlang* des Flusses ist erlaubt und teuer.
