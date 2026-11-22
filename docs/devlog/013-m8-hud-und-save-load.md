# Devlog 013 — M8: Eigenes HUD & Save/Load

**Datum:** 2026-08-28 · **Stand:** Das Spiel wird komplett über ein eigenes Sprite-HUD bedient (obere Leiste +
rechte Seitenleiste mit Tabs Bauen/Lager/Stadt/Info), Text kommt aus einer TTF (Inter) im eigenen Glyph-Atlas, ImGui
zeigt nur noch ein Debug-Panel hinter F1; Spielstände werden binär mit Prüfsumme gespeichert (F5/F9), Pause/Tempo
1×/2×/4×. 66/66 Tests grün.

## Anlass

M8 aus PLAN.md. Entscheidungen des Users: Stil des Vorbilds mit rechter Seitenleiste, Font Inter, alte ImGui-Panels raus und
ein einziges Debug-Panel hinter F1; **nachgereicht:** Spielstände sollen binär sein, damit man Werte nicht einfach
editieren kann.

## Was entstand

### Save/Load (`src/data/save.h/.cpp`, Teil von `neuland_core`)

- **Dokument-Ebene** `worldToJson` / `worldFromJson`: kompletter `sim::World`-Zustand. Def-Verweise als **String-IDs**
  (`BuildingDef::id`, Waren-IDs, `ShipDef::id`, `Tier::id`), Enums als Namen (`working`, `to_source`, `docked` …),
  Terrain als RLE-Triple (Name, Insel, Lauflänge — die Karte ist meist Wasser), Inseln **mit** Metadaten (Name, BBox,
  Fruchtbarkeit, Landtiles), Gebäude dicht nach Handle inklusive toter Slots (`{"next": n}`) und `freeHead`, Karren und
  Schiffe 1:1 (Pfad, `pathIdx`, Festkomma-Position, Laderaum), `tick/money/moneyAcc/taxRate`. `Tile::building` wird
  beim Laden aus den Footprints neu gestempelt. Baut in eine lokale World und tauscht erst bei Erfolg.
- **Selbstprüfung:** der Header trägt den `worldHash`; nach dem Einlesen muss der Hash der geladenen Welt stimmen,
  sonst `LoadError::HashMismatch`. Jede vergessene Größe wäre so sofort aufgefallen — beim Schreiben der
  Serialisierung fiel keine an (der Round-Trip-Test lief auf Anhieb).
