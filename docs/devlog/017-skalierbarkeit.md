# Devlog 017 — Skalierbarkeit: Messung, Threading-Bewertung, Quick Wins

**Datum:** 2026-08-29 · **Stand:** Die Engine wurde daraufhin geprüft, ob sie für 1024×1024 Tiles taugt und ob
Sim und Rendering dafür eigene Threads brauchen. Antwort: **Threading ist nicht das Problem** — der Sim-Tick
kostet 3,4 µs von 100 ms Budget (0,003 %). Der Engpass sind kartenweite `assign()`-Aufrufe, die linear mit der
Fläche wachsen. Sechs Quick Wins umgesetzt, darunter Stempel-Arrays statt Löschläufe in den Pfadsuchen:
bei 1024×1024 **2,4× schneller bei bitgleichem `worldHash`**. 84/84 Tests grün (157 351 Assertions).

## Anlass

Wunsch des Users: „bitte mal kontrollieren wie skalierbar die engine ist zb ob man sim und graphic auf eigene
threads auslagern kann usw" — und im Verlauf präzisiert: Ziel ist **1024×1024**, weil noch eine nördliche und
eine südliche Zone dazukommen sollen.

## Messung statt Vermutung

Alle Zahlen aus dem Release-Build (`sim_headless`, Demo-Szenario, 30 Spielminuten = 18 000 Ticks). Der Devlog
nannte bisher nur Debug-Werte (~16,7 k Ticks/s), was den Eindruck erweckte, die Sim sei teuer.

| Größe | Ist-Wert | Budget | Auslastung |
|---|---|---|---|
| Sim-Tick | ~3,4 µs | 100 ms | **0,003 %** |
| Tick-Durchsatz | 288 157 Ticks/s | 10/s nötig | **~29 000× Echtzeit** |
| `prepare()` CPU | 0,16–0,30 ms | ~4 ms @240 fps | ~6 % |
| Draw-Calls / Sprites | 10–13 / ~2900 | – / 65 536 | trivial |

Skalierung über die drei Szenarien (Zeit je Tick): `start` 0,90 µs → `bis_buerger` 1,86 µs → `demo` 3,06 µs
bei 6 → 10 → 13 Karren. Das ist **superlinear** und deckt sich mit dem Befund unten zu `dispatch()`.

## Threading: geht, lohnt aber nicht

Die Engine ist überraschend gut vorbereitet — das ist ein Verdienst der Grundsätze aus PLAN.md, nicht Zufall:

- `neuland_core` (sim/data/core) hat keine SDL-, gfx- oder ui-Abhängigkeit und läuft schon headless.
- `sim::step()` ist der **einzige** Mutationspunkt der Welt (`sim/commands.cpp:106`).
- Spieler-Input erreicht die Sim ausschließlich über die Command-Queue, angewandt am Tick-Anfang.
- Die Scratch-Puffer sind bereits `static thread_local` — `step()` liefe ohne Änderung auf einem anderen Thread.
- `World` ist ein reines POD-Aggregat ohne Zeiger: kopierbar, serialisierbar, hashbar — Doppelpufferung wäre billig.
- Die Tick-Interpolation (`alpha`) existiert und wird von Karren- und Schiffs-Renderer genutzt.

Was fehlt, ist der **Snapshot-Layer**: Render, HUD, Panels und Ton lesen `world_` direkt per Referenz —
rund 75 Zugriffe in `game_hud.cpp`, ~40 in `game.cpp`, dazu `ui/info_model.*` und `audio/soundscape.*`.
Ein Sim-Thread müsste all das auf eine doppelt gepufferte Kopie umbiegen. Das ist die eigentliche Arbeit,
und sie kauft bei 0,003 % Tick-Auslastung genau nichts.

**Sinnvoll wird ein Sim-Thread erst, wenn der Tick ~30 ms überschreitet.** Davon sind wir Faktor 10 000 entfernt.

Der lohnende Thread-Kandidat ist ein anderer: der **SVG-Rasterizer**. `svg_raster.cpp:15` lädt und parst die
SVG-Datei bei *jedem* Aufruf neu und läuft synchron im Frame — das sind die Ruckler beim Zoomwechsel.
`ISvgRasterizer` ist bereits ein Interface, und die Sache ist determinismus-neutral, weil außerhalb von
`neuland_core`. Nicht in diesem Schritt gemacht, aber vorgemerkt.

## Der wirkliche Engpass: kartenweite `assign()`

Die Suchen auf dem Tile-Gitter löschten ihre Arbeitsfelder **vor jedem Aufruf** über die ganze Karte. Bei
160×160 fällt das nicht auf, bei 1024×1024 ist es der dominierende Posten:

| Stelle | 160² | 1024² | Häufigkeit |
|---|---|---|---|
| `NavScratch` (`g` + `parent` + `closed`) | ~230 KB | **~9 MB** | je A\*-Aufruf |
| `RoadScratch::parent` | ~100 KB | **~4 MB** | **je `roadPath`** — also je Karren-Auftrag |
| `RoadScratch::reach` | 25 KB | ~1 MB | je `roadReach` |
| `Game::overlay_` | 25 KB | ~1 MB | **je Frame** |
| `sim::roadReach()` aus `buildOverlayMask()` | BFS + assign | BFS + assign | **je Frame, bedingungslos** |

