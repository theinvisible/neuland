# 026 — M20: KI mit Tiefe

*Stand: 2026-09-02. Vorher: [025 M19 Straßen im Tile](025-m19-strassen-im-tile.md) · Regelwerk: [THREADING.md](../../THREADING.md) §6*

M14 hat einen Gegner gebaut, der nach denselben Regeln spielt wie der Mensch — und bei Siedlern stehen bleibt,
weil Bürger Alkohol oder Tabak brauchen und die nur über See zu haben sind. M20 gibt der KI drei Dinge, die ihr
dafür fehlten: ein Profil, mehrere Inseln und einen Weg zur See. Dazu kamen aus der Planungsrückfrage drei
Entscheidungen, die den Meilenstein größer gemacht haben als PLAN.md ihn beschrieb: drei Schwierigkeitsgrade als
Voreinstellungen dreier Achsen, „wer zuerst da war, bekommt das Baugebiet" statt der toten Zone, und ein echtes
Hauptmenü mit Startinsel und Gegnerwahl.

## Entscheidungen vorab (Rückfrage 2026-09-02)

1. **Startschiff für die KI** wie für den Menschen — kein Kaufpfad, keine Werft (Preise → M21).
2. **Kein Cheating, kein Würfeln.** Eine leichte KI baut langsamer und trifft deterministisch schlechtere
   Entscheidungen, deren Zahlen alle in `assets/defs/ai.json` stehen: zu wenige Felder je Hof (`fieldTarget 60`),
   erster statt bester Bauplatz (`spotSamples 1`), höhere Reserve, kein Abriss, keine Expansion.
3. **Drei Achsen** Wirtschaft / Expansion / Kampf mit je drei Stufen; „Leicht/Normal/Schwer" sind benannte
   Kombinationen (`presets`). Kampf ist ein Platzhalter: geparst, gespeichert, angezeigt, ohne Wirkung — damit der
   spätere Kampf-Meilenstein Save und Hash nicht noch einmal für dieses Feld bricht.
4. **Territorium: wer zuerst da war.** Bis M19 war der Schnitt zweier Bauradien für beide Parteien tote Zone.
   Jetzt entscheidet unter allen aktiven Hubs, deren Radius den Footprint deckt, der älteste (`Building::builtTick`,
   bei Gleichstand das kleinere Handle).
5. **Hauptmenü** als Schritt in M20: Neues Spiel (Karte, Startinsel, Gegner je Insel mit Profil), Laden, Optionen,
   Beenden. Esc führt ins Menü statt zum Beenden.
6. **Startpaket je Partei** statt insel-gebundenem `startStock`: jede Startinsel ist gleichwertig.

## Reihenfolge und Hash-Zusage

| Schritt | Inhalt | Hash 160² |
|---|---|---|
| 20.0 | `v7_demo.sav`-Fixture mit dem v7-Writer, Baseline `--report --csv` | — |
| 20.1 | Regel-Prädikate, Profil-Stufen (Stufe 2 = M14), Multi-Insel-Iteration, `setupMatch`, Zähler, `Building` gepackt | **unverändert** (viermal geprüft) |
| 20.2 | `builtTick` + „älter gewinnt", `AiState` mit Profil/See/Abriss, Startpaket je Partei, KI-Schiff, **Save v8** | gebrochen: `958c14f6b316a4b2` |
| 20.3 | Abriss, `resourceCheck`, Bauplatzqualität, See-Automat, `ai.json`-Stufen | `668405b7384f2267`; `--no-ai` konstant |
| 20.4 | Parteifarben, Schiffs-Eigentum in der UI, Profil im Info-Panel, F1 je Partei | unverändert |
| 20.5 | Hauptmenü, Neues Spiel, `requestReset(MatchSetup)`, CLI und Headless-Schalter | unverändert |

Die Invariante ab 20.2 hat gehalten: der `--no-ai`-Hash `f33badd33561cf69` blieb von 20.2 bis zum Ende konstant —
alles, was danach kam, war KI-Verhalten und UI.

## Was entstand

### Sim (`neuland_core`)

