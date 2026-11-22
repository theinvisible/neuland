# 051 — Allgemeines Review und seine Befunde

**Auftrag (2026-09-25):** „mach mal ein allgemeines review über das projekt", danach schrittweise „mach die schnell zu
erledigenden punkte", „die hud-sprites", „die punkte in robustheit", „den rest auch noch". Kein Meilenstein, sondern ein
Querschnitt: vier Review-Durchgänge (Sim/Daten/Core, Game/Threading, Gfx/Plattform/UI, Build/Tests/Doku), jeder Befund am
Code nachgeprüft, dann behoben.

## Befund in einem Satz

Die Architektur hält, was CLAUDE.md verspricht (kein SDL in `neuland_core`, keine Threading-Primitive dort, KI schreibt nur
`World::ai[]`, totale Ordnungen überall) — die Schwächen lagen an den **Rändern**: Herunterfahren, Weltwechsel, nicht
vertrauenswürdige Eingaben (Spielstand, JSON), Build-Skript.

## Was sich geändert hat

**Nebenläufigkeit**
- `SimRunner::stop()` hielt die KI-Planer an, *bevor* der Sim-Thread stand — der konnte in `tickOnce` noch eine Runde
  anstoßen (Data Race auf `planCount_`/`planners_`, möglicher Hänger). Jetzt erst Sim-Thread, dann Planer.
- `RasterWorker::stop()` und `SimRunner::stop()` setzen `stop_` unter dem Mutex (verlorenes Aufwecken → `join()` hing).
- Ein Weltwechsel (Laden, neues Spiel) verwirft Commands, die gegen die alte Welt gepostet, aber nicht getickt waren
  (pausiert bauen, F9 → Bauaufträge im ersten Tick des geladenen Stands). Test mit Gegenprobe.
- `sim::step` mit KI sortiert nach dem Einmischen wie der Thread-Pfad (`lockstepSort`); vorher gleich nur, solange der
  Mensch Slot 1 ist.

**Spielstand und Defs**
- `validateLoaded` nach `readWorld`: Free-List (nur freie Slots, keine Schleife), Owner/Insel/Drehung/Stufe, Karren
  (Ware, `inputSlot`, Handles, Pfad, Fortschritt), Schiffe (Position, Heading, Pfad, Ziel, Laderaum, Routen-Inseln), KI
  (Zielinsel je Phase, Def-Indizes, Profil), bbox, Handels-`INT_MIN`. Ganzzahlen werden beim Lesen auf ihren Typ geprüft
  (`get<u8>(300)` war 44). 30 manipulierte Stände im Test, ohne die Prüfung fallen 47 von 69 Assertions durch.
- Typfehler in einer Def-Datei (`"cycleTicks": "40"`) ist eine Logzeile statt `std::terminate`; optionale Dateien fallen
  auf „nicht vorhanden" zurück, `loadIslands`/`peekMap`/`loadScenario` lassen den vorigen Stand stehen. Dito
  `settings.json`.