Dazu kommt, dass `roadReach()` im Render-Pfad hing: bei 240 fps lief es 240× pro Sekunde, obwohl sich das
Straßennetz nur im 10-Hz-Tick ändern kann — 24× zu oft, und das auch dann, wenn gar kein Overlay sichtbar war.

## Was umgesetzt wurde

**1. Per-System-Timer (F1).** Bisher gab es nur `prepareMs`. Neu ist eine Zeile
`CPU ms: Tick · Overlay · Tiles · HUD · Ton · Sort`, exponentiell gemittelt (`ScopeMs`/`addMs` in `game.cpp`).
Ohne diese Aufschlüsselung ist jede weitere Optimierung Raten.

**2. Overlay nur noch, wenn es etwas zu zeigen gibt.** `buildOverlayMask()` prüft jetzt vorab, ob überhaupt
markiert wird (Auswahl mit Radius, Bau- oder Pflanzmodus). Ist nichts aktiv, entfallen `assign()` *und* der
Straßen-BFS komplett; die Leser respektieren das über `overlayActive_`. Gemessen: `Overlay 0.00 ms` im
Normalfall. Die Fallunterscheidung ist deckungsgleich mit dem alten Verhalten — die drei Markier-Blöcke
feuerten genau unter diesen Bedingungen, sonst blieb `overlay_` ohnehin komplett null.

**3. `roadReach()` einmal je Tick statt je Frame.** Das Ergebnis liegt in `Game::updateStats()` und gilt für
`statsTick_`; beim Laden wird es verworfen (die alte Welt hat andere Handle-Größen).

**4. Stempel-Arrays statt Löschläufe** (`sim/visited.h`, neu). Statt die Felder zu nullen, trägt jedes Tile die
Nummer des Laufs, in dem es zuletzt angefasst wurde; `begin()` erhöht die Nummer und entwertet den alten Inhalt
in O(1). Umgestellt: `roadPath`, `roadPathToHub`, `findWaterPath`.

Determinismus war hier die Sorge. Es ändert sich nur die *Kodierung* von „unbesucht", nicht die
Besuchsreihenfolge — und der Zähler lebt im Scratch, nicht in der `World`. Damit greift der Fallstrick aus
Devlog 006 nicht (dort ging es um einen *welt-bezogenen* Versionszähler bei prozessweitem Scratch, den
Weltkopien in Tests aushebeln). Belegt durch Hash-Vergleich, siehe unten.

**5. HUD-Kennzahlen einmal je Tick.** `tierStats`, `taxPerMinuteH` und `upkeepPerMinuteH` liefen mehrfach pro
Frame, jedes Mal als voller Lauf über `world_.buildings`. Sie stehen jetzt in `Game::Stats`, gefüllt von
`updateStats()`. `tick()` berechnete `tierStats` ohnehin schon für den Aufstiegs-Jingle und warf das Ergebnis
weg — das teilen sich beide jetzt.

**6. Karren: Allokation raus, Culling rein.** `CartRenderer::position()` legte pro Karren und Frame einen
`std::vector<Vec2>` an; der Puffer wird jetzt wiederverwendet. Zusätzlich fällt jeder Karren außerhalb des
sichtbaren Bereichs vor der Bogenlängen-Rechnung raus. Die Schranke ist exakt statt geschätzt: die Wegkacheln
sind 4-adjazent verkettet, also liegt jeder Punkt der Polyline höchstens `path.size() + 2` Tiles vom
Heimat-Ursprung entfernt.

**7. `paths::cache()`** rief `create_directories` bei jedem Atlas-Zugriff. Jetzt einmal je Verzeichnis.

## Messergebnis

Kontrolliertes Experiment: `islands.json` auf 1024×1024, aber die Insel-Zentren so gesetzt, dass die Inseln an
**derselben Absolutposition** entstehen. Ergebnis laut Mapgen identisch (2472 und 1459 Land-Tiles, Kontor bei
68/33), das Demo-Szenario läuft unverändert — nur das Tile-Array ist 41× größer. Damit ist der Unterschied
sauber der Kartengröße zuzuordnen und nicht anderem Spielverlauf.

| | vorher | nachher | |
|---|---|---|---|
| 1024×1024, 30 Spielminuten | 0,405 s (44 399 Ticks/s) | **0,170 s (105 808 Ticks/s)** | **2,4×** |
| 160×160, 30 Spielminuten | 288 157 Ticks/s | 286 169 Ticks/s | neutral (im Rauschen) |

Genau das erwartete Bild: Bei 160² ist der Löschlauf zu klein, um aufzufallen; bei 1024² dominiert er.

