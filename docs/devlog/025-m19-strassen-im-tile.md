# 025 — M19: Straßen sind keine Gebäude mehr

*Stand: 2026-09-02. Sichtbar ist nichts — und genau das war die Abnahme.*

## Ausgangslage und Entscheidung

PLAN.md (M19) legt fest: ein `u8 roadOwner` im `Tile` ersetzt die Straßen-`Building`-Instanzen, in fünf
einzeln beweisbaren Schritten, mit Abbruchkriterien. Ausgangspunkt war HEAD `4cee7e8` (M18 committet).

**Ehrliche Neubewertung vorab:** Argument (1) aus PLAN.md („`pickProducer` ist O(B²), Straßen sind 70 % von B
⇒ −91 %") war seit M18.4 hinfällig — das Gitter des Spatial Index enthält nur `production.active()`-Gebäude,
Straßen standen dort nie drin. Was blieb: 18 sim-seitige O(B)-Läufe je Tick über alle Straßen-Slots
(`produce` schrieb je Straße `status = None`, `economy` ×2, `buildIndex` ×2, `roadReach`-Quellensuche, KI-Phasen
1–3, `worldHash` mit 18 Hash-Schritten je Straße, `Snapshot::publish` und der KI-Sandkasten kopierten den
Vektor), der Handle-Raum, die Save-Größe (16 Schlüssel je Straße) und vier Prädikate an zwei Orten.

**Entscheidung (Rückfrage 2026-09-02):** Das Abbruch-Gate bleibt, wird aber auf einer **Stresskarte**
gemessen — auf der 160²-Demo mit 125 Straßen wäre der Gewinn im Rauschen. Dafür bekam `sim_headless` den
Schalter `--fill-roads`: nach Tick 1 wird jedes freie Land-Tile der Startinsel eine eigene Straße (160²: 1830
zusätzlich ⇒ 1955 Straßen; 512²: 3417 ⇒ 3562). Verglichen wird vorher/nachher mit demselben Schalter.

## Reihenfolge und Hash-Zusage — wie geplant eingehalten

| Schritt | Inhalt | Hash 160² | Ergebnis |
|---|---|---|---|
| 19.0 | Ein Prädikat (`roads.h`), alte Speicherung; `--fill-roads`, Report-Zeilen; Vorher-Messung | unverändert | `36801cf12a4f7d9b` ×3 ✓ |
| 19.1 | `Tile::roadOwner` + `static_assert` + sparser Hash-Pass; v6-Fixture erzeugt | unverändert | ×3 ✓ |
| 19.2 + 19.3 | Umschalter (Sim) **und** Save v7 mit `migrate6to7` — ein gemeinsames Gate | **gebrochen** | `1d31b5dadfe6c00f` ×3 |
| 19.4 | Rendering in die Kachelschleife, Minimap, Info-Panel, Debug-Zähler | unverändert ggü. 19.3 | Screenshots ✓, `prepare()` gleich |
| 19.5 | Nachher-Messung, Kennzahlenvergleich, Referenzen, Doku | — | Kennzahlen **identisch** |

19.2 und 19.3 mussten ein Gate sein: zwischen ihnen gäbe es Spielstände ohne Straßen (der v6-Schreiber kannte
das Tile-Feld nicht). Das v6-Fixture wurde deshalb **am Stand 19.1** mit dem v6-Schreiber erzeugt
(`sim_headless --minutes 3 --save tests/fixtures/v6_demo.sav`, Tick 1800, 82 Gebäude + 106 Straßen als
Gebäude, Hash `4650e9ff20b4084e` — derselbe Weltzustand wie das v5-Fixture).

## Was entstand

**Ein Prädikat (19.0).** `roads.h` bekam `roadOwnerAt`/`isRoadAt`/`isRoadOfAt`; `isRoad`/`isRoadOf` in
`buildings.*` und die file-lokalen `isRoadTile`/`tileOwner` in `roads.cpp` fielen weg bzw. wurden darauf
zurückgeführt. Aufrufer: `layout.cpp` (Wegsuche, Ziel, Rückweg), `game.cpp` (Render-Arme), drei Tests. Der
Hash blieb — die vier Prädikate waren äquivalent (einzige bewusste Abweichung: `isRoadOf(…, player = 0)` war
vorher für eine Straße mit Besitzer 0 wahr, was es nie gibt).

**Das Byte (19.1).** `Tile` ist jetzt `terrain@0, island@1, roadOwner@2, reserved0@3, building@4-7`;
`static_assert(sizeof(Tile) == 8 && offsetof(Tile, building) == 4)` — die zwei Bytes lagen bisher im Padding, das
Feld kostet **null Speicher**. `worldHash` hasht nach `tick` einen sparsen Pass (Index + Besitzer je belegtem
Tile); `terrainHash` bleibt der Mapgen-Vertrag. Gegentest: `reserved0` ≠ 0 ändert nichts.

**Der Umschalter (19.2).** Signaturen ohne `BuildingDefs` (`roadOwnerAt(w, x, y)` …) — jede alte Aufrufstelle
brach beim Kompilieren, das war die Migrationsgarantie. Neu `placeRoad(w, t, owner)` / `removeRoad(w, t)`
(prüfen nur Invarianten: innerhalb, Tile frei von Gebäude *und* Straße, gültige Partei) und `placeAny(...)` als
der eine Dispatcher „setze, was die Def sagt" für Command, KI-Sandkasten und Szenario; `placeBuilding` lehnt
Straßen-Defs mit `log::error` ab. `World::ownerAt` ist gelöscht. `canPlaceDef` und `canPlantForest` prüfen
`building != 0 || roadOwner != 0` ⇒ `Occupied`. `Demolish` hat einen Straßenzweig mit derselben
`NotOwner`-Regel. `roads.cpp` ist ein Byte-Vergleich (`t.roadOwner == player`), `hasRoadAccess` liest
`roadOwnerAt`. `PlaceBuilding{roadDef, tile}` blieb — kein neuer Command, kein Replay-Bruch, Ghost und L-Linie
unverändert. `loadBuildings` erzwingt die Straßen-Regel (Footprint 1×1, keine Produktion/Karren/Unterhalt/Puffer,
kein Hub/Kontor/Anleger/Feld/Haus) mit `log::warn` und Überschreiben.

**Save v7 (19.3).** Eigenes Feld `world["roads"]`: RLE-Paare `[owner, run]` über den Tile-Raum, getrennt von
der Terrain-RLE (die bleibt unangetastet). Leseseite: gerade Länge, `owner ≤ kMaxPlayers`, `run > 0`, Abdeckung
der Karte, und in der Footprint-Rekonstruktion „Footprint auf Strasse" ⇒ `Corrupt`. `migrate6to7(json&, const
SaveDefs&)`: jedes Straßen-Gebäude (Def mit `road`) wird ein **toter Slot** `{"next"}` und trägt sein Tile in
`roads`; die frei gewordenen Slots hängen sich aufsteigend verkettet vor die alte Free-List. **Kein
Handle-Remap** — Karren, Kontore und KI-Gedächtnis zeigen weiter auf dieselben Handles. `migrateChain` läuft
jetzt *im* `try` von `worldFromJson`, damit Strukturfehler der Migration wie bei `readWorld` als `Corrupt`
ankommen. `kMinReadableVersion` bleibt 5: das v5-Fixture läuft durch 5→6→7.

**Rendering (19.4).** Der `d.road`-Zweig verließ `prepareBuildings`; Straßen sind Boden in der Kachelschleife
von `Game::prepare`: Early-out über das Byte, Basis + vier Halbarme (Regionen einmal je Frame aufgelöst), Arme
zu jeder Straße auch fremder Parteien wie vorher, `kRoadDepth`. Nur das Sichtfenster wird betrachtet, die
Arme sind vier Byte-Lesezugriffe statt vier Handle-Verfolgungen. Debug-Panel zeigt „650 Tiles (41 Strassen),
41 Gebaeude" statt „82 Gebaeude". `selectTile`, `info_model.cpp` (Gebäude im Hub-Radius), `sim_headless --list`
und `minimap_image.cpp` verloren ihre Straßenfilter; die Minimap liest das Byte vor der Handle-Auflösung.

![Zoom 5 nach M19: Basis + Arme, Kreuzungen, Sortierung gegen Gebäude — bildgleich zum Stand davor](img/025-strassen-zoom5.png)

![Debug-Panel: 41 Strassen-Tiles im Sichtfenster, Prepare 0,16 ms, Hash bitgleich zum Headless-Lauf](img/025-debug-f1.png)

## Messung (Release, `sim_headless --minutes 30`, Median aus 3)

| Lauf | Gebäude | Straßen | `Building`-Slots | Ticks/s | µs/Tick | teuerster Tick | Save |
|---|---|---|---|---|---|---|---|
| 160² demo, vorher | 111 | 125 | 236 | 126 940 | 7,9 | 304 µs | 56 723 B |
| 160² demo, **nachher** | 111 | 125 | **111** | **155 982** | **6,4** | 431 µs (Tick 1) | **36 531 B** (−36 %) |
| 512² demo_512, vorher | 141 | 145 | 286 | 68 028 | 14,7 | 1 633 µs | 90 414 B |
| 512² demo_512, **nachher** | 141 | 145 | **141** | 71 803 | 13,9 | 1 923 µs | **66 908 B** (−26 %) |
| 160² `--fill-roads`, vorher | 111 | 1 955 | 2 066 | 22 254 | 44,9 | 1 331 µs | 356 853 B |
| 160² `--fill-roads`, **nachher** | 111 | 1 955 | **111** | **43 336** | **23,1** | 764 µs | **37 323 B** (−90 %) |
| 512² `--fill-roads`, vorher | 141 | 3 562 | 3 703 | 11 101 | 90,1 | 3 682 µs | 650 848 B |
| 512² `--fill-roads`, **nachher** | 141 | 3 562 | **141** | **19 086** | **52,4** | 2 670 µs | **68 241 B** (−90 %) |

`sizeof(Tile)` 8 (unverändert), `sizeof(Building)` 72. Peak Working Set: 7,0 → 6,9 MiB (160² fill), 24,9 → 24,4 MiB
(512² fill) — das **Speicher-Gate (5 %) wurde nicht erreicht**, das Tick-Gate deutlich: Tickzeit −49 % (160²)
bzw. −42 % (512²) auf der Stresskarte, +23 % Durchsatz sogar auf der normalen 160²-Demo. Die Save-Größe fällt
je Straße von ~164 B auf unter 1 B (RLE). Der Rest der Stresskarten-Tickzeit ist `roadPath`: die BFS läuft
weiter über die (jetzt riesige) Straßenkomponente — das Prädikat ist billiger, die Knotenzahl dieselbe.

Spielseite (1280×720, Demo bei Tick ~9070): `Prepare` 0,14 ms vorher, 0,14–0,16 ms nachher; Working Set des
Spiels 339 MiB vorher, 337–339 MiB nachher. Nichts gewonnen, nichts verloren — die Kachelschleife zahlt für
Straßen nur dort, wo `roadOwner != 0`.

## Verhaltensgleichheit: besser als erwartet

PLAN.md erwartete die Restabweichung der `--no-ai`-Klasse (Handles verschieben sich, `produce()` läuft
aufsteigend). Tatsächlich sind `--report` und `--csv` **vorher/nachher byteidentisch** (160² demo, `--no-ai`,
512²): Lager je (Insel, Ware), Status-Histogramm, Karren, Einwohner je Stufe, Gold, erster Bürger Tick 5723 —
nur die `worldHash`-Zeile unterscheidet sich. Erklärung: Straßen lagen *zwischen* den Gebäude-Handles, ihr
Wegfall ändert die **relative** Reihenfolge der übrigen nicht, und nichts in der Sim rechnet mit absoluten
Handle-Werten. Der Vergleich lief gegen einen Release-Build von HEAD `4cee7e8` in einem Git-Worktree.

## Neue Referenz-Hashes (je dreimal, Debug = Release)

| Lauf | vorher | **nachher** |
|---|---|---|
| `sim_headless --minutes 30` | `36801cf12a4f7d9b` | **`1d31b5dadfe6c00f`** |
| `--minutes 15` (= `neuland --demo --skip 9000`) | `bed6175456f51221` | **`2cfba0c918148a2e`** |
| `--minutes 30 --no-ai` | `6fda83231bdee897` | **`981fc02dd0ce81e5`** |
| 512² `--map islands_512.json --scenario demo_512.json --minutes 30` | `d4ba66e4726a604a` | **`858a2d419bc94f97`** |
| v5-Fixture migriert (Tick 1800) | `4650e9ff20b4084e` | **`64f3b5ae8e27c0c2`** (v6-Fixture: derselbe Wert) |

Spiel = Headless: F1-Hash bei Tick 9076 (Sim- und KI-Thread) = `sim_headless --ticks 9076` =
`a6baa33ff7a63fd8`; mit `--sync-sim --sync-ai` bei Tick 9093 = `94ff7ac3e4c96cd3` = Headless. F5 schreibt v7
(36 606 B, „Kleine See 160x160"), `sim_headless --load quick.sav --ticks 0` liest ihn mit demselben Hash wie
`--ticks 9073` aus der frischen Demo; F9 lädt ihn im Spiel.

## Tests

144/144 in Debug und Release (10 neue `m19:`-Fälle, ein `m12`-Fall aufgeteilt): Tile-Layout + Hash-Pass mit
Gegentest · Ausschluss Straße/Gebäude/Wald, `placeBuilding` lehnt ab, `placeAny` verteilt · Abriss trennt das
Netz, fremde Straßen verbinden nichts und sind nicht abreißbar (`NotOwner`), Neubau per Command schließt die
Lücke · Handle-Raum über 65 535 jetzt mit 70 000 **Feldern**, neu „70 000 Strassen belegen keinen Building-Slot"
· Save v7 Round-Trip mit Lauf über das Zeilenende, sechs `Corrupt`-Fälle, harte Hash-Prüfung, Version 8
abgelehnt · echter v6-Fixture: 106 Straßen-Gebäude → 106 Straßen-Tiles, 106 tote Slots, Free-List-Kette
vollständig, Karren/Kontore gültig, Re-Save rund · v5-Fixture durch die Kette 5→6→7 · Def-Validierung auf einer
Kopie der echten Defs · Minimap-Klasse aus dem Byte. Angepasst: `m13`-Snapshot-Test (`isRoadAt` statt
`buildingAt`), Referenz-Hash-Literale mit Kommentar zu den alten Werten.

## Stolpersteine

- **Test auf dem Kontor-Footprint:** der Save-Test setzte Straßen in Zeile 3, die dem 3×3-Kontor bei (1,1)
  gehört — `placeRoad` sagte korrekt „nein". Zeile 4.
- **Migration außerhalb des `try`:** `migrateChain` lief vor dem `try` in `worldFromJson`; ein `fail()` aus
  `migrate6to7` wäre eine unbehandelte Exception gewesen. Jetzt im `try`.
- **`--fill-roads` erst nach Tick 1:** die Demo-Siedlung wird mit den Commands von Tick 1 gesetzt; vorher gefüllt
  gäbe es keinen Bauplatz mehr.
- **`roadPath` trägt `defs` weiter**, obwohl der Byte-Vergleich sie nicht mehr braucht — Signatur für die
  Aufrufer stabil gelassen, `(void)defs` mit Kommentar. Kandidat fürs Aufräumen.
- **Werkzeug:** Bash-Heredocs über ~150 Zeilen scheitern („unexpected EOF") — Testblöcke per Write-Tool ins
  Scratchpad und mit `cat >>` anhängen. Vorher/Nachher gegen HEAD geht sauber über `git worktree add … <sha>` und
  dessen `tools/build-win.cmd release` (relative Pfade), danach `git worktree remove --force`.

## Abweichungen von PLAN.md (M19-Text)

- Zeilenzitate waren nach M18 veraltet (`roads.cpp:119` statt 116, `game.cpp:809-817` statt 737-744, `selectTile`
  statt `:479`, `ui/minimap_image.cpp:53` statt `minimap.cpp:40`, `sim_headless.cpp:294/328` statt `:250`).
- „~15 kartenweite Scans **filtern** Straßen heraus" — es filterten drei explizit; ~15 der 32 Scans liefen
  *ungefiltert* über Straßen-Slots. Das Argument hielt, die Formulierung nicht.
- `PlaceResult` heißt `PlaceError`; `NoRoad` ist ein `WorkStatus`. Der `static_assert` auf `sizeof(Tile)` war
  neu, nicht vorhanden.
- Def-Validierung mit `log::warn` + Überschreiben statt `log::error`: `loadBuildings` bricht nie wegen einer Def
  ab, `error` steht dort für „Datei kaputt"; Stil wie die 1×1-Regel für Felder.
- Migration ohne Handle-Remap (tote Slots) statt „Handles neu vergeben" — einfacher und ohne Fixups an Karren,
  Kontoren und `AiState`.
- 19.2 und 19.3 als ein Gate; das Speicher-Gate (5 %) wurde nicht erreicht, das Tick-Gate deutlich — nach der
  Regel „Tick **und** Speicher unter 5 % ⇒ Schluss" ging es weiter.
- Erwartete Restabweichung der Kennzahlen trat **nicht** ein (identisch).
- `roadPathToHub` hat keinen Produktiv-Aufrufer (nur Tests) — mit umgestellt, nicht entfernt.

## Offen

`Tile::reserved0` ist frei (später `roadType`). `roadPath` ohne `defs`, `roadPathToHub` entfernen oder nutzen.
Die Stresskarten-Tickzeit dominiert jetzt `roadPath` (BFS über die ganze Komponente je Dispatch) — falls 1024²
das braucht: Pfad-Cache oder Zielgerichtete Suche, aber erst nach Messung.