- Speichern ist atomar (`.tmp`, dann umbenennen).
- **Die Zeitleiste reist im Spielstand mit** (`meta.scenario`, optional, kein Versionssprung, nicht im Hash). Vorher lief
  ein Stand aus `--scenario X` in einer anderen Sitzung mit deren Zeitleiste weiter. Ob sie läuft, steht jetzt im Snapshot
  (`Snapshot::scenarioActive`, die Sim-Regel mit „es gibt ein Schiff") statt in einer eigenen Main-Thread-Regel.

**Bedienung**
- Bau-Drag, der über dem HUD endet, baut nichts (`BuildMode::abortDrag`); Loslassen im Menü wählt nichts hinter dem Menü;
  Pause/Weiter kehrt zum vorigen Tempo zurück; Umlaut-Tasten überleben den Neustart (`"Ä"`, sonst `"Taste N"` lesbar).
- HUD-Sprites nach einem Wechsel der HUD-Größe zur Laufzeit blieben für immer in `pending_` — eine nie vorgewärmte Stufe
  wird nie „vollständig". Solche Stufen packen jetzt sofort.
- Veralteter Scissor nach einem leeren Clip; `Game::beforeWorldChange`/`onWorldReplaced` statt fünf leicht verschiedener
  Aufräum-Kopien (Routenentwurf, Effekte, Kamera-Insel wurden vorher teils vergessen).

**Speicher und Tempo**
- **Atlas: CPU-Kopie nur noch Alpha.** Gebraucht wurde sie nur für den Treffertest und den Dump. Neue Pixel warten als
  eigene Blöcke bis `flush` (statt einer Hüllbox, die bis zur ganzen Seite wuchs), F2 liest die Seite von der GPU zurück.
  F1: **8 Seiten, 128 MB CPU + 512 MB GPU** (vorher 512 + 512).
- `transferAtDock` rechnete `roadReach` über die ganze Karte bei *jedem* Entladen; jetzt einmal je `updateRoutes`, erst
  beim ersten Entladen. Kerning-Paare im Font gecacht.

**Wartbarkeit**
- `aiCommands` (≈ 900 Zeilen, ein Dutzend Lambdas über zwanzig geteilte Locals) ist `AiRound`: Member, Methoden, je Phase
  eine Methode, `run()`. Mechanisch, gleiche Namen und Reihenfolge.
- `game_hud.cpp` (1929 Zeilen) → `game_input`, `game_debug`, `game_saves`, `game_settings`, `game_ship_panel` + Rest;
  `game.cpp` (1275) → `game_render`, `game_session` + Rest. Reine Dateiaufteilung, `Game` bleibt eine Klasse.
- `tests/sim_tests.cpp` (12 416 Zeilen) → 13 Themendateien + `test_common.h` (Helfer) + `test_main.cpp`, per Skript.

**Build**
- `build-win.cmd release` lief *ohne* Tests (kein Test-Preset, `2>nul` verschluckte es). Test-Presets für Release, Fehler
  werden weitergereicht, CMake/Ninja ohne festen CLion-Pfad.
- CI (`.github/workflows/ci.yml`): MSVC mit `/WX`, Linux-GCC, TSan. **Noch nie gelaufen** — lokal nicht prüfbar.
- `NEULAND_WERROR`; der volle `/WX`-Neubau fand eine Warnung, die inkrementell nie auffiel (`logistics.cpp`).
- `-ffp-contract=off` für GCC/Clang (Mapgen rechnet in f32; FMA auf aarch64 bräche den Golden-Hash). stb auf Commit
  gepinnt (Tarball + SHA256), ctest-Timeout 30 min.

## Messwerte

| | vorher | nachher |
|---|---|---|
| `sim_headless --minutes 40` | `12a032474eb55236` | `12a032474eb55236` |
| `sim_headless --map islands_512 --minutes 20` | `29adf3155b40a613` | `29adf3155b40a613` |
| Tests / Assertions (vor dem Aufteilen) | 286 / 326 286 | 286 / 326 286 |
| Atlas-Speicher (8 Stufen) | 512 MB CPU + 512 MB GPU | 128 MB CPU + 512 MB GPU |

Referenz-Hashes und Golden-Hash der Tests unverändert — keiner der Umbauten berührt die Sim-Rechnung.

## Stolpersteine

- Der Test für `SetTrade` rechnete selbst falsch: `-(INT_MIN + 1) - 1` ist `INT_MAX - 1`, nicht `INT_MAX`.
- `setScenario` veröffentlicht jetzt (wie jede mutierende Host-Methode); der Replay-Ursprung einer Szenario-Anfrage kommt
  damit aus einem frischen Snapshot — der alte konnte nach einem übersprungenen Publish einen Fehlalarm „ABWEICHUNG" geben.

## Offen

- Kein eigener `RouteEditor`/`WorldRenderer` als Klasse — nur die Dateien sind getrennt.
- Aus dem Review, nicht umgesetzt: Karren erkennen eine wiederverwendete Quelle nur über `sourceOrigin` (ABA);
  `worldHash` erfasst Free-List/`next` nicht; `dpiScale` bei gebrochenen Skalierungen nicht gerastert; UTF-8-Profilpfade
  unter MSVC; `verifyReplay` hält `mx_` während des Hashens.
