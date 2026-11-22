# Devlog 014 — M9: Polish & Balancing (+ Handelsroute, Save-Slots)

**Datum:** 2026-08-28 · **Stand:** Wasser animiert im Shader, Küstenschaum, Bau-Feedback, Minimap, Edge-Scroll,
Hotkey-Übersicht, Atlas-Prewarm; dazu die vier nachgeforderten Punkte Handelsroute (Auto-Pendeln), Spielstand-Slots +
Autosave, Rechtsklick auf Kontor/Anleger, Umlaute überall. Balancing über `sim_headless --report` nachgezogen: die Demo
hält 100 Bürger stabil. 72/72 Tests, ASan-Läufe sauber. Damit sind M0–M9 abgeschlossen.

## Anlass

M9 aus PLAN.md plus die offenen Punkte, die der User alle mitnehmen wollte — die Handelsroute als größter Posten hebt
das „keine Handelsrouten" des ursprünglichen POC-Umfangs bewusst auf.

## Was entstand

### Rendering
- **Zweite Pipeline im SpriteBatch:** `SpriteInstance::flags` (`kFlagWater`), Runs brechen auch bei Pipeline-Wechsel,
  `render()` bindet `pipelines_[flags & 1]` und pusht die Vertex-Uniforms nach jedem Wechsel neu; nur die
  Wasser-Pipeline bekommt Fragment-Uniforms (`register(b0, space3)`: Kamera-Ursprung, Zeit, Scale). Wasser-Tiles liegen
  in einem eigenen Tiefenband `kWaterDepth = kGroundDepth − 0.5` ⇒ **ein** Run für alles Wasser statt eines
  Pipeline-Wechsels je Küstenübergang. Fehlt der Shader, maskiert `flagMask_` das Flag und Wasser bleibt statisch.
- **`water.frag.hlsl`:** Welt-Pixel aus `SV_Position`, zwei Sinuswellen entlang der Rauten-Diagonalen + langsame
  Drift, Helligkeit ±10 %, Glanz `pow(saturate(wave − 0,9), 2)` nur innerhalb der Raute (Alpha). Zeit als
  `fmod(t, 16)` mit Frequenzen als Vielfache von 2π/16 ⇒ nahtloser Wrap. Bewusst **keine UV-Verschiebung**: die
  Wasser-Raute hat transparente Ecken, verschobene UVs öffnen flackernde Nähte zwischen Nachbartiles.
- **Küstenschaum** als vier Richtungs-Sprites `tiles/foam_{px,nx,py,ny}` (wie die Straßenarme) an Kanten zu
  Land-4-Nachbarn, Alpha pulsiert mit Zeit und Tile-Phase; der Kartenrand zählt nicht (`nearLand` bewusst nicht benutzt).
- Status-Icons 24 px statt 32, schweben ±2 px.