- **`AiProfile {economy, expansion, combat}`** in `world.h`, gehasht und gespeichert als Teil von `AiState`. `AiDef`
  trägt je Achse drei Stufen (`economy[3]`, `expansion[3]`, `combat[3]`) und `presets`; die M14-Werte stehen in
  `ai.json` weiter auf oberster Ebene und sind die Grundlage aller drei Wirtschaftsstufen. Die alten Einzelfelder an
  `AiDef` sind weg — der erste Testlauf zeigte, warum: handgebaute Test-Defs setzten `maxPlaceTries = 1` an einem
  Feld, das `eco()` nicht mehr las.
- **`AiRule`** kennt `belowStock`, `minEconomy`, `where` (home/colony) und `needsInputOnIsland`; der
  Fruchtbarkeitsfilter braucht kein JSON-Feld (`BuildingDef::fertilityGood` gegen `Island::fertilityMask`, bei
  Feld-Defs der des Hofs). Ein Regelsatz funktioniert damit auf jeder Insel: die Getreideinsel baut Mühle und
  Weberei, die Tabakinsel überspringt sie.
- **Mehrere Inseln je Partei.** Heimat ist die Insel mit dem **ältesten** Kontor (`homeIslandOf`, `sim/match.h`) —
  nicht die kleinste ID. Die Kolonie plant in jeder zweiten Runde zuerst, deterministisch aus dem Tick.
- **Phase 0 Abriss** (nur `eco.demolish`): Betrieb mit Terrain-Ressource, der seit der Karenz ab `builtTick`
  `NoResource` meldet, und Felder ohne Hof. Der Sandkasten bucht den Abriss mit, `lastDemolishDef` sperrt den Neubau
  für `demolishCooldown`. `NotConnected` bleibt draußen — das ist fast immer eine Straße, die Phase 1 repariert.
- **Bauplatzqualität** (`spotSamples`): bis N gültige Kandidaten ab dem zufälligen Offset, Auswahl nach kürzestem
  Straßenweg, Tiebreak Abstand zum Kontor. `spotSamples 1` ist bitgleich zu M14. `resourceCheck` verwirft Plätze mit
  Effizienz 0 — nur für Terrain-Ressourcen (Wald, Wasser), denn ein Hof hat ohne seine Felder immer 0.
- **See-Automat** (`AiSea`, acht Phasen: Idle → Loading → Sailing → Founding → Unloading → Colonizing → Trading,
  Failed). Auslöser: ein `forAdvance`-Bedarf der höchsten bewohnten Stufe ist auf keiner eigenen Insel herstellbar
  und nicht vorrätig — auf der Getreideinsel fehlt Alkohol/Tabak, auf der Tabakinsel fehlt Stoff. Zielinsel: ohne
  eigenes Kontor, nicht in `failedMask`, die meisten neuen Fruchtbarkeiten, dann die nächste. Ladung, `kontorSpot`,
  `MoveShip`, `FoundKontor`, `Transfer`, `SetRoute{active}`; die Kolonie baut über die `where: colony`-Regeln.
  Kein Sandkasten für Schiffsbefehle: geprüft wird am Weltzustand der nächsten Runde, der einzige Rückkanal ist
  `Ship::noPath`. `kontorSpot` läuft nur in zwei Phasen, `producibleWith` ersetzt eine fest verdrahtete Warenliste.
- **Territorium „wer zuerst"** in `territoryCheck`; `Building::builtTick` (u32) — durch Umsortieren der u8-Felder
  bleibt `sizeof(Building)` bei 72 (vorher 72 mit 7 Byte Padding, `static_assert`).
- **`sim/match.h`**: `MatchSetup` (Startinsel, Gegner je Insel mit Profil, Startpaket), `setupMatch` als **eine**
  Startsequenz für Spiel, Headless und Tests. Vorher stand sie dreimal da, mit gegenläufiger Reihenfolge von
  Startschiff und Gegnern — harmlos nur, weil die KI kein Schiff hatte. Reihenfolge jetzt: Kontor + Paket + Schiff 1
  des Menschen, dann je Gegner (Insel-ID aufsteigend) Partei, Profil, Paket, Kontor, Schiff.
- **Startpaket** in `population.json` (`economy.startStock`), kartenweit überschreibbar (`islands_512.json` behält
  seine 130 Holz für alle). `startStock` je Insel ist aus beiden Karten raus; ein Rest in einer Kartendatei wird mit
  Warnung ignoriert.