**Determinismus:** `worldHash` in allen Fällen bitgleich vor und nach der Änderung —
`demo 67a529dfe720b13a` · `start 15ac5e2ba8330d7c` · `bis_buerger 3d89248181aeb2c7` · 1024² `009be2ac7a91d4fa`.
Die Baseline wurde dafür eigens per `git stash` gebaut und gemessen, nicht aus dem Devlog übernommen — die dort
notierten `32ee50c23f28b79a` sind seit M10/M11 und den inselweisen Steuersätzen überholt.

Frame-Seite (Release, 1600×900, Demo bei Tick ~2600): 238–240 fps, `Prepare` 0,18–0,30 ms,
`Tick 0,01 · Overlay 0,00 · Tiles 0,10 · HUD 0,09 · Sort 0,03`. Sichtprüfung: Bauradius-Overlay, Auswahl-Panel
(„Bauradius 12, Gebäude im Radius: 41"), Karren und Küstenschaum unverändert korrekt.

## Grenzen, die bei 1024×1024 wichtig werden

- **65 534 Gebäude inklusive Straßen.** `Tile::building` ist ein `u16`, der Wächter sitzt in
  `buildings.cpp:127` (Platzieren wird abgelehnt, kein Überlauf). Straßen sind 1×1-Gebäude und zählen mit —
  bei 1024² und mehreren ausgebauten Inseln ist das erreichbar. Ein Wechsel auf `u32` bricht `worldHash` **und**
  das Save-Format und braucht darum eine eigene Entscheidung samt Migrationspfad.
- 255 Inseln (`Island::id` als `u8`), 32 Waren (`kMaxGoods`, u32-Fruchtbarkeitsmaske), 4 Bevölkerungsstufen,
  65 536 Sprites je Batch.
- Mapgen bei 1024² braucht ~19 ms — unkritisch, aber nicht mehr unsichtbar.
- Savegames nutzen RLE über Terrain und Insel-ID (`save.cpp:161`), skalieren also mit der Zahl der Läufe und
  nicht mit der Fläche. Bei überwiegend Wasser bleibt das handhabbar.

## Nördliche und südliche Zone

Für die geplanten Klimazonen ist **keine Änderung an `World` oder `Island` nötig**. `Island::fertilityMask`
trägt die Zonen-Semantik bereits. Gebraucht werden nur breitengradabhängige Schwellwerte in `sim/mapgen.cpp`
und passende Einträge in `assets/defs/islands.json` — also Daten nach Grundsatz 5, kein Strukturumbau.

## Was als Nächstes lohnt

1. **Spatial Index für Gebäude (Gitter je Insel).** `pickProducer`, `pickHub` und `hasReachableConsumer`
   (`logistics.cpp:25-85`) sind lineare Läufe über alle Gebäude; in Kombination ist `dispatch()` **O(B²·T)**.
   Das ist der härteste Blocker jenseits von ~1000 Gebäuden und nach den Stempeln der nächste strukturelle Schritt.
2. **Rasterizer-Thread** gegen die Zoom-Ruckler (siehe oben).
3. `SpriteBatch::upload()` sortiert alle Instanzen per `stable_sort`; die Tiefen liegen bereits in Bändern,
   ein Bucket-Sort wäre der natürliche Ersatz.
4. `islandCapacity()` (`production.cpp:17`) rechnet je Aufruf einen kompletten Straßen-BFS. `Game` hat die
   Kapazitäten jetzt gecacht, `ui/info_model.*` ruft aber weiter direkt — das aufzulösen hieße, die Signaturen
   dort zu erweitern.
5. `nearestWater()` (`pathfind.cpp:36`) ist eine Ringsuche bis zur Kartenkante; bisher unkritisch, weil nur bei
   Fahrbefehlen.

## Stolpersteine

- **Debug-Zahlen sind keine Release-Zahlen.** Der Devlog führte bisher ~16,7 k Ticks/s (Debug); im Release sind
  es 288 k. Wer nur die Debug-Zahl kennt, hält die Sim für den Engpass — sie ist um Faktor 18 daneben.
- **Der Test muss die Zielgröße treffen.** Ein erster 1024²-Lauf mit `--no-scenario` zeigte gar keinen
  Unterschied — ohne Straßen und Karren läuft nie eine Pfadsuche, und genau die war optimiert worden. Erst das
  Szenario auf der großen Karte machte den Effekt sichtbar.
- **Screenshot-Automation braucht `SetProcessDPIAware()`.** Ohne das virtualisiert Windows `GetClientRect` und
  `ClientToScreen` für den (DPI-unbewussten) PowerShell-Prozess: das „Client-Rect" lieferte 1280×720 statt
  1600×900 und enthielt den Titelbalken, Klickpositionen landeten systematisch daneben. Das kostete mehrere
  Fehlversuche, bis das F1-Panel („Modus: …" fehlte) zeigte, dass nicht das Overlay kaputt war, sondern der
  Tastendruck nie ankam.
- `/W4` meldet `C4456` (Shadowing) für kurze Namen wie `t` oder `sel` — die Timer-Variablen heißen deshalb `tmr`.