### Feedback & Bedienung
- **Bau-/Abriss-Feedback** (`Game::buildFeedback`): neu eingereihte Commands werden gegen die Welt geprüft — Fehler ⇒
  Toast mit `placeErrorName` (einmal je Klick, z. B. „Untergrund ungeeignet"), Erfolg ⇒ Blitz auf dem Footprint
  (`effects_`, 0,45 s, weiß bzw. rot beim Abriss). „Kein Seeweg zum Ziel" als Toast, wenn `Ship::noPath` kippt.
- **Minimap** unten in der Seitenleiste (`HudLayout::minimap`, Content schrumpft): `game/minimap.*` baut alle 2 s ein
  160×160-Bitmap (Terrain, Gebäude, Kontor gold) in einen eigenen 256²-`SpriteAtlas`; neu dafür
  `SpriteAtlas::update(region, bitmap)`. Pro Frame darüber: Kontore, Schiffe, Kamera-Raute (Viewport-Ecken →
  Tile-Raum, gepunktet), aktive Routen als Linie. Klick/Ziehen = `centerOn`. Top-Down statt Iso — lesbarer.
- **Edge-Scroll** (24 lp Rand des freien Viewports, nur mit Mausfokus, nicht beim Drag), **Hotkey-Übersicht** (H oder
  „?" in der Top-Bar), **Overlay-Modus im Hud** (`beginOverlay`: alle Tiefenbänder +10, Tooltips +20) für schwebende
  Panels über der Seitenleiste.
- **Spielstand-Panel:** Quick / Slot 1–3 / Autosave mit `data::saveInfo` (Tick + Uhrzeit, „leer", Fehlertext), Buttons
  Speichern/Laden je Zeile; Autosave alle 5 Spielminuten an der Tick-Grenze (`requestSave`).
- **Rechtsklick auf Kontor/Anleger** fährt zum Anleger der Insel (`sim::islandPier`, ersetzt zwei Suchschleifen).
- **Atlas-Prewarm:** `SpriteLibrary::prewarmStep(scale)` rastert einen fehlenden Sprite je Aufruf; `prepare()` ruft
  ihn einmal pro Frame für Zoom ±1 — 74 Sprites ≈ 1,2 s, unsichtbar.

### Handelsroute (Sim)
- `Ship::route` (`TradeRoute{active, stops[2]{island, goods ±}, next, timer}`), `sim/route.*`: `islandPier`,
  `transferAtDock` (gemeinsame Klammer mit dem manuellen `Transfer`), `validateRoute` (Schiff, zwei verschiedene
  besiedelte Inseln mit Anleger, Waren gültig, Menge ≠ 0 und ≤ Laderaum, je Ware ein Eintrag), `updateRoutes` nach
  `updateShips`: am Zielstop erst entladen, dann bis Zielmenge auffüllen, Liegezeit 20 Ticks, dann `orderMove` zum
  anderen Anleger; kein Weg ⇒ Retry nach 50 Ticks; Insel ohne Anleger ⇒ Route stoppt.
- Commands `SetRoute` (Validierung, `next` = Stop, an dem das Schiff gerade liegt) und `ClearRoute`; `MoveShip` und
  `FoundKontor` deaktivieren die Route, die Konfiguration bleibt. Hash und Save (Version 2) enthalten die Route.
- Zeitleisten-Schritt `route` — `demo.json` ersetzt die vier skriptierten Handelsfahrten durch eine Route ab Tick 4500.
- HUD: Abschnitt „Handelsroute" im Info-Tab des Schiffs (Stops rotieren durch besiedelte Inseln, je Ware –/Laden/
  Entladen pro Stop, Menge 10/25/50, Starten/Stoppen/Löschen, Gültigkeitsgrund als graue Zeile); `shipInfoLines` zeigt
  „Route: A ⇄ B · nächster Stop".

### Umlaute & Werkzeuge
- JSON-Namen (Straße, Holzfäller, Mühle, Bäckerei, Bürger) und Sim-Strings (Gebäudetyp, außerhalb, Küste, Rückweg,
  Fährt, Keine Straße); `core/log.cpp` setzt die Windows-Konsole auf UTF-8. Der alte ASCII-Test prüft jetzt gültiges
  UTF-8 + `asciiFold`.
- `sim_headless`: CSV-Spalten `houses,working,idle`, `--report` (Minutentabelle), Szenarien `start.json` und
  `bis_buerger.json`. CMake-Preset `windows-msvc-asan` (nur `sim_tests`/`sim_headless`; die ASan-Runtime-DLL muss neben
  den Exes liegen bzw. per vcvars im PATH sein).

## Balancing — was der Report gezeigt hat

Ausgang (M8-Stand, Demo 30 min): Bürgerzahl pendelte ab Minute 15 zwischen 95 und 50, Bürgerhäuser „0 versorgt" trotz
Nahrung im Lager. Vier Ursachen, nacheinander gefunden:

1. **Einwohner-Karren** (Kapazität 2, Vorrat 4) schaffte die ~8 Waren/min eines 25-Personen-Hauses nicht ⇒
   `walkerCapacity` 4, `houseBuffer` 6.
2. **Skriptierte Handelsfahrten** endeten bei Minute 23, danach kein Alkohol/Tabak ⇒ Demo nutzt jetzt die Handelsroute.
3. **Insel B lieferte 4/min** (Tabak 2 + Alkohol 2), 100 Bürger brauchen 5; **Wolle 6/min** gegen 8 Stoffbedarf ⇒
   Tabak-/Zuckerfarm 300 → 200 Ticks, Schaffarm 100 → 60, Weberei 80 → 60; Getreidefarm 300 → 150 (Getreide war der
   Nahrungs-Flaschenhals: 12 Felder → 1 Getreide/30 s ⇒ nur 4 Brot/min), Fischer 300 → 240.
4. **Ein Verarbeiter-Karren** mit Kapazität 2 hielt die Weberei bei 60-Tick-Zyklen nicht aus (62 Wolle im Lager, 0 Stoff)
   ⇒ `cartCapacity` 4 global.

Ergebnis (`sim_headless --minutes 30 --report`): Siedler ab Minute 3, erster Bürger bei 9,5 min, **100 Bürger ab
Minute 14 durchgehend versorgt**, +308 Gold/min, Gold 8705 nach 30 min, alle Waren im Lager (Stoff 73, Tabak 21,
Nahrung 88), Hash stabil `32ee50c23f28b79a`. `bis_buerger.json` (ohne Seehandel) bleibt bei 60 Siedlern — der
Handelszwang hält. `start.json` (Startlayout) plateaut bei 32 Pionieren mit +49/min, bis der Spieler Stoff baut.

## Sichtprüfung

![Wasser mit Wellenbändern und Küstenschaum, kleinere Status-Icons](img/014-wasser-schaum.png)

![Minimap unten in der Seitenleiste: Inseln, Kontore gold, Schiff, Kamera-Raute; Info-Tab Schiff](img/014-minimap.png)

![Hotkey-Übersicht (H)](img/014-hilfe.png)

![Bau-Feedback: roter Ghost auf Wasser, Toast „Untergrund ungeeignet"](img/014-bau-feedback.png)

![Routen-Editor im Info-Tab (Stops), Schiff unterwegs, Route in der Minimap](img/014-route-editor.png)

![Spielstand-Panel mit Quick/Slots/Autosave](img/014-spielstaende.png)

## Messwerte

- Tests: **72** (6 neu: `islandPier`, Route ×5) + erweiterte Layout-/Minimap-Mathe; Demo-Test prüft jetzt „Route aktiv".
- Headless: 16,7 k Ticks/s (Debug); unter ASan 10 k Ticks/s, 60 Spielminuten ohne Befund, `sim_tests` unter ASan
  72/72 ohne Sanitizer-Meldung.
- Stabilität: `neuland.exe --demo --speed 4 --novsync` 66 Minuten Echtzeit (davon ~17 aktiv, dann Standby des Rechners —
  das Spiel lief danach weiter und reagierte): 39 000 Ticks = 65 Spielminuten, 13 Autosaves (`autosave.sav`, 33 KB),
  **0 WRN / 0 ERR**, Private Bytes konstant 625–627 MB über die gesamte Laufzeit (Working Set 382–405 MB, im Standby
  auf 20–33 MB getrimmt), kein Crash. ASan (MSVC, `neuland_core`/Tests/Headless): 72/72 Tests und 60 Spielminuten
  Headless ohne Befund.

## Stolpersteine

- ASan-Preset: `CMAKE_CXX_FLAGS` überschreibt die MSVC-Defaults (`/EHsc` fiel weg ⇒ doctest verlangt Exceptions), und
  `/RTC1` aus `CMAKE_CXX_FLAGS_DEBUG` ist mit `/fsanitize=address` inkompatibel — beide Variablen im Preset explizit
  gesetzt. Die Exes brauchen `clang_rt.asan_dynamic-x86_64.dll` aus dem MSVC-Toolset im PATH.
- Overlay-Panels (Hilfe, Spielstände) lagen anfangs im Tooltip-Band, ihre Buttons darunter unsichtbar ⇒ Overlay-Modus
  mit Band-Offset statt Sonder-Layern.
- Perl-Einzeiler mit mehreren gleichen Zeilen ersetzten auch die falsche Stelle (Umlade-Tabelle) — Fix per Edit.
- Der Save/Load-Routentest erwartete nach 400 Ticks genau eine Lieferung; das Schiff schaffte zwei (`>= 50`).
- Screenshot-Klicks auf Tabs: das HUD skaliert mit 1,25 (Display), Koordinaten entsprechend (Memory-Notiz).