- **Save v8**: `builtTick` je Gebäude, `profile`/`sea`/`demolish` je `AiState`. `migrate7to8` setzt `builtTick 0`
  (dort entscheidet das Handle) und Defaults; v5/v6/v7 lesbar, echte Fixtures für alle drei. Der v7-Fixture wurde
  **vor** dem Versionswechsel erzeugt (Tick 1800, 31 302 B).
- **Zähler** `SimStats::ai[]` je Partei (Runden, Commands, geprüfte Bauplätze, Kandidaten, Abrisse, See-Befehle),
  `layoutTiles`; alles thread_local, hash-neutral.

### Spiel und Werkzeuge

- **Hauptmenü** (`game/game_menu.cpp`) als Overlay über einer pausierten Welt: `Screen {Menu, NewGame, Game}`,
  `setTimeScale` klemmt außerhalb des Spiels auf 0 und merkt sich den Wunsch. Neues Spiel: links Karten (aus
  `peekMap`, das jetzt Inselnamen und Fruchtbarkeits-IDs mitliest), rechts je Insel `[Spieler]` und ein
  Rollen-Knopf, der durch frei → Leicht → Normal → Schwer läuft; darunter die drei Achsen der fokussierten KI.
  Die letzte Belegung liegt in `settings.json` (`newGame`). `--demo/--load/--map/--skip/--human-island/--opponent`
  überspringen das Menü wie bisher das Kartenpanel.
- **Parteifarben** (`ui/party_colors.h`, SDL-frei): acht Slots, 1 = Gold, 2 = das alte Rot. Minimap-Kontore und
  -Schiffe, Auswahl-Overlay und ein Wimpel am Mast (`ui/pennant.svg`, getönt) tragen sie.