- **Datei-Ebene binär** (`encodeSave`/`decodeSave`): `NEULANDS` (8 Byte) + Version u32 + Payload-Größe u64 + FNV-1a-
  Prüfsumme u64 + **CBOR** (`nlohmann::json::to_cbor`). Kein Klartext; ein gekipptes Byte ⇒ `Checksum`, falsches
  Magic/Version ⇒ eigene Fehler. Endung `.sav`, Pfad `paths::save("quick.sav")` (`%APPDATA%\neuland\saves\`).
- `LoadError { None, FileNotFound, Parse, BadMagic, Version, UnknownId, Corrupt, Checksum, HashMismatch }` mit
  Klartext-Namen fürs HUD.
- `Game`: F5 setzt `pendingSave_`, gespeichert wird in `frame()` **nach** dem Tick-Block (Commands leer); F9 lädt
  sofort, setzt Auswahl/Baumodus zurück, übernimmt Kamera, Lager-Insel, Tempo und `demoActive` aus `SaveMeta`
  (die Zeitleiste läuft weiter, Ticks sind absolut). Toast in der oberen Leiste. `--load <datei>` beim Start.
  `sim_headless --save/--load` für den Headless-Round-Trip.

### HUD (`src/ui/hud.*`, `src/game/game_hud.cpp`)

- **Immediate-Mode** statt „Retained" (Abweichung zu PLAN): die alten Panels waren schon IM-Funktionen mit
  Action-Structs, der Inhalt ändert sich jeden Tick, es gibt kein Texteingabe-Widget. `ui::Hud` hält nur hot/active-Id,
  Maus-Flanken, Scroll-Offsets, Tooltip. Widgets: 9-Slice-Panel, Button/Icon-Button, Tab-Leiste, Label (ellipsiert,
  Umbruch), Header, Fortschrittsbalken, Slider (feuert beim Loslassen — `SetTax`-Semantik), Raster-Zelle mit
  Hotkey-Badge, wählbare Zeile, Tooltip, Scrollbereich.
- **Tiefenbänder** ab `2e6` (Welt endet bei `1e6`): PanelBg/Frame/Icon/Text/Tooltip — alle Texte liegen in einem Band,
  damit Panel-Atlas und Font-Textur nicht pro Widget wechseln. Ergebnis: **6 Draw-Calls für den ganzen Frame**
  (Welt + HUD), siehe Debug-Panel unten.
- **Eingabe:** `Game::event` fragt zuerst das HUD (`onMouseDown/Up/Wheel`, Capture je Maustaste: ein Druck auf dem HUD
  bleibt beim HUD, ein Welt-Drag bleibt in der Welt; ein Bau-Drag, der über der Leiste endet, setzt nichts);
  `mouseOnUi()` ersetzt alle `WantCaptureMouse`-Stellen. Tastatur fängt das HUD nie — damit ist das alte
  Hotkey-Schlucken durch `NavEnableKeyboard` erledigt (Flag entfernt).
- **Clip-Stack im SpriteBatch:** `SpriteInstance` bekam `clip` (56 Byte, Pitch = sizeof, Shader unverändert), Runs
  brechen bei Textur- **oder** Clip-Wechsel, `render()` setzt `SDL_SetGPUScissor`. Weltcode pusht nie ⇒ dessen
  Draw-Calls bleiben; die Seitenleiste scrollt per Rad (Inhaltshöhe aus dem vorigen Frame, wie ImGui).
- **Font** `gfx::Font`: stb_truetype (Implementierung in `stb_impl.cpp`), Glyphen lazy je (px, Codepoint) als
  premultiplied Weiß in einen eigenen `SpriteAtlas` (1024², Padding 1), Kerning aus der Schrift, ganzzahlige
  Platzierung ⇒ texelgenau. Größen 12/14/18 logische px × HUD-Skalierung. Inter Regular + SemiBold (OFL) unter
  `assets/fonts/`.
- **SDL-freie Helfer**, in `sim_tests` mitgeprüft: `core/utf8.h` (`utf8Next`, `asciiFold`), `ui/ui_layout.h`
  (`computeLayout`, `nineSliceRects`, `gridCellRect`, `sliderValue/KnobX`, `clampToScreen`), `ui/info_model.*`
  (Textzeilen mit Ton für Gebäude, Datenblatt, Schiff, Insel, Platzierung; `stockSummary`, `clockText`) — die
  bisher in vier ImGui-Dateien verteilte Textlogik liegt jetzt an einer Stelle, das Debug-Panel zeigt dieselben
  Zeilen per `asciiFold`.
- **Layout:** Sidebar 300 lp rechts über die volle Höhe, Top-Bar 36 lp, alles über `lp() = round(logisch × uiScale)`;
  `uiScale` = Display-Skalierung oder `--uiscale`. Kamera-Zentrierung (`Game::centerOn`) zielt auf die Mitte des
  **freien** Viewports. Tabs: Bauen (Raster je Kategorie, Badges 1–9 aus `menuOrder`, Tooltip-Datenblatt, Aktionen,
  Modus + Platzierungs-Feedback), Lager (Inselwahl ≥ 2 besiedelt, Kapazität, aktiv/wartend, Icon/Bestand/Balken),
  Stadt (Gold, Steuern/Unterhalt, je Stufe Häuser/versorgt/Einwohner + Slider 0–200 in Zehnern), Info (Gebäude mit
  Buttons Wald pflanzen/<Feld> anlegen/Abreißen/Schließen · Schiff mit Laderaum, Umladen +10/+50/−10/alle, Block
  „Unbesiedelte Insel" mit „Kontor gründen", Stopp/Zum Anleger/Schließen · sonst Insel unter der Maus, sticky).
  Auswahl ⇒ Info, Abwahl ⇒ zurück, Hotkeys 1–9/X ⇒ Bauen.
- **Pause/Tempo:** `App::setTimeScale` (Akkumulator × Tempo, Nachhol-Deckel 8 Ticks/Frame), Space, `,`/`.`, Buttons
  1×/2×/4×; „Pause" in der Uhr-Zeile. `--speed`, `--pause`.
- **Debug-Panel** (`ui/debug_panel.*`, F1, Default aus): FPS/Frametime, GPU/DPI/UI-Skalierung, Tick/Tempo, Kamera,
  sichtbare Tiles/Gebäude, Batch (Sprites, Draw-Calls, dropped), HUD-Widgets, Prepare-ms, SpriteLib/Font-Atlas,
  Tile/Insel/Gebäude unter der Maus, Modus/Platzierungstext, Tastenhilfe. `NoFocusOnAppearing | NoNavInputs`.
- **Assets:** 18 UI-SVGs (Panel, Inset, Button, Pixel, Knopf, 8 Icons, 4 Tab-Icons), 11 Waren-Icons
  (`assets/svg/goods/<id>.svg`, per Namenskonvention gefunden), Stufen-Icons = Haus-Sprites der Stufe.

## Sichtprüfung (1280×720, Display-Skalierung 1,25 — Sidebar 375 px)

![Info-Tab mit Kontor: Umlaute, Bauradius/Lager, Karren-Liste, Buttons](img/013-hud-kontor.png)

![Bauen-Tab: Raster je Kategorie mit Hotkey-Badges, Tooltip-Datenblatt „Markthaus"](img/013-bauen-tooltip.png)

![Schiff am Anleger: Laderaum-Slots mit Waren-Icons, Tabelle „Umladen – Nordland"](img/013-schiff-umladen.png)

![Schiff vor Suedgold: Block „Unbesiedelte Insel" mit Materialliste (grün) und „Kontor gründen"](img/013-kontor-gruenden.png)

![Lager-Tab: Inselwahl Nordland/Suedgold, Betriebe aktiv/wartend, Bestand mit Füllbalken](img/013-lager.png)

![Stadt-Tab: Steuer-Slider je Stufe, Zuzugs-/Abwanderungsgrenzen](img/013-stadt.png)

![F9: Toast „Geladen: Tick 1572", Uhr springt auf 02:38](img/013-geladen.png)

![1920×1080 mit `--uiscale 2` (4K-Simulation): identisches Layout, doppelt so groß, Text scharf](img/013-uiscale2.png)

![Debug-Panel (F1): 1540 Sprites in 6 Draw-Calls, 12 HUD-Widgets, 122 Glyphen, Prepare 1,3 ms](img/013-debug-panel.png)

## Messwerte

- **Draw-Calls:** 6 für Welt + HUD (Info-Tab offen), 1540 Sprites, Prepare 1,28 ms, 165 fps (Debug-Build, D3D12).
  Font-Atlas: 122 Glyphen auf einer 1024²-Seite (12/14/18 px × 1,25).
- **Save/Load headless:** `sim_headless --minutes 10 --save a.sav` → 33 KB, Hash `fc1dbd40451f285d`; `--load a.sav
  --ticks 0` liefert denselben Hash; `--load a.sav --minutes 15` endet bei `10b8b456b5fcc68c` = Hash des durchgehenden
  25-Minuten-Laufs (Zeitleiste läuft nach dem Laden nahtlos weiter). Quick-Save im Spiel bei Tick 1572: 24 KB.
- **Tests:** 66 (8 neu): `save: round-trip auf der echten karte` (Demo bis Tick 1700 mit fahrendem Schiff und
  Abriss ⇒ Free-List; Hash gleich, `freeHead`/`Tile::building` gleich; 600 Ticks weiter mit Zeitleiste ⇒ gleich, Kontor
  B bekommt in beiden Welten denselben Handle; Binär-Container: Manipulation ⇒ `Checksum`, Magic/Version) · `save:
  schiff auf halbem pfad` · `save: version, magic, unbekannte ids und manipulation werden abgelehnt` (15 Fälle, Ziel-
  World bleibt unverändert; manipuliertes `money`/`taxRate`/`residents` ⇒ `HashMismatch`) · `save: datei schreiben und
  lesen (binaer, kein klartext)` · `utf8: dekoder und ascii-faltung` · `hud: layout` (720p@1, 4K@2, ganzzahlig bei
  1,25/1,5/1,75, schmales Fenster) · `hud: 9-slice, raster, slider, clamp` · `hud: textmodell aus den echten defs`.

## Stolpersteine

- `canFoundKontor` auf dem Kontor-Tile meldet „belegt", nicht „besiedelt" (`canPlace` läuft vor `IslandSettled`, wie in
  Devlog 012 notiert) — Testerwartung angepasst.
- Perl-Mehrzeilen-Ersetzungen mit `{}` im Ersatztext und große Bash-Heredocs (> ~150 Zeilen) scheitern weiterhin —
  Testblöcke per Write ins Scratchpad und `cat >>`.
- Die Screenshot-Klicks auf die Tab-Leiste trafen zunächst „Stadt" statt „Lager": das HUD skaliert mit der
  Display-Skalierung (hier 1,25 ⇒ Sidebar 375 statt 300 px). Tab-Mitten bei 1280×720@1,25: Bauen 958, Lager 1046,
  Stadt 1135, Info 1225 (y 29). F1 ist jetzt standardmäßig aus — kein `{F1}` vor dem Klick mehr nötig.
- `SpriteInstance` von 48 auf 56 Byte: Shader liest nur die ersten 36 Byte über `offsetof`, der Pitch ist `sizeof` —
  keine Shader-Änderung, `static_assert` angepasst.
- Slider-Wert während des Ziehens: die Welt ändert `taxRate` erst nach `SetTax` (nächster Tick). Der Tab hält eine
  UI-Kopie und synchronisiert sie nur, wenn sich der Weltwert ändert — sonst springt der Knopf beim Ziehen zurück.
