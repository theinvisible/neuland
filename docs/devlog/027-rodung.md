# 027 — Rodung: Wälder abholzen

*Stand: 2026-09-02. Vorher: [026 M20 KI mit Tiefe](026-m20-ki-mit-tiefe.md) · Zwischenschritt, kein Meilenstein*

Wald war bisher unveränderlich nach unten: der Holzfäller braucht ihn nur im Radius (`resource.terrainMask`, kein
Verbrauch), auf Waldtiles durfte weder gebaut noch eine Straße gelegt werden, und PLAN.md vermerkte „Rodung wäre eine
spätere Design-Entscheidung". Pflanzen ging seit Devlog 009 (`PlantForest`), entfernen nicht — große Waldflecken im
Baugebiet waren tote Fläche. Dieser Schritt liefert das Gegenstück.

![Roden-Werkzeug: grüner Ghost auf Wald, Statuszeile „Roden: möglich"](img/027-roden.png)

## Entscheidungen (Rückfrage 2026-09-02)

1. **Werkzeug „Roden"** neben „Wald pflanzen": Wald-Tile → Gras, Ziehen = mehrere Tiles.
2. **Bauen direkt auf Wald**: Gebäude, Felder und Straßen dürfen auf Wald gesetzt werden, das Tile wird beim Setzen
   Gras (implizite Rodung). Berg bleibt gesperrt, reine Wasser-Defs (Anleger) roden nicht.
3. **Kostenlos**, keine Gutschrift — wie `PlantForest`.
4. **Nur im eigenen Baugebiet**: dieselbe Territoriumsregel wie beim Bauen (`territoryCheck`, „wer zuerst da war").
   Fremder Wald ⇒ „fremdes Gebiet", Wald ohne eigenen Hub ⇒ „außerhalb des Bauradius".
5. **Die KI darf auf jeder Stufe roden.**

## Was entstand

### Sim (`neuland_core`)

- **`ClearForest{tile}`** als zehnter Command (`sim/commands.h`), Prüfung `canClearForest` (`sim/buildings.h`) in zwei
  Überladungen — ohne `hubActive` rechnet sie `roadReach` selbst (Command, Tests), Ghost-Drag und KI reichen die
  Hub-Liste durch, weil sonst jeder gezogene Tile einen kartenweiten BFS kostete. Reihenfolge: außerhalb → kein Wald
  (`BadTerrain`) → belegt → kein Land → Territorium.
- **Bauen auf Wald**: `canPlaceDef` wertet Wald als Gras, wenn die Def Gras erlaubt; `placeBuilding` und `placeRoad`
  setzen Wald unter dem Footprint auf Gras. Ein Schreibpfad je Setzer, deshalb gilt es für Command, KI-Sandkasten,
  Szenario und `--fill-roads` gleich. Der Holzfäller auf Wald verliert nichts — sein Footprint zählte nie zur Ressource.
- **Zwei Durchgänge in der Bauplatzsuche** (`layout.cpp: findBuildSpot`, `findRoadRoute`): erst ohne Wald unter dem
  Footprint und im Straßenweg, dann — nur wenn der erste Durchgang *an Wald* scheiterte, mit frischem
  `maxTries`-Budget — mit Rodung. `kontorSpot` bevorzugt genauso Küstenplätze ohne Wald. Solange es Gras gibt, stehen
  Siedlung, Startkontore und Kolonien damit exakt dort, wo sie vor der Rodung standen (siehe Stolpersteine).
- **`keepForest`** je Wirtschaftsstufe (`ai.json economy[]`, leicht `false`, normal/schwer `true`): im Wald-Durchgang
  nimmt die KI keinen Platz, dessen Footprint Wald im Radius eines eigenen Holzfällers rodet
  (`footprintOnOwnForest`). Die Prüfung sitzt **in** `findBuildSpot`, nicht beim Aufrufer — der Scan läuft weiter,
  statt der KI einen unbrauchbaren Kandidaten zu liefern (siehe Stolpersteine). Zähler `AiPartyStats::forestSpared`,
  Headless-Endtabelle „Wald geschont".
- Kein eigener `ClearForest`-Emitter in der KI: sie braucht Fläche nur zum Bauen, die implizite Rodung reicht.
- **Kein Save-Bump**: Terrain steht als RLE im Save (v8 bleibt), gerodete Tiles überleben Speichern/Laden von selbst.
  Commands werden nicht serialisiert. `terrainHash`/`worldHash` ändern sich durch Rodung wie durch Pflanzen.

### Spiel und Textmodell

- `BuildMode::Mode::Clear` mit Mal-Drag wie Pflanzen, Ghost je Tile über `canClearForest(…, snap.hubActive)`. Der
  Zweig hat **keinen** `buildingAt`-Filter — Wald ist Terrain, kein Gebäude (die Falle, durch die heute noch der
  Straßenabriss im Demolish-Zweig fällt; nicht angefasst, eigener Punkt).
- Bauen-Tab: „Wald pflanzen" | „Roden", darunter „Abreißen (X)" volle Breite; Modus-Label, Statuszeile
  (`ui::clearLine`), Debug-Texte, Hilfe. Erfolg ⇒ roter Blitz + Abriss-Klang, Fehler ⇒ Toast „Roden: …".
- Boden-Overlay im Roden-Modus wie beim Pflanzen: Radien aller Holzfäller — man sieht, welchen Wald man wem wegnimmt.
- `placeLine` nennt „· rodet N Wald-Tiles", wenn der Footprint Wald deckt.
- Renderer und Minimap brauchten nichts: Terrain wird jeden Frame direkt gezeichnet, die Minimap baut sich alle 2 s neu.
  Das Waldbett im Ambiente geht mit gerodeten Tiles von selbst zurück (Devlog 015 hatte das vorausgesagt).

### Balancing (`ai.json`)

Leicht: `buildRange 16 → 10`. Das große Fenster war in M20 die „schlechtere Entscheidung" (längere Wege); mit Rodung
wurde es zum Vorteil — mehr rodbares Land. Ohne die Änderung überholte leicht die normale KI (siehe Messungen).

## Messungen (Release, 160²-Karte, Gegner auf Ostwacht, 90 Spielminuten)

| Stufe | M20 | Rodung, `buildRange 16` | Rodung, `buildRange 10` (final) |
|---|---|---|---|
| leicht | 6 Siedlerhäuser · 90 Einw. · 324 Steuern/min | 14 Häuser · 159 Einw. · **542** | 5 Siedlerhäuser · 75 Einw. · **270** |
| normal | 3 Bürgerhäuser · 82 · 377 | 7 Häuser · 86 · 395 | unverändert 395 |
| schwer | 4 Bürgerhäuser · 96 · 461 | 8 Häuser · 137 · 620 | unverändert 620 |

Normal und schwer profitieren von der Rodung (mehr Fläche, Bürgerhäuser), die Reihenfolge leicht < normal < schwer
hält bei 60, 90 und 120 Minuten (leicht plateaut bei 270 ab Minute 60; normal 356/395/433; schwer 560/620/594).

| Lauf | M20 | Rodung |
|---|---|---|
| 160² demo 30 min | 138 197 Ticks/s | 120 752 (mehr Kandidaten je Suche) |
| 160² `--no-ai` | 260 664 | 265 483 |
| 512² demo_512 | 61 006 | 58 492 |
| 512² 4 Gegner 60 min, `--ai-timing` | ~6 900, teuerster Tick 25 ms, P5 4,3 ms je Runde | **29 839**, teuerster Tick 3,1 ms, Denkzeit je Runde 0,08–0,16 ms |

Die 512²-Partie ist deutlich schneller geworden: der Ausreißer aus M20 (Partei 5 auf Südriff mit unanschließbaren
Betrieben, Phase 1 suchte je Runde per BFS) tritt mit rodbaren Straßenwegen nicht mehr auf. „Wald geschont" je Partei
(60 min): schwer 19 973, normal 3 364 / 124, leicht 0.

## Kennzahlen und Hashes

Alle ×3, Debug = Release, Spiel (`--demo --skip 9000`, F1) = Headless 15 min, auch mit `--sync-sim --sync-ai`:

| Lauf | M20 | Rodung |
|---|---|---|
| 160² demo 15 min | `b0c665dfc0682000` | **`bf14b2d2dfaded3c`** |
| 160² demo 30 min | `668405b7384f2267` | **`7c568185111f2488`** (erster Bürger Tick 5723 wie M20) |
| 160² `--no-ai` 30 min | `f33badd33561cf69` | **unverändert** — das Gate |
| 512² demo_512 30 min | `ba449de8774f3b0f` | **`377b9fcdb21c9a09`** |
| 512² 4 Gegner 60 min | `5852a80cb5590488` | **`fb6a8b3c1e0a4b6f`** (mit und ohne `--ai-timing`) |
| v5/v6/v7-Fixtures migriert | `119263820b6f1f7a` / `eb7b159ee2354d42` | unverändert |

Der `--no-ai`-Hash bleibt, weil der Mensch im Demo-Szenario nichts anders tut: die Siedlung steht auf denselben
Grasplätzen wie zuvor. Nur KI-Läufe ändern sich, weil die KI Wald nutzt, sobald ihr das Gras ausgeht. 168/168 Tests
(7 neu mit Präfix `roden:`).

## Stolpersteine

- **Der `--no-ai`-Hash brach zuerst — und deckte ein Layoutproblem auf.** In der ersten Fassung nahm `findBuildSpot`
  Wald wie Gras. Das Demo-Szenario (es sucht seine Plätze mit derselben Funktion) rutschte damit in den Wald westlich
  des Kontors, ein Haus holte seine Nahrung beim luftlinien-näheren Markthaus mit sehr langem Straßenweg und blieb
  leer (`population: demo 30 minuten` rot). Der Wald war nie das Problem, die Platzwahl war es. Lösung: zwei
  Durchgänge — Wald ist Ausweichfläche, nicht erste Wahl. Damit kam der `--no-ai`-Hash byteidentisch zurück.
- **`kontorSpot` wanderte auch.** Mit Wald als Gras rückte der Kontorplatz an der Küste näher zur BBox-Mitte; die
  KI-Hashes wichen selbst ohne Wald-Durchgang ab. Dieselbe Regel (ohne Wald vor mit Wald) stellt die M20-Plätze wieder her.
- **`keepForest` beim Aufrufer fraß das Budget.** Zuerst prüfte `ai.cpp: findSpot` den Kandidaten nach der Suche und
  warf ihn weg — jede Verwerfung kostete einen der `spotSamples × 2` Aufrufe, 1 700 Verwerfungen je 90 Minuten, die
  normale KI stand mit hungernden Verarbeitern da (Mühle „Rohstoff fehlt" bei 100 Getreide im Lager, weil ein Bau
  nach dem anderen ausfiel). In `findBuildSpot` verlegt, läuft der Scan einfach weiter: 395 statt 360 Steuern.
- **Leicht überholte normal** (542 gegen 395): das große Baufenster der leichten Stufe wurde mit Rodung zum Vorteil.
  Daten-Fix `buildRange 10`, getestet mit 8/9/10/11/16 — die Kurve ist steil (108/162/270/418/542), weil Ostwacht
  um das Kontor herum fast nur Wald hat.
- `sim_tests.cpp` überschritt im Release die Sektionsgrenze der Objektdatei (C1128) ⇒ `/bigobj` für das Test-Target.
- `far` ist ein Windows-Makro (zum zweiten Mal, siehe Devlog 026) — Variable heißt `away`.

## Abweichungen vom Plan

- Die Bauplatzsuche meidet Wald aktiv (zwei Durchgänge) statt ihn gleichwertig zu nehmen — nicht geplant, aber die
  einzige Fassung, die Demo und Startkontore stehen lässt und den `--no-ai`-Hash hält.
- `keepForest` sitzt in `findBuildSpot` statt in `ai.cpp` (Budgetgrund oben); die Route (Straßentiles) bleibt wie
  geplant ungeprüft.
- `ai.json`: leicht `buildRange 10` statt 16 (Balancing-Folge der Rodung, Regel 4: Zahlen in den Defs).
- Kein Hotkey fürs Roden (wie Pflanzen); `X` bleibt Abreißen.

## Offen geblieben

- Der Demolish-Zweig des HUD filtert über `buildingAt` und reicht deshalb keinen Straßenabriss ein, obwohl die Sim ihn
  kann (M19). Nicht Teil dieses Schritts.
- Wald wächst nicht nach und wird nicht verbraucht (bewusst, Rückfrage); das Reservebyte im Tile bliebe dafür frei.
- `--fill-roads`-Referenzen nicht neu gemessen (wie M20).