- **Fremde Schiffe**: anklickbar für Info („Gehört Gegner (Partei 2, Schwer)"), aber kein Umladen, keine Route,
  kein Gründen, kein Fahrbefehl, kein `Tab`. Die Sim lehnte fremde Befehle schon immer ab (`ownShip`); das HUD zeigt
  sie jetzt gar nicht erst.
- **F1** je KI-Partei eine Zeile: Denkzeit (`Stats::aiThinkMsBy`), Ziel, See-Phase, Inseln, Profil.
- **CLI** `neuland --human-island N --opponent N[:easy|normal|hard]`; `sim_headless` dazu `--ai-profile`,
  `--report-all` (je Minute eine Zeile je Partei), `--csv-all` (Spalte `player`; das alte `--csv` bleibt für
  Vergleiche unverändert — bis auf einen Bugfix: die Inselspalte war ein Steuerzeichen statt einer Zahl),
  `--ai-timing` (der Spielpfad `aiSlots/aiPlanFor/aiApply` mit der Uhr um jede Planung; bitgleich zu `sim::step`).

## Messungen (Release)

| Lauf | vorher | nachher |
|---|---|---|
| 160² Demo 30 min, Ticks/s | 159 249 | 138 197 (Median aus 3) |
| 160² `--no-ai` 30 min | 254 148 | 260 664 |
| 512² Demo 30 min | 75 601 | 61 006 |
| 512² ohne Szenario, **4 Gegner**, 60 min | — | 6 900 Ticks/s, teuerster Tick 25 ms, Peak WS 22,3 MiB |

Der Rückgang mit KI ist die KI selbst: sie tut jetzt mehr (Kolonie, Route, Bauplatzkandidaten). Im Headless denken
alle Parteien **im Tick**; im Spiel planen sie auf eigenen Threads, dort zählt die Denkzeit je Partei:

| Partei (512², 60 min) | Profil | Denkzeit je Runde |
|---|---|---|
| P2 Ostwacht | schwer | 0,22 ms |
| P3 Westkap | leicht | 0,11 ms |
| P4 Mittland | normal | 0,13 ms |
| P5 Südriff (Kolonie Mittland) | normal | **4,3 ms** |

P5 ist die Tabakinsel: sie hat Betriebe ohne Straßenanschluss, die Phase 1 jede Runde per BFS anzuschließen versucht,
und `roadRouteImpl` prüft je begehbarem Tile `canPlace` (mit `territoryCheck` über alle Gebäude). Auf einer Insel mit
~2 500 Land-Tiles und 300 Gebäuden sind das Millisekunden je Suche. Unter der 10-ms-Schwelle aus dem Plan, aber der
erste Posten, wenn die Denkzeit je Partei einmal zählt (Mitigation: erfolglose Anbindungsversuche merken).

**Profilwirkung** (160², 90 Spielminuten, ohne Demo-Szenario):

| Profil | Häuser | Einwohner | Steuern/min | See |
|---|---|---|---|---|
| leicht | 6 Siedler | 90 | 324 | nie |
| normal | 3 Bürger + 1 Siedler + 1 Pionier | 82 | 377 | Kolonie Südgold, Route aktiv |
| schwer | 4 Bürger | 96 | 461 | Kolonie Südgold, Route aktiv |

Einwohner allein taugen nicht als Maß — die Kolonie kostet erst (Kontor 500 Gold, 20 Holz, 5 Werkzeug, Ladung),
bevor Bürger mehr zahlen; der Test vergleicht deshalb die Steuerkraft. Nach 60 Minuten lag „schwer" bei den
Einwohnern sogar hinter „leicht" (88 gegen 90), nach 90 Minuten davor.

**Die Abnahme aus PLAN.md** („eine KI erreicht Bürger und hält sie über See versorgt") steht als Test: auf der
160er-Karte mit dem Demo-Szenario durchläuft die normale KI alle sieben Phasen in Reihenfolge, gründet auf Südgold
neben Kontor B des Menschen, setzt die Route Tabak/Alkohol und erreicht Bürger. Vier Gegner auf 512² laufen 60
Minuten dreimal bitgleich (`5852a80cb5590488`), auch mit `--ai-timing`; drei Gegner über 6 000 Ticks im Spiel
gleich Headless (`a26730a7ec8e3d73`).

## Kennzahlen und Hashes

`--no-ai --report` vorher/nachher **byteidentisch**; die `--no-ai`-CSV unterscheidet sich nur in den Zeilen der
unbesiedelten Insel Ostwacht: dort lag bisher ein Geistervorrat (100 Holz, 20 Werkzeug, 30 Nahrung) für Partei 1,
weil `startStock` an der Insel hing und `generateWorld` ihn Partei 1 gab. Mit dem Startpaket je Partei ist er weg —
das ist die Absicht, kein Fehler. Mit KI blieb das Gold des Menschen bis Minute 26 identisch und wich danach um
1 Gold ab: die M14-Klasse (Handle-Reihenfolge in `produce`), weil die KI jetzt anders baut.

| Lauf | M19 | M20 |
|---|---|---|
| `sim_headless --minutes 30` | `1d31b5dadfe6c00f` | **`668405b7384f2267`** |
| `--minutes 15` = `neuland --demo --skip 9000` | `2cfba0c918148a2e` | **`b0c665dfc0682000`** |
| `--minutes 30 --no-ai` | `981fc02dd0ce81e5` | **`f33badd33561cf69`** |
| 512² `demo_512` 30 min | `858a2d419bc94f97` | **`ba449de8774f3b0f`** |
| 512² 4 Gegner 60 min (neu) | — | `5852a80cb5590488` |
| v5/v6-Fixture migriert | `64f3b5ae8e27c0c2` | `119263820b6f1f7a` |
| v7-Fixture migriert (neu) | — | `eb7b159ee2354d42` |

Alle je dreimal, Debug = Release, Spiel = Headless mit und ohne `--sync-sim --sync-ai`. **161/161 Tests** (17 neu:
Prädikate, Parser, `setupMatch`, Zähler, Territorium, Hash-Felder, Save v8, v7-Fixture, Abriss, Cooldown,
`resourceCheck`/Bauplatzqualität, See-Automat, See-Fehlerpfade, Profilwirkung, Textmodell, Parteifarben). Die Suite
braucht im Debug jetzt 60 statt 25 s — die See-Tests laufen 90 Spielminuten auf der echten Karte.

![Hauptmenü über der pausierten Welt](img/026-hauptmenue.png)

![Neues Spiel: Karte, Inseln mit Rolle, Achsen der KI](img/026-neues-spiel.png)

![F1 mit drei KI-Zeilen; Minimap in Parteifarben](img/026-debug-ki.png)

## Stolpersteine

- **Heimat = kleinste Insel-ID.** Sobald die KI von Ostwacht (3) nach Südgold (2) expandierte, wurde die Kolonie zur
  Heimat, die `where: home`-Regeln bauten Häuser und Fischer auf der Kolonie, und die Tabakfarm kam nie. Heimat ist
  jetzt das älteste Kontor — `builtTick` zahlt sich ein zweites Mal aus.
- **`resourceCheck` gegen Höfe.** Ein Hof ohne Felder hat Effizienz 0; die Prüfung verwarf jeden Hof, die
  Regelleiter blieb an der Farm hängen (gibt auf, fängt nächste Runde wieder bei ihr an), die KI stand nach 60
  Minuten bei zwei Häusern. Die Prüfung gilt nur noch für Terrain-Ressourcen.
- **Legacy-Felder an `AiDef`** wurden von `eco()` ignoriert (siehe oben) — gelöscht statt gedoppelt.
- **Positionale Initialisierungen** von `AiState` in Tests: neue Felder hinten anhängen, sonst kompiliert nichts.
- **Slot-Wiederverwendung** im Abrisstest: `w.building(handle)` war nach dem Abriss wieder lebendig — ein anderes
  Gebäude im selben Slot. Geprüft wird über das Tile.
- **`far`** ist unter Windows ein Makro. Variable umbenannt.
- **nlohmann sortiert Objektschlüssel**: `cargo {"wood","tools"}` kommt als `tools, wood` an — Tests dürfen keine
  Reihenfolge annehmen.
- **pwsh und Backslash-Pfade** in `-GameArgs`: die Argumentliste zerfällt; ein Wrapper-`.ps1` mit dem Aufruf darin
  umgeht es.
- **CSV-Inselspalte** streamte `u8` als Zeichen — seit M4 unsichtbar, weil niemand die Spalte las.
- **Overlay-Band:** Laden/Optionen/Hilfe liegen im selben Band wie das Menüpanel, das schien durch. Solange eines offen
  ist, zeichnet das Menü nur den Hintergrund; die Fenster zentrieren sich im Menü auf das ganze Fenster statt auf den
  Spiel-Viewport ohne Seitenleiste.

## Abweichungen vom Plan

- Der See-Automat läuft **vor** der Versorgungsphase (nicht nach den Steuern), sonst verhungert er am
  Command-Budget einer bauenden Runde. Je Runde fallen höchstens eine Handvoll Schiffsbefehle.
- Abriss nur bei `NoResource`, nicht bei `NotConnected` (Begründung oben). Straßen ohne Netz werden nicht
  abgerissen (kein Gedächtnis je Tile; Stretch).
- Der Auslöser der Expansion ist allgemein („Aufstiegsbedarf nicht herstellbar"), nicht „Alkohol/Tabak" — sonst
  ginge eine Tabakinsel nie zur See.
- `maxColonies` wird geparst, bespielt ist genau eine Kolonie (eine zweite bräuchte `ClearRoute` und ein freies
  Schiff).
- Stufe 2 in `ai.json` ist nicht mehr exakt M14: `spotSamples 2`, `resourceCheck`, `demolish`, `belowStock` beim
  dritten Fischer, `needsInputOnIsland` für Verarbeiter und `where: home` für die Kette. Die KI-Referenzhashes wurden
  deshalb erst am Ende von 20.3 gepinnt; der `--no-ai`-Hash isolierte alles andere.
- Das Startpaket ist kartenweit überschreibbar (Plan: nur `population.json`) — sonst hätte `demo_512` mit 100 statt
  130 Holz nicht mehr vollständig gestanden.

## Offen geblieben

- Denkzeit einer Partei mit unanschließbaren Betrieben (4,3 ms je Runde bei 512²): erfolglose Anbindungen merken.
- Nahrung wird bei der normalen KI knapp, sobald Bürger da sind (`Nahrung 3–4` im Lager, 2 von 4 Bürgerhäusern
  versorgt) — Balancing der Fischer-Regel (`belowStock food 60`, `atMost 6`).
- Eine Kolonie mit einem Schiff hält die Bürger nur teilweise versorgt; mehrere Schiffe oder Routen mit mehr Stops
  → M21.
- Screenshot eines angewählten fremden Schiffs fehlt (Klickkoordinate); das Textmodell ist getestet.
- `--fill-roads`-Referenzen aus M19 nicht neu gemessen.
