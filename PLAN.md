# neuland — Entwicklungsplan

Neuland: Aufbauspiel-Proof-of-Concept mit eigener Engine. C++20, SDL3 + SDL_GPU (Vulkan/D3D12),
alle Sprites als SVG (Laufzeit-Rasterisierung), Windows + Linux, Single Binary.

Ziel-Spielschleife des POC: Insel besiedeln → Produktionsketten → Bevölkerungsaufstieg →
**zweite Insel mit Handelszwang** → manueller Seehandel per Schiff → Kontor auf Insel B gründen.

**Bewusst nicht im POC:** fremde Händler/Piraten, Kampf, Feuer/Seuche, Diplomatie, Fog-of-War,
stufenloser Zoom, KI-Gegner, Multiplayer, Packaging.
*(Nachgezogen: automatische Handelsrouten kamen in M9 dazu, Ton in M10, Einstellungen in M11.
KI-Gegner und Multiplayer bleiben außerhalb des POC, sind aber ab M12 als Ausbaustufe geplant —
Entwurf in [THREADING.md](THREADING.md).)*

---

## Architektur-Grundsätze

1. **Sim ist headless.** `src/sim` + `src/data` + `src/core` (= Target `neuland_core`) includen kein SDL
   und nichts aus `gfx/platform/ui`. Alles darin läuft in Tests und im CLI-Tool `sim_headless`.
2. **Sim ist deterministisch.** Fixed Tick 10 Hz, eigener RNG (`core/rng.h`, SplitMix64),
   kein `Date.now()`-Äquivalent, keine Float-Reihenfolge-Abhängigkeit über Plattformen.
   Determinismus wird per `terrainHash`/World-Hash getestet.
3. **Spieler-Input nur über Commands.** Alle Aktionen (`PlaceBuilding`, `Demolish`, `PlantForest`, `SetTax`,
   `MoveShip`, `Transfer`, `FoundKontor`) sind Structs in einer Queue, angewendet am Tick-Anfang
   → Replay-fähig, testbar, später netzwerkfähig.
   Seit M12 trägt jeder Command einen Absender — nicht als Feld je Alternative, sondern als Hülle
   `PlayerCommand{player, cmd}`; sie nimmt in M16 zusätzlich Slot und Sequenz der Lockstep-Ordnung auf.
   Gegner-KI und Netzwerkspieler nutzen denselben Weg, siehe [THREADING.md](THREADING.md).
4. **Lager ist pro (Insel, Spieler)** — die Insel-Hälfte von Anfang an, die Spieler-Hälfte seit M12.
   Jedes Gebäude kennt seine Insel *und* seinen Besitzer; Produktion/Verbrauch laufen gegen
   `World::city(island, player)` (`IslandCity`: eigenes Lager, eigene Steuersätze, eigenes Kontor).
   Mehrere Parteien dürfen dieselbe Insel besiedeln und teilen sich nichts außer dem Boden.
   (Der teuerste nachträgliche Refactor — deshalb war die Insel-Hälfte eine Tag-1-Regel.)
5. **Alles Balancing ist Daten.** Gebäude, Waren, Bevölkerungsstufen, Bedürfnisse, Inseln liegen in
   `assets/defs/*.json` — Ändern ohne Rebuild.
6. **SVG-Assets, Atlas zur Laufzeit.** Sprites werden pro (Zoomstufe × DPI) exakt pixelgenau
   gerastert (plutosvg) und in 4096²-Atlanten gepackt, mit Disk-Cache. Zoomstufen sind Vielfache
   von 0,25, damit Tile-Geometrie bei DPI 1.0/1.25/1.5/1.75/2.0 ganzzahlig bleibt (keine Nähte).

## Modul-Layout

```
src/core      Typen, Math (Vec2/IVec2/Rect), Log, Hash (FNV-1a), RNG        — keine Abhängigkeiten
src/sim       World, Tile, Island, MapGen, ab M3: Buildings, Production,
              Population, Economy, Ship, Pathfind, Commands, Tick,
              ab M13: Snapshot (was die Leser sehen)                        — nur core
src/data      JSON-Defs → Structs (goods, islands, buildings, ...), Save/Load — core + nlohmann
src/platform  App-Loop (10-Hz-Accumulator + freies Rendering), Fenster,
              Input, Pfade, ImGui-Integration                               — SDL
src/gfx       GpuDevice, Shader-Loader, Szene-Renderer (Netze, Schatten), fürs HUD:
              SVG-Rasterizer (plutosvg), Atlas, SpriteLibrary, SpriteBatch   — SDL_GPU
src/game      Game (IGame-Impl), BuildMode, Picking, Karren-/Schiff-Renderer,
              HUD-Aufbau (game_hud.cpp), Quick-Save/-Load, SimHost (einziger
              Besitzer der Welt, ab M13)                                    — alles darüber
src/ui        Sprite-HUD (hud, ui_layout, info_model), ein ImGui-Debug-Panel (F1)
src/audio     Device/Voices (SDL_AudioStream), OGG (stb_vorbis), Musik-Playlist,
              Soundscape (Blick -> Layer-Pegel, SDL-frei und getestet)      — SDL_Audio
```

Targets: `neuland` (Spiel) · `neuland_core` (Lib) · `sim_tests` (doctest) · `sim_headless` (Balancing-CLI, ab M4).

## Werkzeuge / Build

- CMake ≥ 3.24 + Ninja, Presets: `windows-msvc-{debug,release}`, `linux-gcc-{debug,release}`, `linux-clang-asan`
- Alle Deps per FetchContent, statisch: SDL3 3.4.22, Dear ImGui 1.93.1, plutosvg 0.0.8/plutovg 1.3.3, nlohmann/json 3.12, doctest 2.5.3, stb
- Windows-Build ohne CLion: `tools\build-win.cmd [debug|release]`
- Browser (M24): Emscripten 7.0.5, `tools\build-web.cmd [debug|release] [test]`, Presets `web-{debug,release}`
- Shader: HLSL → dxc → SPIR-V + DXIL, daraus mit tint WGSL für den Browser; Blobs eingecheckt in `shaders/compiled/`.
  **Windows-SDK-dxc kann kein SPIR-V** → GitHub-Release des DirectXShaderCompiler verwenden
  (`tools/dxc/` gitignored oder `H:\DEV\tools\dxc`, Suchpfade siehe `cmake/Shaders.cmake`; CMake
  filtert `Windows Kits` und macht einen SPIR-V-Probe-Compile, sonst Blobs).
- **Smart App Control (Win 11)** blockiert frisch gebaute unsignierte EXEs — für die Entwicklung aus.

---

## Meilensteine

### ✅ M0 — Gerüst & Fenster (fertig)

Fenster + SDL_GPU-Device (D3D12/Vulkan), Main-Loop mit fixem 10-Hz-Sim-Tick (Accumulator) und
freiem Rendering, ImGui (SDL3+SDLGPU3-Backend), Debug-Overlay (FPS, Frametime-Graph, Backend,
DPI), Log/Math/Typen, leere Sim, doctest-Gerüst, CMake-Presets, `build-win.cmd`.

### ✅ M1 — SVG → Atlas → Sprite-Batcher, Iso-Kamera (fertig)

- `sprite.vert/frag.hlsl`: instanced Quads aus `SV_VertexID`, premultiplied-Alpha-Blend
- `gfx/SvgRasterizer` (Interface + plutosvg), `gfx/Atlas` (Shelf-Packer, Dirty-Rect-Upload),
  `gfx/SpriteLibrary` (Name→SVG, ein Atlas pro Scale, Disk-Cache: FNV(SVG)+Scale),
  `gfx/SpriteBatch` (Sortierung nach Tiefe, Runs pro Textur, Pixel-Snapping)
- `gfx/iso.h`: Tile↔Welt↔Screen, Kamera mit 8 Zoomstufen (0,5–3,0) × DPI, `zoomAt(Cursor)`
- Platzhalter-Tiles (Gras, Wasser, Tiefwasser, Strand, Wald, Berg, Cursor)
- Tests: Iso-Roundtrip, Ganzzahligkeit für alle Zoom×DPI, zoomAt-Invariante
- Gemessen: ~10k sichtbare Tiles, 1 Draw-Call, < 2 ms Prepare, 240 fps

### ✅ M2 — Karte mit zwei Inseln, Picking (fertig)

- `sim/world.h`: Tile {terrain, island, building}, Island {name, bbox, fertilityMask, kontor}
- `sim/mapgen`: Value-Noise (fBm) + Radial-Falloff, deterministisch (terrainHash-Test),
  Berge im Kern, Waldcluster, Beach-Ring, Flachwasser-Saum (3 Tiles, Multi-Source-BFS)
- `assets/defs/goods.json` (11 Waren, Fruchtbarkeits-Flag) + `islands.json`
  (Seed, 160×160, Nordland: Getreide+Wolle · Suedgold: Tabak+Zuckerrohr), `data/Defs`-Loader
- Picking Screen→Tile, Insel-Panel (Name, Terrain, Fruchtbarkeit, Status), `--overview`
- Tests: Defs-Parsing, Mapgen-Determinismus, Land↔Insel-Konsistenz, kein Insel-Randkontakt

### ✅ M3 — Bauen (fertig)

**Sichtbar:** Baumenü (ImGui), Gebäude mit Ghost-Vorschau (grün/rot) setzen, Straßen ziehen,
Abreißen. Kontor + Schiffsanleger stehen beim Start auf Nordland.

- `assets/defs/buildings.json`: id, name, footprint (w×h), sprite, category, cost
  (Geld/Holz/Werkzeug/Ziegel — aktiv ab M5), radius (Einzugsbereich), production (genutzt ab M4),
  terrain (bebaubar, Default Gras+Strand), coast, fertility, road/kontor/indestructible/buildable
- `sim::BuildingDef` (Plain-Struct in `sim/buildings.h`, Muster `IslandGenDef`) — von `data::Defs`
  befüllt (`loadBuildings`, Waren-IDs → Indizes). Sprite-Namen prüft `Game::init` (Defs ist headless).
  *Statt* einer eigenen `DefRegistry`.
- `sim/buildings`: `Building {def, island, origin, rot, alive, next}`; `World::buildings` (Slot 0
  reserviert, Free-List `freeHead`), `Tile::building` = Handle; `canPlace()` mit `PlaceError`
  (Terrain, belegt, Inseln gemischt, kein Land, Fruchtbarkeit, Küste, nicht baubar), `placeBuilding`,
  `demolish`, `placeStartKontor` (Beach+Wasser-Nachbar, nah an der BBox-Mitte, Fallback ohne Küste,
  Anleger auf Wasser-Nachbartile mit Insel des angrenzenden Landes), `isRoad`, `worldHash()`
- `sim/commands`: `std::variant<PlaceBuilding, Demolish>` (Demolish per Tile → replay-stabil),
  `applyCommands()` + `step(World&, BuildingDefs, span<Command>)` am Tick-Anfang. *Kein* `PlaceRoad`:
  Straße ist 1×1-Gebäudetyp, BuildMode emittiert pro Drag-Tile ein `PlaceBuilding`.
- `game/BuildMode`: Auswahl (Menü/Hotkeys 1–9), Ghost (premultiplied Tint `kGhostOk/kGhostBad`),
  Straßen-Drag als Manhattan-L, Abriss-Modus (X), Abbruch per Rechtsklick ohne Bewegung / Esc
- **Bauradius** (Nachschliff 2026-08-28, Devlog 007): `canPlace` verlangt für jede *baubare* Def einen
  lebenden Hub derselben Insel, in dessen `radius` der Footprint liegt (`PlaceError::OutOfReach`,
  `sim::inHubReach`, ein Radius für Bauen **und** Anbindung). Markthäuser müssen selbst im Radius stehen
  und erweitern ihn — der Bauradius wächst nur kettenweise. Kontor/Anleger (`buildable: false`) exempt.
  Ein Markthaus zählt nur **mit Straßenverbindung zum Kontor** (`roadReach` aktiviert Hubs entlang der
  BFS, `RoadScratch::hubActive`; Kette Kontor → Markthaus → Markthaus); inaktiv ⇒ kein Bauradius, keine
  Anbindung, kein Lager, Status `NoRoad`.
- **Auswahl + Gebäude-Panel** (Nachschliff): Linksklick ohne Baumodus → `Game::selected_` (Handle +
  Ursprung gegen Slot-Reuse), Fenster „Gebaeude" (`ui/building_panel`, auch vom Debug-Insel-Panel
  genutzt) mit Abreissen/Schliessen. **Radius-Overlay**: Tile-Maske pro Frame, flache Raute
  `ui/tile_overlay` bei `gfx::overlayDepth` (= Boden, unter Gebäuden/Bäumen), Hub blau, Rohstoff-Radius
  gelb, gezählte Rohstoff-Tiles per Terrain-Tint grün; im Baumodus Bauradius aller Hubs + Ghost-Radius
- Startzustand: Kontor bei Nordland 68/33 + Anleger; Kamera startet auf dem Kontor; `--demo` reiht eine
  Demo-Siedlung als Commands ein
- SVGs (`assets/svg/buildings/`): kontor 3×3 (192×160), 9× 2×2 (128×112), road_base + Halbarme
  road_px/nx/py/ny (Kompositing statt 16 Varianten), pier (64×48)
- Iso-Tiefe für Mehr-Tile-Gebäude: **Streifen** statt Skalar — Sprite in (w+h) Streifen à 32 Welt-px,
  Tiefe je Streifen = max(tx+ty) der Footprint-Tiles in den überdeckten Spalten + 0.5
  (`gfx/iso.h: footprintAnchor/footprintStripDepth`, `gfx/footprint_draw.h`). Ein Skalar sortiert
  hohe Nachbar-Tiles (Wald) an den Flanken falsch.
- Tests: Defs-Parsing, canPlace-Fälle (synthetische Welt), Demolish/Free-List, Startkontor,
  Command-Replay (gleiche Liste ⇒ gleicher `worldHash`, vertauschte Reihenfolge ⇒ anders,
  Teil-Straße), Footprint-Anker/Streifen-Tiefen
- **Abnahme:** 2×2/3×3-Gebäude sortieren korrekt vor/hinter Terrain und einander; Abriss sauber.

**Ist-Stand (2026-08-28):** Code komplett, Build (MSVC /W4) warnungsfrei, ctest grün. Sichtprüfung
(Sortierung 2×2/3×3 gegen Wald und untereinander, Straßen-Kompositing) mit den M4-Screenshots in
Devlog 005 bestätigt. **Windows Smart App Control** blockiert frisch gelinkte EXEs für einige Minuten.

### ✅ M4 — Sim-Core: Produktion & Insellager (fertig)

**Sichtbar:** Lagerbestand pro Insel steigt live (Lager-Panel), Gebäude zeigen Aktiv/Idle mit Grund
(Icon + Insel-Panel), Marktkarren fährt kosmetisch Gebäude→Kontor.

- Tick-Reihenfolge in `sim::step`: Commands → Produktion → Karren → Bevölkerung → Wirtschaft (M5) → Schiffe (M6) → tick++
- `Island::stock` (`array<i32, kMaxGoods=32>`), Kapazität = Summe `storage` der Hubs (`islandCapacity`);
  `startStock` aus `islands.json`
- Produktion (`sim/production.h`): Zyklus mit `cycleTicks`, Inputs am Zyklusstart aus dem eigenen
  Eingangspuffer, Output am Ende in den eigenen Ausgangspuffer (voll ⇒ `StorageFull`); Status
  `Working/NotConnected/NoRoad/NoResource/MissingInput/StorageFull` pro Gebäude. Das Insel-Lager füllen/leeren
  nur Karren (Pull-Logistik, unten); M5-Häuser konsumieren aus dem Insel-Lager
- Anbindung: Hub (`hub: true`, `radius`) derselben Insel im Rechteck-Chebyshev-Abstand **und**
  Straßenzugang (`sim/roads.h`: BFS über Straßen-Tiles von Hub-Nachbarn, Status `NoRoad`) —
  beides **on-the-fly pro Tick** (kein Zustand, robust für M7 `FoundKontor`)
- Rohstoffbindung mit **Effizienz**: `resource { terrain[], buildings[], radius, tiles }` →
  `Building::efficiency` (%, **pro Tick** aus der Tile-Zahl im Radius; Holzfäller Wald 20 Tiles / r3, Fischer
  Wasser 12 / r3, Getreidefarm 12 Getreidefelder / r3, Schaffarm 12 Weiden / r3); `progress` zählt in
  Hundertsteln (`kProgressScale`), `+= efficiency` pro Tick. **Felder/Weiden** sind flache 1×1-Defs
  (`field`, `for`), nur im Radius ihres Hofs baubar (`NoResourceOwner`), Mal-Drag im BuildMode; **Wald
  pflanzen** per Command `PlantForest` (Gras → Wald im Radius eines Holzfällers), Devlog 009.
- Ketten: Holzfäller→Holz · Fischer→Nahrung · Getreidefarm→Getreide→Mühle→Mehl→Bäckerei→Nahrung ·
  Schaffarm→Wolle→Weberei→Stoff (Werte in `buildings.json`)
- `sim_headless` (`src/tools/`): Szenario (`assets/scenarios/*.json` → `Defs::loadScenario` →
  `sim::buildSettlement`), N Ticks, Lagertabelle, Status-Histogramm, CSV, `worldHash`
- **Pull-Logistik** (Umbau 2026-08-28, Devlog 008): Betriebe füllen einen eigenen Puffer
  (`Building::outStock`, `buffer` 4); **Karren sind Sim-Zustand** (`World::carts`, gehasht). Hub-Karren
  (`carts`: Kontor 2, Markthaus 1) holen bei Betrieben im Radius ab (Reservierung gegen Doppelabholung, nur
  wenn das Lager Platz hat; Verarbeiter mit direkter Straße haben Vorrang, der Hub holt dort erst bei vollem
  Puffer), Verarbeiter-Karren holen Inputs direkt beim Produzenten im `fetchRadius`,
  ersatzweise beim Insel-Lager eines aktiven Hubs (`inStock`). Echte Fahrzeit (`cartSpeed` 2 Tiles/s) über
  `sim::roadPath` (nur Straßen, keine Durchfahrt durch Hubs — sonst holt der Hub ab). Überschuss beim Abladen
  verfällt (Deadlock-Vermeidung).
  Werte im `logistics`-Block von `buildings.json`. `sim/logistics.h: runCarts` läuft nach `produce`.
- Karren-Rendering: `game/carts.*` (`CartRenderer`) interpoliert die Sim-Position entlang des Pfads und
  zwischen zwei Ticks (`alpha · cartSpeed`, sonst 10-Hz-Ruckeln — Muster für M6-Schiffe). Tiefe
  `gfx::entityDepth` (kontinuierlich) + **Boden-Layer** für flache Kacheln/Straßen (`kGroundDepth`) —
  Vorlage für M6-Schiffe
- Tests: Kettenausstoß exakt (vorgerechnete Ticks), nicht verbunden → Markthaus → Abriss, Lager voll,
  Szenario, Determinismus auf echter Karte, 6000 Ticks < 1 s (gemessen ~10 ms)
- **Abnahme:** Ketten laufen sichtbar an, Zahlen im Panel plausibel und deterministisch.

**Ist-Stand (2026-08-28):** 20/20 Tests grün; `sim_headless --minutes 10`: Holz/Nahrung voll (100),
Mehl 54, Stoff 59, Hash bei zwei Läufen identisch, ~570 k Ticks/s (Debug). Abweichungen zum Plan:
`cycleTicks` statt `progress += rate`, Anbindung on-the-fly, Kapazität über `storage`/`hub`-Flag,
`startStock`, `step(World&)` entfernt. Details Devlog 005. **Nachschliffe** (Devlog 006–008): Straßenpflicht
+ Effizienz, Bauradius/Auswahl/Panel, Markthaus braucht Straße zum Kontor, Pull-Logistik mit Sim-Karren
(35/35 Tests; 10 min Demo: Holz 59, Nahrung 100, Mehl 32, Stoff 57, Hash `0c112ab2c3ed05eb`), Felder/Weiden +
Wald pflanzen + Zykluszeiten Farm 30 s / Mühle 15 s / Bäckerei 10 s (Devlog 009: 37/37 Tests; Demo mit 12
Feldern + 12 Weiden: Holz 57, Nahrung 80, Stoff 50, Hash `cd6c03bd6e34a207`, ~33 k Ticks/s).

### ✅ M5 — Bevölkerung, Bedürfnisse, Geld, Aufstieg (fertig)

**Sichtbar:** Einwohner ziehen ein, Geld läuft, Steuerregler, Häuser steigen zu Siedlern auf
(Sprite-Wechsel), Zufriedenheits-Icon.

**Ist-Stand (2026-08-28, Devlog 010):** `assets/defs/population.json` (economy + 3 Stufen, Bedürfnisse als
Alternativlisten, Raten/Steuern in Hundertsteln), `sim/population.*` (Verbrauch, Zuzug/Abwanderung, Auf-/Abstieg,
Status), `sim/economy.*` (Steuern je Stufe und Insel `Island::taxRate`, Unterhalt `upkeep`, Baukosten `payCost` im
Command, `NoMaterials`), Command `SetTax{island, tier, percent}`, `SimDefs` als Sim-Eingang (`step(World&, SimDefs, cmds)`).
**Abweichungen:** Einwohner sind Karren (`World::carts`, `home` = Haus, holen nur beim aktiven Hub im Radius —
Rückfrage: „sichtbar selbst abholen"), Steuersatz **je Stufe und Insel/Stadt** (Rückfrage), Zufriedenheit = Grundbedürfnisse +
Steuerschwellen (`growthMaxTax`/`stayMaxTax`) statt Score, Zufriedenheits-Icon = bestehendes `MissingInput`-Icon.
HUD „Stadt" (ImGui, oben links), Haus-Panel, Sprites `house_settler/house_citizen`, `units/walker`.
45/45 Tests; Demo 30 min: 43 Einwohner, 3 Siedlerhäuser, Gold 6076 (+74/min), Hash `e51025b48482d00e`.
Bürger brauchen Alkohol/Tabak ⇒ nur über M7 erreichbar (Design-Anker steht).

- `assets/defs/population.json`: Stufen Pioniere/Siedler/Bürger — Einwohner/Haus, Bedürfnisse
  (Ware, Menge/Einwohner/Tick), Steuern/Einwohner, Aufstiegsbedingungen (Bedürfnisse erfüllt für
  N Ticks, ggf. Gebäude in Reichweite), Baumaterial-Reife
- `sim/population`: Verbrauch aus Insel-Stock, Zufriedenheit (Bedürfnis-Erfüllung + Steuerdruck),
  Zuzug/Abwanderung, Aufstieg/Abstieg pro Haus
- `sim/economy`: Steuereinnahmen, Betriebskosten pro Gebäude, Baukosten aktivieren (Geld + Material
  aus Insel-Stock), Verschuldung nur als Anzeige
- Bürger brauchen Alkohol **oder** Tabak → gibt es nur via Insel B → Handelszwang (Design-Anker!)
- Tests: Standard-Layout erreicht Siedler ≤ X Ticks, ohne Stoff kein Aufstieg, Geldbilanz
  30 Spielminuten positiv (headless)
- **Abnahme:** Aufstiegs-Loop Pioniere→Siedler spielbar, Balancing über JSON iterierbar.

### ✅ M6 — Schiff: Bewegung & Steuerung (fertig)

**Sichtbar:** Schiff liegt am Kontor, Klick wählt aus, Rechtsklick auf Wasser → fährt hin,
umfährt Inseln, 8-Richtungs-Sprite.

**Ist-Stand (2026-08-28, Devlog 011):** `assets/defs/ships.json` (`nav.coastPenalty`, Schiffstypen mit `speed`,
`turnTicks`, `holdSlots/slotCapacity` für M7), `sim/pathfind.*` (A\* 8-verbunden auf dem Tile-Grid, Küsten-Penalty,
+1 je Richtungswechsel, Wegpunkte an Richtungswechseln, `nearestWater`), `sim/ship.*` (`Ship` in `World::ships`,
gehasht; `spawnShip`, `placeStartShip` am Anleger `pier: true`, `orderMove`, `updateShips`), Command `MoveShip`,
Tick: … → Wirtschaft → Schiffe → tick++. Game: `game/ships.*` (Renderer mit Tick-Alpha, Hit-Test), `ui/ship_panel.*`,
Tab wählt/zentriert, Rechtsklick-Prioritäten (Baumodus → Schiff → Auswahl aufheben), `sim_headless --sail X,Y`.
**Abweichungen:** Festkomma (1/1000 Tile, `isqrt`) statt f32; 8-Richtungs-A\* auf dem vollen Grid statt 2×-Grid +
String-Pulling (Heading = Sprite-Index, keine Winkel); Küstenabstand als Kosten statt Verbot; Heading dreht in
45°-Schritten statt interpoliert. 53/53 Tests (8 neu, inkl. Property-Test „strandet nie" mit 200 Zufallszielen auf der
echten Karte); Fahrt zur Südinsel 5 Wegpunkte, Hash `03e89a922c212bf7`; Demo-30-min-Hash jetzt `f8529fb16e015200`.

- `sim/ship`: kontinuierliche Position (Tile-Koordinaten als f32), Geschwindigkeit,
  Heading-Interpolation, Zustände Idle/Moving/Docked
- `sim/pathfind`: A* auf 2× gröberem Wasser-Grid (Wasser+Tiefwasser passierbar), String-Pulling-
  Glättung, Neuplanung bei neuem Ziel; Render-Interpolation über Tick-Alpha
- `game/ShipControl`: Auswahl (Klick auf Sprite-Bounds), `MoveShip`-Command, Zielmarker
- Sprite-Batch: Sub-Tile-Tiefe für bewegte Entities — vorhanden seit M4-Nachschliff: `gfx::entityDepth`
  + Boden-Layer (Wasser liegt auf `kGroundDepth`, das Schiff sortiert nur gegen hohe Dinge)
- SVGs: ship_0..7, move_marker
- Tests: Pfad existiert um beide Inseln, Schiff strandet nie (Property-Test mit zufälligen Zielen,
  fester Seed), Ankunft ohne Oszillieren
- **Abnahme:** Schiff fährt flüssig (Interpolation), reagiert sofort, bleibt nie hängen.

### ✅ M7 — Seehandel & zweite Insel besiedeln (fertig)

**Sichtbar:** Der komplette Aufbau-Loop bis zum ersten Bürger.

**Ist-Stand (2026-08-28, Devlog 012):** Laderaum `Ship::hold` (4 Slots × 50, gehasht), Command `Transfer{ship, good,
±amount}` am Anleger einer Insel mit Kontor (Bestand/Platz/Kapazität begrenzen, Rest verfällt), Command
`FoundKontor{ship, origin}` mit `canFoundKontor` (neue Fehler `IslandSettled`, `ShipTooFar`; `nav.foundRadius` 4;
Kontor-`cost` 500 Gold + 20 Holz + 5 Werkzeug aus dem Laderaum), `kontorSpot`/`placePierNextTo` aus `placeStartKontor`
herausgelöst. Insel B: `farm_tobacco`/`field_tobacco`, `farm_sugar`/`field_sugar`, `distillery`. **Zeitleiste** im
Szenario (`TimelineStep` Sail/Found/Load/Unload/Build mit symbolischen Insel-Zielen, `timelineCommands` für `--demo`,
`sim_headless`, Test). UI: Panel „Schiff" mit Laderaum + Umladen-Tabelle + „Kontor gruenden" (BuildMode `Found`,
Ghost per `canFoundKontor`), Lager-Panel mit Insel-Combo, Taste N → nächste Insel, `neuland --skip N`.
**Abweichungen:** Spieler setzt Kontor B per Ghost (Rückfrage), Farmen mit Feldern (Rückfrage), kein extra
Anleger-Marker (Ghost zeigt das Kontor, Anleger automatisch), Kontor-Kosten in `buildings.json` statt eigener Def.
58/58 Tests (5 neu); Demo 25 min: erster Bürger nach 9,7 Spielminuten, 80 Einwohner (30 Siedler, 50 Bürger), Gold
6154, Hash `10b8b456b5fcc68c` stabil (Devlog 012). Demo-Szenario hat jetzt 5 Fischer (Bürger essen mehr).

- Docking: Schiff adjazent zu Kontor-Küste → `Docked`; Laderaum 4 Slots × 50 t
- `Transfer`-Command (Kontor↔Schiff, Ware, Menge) + Transfer-UI (ImGui: Slots + Insellager)
- `FoundKontor`-Command: Schiff an unbesiedelter Küste + Holz/Werkzeug an Bord → Kontor B,
  Insel gehört Spieler, eigener Stock
- Insel B: Tabakfarm→Tabak, Zuckerrohrfarm→Brennerei→Alkohol (Fruchtbarkeits-Validierung beim Bau)
- SVGs: farm_tobacco, farm_sugar, distillery, Anleger-Marker
- Tests: Transfer erhält Warenmenge (Round-Trip), FoundKontor ohne Material schlägt fehl,
  Szenario "bis erster Bürger" headless ≤ 25 Spielminuten
- **Abnahme:** Von Spielstart bis Bürger ohne Cheats in ≤ 25 Spielminuten spielbar.

### ✅ M8 — Eigenes HUD & Save/Load (fertig)

**Sichtbar:** Spiel sieht aus wie ein Spiel; ImGui nur noch hinter F1.

**Ist-Stand (2026-08-28, Devlog 013):** **Save/Load** in `data/save.*` (neuland_core, headless testbar): Dokument-Ebene
`worldToJson/worldFromJson` (Def-Verweise als String-IDs, Terrain RLE, Gebäude-Handles inkl. toter Slots/Free-List,
Karren/Schiffe 1:1, Insel-Metadaten mitgespeichert — kein Mapgen nötig), Datei-Ebene binär (`NEULANDS` + Version +
Größe + FNV-1a-Prüfsumme + CBOR, Rückfrage: keine editierbaren Klartext-Werte), Selbstprüfung `worldHash` beim Laden
(`HashMismatch`), `LoadError` mit Version/Magic/UnknownId/Corrupt/Checksum; `paths::save()`, `Game` F5/F9 + HUD-Buttons
+ `--load`, `sim_headless --save/--load`. **HUD** als Immediate-Mode-UI auf dem SpriteBatch (`ui/hud.*`: 9-Slice-Panel,
Button, Tab-Leiste, Label/Umbruch, Fortschritt, Slider, Raster-Zelle, Tooltip, Scrollbereich über neuen Clip-Stack
`SpriteBatch::pushClip` + `SDL_SetGPUScissor`), Text per `gfx::Font` (stb_truetype, Inter Regular, eigener 1024²-
Glyph-Atlas, premultiplied Weiß + Tint), SDL-freie Helfer `ui/ui_layout.h` (Layout, 9-Slice, Slider, Raster) und
`ui/info_model.*` (Textzeilen für Gebäude/Datenblatt/Schiff/Insel/Platzierung, Lager-Zusammenfassung) — beide in
`sim_tests`. Layout: obere Leiste (Gold ±/min, Einwohner je Stufe, Uhr, Pause/1×/2×/4×, Speichern/Laden, Toast) +
rechte Seitenleiste mit Tabs Bauen/Lager/Stadt/Info; `App::setTimeScale` (Space, `,`/`.`), `Game::centerOn` auf den
freien Viewport, `--uiscale`/`--speed`/`--pause`. Alte ImGui-Panels gelöscht, ein Debug-Panel (`ui/debug_panel.*`)
hinter F1 (Default aus), `NavEnableKeyboard` entfernt. 15 UI-SVGs + 11 Waren-Icons. **Abweichungen:** Immediate-Mode
statt Retained; `data/save` statt `game/save`; binär (CBOR) statt JSON-Datei; Waren-/Stufen-Icons per Namenskonvention
(`goods/<id>`, Haus-Sprite der Stufe) statt JSON-Feld; Tempo-Tasten `,`/`.` (Zoom bleibt +/−). 66/66 Tests (8 neu),
Headless-Round-Trip 10 min speichern + 15 min weiter = Hash des 25-min-Laufs (`10b8b456b5fcc68c`, Stand M8 — durch den M12-Bruch ungültig); HUD bei 1280×720@1,25
und 1920×1080 mit `--uiscale 2` geprüft.

- `ui/hud`: kleines Retained-UI auf dem SpriteBatch (Panel, Button, Icon, Label, Slider),
  9-Slice aus SVG, Hit-Test vor Welt-Picking; Panels: Geld/Einwohner-Leiste, Uhr/Pause/Speed, das
  ImGui-„Gebaeude"-Panel (Auswahl, Radius-Overlay) aus dem M3/M4-Nachschliff wandert ins HUD
  (1×/2×/4×), Baumenü mit Kategorien, Insel-Lager, Gebäude-Info, Schiffs-Laderaum
- Text: TTF via stb_truetype in den Atlas (pro DPI-Scale), kein SDF nötig
- `game/save`: kompletter World-State als JSON (Version im Header), Quick-Save/-Load F5/F9
- Tests: Save→Load→World-Hash identisch (inkl. Schiff auf halbem Pfad), Version-Mismatch
  wird abgelehnt
- **Abnahme:** komplette Bedienung ohne ImGui möglich; HUD skaliert korrekt auf 1080p und 4K.

### ✅ M9 — Polish & Balancing (fertig)

**Sichtbar:** animiertes Wasser, Feedback, Warnungen, rundes Spielgefühl.

**Ist-Stand (2026-08-28, Devlog 014):** **Wasser** über eine zweite Pipeline im `SpriteBatch` (`SpriteInstance::flags`,
`kFlagWater`, `water.frag.hlsl` mit Fragment-UBO `origin/time/scale`, weltfeste Sinuswellen + Glanz, Wasser im eigenen
Tiefenband `kWaterDepth` ⇒ ein Run; Fallback ohne Shader = statisch), **Küstenschaum** als vier Richtungs-Sprites
(`tiles/foam_*`), Status-Icons 24 px schwebend. **Bau-/Abriss-Feedback**: Toast mit `placeErrorName` bei Fehlklick,
Blitz auf dem Footprint bei Erfolg (`Game::buildFeedback`), Toast „Kein Seeweg". **Minimap** unten in der Seitenleiste
(`game/minimap.*`: 1 px je Tile in eigenem `SpriteAtlas`, `SpriteAtlas::update`, alle 2 s neu; Kontore/Schiffe/Kamera-
Raute/Route per Frame, Klick/Ziehen springt), **Edge-Scroll**, **Hotkey-Übersicht** (H / „?"), **Atlas-Prewarm**
(`SpriteLibrary::prewarmStep`, ein Sprite je Frame für Zoom ±1). **Save-Slots**: `quick/slot1..3/autosave.sav`,
Spielstand-Panel mit `data::saveInfo`, Autosave alle 5 Spielminuten. **Handelsroute** (`sim/route.*`, `Ship::route`,
Commands `SetRoute/ClearRoute`, `updateRoutes` nach `updateShips`, `transferAtDock` gemeinsam mit `Transfer`,
manueller `MoveShip` deaktiviert; Save-Version 2; Zeitleisten-Schritt `route`; Routen-Editor im Info-Tab; Linie in der
Minimap). **Rechtsklick auf Kontor/Anleger** fährt zum Anleger (`islandPier`). **Umlaut-Pass** in JSON-Namen und
Sim-Strings, Konsole UTF-8. **Balancing** (`sim_headless --report`, Szenarien `start.json`/`bis_buerger.json`, CSV mit
`houses,working,idle`): Einwohner-Karren Kapazität 4/Vorrat 6, Karren-Kapazität 4, Fischer 240, Getreide 150, Schafe/Weber
60, Tabak/Zucker 200 Ticks, Demo-Handel als Route statt vier Skript-Fahrten ⇒ 100 Bürger ab Minute 14 stabil versorgt,
+308 Gold/min; `bis_buerger.json` bleibt bei 60 Siedlern (Handelszwang bestätigt). **Stabilität**: MSVC-ASan-Preset
(`windows-msvc-asan`) für `sim_tests`/`sim_headless` (60 min sauber), 20-min-Spielsession (siehe Devlog).
**Abweichungen:** Handelsroute als Zusatzumfang (Rückfrage), Top-Down-Minimap statt Iso, Schaum als Sprite statt im Shader,
Linux-ASan offen (keine Box), keine UV-Verschiebung im Wasser-Shader (Nähte). 72/72 Tests (6 neu).

- `water.frag.hlsl` (UV-Scroll/Sinus), Küstenschaum-Overlay
- Warn-Icons (Ware fehlt, kein Anschluss ans Kontor), Bau-/Abriss-Feedback
- Minimap (Insel-Umrisse + Schiffe), Kamera-Edge-Scroll, Hotkey-Übersicht
- `sim_headless`: Szenario-JSONs + CSV-Ausgabe (Tick, Geld, Einwohner, Lager) → defs tunen
- Atlas-Prewarm der Nachbar-Zoomstufen im Hintergrund (falls Stufenwechsel ruckelt)
- ASan-Lauf (Linux), 20-Minuten-Session ohne Crash/Leak
- Zusatz (Rückfrage): Handelsroute, Save-Slots + Autosave, Rechtsklick auf Kontor/Anleger, Umlaut-Namen
- **Abnahme:** POC komplett über HUD spielbar, stabil, fühlt sich nach dem Vorbild an.

## M10 — Sound & Ambiente ✅ fertig

**Ist-Stand:** Musik und ein kamera-getriebenes Ambiente, alle Klänge lokal erzeugt — ACE-Step 1.5 (MIT) für
die vier Titel und die Fanfare, Stable Audio 3 `small-sfx` für Schleifen und One-Shots —, reproduzierbar über
`tools/gen-audio/clips.json` (Prompt + fester Seed je Clip).
Die erste Fassung kam aus AudioCraft Plus; wegen dessen CC-BY-NC-Gewichten wurde im August 2026 alles neu
erzeugt (siehe `docs/devlog/023-audio-neuerzeugung.md`). Seit Devlog 100 (Dezember 2026) kommen alle Klänge aus dem
gamesound-MCP: sechs orchestrale Titel und die Fanfare aus ACE-Music-V1-Flash, Schleifen und Effekte aus
Stable Audio 3 Medium. **Keine neue Dependency:** SDL3 bringt das
Audio-Subsystem mit, `stb_vorbis` liegt im bereits gefetchten `stb`-Target. **Kein eigener Mixer** — jede Stimme
ist ein `SDL_AudioStream` an einem Logical Device, SDL mischt, resampled und regelt den Pegel; nachgefüllt wird
einmal pro Frame aus dem Main-Thread (kein Callback, kein Thread, kein Lock).

**Soundscape** (`src/audio/soundscape.*`, SDL-frei wie `ui/info_model.cpp` und in `sim_tests` mitkompiliert):
aus dem in `Game::prepare` ohnehin berechneten sichtbaren Kachelbereich werden je Layer Zielpegel bestimmt —
Terrain-Anteile (Meer, Küste, Wald, Wiese), Einwohner sichtbarer Häuser (Stadt), sichtbare Gebäude als
Punktquellen (nur bei `WorkStatus::Working`, Abstandsabfall über `radius`, Panorama entlang der Iso-Achse
`tx − ty`) und fahrende Schiffe. Unter `buildingMinZoom` schweigen die Gebäude-Layer. Alle Pegel gleiten mit
`slewPerSecond` auf ihr Ziel, deshalb blendet Scrollen über statt zu knacken. Ein Holzfäller ohne Wald verstummt —
gratis akustisches Feedback.

**Nachgezogen:** Der Gesamtpegel des Ambientes folgt der Zoomstufe (`zoomVolume` in `audio.json`) — 20 % bei 0,5×,
linear auf 100 % ab 2×, also 20 / 33 / 47 / 60 / 73 / 100 / 100 / 100 % über die acht Stufen. Herangezoomt ist die
Welt voll da, in der Übersicht nur noch eine leise Kulisse. Bewusst **nur** das Ambiente: Musik und die
Rückmeldungs-Klänge (`sfx`) bleiben unabhängig von der Kameraposition gleich laut. Die Kurve nutzt die vorhandene
`AudioCurve`, der Faktor greift in `evaluate()` und läuft damit automatisch durch `slew()` — Zoomwechsel blenden über.

**Assets** (`assets/audio`, OGG Vorbis, 11,4 MB): 4 Musiktitel à 2:30 (48 kHz stereo, gestreamt),
15 Ambiente-Schleifen (44,1 kHz; Betten stereo, Punktquellen mono zum Schwenken), 4 One-Shots. Schleifen sind per *Loop-Fold*
(`tools/gen-audio/post.py`, ffmpeg `acrossfade`) nahtlos: aus `T` mit Crossfade `X` wird
`concat(acrossfade(tail, head), body)` der Länge `T − X`.

**Bedienung:** vier Regler (Gesamt/Musik/Ambiente/Effekte) im Spielstand-Panel, gesichert in
`%APPDATA%\neuland\settings.json` (gehört zum Rechner, nicht zum Spielstand); `--nosound`; Pegel aller Layer
im Debug-Panel (F1) zum Abstimmen der Kurven. One-Shots hängen an `Game::buildFeedback` (Bauen/Abriss/Fehler),
der Aufstiegs-Jingle vergleicht `sim::tierStats` mit dem Vortick — **ohne Eingriff in die Sim**.

**Determinismus:** Audio liest die Welt nur und benutzt einen eigenen RNG (nie `core/rng.h`).
`sim_headless --minutes 30` lieferte unverändert `worldHash 32ee50c23f28b79a` (Stand M10 — durch den
M12-Bruch ungültig, aktuell `d14e2f8abdfec7bd`). Fehlt ein Ausgabegerät oder eine
Datei, läuft das Spiel stumm weiter — Ton ist nie eine Startbedingung.

- `assets/defs/audio.json`: Playlist, Ambiente-Layer mit Quelle/Kurve/Radius, Lautstärken (Regel 4: kein Balancing in C++)
- `src/audio/{soundscape,sound,device,audio}.*` + `vorbis_impl.c`, `src/platform/settings.*`
- `tools/gen-audio/{clips.json,post.py}` — erstes Python im Repo, nur stdlib + ffmpeg (`gen.py` für Pinokio entfiel mit Devlog 100)
- **Abnahme:** Über dem Meer rauschen Wellen, über der Stadt gemurmelt es, ein arbeitender Holzfäller ist zu hören
  und verstummt, wenn ihm der Wald fehlt. 80/80 Tests (8 neu).

## M11 — Einstellungen-Fenster ✅ fertig

**Ist-Stand:** Eigener Knopf in der Top-Bar (Schraubenschlüssel, `ui/icon_settings`) und Taste `O` öffnen ein
zentriertes Fenster mit **zwei Spalten**: links die Gruppen, rechts deren Werte. Damit haben Optionen endlich
einen eigenen Ort — die M10-Lautstärkeregler saßen mangels Alternative im Spielstand-Panel.

**Allgemein**: Autosave-Intervall (feste Stufen aus/1/2/5/10/15/30 Spielminuten statt der hart verdrahteten 5;
die Beschriftung des Autosave-Slots folgt), Rand-Scrollen an/aus (vorher gar nicht abschaltbar), Scrolltempo
400–1600 px/s, HUD-Größe (Automatik oder 100–200 %, wirkt sofort — vorher nur `--uiscale` beim Start).
**Sound**: die vier Lautstärkeregler, aus dem Spielstand-Panel hierher gezogen; das Panel ist wieder
ausschließlich Spielstände.

**Kein neues Widget nötig.** `selectableRow` trägt die Gruppenspalte, `button(..., toggled)` den An/Aus-Schalter
(die Haussprache des HUD: Tabs, Tempo und Pause nutzen dasselbe), `sliderInt` alle Werte — der Autosave-Regler
läuft über den Stufen**index**, damit man nur sinnvolle Werte trifft. Zwei Spalten entstehen dadurch, dass
`beginContent` mehrfach je Panel aufgerufen werden darf; die Aufteilung selbst ist der neue, SDL-freie und
getestete Helfer `ui::splitPanes` in `ui_layout.h`.

`settings::Gameplay` kommt als `"gameplay"`-Block in `settings.json` dazu; `load()` merged weiterhin in die
Vorgaben hinein, alte Dateien bleiben also gültig.

**Nebenbei behoben:** `Esc` schloss bisher nur die Hilfe — jetzt jedes offene Fenster, und die drei Fenster
(Einstellungen/Spielstände/Hilfe) schließen sich gegenseitig. Die Top-Bar lässt bei großer HUD-Skalierung auf
schmalem Fenster die Aufschlüsselung je Bevölkerungsstufe und notfalls die Uhr weg, statt über die Knöpfe zu
zeichnen — vorher nur über `--uiscale` erreichbar, jetzt einen Klick entfernt.

- `src/ui/ui_layout.h` (`splitPanes`), `src/platform/settings.*`, `src/game/game_hud.cpp` (Fenster),
  `assets/svg/ui/icon_settings.svg`
- **Abnahme:** Optionen sind an einem Ort, überleben den Neustart und wirken sofort. 81/81 Tests (2 neu).

---

## Ausblick: Mehrspieler, Gegner-KI, Nebenläufigkeit (M12–M16, M17 zurückgestellt)

Entwurf, Regelwerk und Begründung stehen in **[THREADING.md](THREADING.md)** — dort auch, warum
Threading heute *keine* Performance bringt (Sim-Tick 3,4 µs von 100 ms, Devlog 017) und trotzdem
gebaut wird: 3–4 Gegner-KIs sollen je einen eigenen Thread bekommen, Netzwerk-Multiplayer ist
später geplant.

Leitgedanke: **Nebenläufigkeit kommt zuletzt.** Erst das Datenmodell, dann die Entkopplung, dann
Threads — der Determinismus wird bewiesen, bevor der erste Thread startet.

| | Inhalt | Threads? | `worldHash` |
|---|---|---|---|
| ✅ **M12** | **Datenmodell-Bruch, gebündelt:** Spieler-/Besitzmodell (`Player`, `owner`, `PlayerCommand`, Territorium) **+ Gebäude-Handles u16 → u32**, Save v4 | nein | **einmalig gebrochen** |
| ✅ **M13** | Snapshot-Layer: Renderer, HUD, Panels, Ton lesen einen Snapshot statt `world_` | nein | unverändert |
| ✅ **M14** | Gegner-KI als Command-Erzeuger, im Tick, single-threaded; `AiState` in der `World`, dritte Insel | nein | **einmalig gebrochen** |
| ✅ **M15** | Sim-Thread mit eigener Uhr; Puffer-Ring + Lease, Weltwechsel als Anfragen, Command-Journal | **ja** | unverändert |
| ✅ **M16** | KI-Threads mit festen Slots und Barriere; `PlayerCommand` mit `seq`, Ordnung `(tick, slot, seq)` prüfbar | **ja** | unverändert |
| ⏸ **M17** | Netzwerk-Lockstep über dieselben Slots — **zurückgestellt** (2026-09-01), Grundstein liegt: siehe „Weiterer Fahrplan" | ja | unverändert |

Die KI ist am Sim-Rand nicht von einem Menschen zu unterscheiden: gleiche Commands, gleiche
Prüfungen, kein zweiter Schreibpfad. **Cheating ist damit strukturell ausgeschlossen**, nicht per
Disziplin. M12 war der eigentliche Brocken — vorher gab es keinerlei Spieler- oder Besitzbegriff; seit
M14 ist die Zusage an einem echten Gegner geprüft (Devlog 020).

### ✅ M12 — Spieler-/Besitzmodell und u32-Handles (fertig)

**Ist-Stand (2026-08-29, Devlog 018):** `World::players` (feste `std::array<Player, 8>`, Index =
`owner - 1`, `PlayerKind None/Human/Ai/Neutral`) ersetzt die globale Kasse; `Island::stock`/
`taxRate`/`kontor` sind in `IslandCity` gewandert (`std::array<IslandCity, kMaxPlayers> cities`,
Zugriff über `World::city(island, player)`). `Building` und `Ship` tragen `u8 owner`, Karren erben
ihn vom `home`-Gebäude. Commands bekommen den Absender über die Hülle `PlayerCommand{player, cmd}`;
`applyCommands` prüft jeden Handler gegen den Absender (Abriss, Steuersatz, alle Schiffs-Commands).
Handles sind `sim::BuildingHandle = u32`, Save-Version 4. 94/94 Tests (10 neu), Debug und Release warnungsfrei.
Nachgereicht im selben Zug (kein M12-Thema): das F1-Panel kann Szenarien aus `assets/scenarios` laden und
vorspulen (`Game::startScenario`, deterministisch wie `--demo --skip`) und zeigt den `worldHash`; dabei fiel auf,
dass `sim::generateWorld` `carts`/`ships` **nicht** zurücksetzte — behoben samt Regressionstest.

**Territorium** ist die einzige neue *Spiel*-Regel: `territoryCheck` beantwortet in **einem**
Hub-Durchlauf beide Hälften — „eigener aktiver Hub in Reichweite?" (sonst `OutOfReach`) und „fremder
in Reichweite?" (dann `ForeignTerritory`, auch für Kontor und Anleger, die vom eigenen Bauradius
ausgenommen sind). Der fremde Hub gewinnt: **überlappende Baugebiete sind für beide Parteien tote
Zone.** Neutrale Parteien (Eingeborenendörfer) blockieren über genau denselben Mechanismus, nehmen
aber an Steuern und Unterhalt nicht teil.

**Straßennetze trennen sich von allein.** Weil jedes Straßen-Tile genau einen Besitzer hat, sind die
BFS-Bäume der Parteien disjunkt — `roadReach` startet weiterhin *einmal* von allen Kontoren und
liest den Besitzer des Astes aus dem Straßen-Tile selbst. Kein Lauf je Spieler, keine
Kostenmultiplikation. Ein fremdes Straßennetz aktiviert kein eigenes Markthaus.

**Nebenbei geschlossen:** `countResourceTiles` zählte Felder ohne Besitzerprüfung — fremde Felder
hätten die eigene Farm-Effizienz gespeist. Zählt jetzt nur eigene.

**Referenz-Hash neu:** `sim_headless --minutes 30` ⇒ **`d14e2f8abdfec7bd`** (drei Läufe identisch),
286–317 k Ticks/s. Balancing unverändert: 100 Bürger, Gold 8705, +308 Gold/min (Steuern +400,
Unterhalt −92). **Alle älteren Referenz-Hashes in PLAN.md und `docs/devlog/*` sind mit diesem Bruch
ungültig** — sie bleiben als historischer Messwert stehen, gelten aber nur für ihren Stand.
Spielstände vor Version 4 werden mit `LoadError::Version` abgelehnt (kein Migrationspfad, siehe
„Offene Punkte").

### Warum M12 zwei Dinge auf einmal gemacht hat

Sowohl das Spielermodell als auch die Verbreiterung der Gebäude-Handles ändern das `World`-Layout
und damit `worldHash` **und** das Save-Format. Getrennt umgesetzt hätte es zwei Hash-Brüche und zwei
Save-Versionen gebraucht. Deshalb bündelte M12 alles, was die Datenstruktur bricht — danach ist der
Hash wieder für lange Zeit stabil.

**Handle-Grenze:** `Tile::building` war ein `u16`, `placeBuilding` lehnte ab `>= 0xFFFF`. Das waren
**65 534 Gebäude inklusive Straßen** — und Straßen sind 1×1-Gebäude, die voll mitzählen (Devlog 006
maß 49 Gebäude, davon ~35 Straßen-Tiles). Für 1024×1024 mit mehreren ausgebauten Inseln und mehreren
Parteien zu wenig. Ein Test setzt jetzt 70 000 Straßen und prüft, dass ein Handle jenseits von
0xFFFF sauber auf sein Tile zeigt und die Free-List ihn wiederverwendet.

Der Alias `sim::BuildingHandle` war dabei der eigentliche Sicherheitsgurt: das Risiko war nicht die
Breite, sondern die Verwechslung mit **Def-Indizes** und **Schiffsnummern**, die `u16` bleiben
mussten (`Building::def`, `PlaceBuilding::def`, `Resource::buildingDefs`, alle `Command::ship`,
`gfx::SpriteId`).

Kosten: `Tile` wächst durch die Ausrichtung von 4 auf 8 Byte, die Kachelfläche bei 1024² also von
4,2 auf 8,4 MB — neben den ~600 MB der Sprite-Atlanten vernachlässigbar.

**Der größere Hebel bleibt offen: Straßen gar nicht erst als Gebäude zu führen.** Sie sind 1×1,
haben keine Produktion, keine Karren und keinen Zustand außer „existiert" — kosten aber je einen
vollen `Building`-Slot (~64 B) und werden von *jedem* Full-Scan mitgelaufen (`produce`,
`prepareBuildings`, `soundscape`). Ein Byte in `Tile` (Besitzer statt Handle) würde die Mehrzahl
aller Handles freigeben, Speicher sparen und alle Scans beschleunigen. Das berührt aber `isRoad`,
`roadReach`, `placeBuilding`/`demolish`, den `BuildMode`, das Straßenarm-Rendering und den Save —
also die riskantere Hälfte, und es wäre ein **weiterer** Save-/Hash-Bruch. Bewusst nicht in M12
mitgenommen (Rückfrage): die u32-Verbreiterung allein ist mechanisch und macht die Straßenfrage
nicht dringlich. Blieb als **M12b** offen — umgesetzt als **M19** (2026-09-02, Devlog 025: Tickzeit auf der Stresskarte −49 %, Save −90 %, Kennzahlen byteidentisch).

### ✅ M13 — Snapshot-Layer (fertig)

**Ist-Stand (2026-08-29, Devlog 019):** `Game` hält keine veränderliche Welt mehr. Die lebende
`sim::World` liegt **privat** in `game::SimHost`; nach außen gibt es nur `const sim::Snapshot&`
(`sim/snapshot.h`, neuland_core, headless testbar). „Ein Leser greift auf die lebende Welt zu" ist damit
ein **Compilerfehler** statt einer Disziplinfrage. Die drei früheren Mutationsstellen aus `game.cpp`
sind drei Methoden (`reset`/`load`/`step`), jede endet mit `publish()` — der Snapshot ist per
Konstruktion gültig, `Game::statsTick_` entfällt ersatzlos. `saveTo` schreibt aus dem Snapshot
(M15-korrekt: das Schreiben läuft dort nebenläufig zum Sim-Thread). 99/99 Tests (5 neu), Debug und
Release warnungsfrei.

Der Snapshot trägt neben der World-Kopie das, was vorher `Game::stats_` hielt (Häuser/Einwohner je
Stufe, Steuern, Unterhalt, Lagerkapazität je Insel — alles für die Sicht-Partei) **und** `hubActive`
aus `roadReach`. Puffer-Wiederverwendung ist Teil des Vertrags: `out.world = w` recycelt die
Kapazitäten, nach dem Aufwärmen ist publish reines memcpy ohne Allokation (Test hält
`tiles.data()` fest).

**Der eigentliche Gewinn — die pro-Frame-BFS sind weg.** `sim::canPlace` fährt intern einen
kartenweiten `roadReach`, und der Ghost rief es **je gezogenem Tile** auf: ein Straßen-Drag über 20
Tiles waren 20 kartenweite BFS *pro Frame*. Dasselbe bei `sim::islandCapacity` aus `info_model` und
dem Schiffs-Panel. Neue Überladungen nehmen die fertige `hubActive`-Spanne (Muster wie `inHubReach`
seit M12). Gemessen am selben Drag: `prepare()` **0,38 → 0,25 ms**, 234 → 240 fps. Der Posten
skaliert mit der Kartenfläche — bei 1024² hätte der Ghost alles andere erdrückt.

**Kosten:** eine volle World-Kopie je Tick, im F1-Panel getrennt ausgewiesen
(`CPU ms: Tick 0.03 (Publish 0.01)`). Bei 1024² wären es ~0,4 ms; dann greift der Hebel aus
THREADING.md §14 (Tiles nur bei Änderung kopieren). Erst messen, dann bauen.

**`Game::tick()` hat keine Nebenwirkungen mehr** (THREADING.md §10, in M13 vorgezogen): Aufstiegs-
Jingle und Autosave setzen nur noch eine Flagge (`TickEvents`), ausgeführt wird in `frame()`.

**Hash unverändert, wie zugesagt:** `sim_headless --minutes 30` ⇒ `d14e2f8abdfec7bd`. Abnahme ist
der Weg durch die komplette Spielschleife: `neuland --demo --skip 9000` ⇒ `1a928393a056b0cd`, bitgleich
mit `sim_headless --minutes 15` (der Startlauf loggt den Wert jetzt selbst). F5 → F9 liefert
denselben Hash.

**Nebenbei behoben:** `game_hud.cpp` reichte `cityIsland_` in den **Spieler**-Parameter von
`taxPerMinuteH` (Folgeschaden der M12-Signaturänderung) — mit Einwohnern auf zwei Inseln zeigte der
Stadt-Tab die Gesamtsumme für Insel 1 und 0 für Insel 2. Und `sim::tierStats` hatte gar keinen
Spielerfilter, hätte also die Einwohner eines Gegners mitgezählt.

---

### ✅ M14 — Gegner-KI als Command-Erzeuger (fertig)

**Ist-Stand (2026-08-29, Devlog 020):** Ein Gegner spielt nach denselben Regeln wie der Mensch.
`sim::aiCommands` (`sim/ai.h`, neuland_core) liest die Welt `const`, nimmt den KI-Zustand **per Wert**
und gibt den Folgezustand zurück — „gleicher Weltzustand + gleicher Zustand ⇒ gleiche Commands und
gleicher Folgezustand" steht damit im Typ und ist in zwei Zeilen testbar. `sim::step` bekam eine
KI-Phase am Tick-Anfang: der Mensch steht vorn (Slot 0), die KI-Parteien folgen aufsteigend — die
Reihenfolge ist damit **schon** `(tick, slot, seq)`, auf der M16 die Lockstep-Ordnung aufsetzt.
Entscheidungsleiter: Anbindung (Straße) → Effizienz (Felder, Wald) → Versorgung/Wachstum
(Prioritätsliste aus `assets/defs/ai.json`) → Steuern. 106/106 Tests (7 neu), Debug und Release
warnungsfrei.

**Anti-Cheat ist strukturell, nicht per Disziplin** — und jetzt zum ersten Mal an einem echten
Gegner geprüft: Mensch und KI auf *einer* Insel, der Mensch untätig und ohne Produktion (sonst hinge
sein Geld an der Handle-Reihenfolge). Nach 600 Ticks sind seine Gebäude, sein Gold, sein Lager und
seine Steuersätze **identisch** zum Lauf ohne Gegner, und die KI hat aus der eigenen Kasse bezahlt.
Kein KI-Gebäude liegt im Bauradius des Menschen (`territoryCheck` greift auch für sie).

**Aufbau-KI an Land, mit Ansage.** `tools`/`bricks` haben keinen Produzenten, kosten aber nur
Bäckerei/Weberei/Brennerei — die KI hat also keine Materialdecke. Wohl aber eine Bedarfsdecke:
Bürger brauchen Alkohol oder Tabak, und die gibt es nur über See. **Abnahme: die KI erreicht Siedler
und hält sie versorgt** — nach 60 Spielminuten 5 Siedlerhäuser, 75 Einwohner, alle versorgt, Gold
14 897, +270 Steuern gegen −54 Unterhalt. Das Bürger-Plateau ist der Design-Anker aus M5/M7, kein
Mangel.

**Vorarbeit erledigt** (THREADING.md §6): `findRoadRoute` liegt jetzt in `sim/layout.*`, nutzt die
Stempel aus `visited.h` statt eines `parent(n, -1)` je Aufruf — und berechnet `roadReach` einmal je
Suchlauf statt einmal je geprüftem Nachbarn (`canPlace` fährt seit M12 intern einen). Die Suche war
O(Tiles × Karte). `buildSettlement` und die KI teilen sich seither `findRoadRoute`/`findBuildSpot`;
der Umbau war verhaltensgleich (`worldHash` blieb bei diesem Schritt `d14e2f8abdfec7bd`).

**Zwei Fehler, die erst die KI sichtbar machte:** Die erste Fassung setzte den Steuersatz auf
`stayMaxTax`, sobald die Häuser voll waren — und blockierte damit ihren *eigenen* Aufstieg, denn der
verlangt `tax <= growthMaxTax` (`population.cpp`). Und Gebäude plus Straßenweg wurden getrennt
emittiert, sodass das Command-Budget lange Wege mitten durchschnitt; jetzt sind sie ein Paket.

**Hash und Save gebrochen, gebündelt wie bei M12:** neues Feld `World::ai` *und* neue Karte (dritte
Insel „Ostwacht", Getreide + Wolle, Heimat des Gegners). Save-Version 4 → **5**, alte Stände werden
mit `LoadError::Version` abgelehnt. Neue Referenzwerte, je dreimal identisch:
`sim_headless --minutes 30` ⇒ **`36801cf12a4f7d9b`**, mit `--no-ai` ⇒ **`6fda83231bdee897`**.

**`--no-ai` ist kein Luxus:** der Mensch läuft mit und ohne Gegner nicht bitgleich, obwohl die KI
seinen Besitz nicht anfasst — `setupOpponents` verschiebt alle Handles um zwei, und `produce()` läuft
Handles aufsteigend (Same-Tick-Sichtbarkeit, `production.h`). Gold 8686 statt 8705, erster Bürger
Tick 5723 statt 5725. Deterministisch und winzig, aber für Balancing-Regressionen will man die KI
abschalten können.

**Kosten:** 183 k Ticks/s mit KI gegen 286 k ohne (Release, 160×160) — amortisiert ~2 µs je Tick, ein
Denkvorgang grob 80 µs gegen ein Tickbudget von 100 ms.


---

### ✅ M15 — Sim-Thread mit eigener Uhr (fertig)

**Ist-Stand (2026-08-29, Devlog 021):** Die Sim läuft auf einem eigenen Thread und taktet sich selbst.
Akkumulator und `IGame::tick` sind aus `platform/app.*` verschwunden; `alpha` kommt aus dem Alter des
gehaltenen Snapshots. Die Naht ist zweigeteilt: `game::SimHost` beantwortet, *was* ein Tick ist —
weiterhin **ohne eine einzige Threading-Primitive** und synchron testbar —, `game::SimRunner`
entscheidet, *wann* und *auf welchem Thread*. Der Host hat dabei seinen Snapshot-Puffer abgegeben:
er veröffentlicht in einen Puffer, den der Aufrufer stellt, und der Ring aus drei Puffern lebt
vollständig im Runner. 114/114 Tests (8 neu), Debug und Release warnungsfrei.

**`worldHash` unverändert, wie zugesagt:** `sim_headless --minutes 30` ⇒ **`36801cf12a4f7d9b`**
(dreimal identisch), mit `--no-ai` ⇒ **`6fda83231bdee897`**. Abnahme ist wieder der Weg durch die
komplette Spielschleife: `neuland --demo --skip 9000` ⇒ **`bed6175456f51221`**, bitgleich mit
`sim_headless --minutes 15` — **mit und ohne Thread**. Save-Version bleibt 5.

**Ein Lease je Frame.** `Game` pachtet in `beginFrame()` genau einen Snapshot, den `event()`,
`frame()`, `gui()` und `prepare()` gemeinsam sehen. Das ist Pflicht: `prepare()` eicht mit `overlay_`
einen kartengroßen Cache darauf, und das HUD hält Referenzen hinein über ganze Funktionen. Ein Test
hält ein Lease über 50 Ticks fest — Tick, Hash und `tiles.data()` stehen still, während die Sim
weiterläuft. Die M13-Zusage „publish alloziert nicht" gilt weiter, jetzt **je Slot**.

**Drei Dinge mussten sim-seitig werden, sonst wäre die Tick-Treue weg:** die Szenario-Zeitleiste
(sonst hinge die Zuordnung Command → Tick am Main-Thread und `--demo --skip` verlöre die
Bitgleichheit), die Aufstiegserkennung (ein Vortick-Delta braucht **lückenlose** Tick-Sicht, der
Main-Thread sieht künftig nur den neuesten Snapshot) und die Autosave-Schwelle (`tick % n == 0`
bricht bei übersprungenen Ticks). Nebeneffekt: nach dem Laden eicht der Host das Vortick-Bild neu —
der Schein-Aufstieg direkt nach F9 ist weg, bisher hielt ihn nur ein Cooldown zurück.

**Drei synchrone Weltwechsel wurden Anfragen** — THREADING.md §10 nannte nur einen davon. Dazu kamen
`loadFrom` aus dem Spielstand-Panel (lief **mitten in `prepare()`**) und `startScenario` aus dem
F1-Panel (`reset()` plus synchrone Tick-Schleife, aufgerufen aus `gui()`). Alle drei laufen jetzt an
einer Tick-Grenze; die Antwort kommt in `frame()` an. `--load` und `--skip` beim Start bleiben
synchron, weil der Thread erst am Ende von `Game::init` startet.

**Command-Journal (im Speicher).** Der Runner hält beim letzten Weltwechsel eine Ursprungskopie und
danach je Tick die Spieler-Commands; Zeitleiste und KI stehen nicht darin, beide sind aus Ursprung
und Szenario reproduzierbar. `verifyReplay()` setzt einen zweiten Host auf den Ursprung und fährt
nach — damit ist „der Thread hat nichts verändert" auch für eine **von Hand gespielte Sitzung**
belegbar, nicht nur für Skript-Läufe. Knopf „Replay pruefen" im F1-Panel.

**Determinismus mit Gegentest** (R10): threaded gegen `--sync-sim`, 1200 Ticks, fünf Wiederholungen,
zusätzlich mit Jitter-Injektion ⇒ jedes Mal derselbe Hash. Der Gegentest: derselbe Command **einen
Tick später** ⇒ **anderer** Hash. Ohne ihn zeigten die Wiederholungen nur, dass der Test nichts
bemerkt hat. Alle Fälle steuern den Takt von Hand (`timeScale 0` + `runTicks`) — keine Zusicherung
hängt an einer Wanduhr.

**Kosten: keine, wie vorhergesagt.** 4× Tempo, `--novsync`, gleiche Kamera: 240 fps / 4,13 ms mit
Thread gegen 240 fps / 4,24 ms inline, Tick 0,03 ms und Publish 0,01 ms in beiden Fällen — der
Unterschied ist Rauschen. Speicher +0,7 MB für die zwei zusätzlichen Snapshot-Puffer bei 160×160
(295,5 gegen 294,8 MB Working Set). Bei 1024² wären es ~+17 MB; dann lohnt der Copy-on-Write-Hebel
aus [THREADING.md](THREADING.md) §14, heute nicht.

**`--sync-sim` ist die A/B-Referenz**, nicht Zierde: liefert es denselben Hash und der Thread-Lauf
nicht, liegt es an der Nebenläufigkeit und nirgends sonst. Dazu ein neuer Preset `linux-gcc-tsan` —
ThreadSanitizer gibt es unter MSVC nicht, gefahren wird er, sobald es eine Linux-Box oder WSL2 gibt.

---

### ✅ M16 — KI-Threads mit Slots und Barriere (fertig)

**Ist-Stand (2026-08-30, Devlog 022):** Die Gegner planen auf **eigenen Threads**, einer je planender
Partei. `sim::aiThink` ist zur Komposition dreier Bausteine geworden (`aiSlots`, `aiPlanFor`,
`aiApply`, alle in `neuland_core` und weiterhin ohne jede Threading-Primitive); der einthreadige Pfad
(`sim_headless`, Tests, `--sync-ai`) und die KI-Threads teilen sich damit denselben Code —
**Gleichheit ist Konstruktion, nicht Zufall.** 120/120 Tests (6 neu), Debug und Release warnungsfrei.

**`worldHash` unverändert, wie zugesagt:** `sim_headless --minutes 30` ⇒ **`36801cf12a4f7d9b`**,
`--no-ai` ⇒ **`6fda83231bdee897`**, `neuland --demo --skip 9000` ⇒ **`bed6175456f51221`** (bitgleich mit
`sim_headless --minutes 15`) — mit KI-Threads, mit `--sync-ai` und mit `--sync-sim`, je dreimal.

**N+1 statt N+2 — ein Widerspruch im eigenen Dokument.** THREADING.md §7 beschrieb N+2, §12
versprach für M16 „`worldHash` unverändert"; beides geht nicht. Nachgerechnet: `aiThink` läuft am
*Anfang* des Ticks, liest also den Zustand vom Ende des Vorticks — genau das, was Snapshot(N) trägt.
Die KI auf Snapshot(N) planen zu lassen und im nächsten Tick anzuwenden ist deshalb **keine Latenz**,
sondern nur ein anderer Rechenzeitpunkt. Zeitbudget bleibt die ganze Tick-Lücke (~100 ms bei 1×,
25 ms bei 4×) gegen gemessene **0,03 ms** Denkzeit. N+2 hätte nur Jitter-Reserve gekauft und dafür
den Hash gekostet — plus ein Problem, das N+1 nicht hat: dort läge beim Speichern immer ein Plan „in
der Luft", der weder in der `World` steht noch in Save v5. §7 ist umgeschrieben.

**`PlayerCommand` trägt jetzt `seq`** (seit M12 angekündigt): aus der impliziten Reihenfolge ist eine
**prüfbare** geworden — `lockstepBefore`/`lockstepSort` machen `(tick, slot, seq)` (R4) zu einem
Vergleich statt zu einer Gewohnheit. Der Slot ist bewusst die Partei; ein Netzwerk-Peer in M17 ist
genau das. `sim::step` sortiert nicht selbst — dort ist die Liste Eingabe, und Tests bauen sie
absichtlich verdreht. Sortiert wird beim Zusammenführen im `SimHost`, wo es heute ein No-op ist.

**Eine Gleichwertigkeit, die geprüft statt geglaubt wird.** Vor M16 schrieb `aiThink` den
Folgezustand jeder Partei sofort in die Welt; Slot 3 plante gegen eine Welt, in der Slot 2 sein
`ai`-Feld schon aktualisiert hatte. Auf Threads planen alle auf **demselben** Snapshot. Das trägt nur,
weil `aiCommands` fremde `ai`-Einträge nicht liest — ein Test verbiegt sie und verlangt dieselben
Commands.

**Kein vierter Snapshot-Puffer nötig.** Der Entwurf sah ein Lease für die Planer und `kSlots` 3→4
vor. Beim Bauen zeigte sich: zwischen „publish + anstoßen" und „einsammeln + nächster Tick" schreibt
der Sim-Thread keinen Puffer — die Planer lesen eine Welt, die garantiert stillsteht. `kSlots` bleibt
3, `Publish uebersprungen` bleibt 0.

**Verifikation:** 5 Wiederholungen threaded gegen `--sync-ai` und gegen den einthreadigen Lauf, dazu
dreimal mit Jitter (der sitzt jetzt im Planer-Thread und trifft die Barriere); **1/2/4/7
Planer-Threads** über einen Spielstand eingespielt, mit `CHECK` auf `stats().aiThreads`; und der
Gegentest: verdrehte Slot-Reihenfolge ⇒ **anderer** Hash, `lockstepSort` stellt ihn wieder her. Der
Replay-Prüfer aus M15 ist dabei der schönste Beleg — er fährt eine live mit KI-Threads gespielte
Sitzung mit der KI **im Tick** nach und kommt bitgleich heraus.

**Kosten: keine, auch beim Speicher nicht.** 240 fps / 4,05 ms mit Threads gegen 4,16 ms inline
(Rauschen). Speicher **295,7 MB gegen 296,3 MB** bei einem zusätzlichen Thread: der `AiScratch` ist
nicht dazugekommen, er ist nur vom Sim- auf den Planer-Thread **umgezogen** (beide halten ihn
`thread_local`). Erst der zweite Gegner kostet ~0,6 MB bei 160×160, hochgerechnet ~26 MB bei 1024².
Damit ist die in [THREADING.md](THREADING.md) §14 offene Entscheidung beantwortet: **die KI plant,
sie simuliert keine Varianten durch.**

---

## Weiterer Fahrplan: M18–M23 (aus den offenen Punkten)

**M17 (Netzwerk-Lockstep) ist zurückgestellt** (Entscheidung 2026-09-01): Mehrspieler ist am Anfang
nicht wichtig, wichtig war, dass der **Grundstein liegt** — und der liegt vollständig. Slots sind
Parteien, `PlayerCommand` trägt `player`/`slot`/`seq`, `lockstepBefore`/`lockstepSort` machen die
Ordnung `(tick, slot, seq)` zu einem prüfbaren Vergleich, die Barriere im `SimRunner` steht, das
Command-Journal samt `verifyReplay()` belegt eine von Hand gespielte Sitzung, und `--sync-sim` /
`--sync-ai` entscheiden jeden Determinismusverdacht in einem Lauf. Was M17 noch zu klären hat, ist
allein die **Latenz** über eine Leitung ([THREADING.md](THREADING.md) §7/§12) — nichts davon verfällt
durch das Warten.

Stattdessen werden die Einträge aus „Offene Punkte" zu benannten Meilensteinen. Reihenfolge nach
demselben Grundsatz wie M12→M14: **erst Datenmodell und Kosten, dann Spielinhalt, dann Politur.**

| | Inhalt | Threads? | `worldHash` | Save |
|---|---|---|---|---|
| ✅ **M18** | Große Karte: 512² **wählbar** (Startmenü, 160² bleibt Standard), Minimap-Downsampling, Spatial Index, Pfad-Spitzen, Speicherbudget | nein | **unverändert** (Kartenwechsel entfiel) | **v6** (Migrationsnaht, v5 lesbar) |
| ✅ **M19** | Straßen sind keine Gebäude mehr (`Tile::roadOwner`, der alte **M12b**), eine Wahrheit in `roads.h`, Save v7 mit Migration v5/v6 | nein | **einmalig gebrochen** (`36801cf12a4f7d9b` → `1d31b5dadfe6c00f`) | **v7** (v5/v6 lesbar) |
| ✅ **M20** | KI mit Tiefe: Profil (3 Achsen × 3 Stufen, Presets leicht/normal/schwer), Lagerbedingungen, Abriss, mehrere Inseln, KI zur See, Territorium „wer zuerst da war", Hauptmenü mit Startinsel/Gegnern | nein | **einmalig gebrochen** (`1d31b5dadfe6c00f` → `668405b7384f2267`) | **v8** (v5/v6/v7 lesbar) |
| ✅ **Rodung** | Zwischenschritt nach M20: Werkzeug „Roden" (`ClearForest`), Bauen auf Wald rodet den Footprint, Bauplatzsuche meidet Wald bis es keinen Platz gibt, KI rodet auf allen Stufen (`keepForest` bei normal/schwer) | nein | **einmalig gebrochen** (`668405b7384f2267` → `7c568185111f2488`; `--no-ai` unverändert) | unverändert (v8) |
| ✅ **M21** | Handel & Preise: Eingeborenendörfer (neutrale Partei, Karrenhandel über Land), statische Preise, Routen mit 2..8 Stops und Wartebedingung, kleine Werft, KI kauft beim Dorf, Menürolle „Eingeborene" | nein | **einmalig gebrochen** (`7c568185111f2488` → `666513704a7ecbb1`) | **v9** (v5–v8 lesbar) |
| ✅ **Flüsse** | Zwischenschritt nach M21 ([Devlog 029](docs/devlog/029-fluesse-und-bruecken.md)): `Terrain::River` vom Berg zum Meer (1–2 Tiles breit, große Inseln zwei), Brücke = Straße auf Fluss (`bridge`-Kosten, Ufer-Regel), Wegsuche brückt nur ohne Alternative, `hubSpot` meidet Mündungen, `--no-rivers` | nein | **einmalig gebrochen** (`666513704a7ecbb1` → `a842243a1ecb0c9a`; `--no-rivers` = M21) | unverändert (v9, Terrain-RLE kennt `river`) |
| ✅ **KI-Tempo** | Zwischenschritt nach den Flüssen ([Devlog 030](docs/devlog/030-ki-bautakt.md)): die Gegner-KI baut über alle drei Stufen langsamer — `thinkTicks` 60/40/30 → **120/80/60** in `ai.json`, nichts sonst. Der Aufbau war nach 2–4 Spielminuten fertig und damit kein Wettlauf; jetzt braucht er 3–6 | nein | **einmalig gebrochen** (`a842243a1ecb0c9a` → `7c959a3dfb186abc`; `--no-ai` unverändert) | unverändert (v9) |
| ✅ **Arbeitsradius** | Zwischenschritt nach dem KI-Bautakt ([Devlog 031](docs/devlog/031-arbeitsradius.md)): gleiche Produktionsgebäude teilen ihren `resource.radius` nicht mehr — wer zuerst gebaut hat (`builtTick`, dann Handle, wie `territoryCheck`), beansprucht so viele Tiles, wie er für 100 % braucht (`resource.tiles`), der Rest bleibt für die Jüngeren liegen. **Kein Mindestabstand, keine neue Bauregel**: die Strafe ist allein die Effizienz | nein | **einmalig gebrochen** (`7c959a3dfb186abc` → `8c9e4b56a5662e4f`; `--no-ai` unverändert) | unverändert (v9) |
| ✅ **M22** | Bedienung ([Devlog 032](docs/devlog/032-m22-bedienung.md)): Checkbox, ziehbarer Scrollbalken, Fokusmodell + Tastatur (Tab/Space/Pfeile), Texteingabe, freie Spielstandsnamen (`SaveMeta::name` + `saveSlug`), zentrale Keymap mit Umbelegen, Gruppen „Anzeige"/„Tasten" | nein | **unverändert** (`8c9e4b56a5662e4f`) | **unverändert** (v9, `meta.name` optional angehängt) |
| ✅ **Kartendrehung** | Zwischenschritt nach M22 ([Devlog 034](docs/devlog/034-kartendrehung.md)): Ansicht in 90°-Schritten drehen (`Q`/`E`, `Bild ↑/↓`), `gfx::ViewRot` als einzige Naht Welt-Tile ↔ View-Tile, Sprite-Varianten `_r1.._r3` mit Spiegel-Rückfall (`RotatedSprite`), Straßenarme/Schaum/Schiffs-Heading umindiziert, Panorama dreht mit, Minimap bleibt Nord-oben, Kompass-Leiste (Drehknöpfe + Rose, Klick = Norden) | nein | **unverändert** (`f53c7f5f2484c130`) | **unverändert** (v9, `meta.camera.rot` optional angehängt) |
| ✅ **Gebäude-Drehung** | M23.5 vorgezogen ([Devlog 035](docs/devlog/035-gebaeude-drehung.md)): Gebäude beim Bau mit `,`/`.` drehen, `sim::footprintOf` als einzige Naht (ungerade Drehung transponiert den Footprint, Werft 3×2 ↔ 2×3), `rot` in `PlaceBuilding`/`FoundKontor`, Zyklus je nach Sprite (`buildRotSteps`: 1 richtungslos, 2 Spiegel-Rückfall, 4 gezeichnete Ansichten), Tempo zieht auf `Bild ↑/↓` (einmalige `settings.json`-Migration) | nein | **unverändert** (`f53c7f5f2484c130`, `--no-ai` `5323d1e69719bc58`) | **unverändert** (v9, `Building::rot` lag schon drin) |
| ✅ **KI-Produktionsketten** | Zwischenschritt nach M23.5 ([Devlog 037](docs/devlog/037-ki-produktionsketten.md)): normal/schwer setzen Kettengebäude zuerst in Fenstern um den Kettenpartner (`economy[].chainRadii` `[10]` / `[5, 10]`) und bewerten nach **Transportweg** (neue Straße + `roadPath` zum Partner) statt Kontornähe; Partnerwahl „wenigste Gegenstücke im Karrenradius"; Markthaus-Score wiegt Landgewinn gegen Straße (20 Tiles je Straßentile); leicht wählt wie M20 | nein | **einmalig gebrochen** (`f53c7f5f2484c130` → `d46d4363444f21c5`; `--no-ai` unverändert) | unverändert (v9, `AiEconomyDef` ist Def-Datum) |
| ✅ **Auswahl per Sprite** | Zwischenschritt nach den KI-Produktionsketten ([Devlog 038](docs/devlog/038-auswahl-per-sprite.md)): der Klick trifft die **Silhouette** des gezeichneten Sprites statt der Bodenraute (`gfx::footprintHitTest` als exakte Umkehr von `drawFootprint`, Alpha aus der CPU-Kopie des Atlas), die Auswahl bekommt eine Kontur (`outline.frag`, dritte Pipeline) **zusätzlich** zu den Grundrissrauten; Abriss und Schiffsauswahl ebenso pixelgenau (inkl. Wimpel), Schiff gegen Gebäude über die Sortiertiefe, **Gleichstand gehört dem Schiff** (angedockt trifft `entityDepth` exakt die Streifentiefe des Anlegers — wie im Bild, wo der stabile Sort das später eingefügte Schiff oben lässt); ausgewähltes Schiff bekommt dieselbe Kontur wie ein Gebäude, weil seine Auswahl-Raute unter dem Plankendeck liegt | nein | **unverändert** (reiner Ansichtscode, kein `neuland_core`-Quelltext berührt) | **unverändert** (v9) |
| ✅ **Animationen (Stufe 1)** | Zwischenschritt nach den KI-Markthäusern ([Devlog 045](docs/devlog/045-animationen.md)): Bildfolgen über die Namenskonvention `<name>[_<dir>][_a<frame>][_r<rot>].svg` (die Dateien *sind* die Registrierung, `SpriteLibrary` scannt ohnehin rekursiv), Tempo und Ankerpunkte in `assets/defs/animations.json`; zwei Platzierungen — **Frame-Swap** (Karren, Läufer mit je vier echten Blickrichtungen über `ViewRot::heading4`) und **Overlay** (mittenverankertes Billboard über einem Gebäude: die Mühlenflügel, später Rauch, Sägeblatt, Flagge); drei Antriebe, alle **zustandslos** — `Building::progress` (die Sim zählt bereits: steht still ohne Arbeit, folgt Effizienz und Spieltempo), zurückgelegte Strecke, freilaufende Echtzeit. Die Flügel wurden ein Overlay statt eines Frame-Satzes, weil 8 Bilder × 4 Drehvarianten des ganzen Gebäudes den Atlas gesprengt hätten (~4,1 statt ~0,46 Mio. Pixel je Zoomstufe); Treffertest, Auswahl-Kontur, Bau-Ghost und Menü-Kachel ziehen mit, Bild und Treffer gehen durch **einen** Helfer (`Game::buildingFrame`). 106 → 145 Sprites, weiterhin **eine** Atlas-Seite je Stufe. | nein | **unverändert** (reiner Ansichtscode; die Phase ist eine Funktion des Snapshots, keine Variable) | **unverändert** (v9) |
| ✅ **Vorwärmen aller Zoomstufen** | Zwischenschritt nach den Animationen ([Devlog 046](docs/devlog/046-vorwaermen.md)): `Game::init` legt **alle acht** Zoomstufen an und reiht sie als Hintergrundjobs ein (von der Startstufe nach außen), statt wie bisher nur ±1 vorzuwärmen — damit ist nach dem Start **jeder** Zoomwechsel frei, auch der Sprung über mehrere Stufen. Der Rasterizer wird dafür ein **Thread-Pool** (`--raster-threads N`, Vorgabe `min(Kerne−1, 4)`); plutosvg trägt das nachweislich (kein globaler veränderlicher Zustand im Renderpfad). `integrate` packt eine Stufe erst, wenn sie vollständig ist, sortiert nach Höhe (FFDH) und verteilt sie über Frames — ohne diese Kopplung kostete das Byte-Budget eine **ganze Atlas-Seite** (9 statt 8). **Preis: die 512 MB CPU + 512 MB GPU aus M18.7 stehen jetzt ab Sekunde eins** statt erst, wenn jemand einmal durch alle Stufen gezoomt hat (Stufen werden nie freigegeben — das Dach war vorher dasselbe, nur später). | ja (Pool statt einem) | **unverändert** (kein `neuland_core` berührt) | **unverändert** (v9) |
| ✅ **Linux-Sanitizer** | Zwischenschritt nach dem Vorwärmen ([Devlog 047](docs/devlog/047-sanitizer-linux.md), M23 Punkt 4): erstmals TSan und ASan+UBSan auf Linux gefahren — `sim_tests`, `sim_headless` und das **volle Spiel**. TSan fand genau **ein** Race: der Zähler des Test-Jitters in `SimRunner` (`jitterState_`, jetzt `thread_local`); Barriere, Snapshot-Ring, Planer-Pool und Raster-Pool sind ohne Befund. ASan/UBSan ohne Fund, LSan nur SDL/X11. Neu: Preset `linux-gcc-asan`, Build-Preset `linux-gcc-tsan-game`, `tools/sanitizers/*.supp`, `kTimeBudgetScale` in den Tests (Zeitbudgets ×10 unter Sanitizer). | nein (Fix an bestehendem Code) | **unverändert** (kein `neuland_core` berührt) | **unverändert** (v9) |
| ✅ **Sprite-Sortierung** | M23 Punkt 1 ([Devlog 049](docs/devlog/049-sprite-sort.md)): `SpriteBatch::upload` sortiert `{depthKey, idx}`-Paare per stabilem Radix (`gfx/sprite_sort.h`, SDL-frei, Orakel-Test gegen `stable_sort`) statt die 56-B-Nutzlast per `stable_sort`; nur noch 36 B je Sprite (`SpriteGpu`) wandern in Sortierreihenfolge direkt in den gemappten Transfer-Buffer, der 1-MB-`memcpy` entfällt. `Sort` 0,19 → 0,06 ms, `Prepare` 0,49 → 0,34 ms (Release, 2560×1600, 9458 Sprites). Neu: `Upload`-Zeile im F1-Panel, `--debug` öffnet das Panel beim Start. | nein | **unverändert** (kein `neuland_core` berührt) | **unverändert** (v9) |
| ✅ **Kachelschleife exakt** | M23 Punkt 3 ([Devlog 050](docs/devlog/050-kachelschleife.md)): `gfx::visibleBand`/`rowSpan` (iso.h) rechnen das Sichtband in (vx−vy, vx+vy) geschlossen aus; die Schleife besucht 7907 statt 13 871 Kacheln für 7857 sichtbare, Sprite-Zahl bitgleich, `Tiles` 0,18 → 0,15 ms; Orakel-Test „genau dann, wenn" über Drehung × Zoom × DPI × Viewport. `drawRect` inline im Header (kein messbarer Effekt auf GCC). F1-Panel zeigt „durchlaufen". | nein | **unverändert** | **unverändert** (v9) |
| ✅ **Review 2026-09** | Querschnitt ([Devlog 051](docs/devlog/051-review.md)): Stop-Reihenfolge SimRunner, verlorenes Aufwecken, Inbox beim Weltwechsel, `validateLoaded` + BereichsprÃ¼fung beim Laden, Typfehler in Defs/Settings ohne Absturz, atomares Speichern, Zeitleiste im Spielstand (`meta.scenario`), Atlas-CPU-Kopie nur Alpha (128 statt 512 MB), `AiRound` statt 900-Zeilen-`aiCommands`, `game_hud`/`game`/`sim_tests` aufgeteilt, CI + `NEULAND_WERROR` + `-ffp-contract=off`. | nein | **unverÃ¤ndert** (Referenz-Hashes bitgleich) | **unverÃ¤ndert** (v9; `meta.scenario` optional) |
| ✅ **3D-Spike** | Zwischenschritt nach dem Review ([Devlog 052](docs/devlog/052-render3d-spike.md)): `--render3d` zeichnet die Welt als 3D-Szene mit freiem Zoom und freier Drehung — zweiter Renderer hinter demselben Snapshot, Sprite-Pfad bleibt Standard. Gelände als Höhenfeld aus dem Tile-Gitter (`game/terrain3d`, 32er-Chunks), Gebäude/Einheiten als Platzhalter-Körper, eigener Szene-Pass mit Tiefenpuffer + MSAA (`GpuDevice::beginScenePass`), Orbit-Kamera (`gfx/camera3d.h`), Treffertest per Strahl. Nähte: `prepareWorld2d`/`prepareWorld3d`, `Game::tileUnderPx`, `BuildMode::describeGhost`. D3D12 und Maus-Bedienung noch ungeprüft | nein | **unverändert** (`--demo --skip 6000` mit und ohne: `c48f74944c382ee2`) | **unverändert** (v9; im Stand steht weiter die 2D-Kamera) |
| ✅ **3D-Modelle** | Erster Schritt zum 3D-Hauptpfad ([Devlog 053](docs/devlog/053-modelle-und-instancing.md)): **entschieden ist, dass 3D der Hauptpfad wird und der Sprite-Pfad entfällt.** Gebäude, Wohnstufen, Schiff, Karren, Läufer und Bäume kommen aus `assets/defs/models.json` (acht Bausteine, Palette, Parteifarbe `party`, Rotoren mit den Antrieben aus `game/anim.h`), liegen als ein Netz auf der GPU und werden instanziert gezeichnet (`gfx/model_mesh`, `model.vert`); in `game_render3d.cpp` steht keine Form und keine Modellfarbe mehr. `Tiles` 1,47 → 0,50 ms. Werkzeuge: F1 „Modelle neu laden", `--model-sheet` | nein | **unverändert** (`c48f74944c382ee2`) | **unverändert** (v9) |
| ✅ **Sprite-Renderer entfernt** | [Devlog 054](docs/devlog/054-sprite-pfad-entfernt.md): die 3D-Szene ist der einzige Renderer der Welt, `--render3d` entfällt als Schalter. Weg sind Iso-Kamera und `ViewRot` (`gfx/iso.h`), Streifen-Sprites und Silhouetten-Treffertest (`footprint_draw.h`), Sprite-Bildfolgen (`gfx/anim.h`, `animations.json`), Wasser- und Kontur-Pipeline des Sprite-Batch, die acht Zoomstufen samt Vorwärmen, 107 Welt-SVGs, `tools/gen-sprites` und die `sprite`-Felder der Defs. Das Bau-Menü zeigt Vorschaubilder der Modelle (`gfx/icon_atlas`). Sprites gibt es nur noch fürs HUD | nein | **unverändert** (`c48f74944c382ee2`) | **unverändert** (v9; 3D-Kamera optional unter `meta.camera.view3d`, ältere Stände werden umgerechnet) |
| ✅ **Interaktion 3D** | [Devlog 055](docs/devlog/055-interaktion.md): Auswahl-Kontur im Bildraum (Maske der markierten Instanzen + Ring, `gfx/outline_pass`; weiß für die Auswahl, rot im Abriss-Modus), Treffertest gegen die Dreiecke des Modells samt Rotoren (`gfx::rayRange`, der Quader ist nur Vorfilter), Bodentreffer gegen Gelände und Wasserfläche statt gegen die Ebene (`terrain3d::rayHit`). `buildingInstances3d`/`shipInstances3d` sind die eine Quelle für Zeichnen, Kontur und Treffer. Schalter `--select`, `--demolish-at` für die Sichtprüfung ohne Maus | nein | **unverändert** | **unverändert** (v9) |
| ✅ **Licht, Schatten, Texturen** | [Devlog 056](docs/devlog/056-licht-schatten-texturen.md): Schattenkarte der Sonne (eigener Tiefen-Pass, 4096², weich gefiltert; Ausschnitt exakt aus Sichtpyramide × Geländeschicht, rastet in Texelschritten ein — `gfx/shadow_fit.h`), Licht aus `models.json` (`light`), Texturen ohne Bilddateien: Materialien als Zahlen in `models.json` → nahtlose Graustufenkacheln (`gfx/texture_gen`, sechs Muster), die die Farbe der Fläche modulieren; Lage aus Punkt und Normale statt aus Texturkoordinaten, Boden mit vier überblendeten Schichten. `MeshVertex` 16 → 20 Byte (Material). Schalter `--shadows N`, F1: „Schatten"/„Texturen" | nein | **unverändert** | **unverändert** (v9) |
| ✅ **Grafik-Einstellungen** | [Devlog 057](docs/devlog/057-grafik-einstellungen.md): Gruppe „Grafik" im Einstellungen-Fenster — Schatten (Aus/Mittel/Hoch), Kantenglättung (nur verfügbare Stufen), Texturen; wirkt sofort (`Game::applyGraphics3d`, vorgemerkt wie VSync) und steht in `settings.json` (`graphics`). `--shadows`/`--msaa` haben Vorrang. Die F1-Haken aus Devlog 056 entfallen. Schalter `--settings <gruppe>`, `--gfx-cycle` für die Sichtprüfung ohne Maus | nein | **unverändert** | **unverändert** (v9) |
| ✅ **Wasser und Küste** | [Devlog 058](docs/devlog/058-wasser-und-kueste.md): die Uferlinie ist die 0,5-Linie eines Felds „Landanteil" (bilinear zwischen den Kachelmitten) statt der Kachelkante — Ecken rund, Treppen schräg, flach → tief als Verlauf. Küstenkacheln fein vernetzt (4×4), alle Punkte sind Knoten eines weltweiten Rasters (bitgleiche Nähte, kein T-Stoß). `terrain3d::tileSurface` ist die eine Quelle für Netz, Fahrhöhe und Mausstrahl. Wasser: gebogene, in der Ferne ausblendende Wellen (keine Streifen), Brandung, nasser Sand. Karren fahren auf dem Brückendeck | nein | **unverändert** | **unverändert** (v9) |
| ✅ **Abholreihenfolge + Auslastung** | [Devlog 059](docs/devlog/059-abholreihenfolge-und-auslastung.md), Spielstand test123: Hub-Karren wählen bei gleich vollem Puffer den **nächstgelegenen** Betrieb statt den mit dem kleinsten Handle (eine Mühle am Kontor staute 55–60 % der Zeit, jetzt 8–15 %). Die Sim misst je Hub die Auslastung der Karren (`hubCartLoad`, Träger `needAcc[0]`, kein Save-Bump); Info-Panel von Kontor/Markthaus zeigt sie samt wartender Betriebe. KI: überlasteter Hub (85 % + 3 wartende) erlaubt ein Markthaus über die Häuserzahl hinaus — auf der Standardkarte derzeit ohne messbare Wirkung; das Sparen darauf ist gebaut, aber abgeschaltet. Abnahme `see-automat` über einen Zeitraum statt am Stichtag | nein | **gebrochen** (15 min `2388e97031de06fc`) | **unverändert** (v9) |
| ✅ **Modelle aus Blender** | [Devlog 060](docs/devlog/060-modelle-aus-blender.md): Karren (Ochsenkarren, 792 Dreiecke) und Einwohner (168) sind in Blender gebaute Netze mit Animation, erzeugt über das Blender-MCP. Weg: `art/models/*.blend` → `tools/blender/export_glb.py` → `assets/models/*.glb` → `"mesh"` in `models.json`. Neuer glTF-Leser `data/mesh_asset` (SDL-frei); Animation als starre Teile: je bewegtem Knoten 49 Stützstellen, im Renderer gemischt, Antrieb wie bei den Rotoren (`distance`). `colors` färbt Materialien um, `party` trägt die Parteifarbe | nein | unverändert | unverändert |
| ✅ **Schoner aus Blender** | [Devlog 061](docs/devlog/061-schoner-aus-blender.md): `ship:schooner` als Netz aus Blender (Rumpf als Loft durch Spanten, zwei Masten mit Rahsegeln, Klüver, Kajüte; 904 Dreiecke), Bergholz und Flagge in Parteifarbe, Planken- und Tuchtextur. Umlauf `segeln` (`time`, 6 s): Rollen, Stampfen, Segel atmen, Flagge schlägt. Dazu: bewegte Netz-Teile liegen jetzt in Tiles (Texturen) | nein | unverändert | unverändert |
| ✅ **Kontor + Markthaus aus Blender** | [Devlog 062](docs/devlog/062-kontor-und-markthaus-aus-blender.md): beide Gebäude als detaillierte Netze aus Blender (Kontor 4536 Dreiecke: Lagerhaus, Walmdach in Parteifarbe, Hof, Schuppen, Ladekran; Markthaus 4082: Fachwerk, Laubengang, drei Marktstände). Bewegt: Flagge/Wimpel, Banner, Kran, Schild, Markisen (`time`). Bauskripte `tools/blender/build_kontor.py`, `build_markthaus.py` im Repo | nein | unverändert | unverändert |
| ✅ **Ausbaustufen + Produktion nach dem Vorbild** | [Devlog 065](docs/devlog/065-ausbaustufen-und-produktion-nach-dem-vorbild.md): Kontor I–IV (Lager 100/170/250/330, Karren 2/3/3/4) und Markthaus I–III (Karren 2/3/4) per Command `UpgradeBuilding`, freigeschaltet über die Bevölkerung (30 Siedler, 100/250 Bürger), bezahlt mit Gold, Holz, **Ziegel** vom neuen **Steinmetz** (Berg im Radius). `Building::level` im Padding, nur gesetzt gehasht/gespeichert. Raten: Gebäudeverhältnisse und Kettenleistung des Originals (4 Höfe : 2 Mühlen : 1 Bäckerei, 2 : 1 bei Wolle/Zucker), Umwandlung 1:1; Verbrauch unverändert. Verarbeiter-Puffer zählt die Ladung anderer Karren mit. KI baut aus (Überlast/Lagerdeckel) und setzt einen Steinmetz. Modelle je Stufe aus Blender (`<id>@<stufe>`, `LEVEL` in den Bauskripten). Nachtrag: Start mit 20 Holz (alle Karten), Kontor-Unterhalt 15, Demo-Szenarien wachsen in `build`-Etappen (erster Bürger Tick 13894) | nein | **gebrochen** (15 min `e5546846861baa8b`) | **unverändert** (v9, `level` optional) |
| ✅ **Alle Modelle aus Blender** | [Devlog 066](docs/devlog/066-alle-modelle-aus-blender.md): die 22 übrigen parts-Modelle (Wohnstufen, Betriebe, Felder, Weide, Werft, Steg, Dorf, Bäume) als Netze aus Blender, je ein Bauskript `tools/blender/build_<id>.py`; nur die Straße bleibt parts. Jedes Gebäude hat eine verspielte Animation (Clip `spiel`, `drive: time`: Hühner, Katzen, Möwen, Rauch, Lamm, Papagei …), Kontor/Markthaus auf allen Stufen nachgerüstet. Engine: `clip` als Liste (je bewegter Knoten ein Clip mit eigenem Antrieb), Bäume aus Netzen (`gfx::buildStatic`). Budgets: Haus ≤ 1500, Betrieb ≤ 2500, Feld ≤ 450, Baum ≤ 70 Dreiecke | nein | unverändert | unverändert |
| ✅ **Sichtbare Arbeiter + Effizienz-Schild** | [Devlog 067](docs/devlog/067-arbeiter-und-effizienz-schild.md): solange ein Holzfäller arbeitet, geht ein Holzfäller zu einem Baum seines Radius, fällt ihn und trägt den Stamm heim; der Fischer rudert hinaus, angelt und rudert zurück. Der Weg ist der Produktionsfortschritt (hin bis 25 %, Arbeit, zurück ab 75 %): bei Phase 1 ist er am Haus, genau wenn der Puffer hochzählt. Zustandslos (`game/workers.h`: Ziel je Zyklus aus `tick - progress / efficiency`), Modelle `worker:<id>`/`workspot:<id>` mit `trip`/`reach`. Beim Bauen steht die Effizienz als Schild über dem Geisterbild (`ui::ghostEfficiency`); `--place-at id,x,y` für die Sichtprüfung | nein | unverändert | unverändert |
| ✅ **GitHub-Releases** | [Devlog 068](docs/devlog/068-github-releases.md): ein Tag `vX.Y.Z` baut über `.github/workflows/release.yml` Setup-EXE (Windows), `.deb` (Ubuntu 26.04, im Container) und Flatpak und veröffentlicht sie als Release, Vorbild proton-forge: Tag = `project(neuland VERSION …)`, Notizen aus `CHANGELOG.md` (Pflicht), Metainfo-`<release>` (Pflicht), Probelauf auf einem Branch ohne `publish`. Dafür: `paths::init` kennt `<exe>/../share/neuland`, Linux-`install()` in der Komponente `neuland`, libstdc++ statisch, `neuland --version`, App-Icon. Ablauf in [RELEASE.md](RELEASE.md) | nein | unverändert | unverändert |
| ✅ **Übersetzung** | [Devlog 069](docs/devlog/069-uebersetzung.md): das ganze Spiel ist übersetzbar — der englische Text im Code ist der Schlüssel (`tr`, Hash zur Kompilierzeit, flache Tabelle), Deutsch liegt in `assets/lang/de.json`. Vorgabe ist die Sprache des Betriebssystems, Rückfall Englisch. Weitere Sprachen als JSON-Datei im Benutzerordner, ohne Neubau (`--new-lang`, `--check-lang`) |
| ✅ **HUD-Grafik verkleinert** | [Devlog 070](docs/devlog/070-hud-grafik-verkleinert.md): SpriteLib und Atlas dienen seit 054 nur noch dem HUD, waren aber noch für die Iso-Welt bemessen. Jetzt eine 1024²-Seite (4 MB) statt einer 4096²-Seite (64 MB) **je HUD-Größe**; Rasterizer-Pool, Disk-Cache, Vorwärmen und `--sync-raster`/`--raster-threads` entfallen. Dazu ein verlorenes Aufwecken beim Beenden der KI-Planer behoben. | ja (Pool entfällt) | **unverändert** | **unverändert** |
| ✅ **Straßen: organisch, Feldweg und Steinweg** | [Devlog 071](docs/devlog/071-strassen-organisch-und-steinweg.md): Straßen werden aus einem Abstandsfeld geschnitten (Kurven, weicher Rand) und reichen bis an ihre Gebäude. Steinweg für 10 Gold + 1 Ziegel, +50 % Tempo für Karren und Bewohner, Wegsuche nach Zeit statt Länge, KI pflastert stark befahrene Wege. Spielstand v10 | nein | Def-Indizes verschoben, Verhalten ohne Steinweg bitgleich | **v10** (v9 wird migriert) |
| ✅ **Straßen mit Spuren und Randsteinen** | [Devlog 072](docs/devlog/072-strassen-mit-spuren-und-randsteinen.md): Feldweg mit fester Kante, Kies, Fahrspuren in Karrenbreite und bewachsenem Mittelstreifen, Steinweg mit gewölbtem Pflaster; Randsteine, Grasbüschel und Feldsteine aus Blender, ins Gelände gebacken | nein | unverändert | unverändert |
| ✅ **Wiese mit Blumen** | [Devlog 073](docs/devlog/073-wiese-mit-blumen.md): Grastextur aus einzelnen Halmen statt Rauschen, Farbflecken über viele Kacheln, dazu Grasbüschel, Blumen, Büsche, Steine und Waldpilze aus Blender, ins Gelände gebacken | nein | unverändert | unverändert |
| ✅ **Strand, Wald und Berge** | [Devlog 074](docs/devlog/074-strand-wald-und-berge.md): gerippelter Sand, Waldboden aus Laub und Moos, gebrochener Fels mit scharfer Schneekante; Muscheln, Treibholz, Dünengras, Farn, Baumstämme und Felszacken aus Blender, ins Gelände gebacken | nein | unverändert | unverändert |
| ✅ **Neue Bäume** | [Devlog 075](docs/devlog/075-baeume.md): zehn Arten aus Blender statt drei, in Beständen statt gleichmäßig gemischt, kein Baum steht mehr im anderen; der Baum des Holzfällers passt dazu | nein | unverändert | unverändert |
| ✅ **Gebirgsketten** | [Devlog 076](docs/devlog/076-gebirgsketten.md): je Insel eine zusammenhängende Kette mit Ausläufern statt verstreuter Einzelberge, seitlich versetzt, damit eine große Ebene bleibt; Höhe wächst mit dem Abstand zum Rand, scharfe Fels- und Schneelinie; am Fuß ist Platz für spätere Minen | nein | **gebrochen** (andere Karte) | unverändert |
| ✅ **Leben im Küstenwasser** | [Devlog 077](docs/devlog/077-leben-im-kuestenwasser.md): klares, türkises Flachwasser mit Lichtnetzen am Grund; Korallenriffe, Seegraswiesen, Tang, Riesenmuscheln und Seeigel aus Blender; Wasserpflanzen wiegen sich in der Strömung | nein | unverändert | unverändert |
| ⬜ **M23** | Render-Feinschliff (✅ Punkt 1 und 3, s. o.), ~~Rasterizer-Thread~~ (gebaut in 036, entfallen mit 070), Linux/TSan/ASan (✅ gefahren, s. o.), Ton-/Asset-Politur | ja (einer) | unverändert | unverändert |
| ✅ **Messbasis für die Warenketten** | [Devlog 078](docs/devlog/078-messbasis-warenketten.md): `tools/measure-ai.py` misst die KI über 96 Seeds und vergleicht zwei Stände, Ergebnis in `docs/messungen/`; im Spiel unverändert | nein | unverändert | unverändert |
| ✅ **Größerer Hausvorrat** | [Devlog 079](docs/devlog/079-hausvorrat.md): Häuser haben 12 statt 3 Plätze für Waren, getrennt von den Eingangspuffern der Betriebe; mehr Plätze heißt nur eine Zahl ändern (`kMaxNeeds`); im Spiel unverändert | nein | unverändert | **v11** |
| ✅ **Eisenvorkommen** | [Devlog 080](docs/devlog/080-eisenvorkommen.md): jede Insel hat am Fuß ihres Gebirges 1–2 Vorkommen mit je 100 Eisenerz, sichtbar als rostiger Fels mit Erzbrocken; Anzahl und Menge in `islands*.json`; Dörfer und Kontore halten Abstand; noch ohne Mine | nein | Vorkommen gehasht, Verhalten gleich (außer ein Dorf oder Kontor weicht aus) | **v12** |
| ✅ **Gebäude freischalten** | [Devlog 081](docs/devlog/081-gebaeude-freischalten.md): `"requires"` in `buildings.json` sperrt ein Gebäude, bis die Partei einmal so viele Einwohner hatte; danach bleibt es frei. Stand auf der Kachel im Baumenü, Meldung beim Freischalten, KI übergeht Gesperrtes. Noch kein Gebäude nutzt es | nein | Höchststand gehasht, Verhalten gleich | **v13** |
| ✅ **Eisenmine** | [Devlog 082](docs/devlog/082-eisenmine.md): baut das Vorkommen neben sich ab, 1 Erz je 30 s, bis es leer ist; frei ab 50 Siedlern. Eigener Zustand „erschöpft“ mit Meldung; die Mine dreht sich selbst zum Berg. Modell mit Stollen, Lore und Fledermaus | nein | nur Dorf-Def-Nummern verschoben, Verhalten gleich | unverändert (v13) |
| ✅ **Köhlerei** | [Devlog 083](docs/devlog/083-koehlerei.md): macht aus dem Wald im Umkreis Kohle, 1 je 24 s; frei ab 50 Siedlern. Modell: Erdmeiler, der hustet | nein | nur Dorf-Def-Nummern verschoben, Verhalten gleich | unverändert (v13) |
| ✅ **Schmelzerei und Werkzeugschmiede** | [Devlog 084](docs/devlog/084-schmelzerei-und-werkzeugschmiede.md): Erz + Kohle → Eisenbarren → Werkzeug, je 30 s; frei ab 50 Siedlern, kein Werkzeug nötig; Werkzeug ist damit herstellbar. Dazu: ein Baum versorgt nur noch einen Betrieb, Holzfäller und Köhlerei konkurrieren | nein | nur Dorf-Def-Nummern verschoben, Verhalten gleich | unverändert (v13) |
| ✅ **KI: Werkzeugkette, Steckenbleiben** | [Devlog 085](docs/devlog/085-ki-werkzeug.md): Die KI baut Köhlerei, Mine, Schmelzerei und Schmiede, wenn ihr Werkzeug knapp wird, und reißt sie nach der Erschöpfung ab. Fünf Planungsfehler behoben: statt 34 bleibt 1 von 648 Läufen stehen, 60–320 Einwohner mehr, „schwer“ nicht mehr schwächer als „normal“ | nein | **bricht** (nur mit KI) | 17,9 / 23,6 µs je Tick |
| ✅ **Fisch und Brot** | [Devlog 086](docs/devlog/086-fisch-und-brot.md): Nahrung wird Fisch (2 je Fahrt, 125 Einwohner je Fischerei) und Brot (Grundbedürfnis ab Siedlern, 250 je Bäckerei); Hügeldorf verkauft Brot. KI: `fromTier`, doppelte Brotkette, Mine nur, wenn eine Straße hinkommt. Erste Siedler nach 5 statt 14 min, nach 90 min gleichauf oder vorn | nein | **bricht** | **v14** |
| ✅ **Räucherei** | [Devlog 087](docs/devlog/087-raeucherei.md): Fisch + Holz → 2 Räucherfisch je 48 s, frei ab 50 Einwohnern; kein Vorrang für die Häuser, man braucht Fisch im Überschuss. Modell: Blockhaus mit Räucherkammer und Fischgestell, eine Möwe stiehlt einen Fisch. Noch ohne Abnehmer (kommt mit 2.4) | nein | nur Dorf-Def-Nummern verschoben, Verhalten gleich | unverändert (v14) |
| ✅ **Alpakafarm und Hutmacher** | [Devlog 088](docs/devlog/088-alpakas-und-filzhuete.md): Filzhüte aus Alpakawolle statt Schafwolle (sonst hätten sich Weber und Hutmacher bei knapper Wolle verdrängt). Alpakafarm mit eigenen Weiden auf jeder Insel, Hutmacher 1 Wolle → 1 Hut je 18,5 s, alles ab 50 Siedlern. Modelle: Steinhütte mit spuckendem Alpaka, Werkstatt mit Riesenhut als Schild. Noch ohne Abnehmer (kommt mit 2.4) | nein | nur Dorf-Def-Nummern verschoben, Verhalten gleich | unverändert (v14) |
| ✅ **Neue Einwohnerregel** | [Devlog 089](docs/devlog/089-einwohnerregel.md): jede vorrätige Ware hebt die Grenze des Hauses (Fisch +5, Tuch +3, Brot +3, Räucherfisch +2, Filzhüte +2), eine fehlende kostet nur ihren Anteil; Pioniere steigen mit Räucherfisch auf; Abstieg erst unter dem Maximum der Stufe darunter. Eine Bedarfsliste für alle Stufen, Träger je 10 Einwohner, Ketten frei nach Einwohnern, Szenarien mit `ensure`-Schritten | ja (Demo, Hashes) | bricht | unverändert (v14) |
| ✅ **KI und Balance für Etappe 2** | [Devlog 089](docs/devlog/089-einwohnerregel.md): Regeln für Räucherei, Alpakafarm und Hutmacher, mehr Holzfäller und Fischer, Steuern und Kolonie nach der Grenze der Häuser. Gegen 2.1: erster Siedler später (12–15 statt 5–6 min), Bürger früher (33–37 statt 43–47 min) und doppelt so viele, mehr Gold, Abstiege fast weg; warme Inseln schwächer | ja | bricht | unverändert (v14) |
| ✅ **Anzeige der Einwohnerregel** | [Devlog 090](docs/devlog/090-hausanzeige.md): Haus-Info je Ware mit Symbol, Vorrat und „+N Einwohner“, Zeile „13 von 15 Einwohnern · es fehlt: …“, Aufstiegsware benannt, Abstieg mit Sekunden und Grund; Bauinfo je Stufe; Meldung bei halber Abstiegszeit; Warnschild nur, wenn ein Haus Leute verliert | nein | unverändert | unverändert (v14) |
| ✅ **Färberdistel** | [Devlog 091](docs/devlog/091-faerberdistel.md): Rohstoff nur auf den warmen Inseln (Fruchtbarkeit `safflower`), Färberdistelhof mit Feldern ab 100 Siedlern, 1 je 19 s. Modelle: Trockenhof, auf dem ein Windstoß Blüten aufwirbelt, Feld mit Hummel. Dabei behoben: Startkontor an einem Binnensee (512er-Karte), Kontor und Anleger wählen jetzt Küste am offenen Meer zuerst | nein | nur Dorf-Def-Nummern verschoben, Verhalten gleich | **v15** |
| ✅ **Papiermühle** | [Devlog 092](docs/devlog/092-papiermuehle.md): Holz → Papier je 20 s, nur an einem Fluss (`river`, `PlaceError::NoRiver`), Effizienz über 4 Flusskacheln im Radius 2, frei ab 100 Siedlern; dreht ihr Wasserrad selbst zum Fluss (`siteRot`). Erster Betrieb mit Rohstoffquelle und Zutat. Modell: Fachwerk-Mühlhaus mit Wasserrad und Stampfwerk, Papierflieger. Dazu: Werkzeug- und Ziegelkosten des Färberdistelhofs nachgezogen; Panel nennt nur noch Kacheln, die ältere Betriebe wirklich halten | nein | nur Dorf-Def-Nummern verschoben, Verhalten gleich | – |
| ✅ **Färberei** | [Devlog 093](docs/devlog/093-faerberei.md): Stoff + Färberdistel → gefärbter Stoff je 20 s, frei ab 100 Siedlern, auf jeder Insel; eine der beiden Zutaten reist per Schiff. Kein Vorrang für die Häuser (wie Räucherei), wer färbt, webt mehr. Modell: Bottiche in Rot, Orange, Gelb, Haspel, Tuchbahnen; eine Katze fällt in den roten Bottich | nein | nur Dorf-Def-Nummern verschoben, Verhalten gleich | – |
| ✅ **Drachenmacher** | [Devlog 094](docs/devlog/094-drachenmacher.md): Papier + gefärbter Stoff → Flugdrachen je 24 s, frei ab 100 Siedlern, auf jeder Insel; schließt die Kette aus Etappe 3. Noch ohne Abnehmer (kommt mit 3.5). Modell: Fachwerkwerkstatt, der Drachenmacher bespannt und bemalt ein Gestell; über dem Dach fliegt ein Rauten-Drache an der Schnur und dreht einen Looping. Dazu `"marker"` in `models.json`: das Statussymbol bleibt über dem Dach | nein | nur Dorf-Def-Nummern verschoben, Verhalten gleich | – |
| ✅ **Bedürfnisse nach Etappe 3** | [Devlog 095](docs/devlog/095-beduerfnisse.md): Flugdrachen lösen den Aufstieg zum Bürger aus und bringen dort +10; Alkohol und Tabak sind freiwillige Zusatzwaren mit je +2 (höchstens 19 Siedler, 29 Bürger). Neue Rezepte: Brennerei 2 Zuckerrohr + 1 Kohle → 2 Alkohol, Tabakfarm 1 Papier → 2 Tabak (erster Hof mit Zutat und Karren). Alte Stände bekommen einmal eine Meldung. Die Demos bauen die ganze Drachenkette (erster Bürger nach 35 Minuten). Die KI bekommt nur eine Köhlerei zur Brennerei und bleibt bis 3.6 bei Siedlern | **v16** (ohne Datenänderung) | bricht | KI ohne Bürger bis 3.6 |
| ✅ **Zigarrenmacher** | [Devlog 096](docs/devlog/096-zigarrenmacher.md): Die Tabakfarm liefert wieder nur den Rohstoff (1 Tabak je 19 s, ohne Papier und ohne Karren). Der Zigarrenmacher rollt 2 Tabak + 1 Papier zu 2 Zigarren je 60 s (reicht für 200 Einwohner), frei ab 100 Siedlern, auf jeder Insel: Der Tabak fährt per Schiff zur Insel mit der Papiermühle. Häuser wollen Zigarren statt Tabak (freiwillig, +2, derselbe Platz 7), das Küstendorf verkauft Zigarren. Modell mit Markise, Trockengestell und drei Rauchringen. Die KI baut beides erst mit 3.7 | **v17** (Karren und Papier der Tabakfarmen entfallen) | bricht | KI unverändert zu 3.5 |
| ✅ **KI segelt für Rohstoffe** | [Devlog 097](docs/devlog/097-ki-segelt-fuer-rohstoffe.md): Die KI baut die Drachenkette, sobald sie freigeschaltet ist (`forGood`: sie zählt die Inseln mit, die sie noch besiedeln kann), holt Färberdistel und Tabak aus der Kolonie und rollt daheim Zigarren. Die Route wird jede Runde aus der Welt neu gerechnet: Importe heim (aus den Regeln abgeleitet, bis zum Rohstoff), fehlendes Baumaterial hinaus, Heimat zuerst. Freigehaltene Plätze je Gebäude (Mühle am Fluss, erste Kettenbetriebe, Schmelzerei, Schmiede); Regeln ohne Material halten die Liste nicht mehr auf; Markthäuser auch bei knappem Land und einen Schritt auf den Bauplatz von Mine oder Mühle zu. Getreide- und Tuchkette `where: any`, die Kolonie zählt die Häuser der Heimat: Eine warme Heimat bekommt Stoff und Brot von dort. Die Platzsuche flutet die Insel einmal je Gebäude statt bis zu vierzigmal. Die Demos zeigen Zigarren | unverändert (v17) | bricht | Bürger in 91 und 89 % der Läufe auf kalter Heimat (3.6: 0 %), 91 % auf der großen Karte, 67 und 84 % auf warmer (Ziel 80 % bei normal verfehlt); 38,5 µs je Tick auf 160², teuerster Tick 8,3 ms (3.6: 28,4 µs und 3,3 ms) |
| ✅ **Baumenü für viele Gebäude** | [Devlog 098](docs/devlog/098-baumenue.md): Drei Unterreiter im Bau-Reiter (Infrastruktur mit Wohnen, Rohstoffe, Verarbeitung; `"menu"` in `buildings.json`), die Tasten 1–9 wählen in der offenen Gruppe. Felder und Weiden verlassen das Raster: Nach einem Hof auf gutem Platz ist sein Feld gewählt. Aktionen in zwei Zeilen fest unten, nur das Raster scrollt; die Minimap nimmt höchstens ein Viertel der Fensterhöhe. Prüfschalter `--build-group N` | unverändert (v17) | **unverändert** | Bei 1280×720 mit 150 % zwei Reihen Gebäude und alle Aktionen sichtbar (vorher fünf Gebäude, keine Aktion); 445 Tests |
| ✅ **Leichte KI: kein Steinmetz ohne Berg** | [Devlog 099](docs/devlog/099-leicht-kein-steinmetz-ohne-berg.md), Anlass Spielstand rene3: Ohne `resourceCheck` verwirft die Platzsuche jetzt nur noch leere Plätze (Effizienz 0) für Betriebe mit Gelände-Rohstoff außer Wald; Holzfäller und Köhlerei regelt weiter `forestPotential`. `minEfficiency` gilt weiter nur mit `resourceCheck` | unverändert (v17) | **bricht** nur für leicht | Steinmetze der leichten KI bei 0 %: 337 von 420 → 0 von 410; normal und schwer in allen 216 Läufen hashgleich |
| ✅ **KI-Seefahrt: Kolonien mit eigenem Land** | [Devlog 101](docs/devlog/101-ki-seefahrt.md), Anlass Durchsicht der KI: Der Kontorplatz einer Kolonie braucht einen Anleger und genug freies eigenes Land (`minColonyLand` in `ai.json`, geprüft vor dem Beladen). Nach einer gescheiterten Fahrt kommt das Schiff heim, gesperrte Inseln werden nach `phaseTimeoutTicks` wieder frei. `measure-ai.py` misst jetzt auch mehrere Gegner (`160 x2`, `512 x5`) | unverändert (v17) | **bricht** nur für normal und schwer mit mehreren Gegnern | Leere Kolonien 11 → 0; eine KI allein in allen 648 Läufen hashgleich |
| ✅ **KI plant mit dem, was da ist** | [Devlog 102](docs/devlog/102-ki-plant-was-sie-hat.md), zweiter Teil der Durchsicht: Verladenes Material wird in der Planung abgebucht, gespart und reserviert wird nur für eine erreichbare Kolonie, Kettenplätze liegen nicht mehr auf dem Wald eigener Holzfäller, verwaiste Felder löschen die Abriss-Sperre nicht. Verworfen nach Messung: Markthaus-Suche über alle Gebiete | unverändert (v17) | **bricht** | Abgelehnte Bau-Commands 67 → 0 in 48 Partien; Einwohner im Rahmen der Streuung; Abstiege auf 160² mit zwei Gegnern 4,8 → 3,2 (normal) und 4,9 → 3,8 (schwer) |
| ✅ **KI-Kolonien auf eigenen Inseln** | [Devlog 103](docs/devlog/103-eigene-inseln.md), Anlass Rückmeldung aus dem Spiel: Die KI nimmt für eine Kolonie zuerst eine freie Insel, sonst die mit den wenigsten Parteien (Spieler und KI zählen gleich). War jemand schneller, lenkt das Schiff unterwegs um. `measure-ai.py` kennt `512 x3` und zählt geteilte Inseln | unverändert (v17) | **bricht** nur mit mehreren Gegnern auf 512² | Vermeidbares Teilen 49 → 0 von 60 Partien; mit fünf Gegnern +80 ±14 (normal) und +83 ±22 Einwohner (schwer) |
| ✅ **Südlicher Flair für die warmen Inseln** | [Devlog 104](docs/devlog/104-suedliche-inseln.md): Inseln mit einer Fruchtbarkeit, die in `goods.json` `"warm"` trägt, haben verdorrten Boden, Palmen am Meer, Pinien, Oliven und Zypressen innen, Sandsteinberge ohne Schnee, eigene Farben auf der Minimap. Auch der Rasen in den Höfen ist dort trocken. Reine Darstellung (`Climate` und `ChunkLook::warm` in `terrain3d.cpp`) | unverändert (v17) | **unverändert** | Nordinseln bitgleich; Dreiecke und Bauzeit je Chunk praktisch gleich |
| ✅ **Gemeinsame Felder und Gehege** | [Devlog 105](docs/devlog/105-gemeinsame-felder.md): Felder und Weiden derselben Art und Partei, die eine Kante teilen, werden als eine Fläche gezeichnet: durchgehende Reihen, ein Zaun außen herum, offen zum eigenen Hof. Vogelscheuchen nur hier und da, Tiere je Kachel anders gestellt. Modelle in Stücken (`join:`/`yard:`/`rare:` in `build_field.py`), Nachbarschaft zustandslos in `game/fields3d.h` | unverändert (v17) | **unverändert** | 47 Formen je Feldart, höchstens 450 Dreiecke je Kachel; Demo 407 → 447 Instanzen, 311 → 357 Draw-Calls |
| ✅ **Karte „Weite See“ (768², 10 Inseln)** | [Devlog 106](docs/devlog/106-karte-768.md): dritte Karte `islands_768.json`, Radius 36–48, vier warme Inseln im Süden, ohne Demo-Szenario. `nav.maxNodes` 120 000 → 200 000, das Menü bietet nur so viele Gegner an, wie in die Partie passen (`sim::maxOpponents`) | unverändert (v17) | **unverändert** auf 160² und 512² | Publish 0,82 ms (512²: 0,48; Schwelle 1 ms); größte Wegsuche 136 000 Knoten. Offen: normale KI baut mit seltenen Seeds nie ein Haus |
| ✅ **Framelimiter ohne VSync** | [Devlog 107](docs/devlog/107-framelimiter.md): Regler in „Anzeige“, Vorgabe 60 fps, 30 bis Bildwiederholrate; `--novsync` bleibt für Messungen unbegrenzt | nein | unverändert | unverändert |
| ✅ **KI: Werft, weitere Schiffe, zweite Kolonie** | [Devlog 108](docs/devlog/108-ki-werft.md): normal und schwer bauen bei Bedarf eine Werft (Engpass in der Kolonie oder zweite Kolonie), keine feste Schiffsgrenze, `maxColonies: 2`; Zuordnung Schiff–Kolonie steht nur in der Route | unverändert (v17) | leicht unverändert, **normal und schwer neu** | −3 % Ticks/s auf 768² mit sechs Gegnern |
| ✅ **Leichte KI gründet eine Kolonie** | [Devlog 109](docs/devlog/109-leicht-segelt.md): eine Kolonie ab 32 Häusern (`seaHouses`), Werft bei Engpass; warme Heimat 324 → 564 Einwohner, kalte nach 90 min 8–19 % weniger | unverändert (v17) | normal und schwer unverändert, **leicht neu** | −1 % Ticks/s auf 768² mit sechs leichten Gegnern |
| ✅ **M24 — Neuland im Browser** | [Devlog 110](docs/devlog/110-browser.md): dasselbe Spiel als WebAssembly mit WebGPU, mit Sim- und KI-Threads; WGSL als dritte Shader-Fassung, Spielstände im Browser-Speicher, `sim_tests` unter Node. SDL-Main nur im Web-Build | ja (dieselben) | **unverändert**, im Browser bitgleich | unverändert (v17) |
| ⬜ **Warenketten für die Wohnstufen** | Ideen und Festlegungen: [docs/warenketten.md](docs/warenketten.md); Bauplan in Schritten (Entwurf): [docs/plan-warenketten.md](docs/plan-warenketten.md) | nein | bricht | neue Formate (v11 ff.) |
| ⏸ **M17** | Netzwerk-Lockstep über dieselben Slots — **zurückgestellt** | ja | unverändert | unverändert |

**Kartenziel:** 512×512 wird jetzt eingeführt — groß genug, dass die Skalierungsposten sichtbar
werden, klein genug, dass Tests und Läufe handhabbar bleiben. **1024² bleibt das Ziel** und wird
entschieden, wenn die M18-Messungen sagen, welcher Posten dort zuerst kippt.

**Spielstände:** dürfen weiter brechen, solange es keine finale Version gibt — aber ab M18 gibt es die
**Naht** für eine spätere Migration (Versionsbereich statt Gleichheit, eine Stelle für
`migrate(json&, from, to)`), und M18.8 belegt sie mit einem winzigen echten Migrator statt sie nur zu
behaupten.

---

### ✅ M18 — Große Karte: 512² spielbar, 1024² in Sicht (fertig)

**Ist-Stand (2026-09-02, [Devlog 024](docs/devlog/024-m18-grosse-karte.md)):** Die 512²-Karte
`assets/defs/islands_512.json` („Neuland", 6 Inseln) ist im Spiel über ein **Startmenü** wählbar
(Top-Bar „+", beim Start offen); die 160²-Karte bleibt Standard für `--demo`, `sim_headless` und Tests —
**Entscheidung vom 2026-09-02**, statt die Standardkarte zu wechseln. Damit gilt der Referenz-Hash durch den
ganzen Meilenstein: `36801cf12a4f7d9b` · `--no-ai` `6fda83231bdee897` · `bed6175456f51221`, alle drei jetzt
**als Test gepinnt** (`m18: referenz-hashes …`). Neue 512²-Referenz: `sim_headless --map islands_512.json
--scenario demo_512.json --minutes 30` ⇒ **`d4ba66e4726a604a`**, dreimal, und bitgleich zum Spiel mit
Sim-/KI-Thread (F1-Hash bei Tick 9119 = `sim_headless --ticks 9119`). 135/135 Tests (15 neu), Debug und
Release warnungsfrei.

Was entstand: `sim/stats.h` (thread_local Zähler, hash-neutral) und `sim_headless --map/--map-size` mit
Zählerblock, teuerstem Tick und Peak Working Set; `neuland --map/--scenario`; **Szenario-Fenster als Daten**
(`Scenario::window`, je Build-Schritt eigenes Fenster — der Grund, warum `demo_512` überhaupt steht) und eine
Warnung in `buildSettlement`, wenn ein Posten nicht vollständig gesetzt wird; `ui/minimap_image.*`
(Downsampling mit Dominanzregel, SDL-frei, bitgleich bei Block 1) und ein `Minimap`, das bei Größenwechsel
die Atlas-Seite neu anlegt; `consumerMemo` und **Spatial Index** im `ProduceScratch` (Hub-Listen mit Handle,
16er-Gitter über Betriebe, expliziter Tiebreak, Orakel-Tests); `NavDef::maxNodes`/`waterSearchRadius` aus
`ships.json`; Save **v6** mit `kMinReadableVersion = 5`, Migrationskette, `SaveMeta::mapName/mapSize/migrated`,
`SaveInfo` mit Version und Karte, echter v5-Fixture (`tests/fixtures/v5_demo.sav`).

Gemessen (Release): Kandidaten-Scans −96 … −99 % (Produzenten 1,94 M → 66 k), Tickzeit auf 160² dagegen
unverändert (4,3/6,0/7,4 → 4,6/6,2/7,5 µs für start/bis_buerger/demo) — bei ~240 Gebäuden kostet der
Indexaufbau, was die Frühausstiege sparten; der Gewinn ist asymptotisch. `consumerMemo` bringt gemessen fast
nichts (2 123 → 2 118 `roadPath`). Publish auf 512² **0,22 ms**, Working Set +23 MiB ⇒ 18.6 `tileEpoch`
und 18.7 Atlas-Schattenkopie **nicht gebaut** (Schwellen 1 ms / 700 MiB nicht erreicht). Teuerster Tick
512²: der Segelbefehl mit 1,65 ms (eine A*-Suche, 7 305 Knoten). Abweichungen zum Plan unten und im Devlog.

**Sichtbar:** Eine Welt mit mehreren Inseln, die sich nach Seefahrt anfühlt — und eine Minimap, die
dabei nicht ausfällt.

**Leitentscheidung für die Reihenfolge:** Alles, was verhaltensgleich sein soll, wird **am heutigen
160²-Hash bewiesen, bevor die Standardkarte wechselt** (`36801cf12a4f7d9b` · `--no-ai`
`6fda83231bdee897` · `neuland --demo --skip 9000` `bed6175456f51221`). Wechselt die Karte zuerst, gibt es
für Index, Memo und Pfadgrenze keinen Maßstab mehr — nur noch „sieht plausibel aus". Der
Kartenwechsel ist deshalb der **letzte** Schritt.

| | Schritt | `worldHash` 160² |
|---|---|---|
| 18.1 | Messbarkeit: `--map` / `--map-size` für `sim_headless`, große Karte + eigenes Szenario, Sim-Zähler | unverändert |
| 18.2 | Minimap-Downsampling, SDL-frei und testbar | unverändert |
| 18.3 | `hasReachableConsumer` einmal je Produzent und Tick (Memo im Scratch) | unverändert |
| 18.4 | Spatial Index: Hub-Listen je Insel + Gitter für Betriebe, im Scratch | unverändert |
| 18.5 | Wasser-A\* mit Knotengrenze aus `ships.json` | unverändert |
| 18.6 | Speicher/Publish messen, `tileEpoch` **nur bei Bedarf** | unverändert |
| 18.7 | Atlas-Schattenkopie abschaffen (optional) | unverändert |
| 18.8 | **512² wird Standardkarte** + Save v6 mit Migrationsnaht | **gebrochen** |

- **18.1 Messbarkeit.** Heute gibt es keinen Schalter für die Kartengröße; die 1024²-Zahlen aus
  Devlog 017 entstanden durch Editieren von `islands.json`. Neu: `sim_headless --map <islands.json>`
  (echter Lauf auf der großen Karte) und `--map-size WxH` (nur `MapGenConfig::size`, für
  Scratch-/Speichermessung). Für `neuland` **nur `--map`** — `--size WxH` ist dort die Fenstergröße.
  **Ein eigenes Szenario ist Pflicht:** Inselzentren sind relativ (`islands.json`), bei 512² liegen
  Nordland und Suedgold ~275 statt ~85 Tiles auseinander — die Demo-Zeitleiste (`sail` 1600 →
  `found` 2000) reicht nicht, die Gründung von Kontor B schlägt **still** fehl und wir würden eine
  halb leere Welt messen (genau der Stolperstein „Der Test muss die Zielgröße treffen", Devlog 017).
  Dazu `sim/stats.h`: `thread_local SimStats` mit `roadReachCalls`, `roadPathCalls/Nodes`,
  `navSearches/Nodes`, `hubScans`, `producerScans` — **nie in der `World`**, also hash- und
  save-neutral. Zähler sind Zeiten überlegen: deterministisch, plattformneutral, und sie zeigen das
  B²-Verhalten direkt.
- **18.2 Minimap.** `Minimap::rebuild` steigt über 256 Tiles kommentarlos aus (`game/minimap.cpp:26`),
  der Atlas ist 256² (`:21`). Gute Nachricht: Overlays, Kamera-Raute, Route und Klick rechnen über
  `ui::tileToMinimap`/`minimapToTile` in **Tile**-Koordinaten gegen `Minimap::size()` — liefert das
  weiter die Weltgröße, bleibt `game_hud.cpp` unverändert. Neu `ui/minimap_image.*` (SDL-frei, in
  `sim_tests` mitkompiliert wie `ui/info_model.cpp`): `minimapBlock` = `ceil(max/256)`,
  `minimapClasses` mit **zweistufiger Dominanzregel** — (1) bebautes Tile im Block gewinnt, Priorität
  Kontor > Gebäude > Straße > Feld; (2) sonst häufigste **Land**klasse, Gleichstand Mountain >
  Forest > Grass > Beach; (3) sonst häufigstes Wasser. Reine Mehrheitswahl fällt durch: ein
  1-Tile-Landstreifen verliert im 4×4-Block 1:15 — genau der befürchtete Fall „schmale Inseln
  verschwinden". Bei `block == 1` ist die Regel **bitgleich** zum heutigen Bild. Nebenbei behoben: bei
  Größenwechsel (Laden eines Stands anderer Kartengröße) blitzt `atlas_.add` in eine volle 256er-Seite
  ⇒ „minimap: Atlas voll", Minimap bleibt leer; der Zweig macht jetzt `shutdown()` + `init()`.
- **18.3 Das Memo — der billigste große Hebel.** `dispatch()` (`sim/logistics.cpp:126`) ruft
  `pickProducer`, das **je Kandidat** `hasReachableConsumer` und darin `roadPath` (BFS über die
  Straßenkomponente) fährt: der `O(B²·T)`-Posten. `hasReachableConsumer` liest aber **keinen
  Bestand** — nur Insel/Besitzer/Def, `footprintDistance`, `s.roads.reach` und `roadPath`; die
  bestandsabhängige Hälfte steht im Aufrufer (`logistics.cpp:60`). Innerhalb eines Ticks ist es damit
  eine reine Funktion der Topologie, ein Memo je Produzenten-Handle also **ergebnisgleich per
  Konstruktion**. `ProduceScratch` bekommt `consumerMemo` (0 unbekannt / 1 ja / 2 nein), **Reset
  unbedingt am Anfang jedes `runCarts`, niemals über einen Tick-Vergleich** — der `thread_local`
  Scratch wird von Sandbox-Welten, `verifyReplay` und Tests mit *gleichen* Tick-Nummern geteilt; ein
  `if (memoTick != w.tick)` wäre exakt die Falle aus Devlog 006/017. Besonders wertvoll, weil eine
  **erfolglose** `roadPath` die ganze erreichbare Komponente durchsucht.
- **18.4 Spatial Index — in den Scratch, je Tick neu.** Nicht in die `World`: alles dort ist hash- und
  save-relevant (Grundsatz 2), und ein redundanter Zustand müsste beim Laden konsistent gemacht
  werden. Nicht inkrementell gepflegt: das bräuchte Hooks in `placeBuilding`/`demolish`/`FoundKontor`/
  `generateWorld`/Save-Reader — ein zweiter Zustand mit eigener Invariante neben dem einen Schreiber
  (Regel 7). Neubau kostet O(B) gegen O(B²) Ersparnis und **hat keine Invariante, die brechen kann**.
  Der Index ist die Verallgemeinerung des vorhandenen `s.hubs` (`production.cpp:56-67`):
  (1) **Hub-Listen je Insel** (CSR, Handle aufsteigend) für `inHubReach`, `territoryCheck`,
  `pickHub`, `connectedTo`, `islandCapacity`; (2) **uniformes Gitter** (16 Tiles/Zelle, CSR) für
  `pickProducer`, `hasReachableConsumer`, `coveredByResourceOwner` — Abfrage über
  `reachRect(origin, fp, radius)`, **erweitert um `maxFootprint − 1`**, danach der unveränderte exakte
  `footprintDistance`-Test. Drei Zusagen, jede mit Test: Kandidatenmenge ⊇ Trefferset · **Tiebreak
  explizit** (`av > best || (av == best && handle < bestHandle)`, analog `dist <`) statt die
  Iterationsordnung nachzubauen — das macht die Auswahl von der Reihenfolge *unabhängig* und ist
  verhaltensgleich zum Ist-Stand, weil heute der erste Extremwert bei aufsteigenden Handles gewinnt ·
  der Hash bleibt bitgleich. **Nicht angefasst** werden die *linearen* Einmal-je-Tick-Läufe
  (economy, population, ai, route, soundscape, `prepareBuildings`): O(B), nicht O(B²) — ihr Hebel ist
  M19.
- **18.5 Pfad-Spitzen einhegen** (Befund, der in Devlog 017 fehlte): `findWaterPath`
  (`sim/pathfind.cpp:56`) hat **keine Knotengrenze**, eine erfolglose Suche durchkämmt den ganzen
  Ozean; `nearestWater` (`:36`) ist eine Ringsuche bis zur Kartenkante. 160² ~20 k Tiles, 512²
  ~250 k, 1024² ~1 M — in *einem* Tick von 100 ms. Der einzige Posten, der bei 512² eine echte
  **Spitze** erzeugt, und Spitzen sind schlimmer als Durchsatz. `nav.maxNodes` und
  `nav.waterSearchRadius` kommen als Daten nach `ships.json` (Grundsatz 5), Defaults so hoch, dass
  160² sie **nie** erreicht (Test über `navNodes`) ⇒ dort bitgleicher Hash. Greift die Grenze, gibt es
  „kein Weg" über den vorhandenen Pfad (`Ship::noPath`, Toast „Kein Seeweg" seit M9).
- **18.6 `tileEpoch` nur bei Bedarf.** Auslösebedingung **vorab festgeschrieben**: gebaut wird nur,
  wenn `publish` > 1 ms *oder* das Speicherbudget reißt. Rechnung für 512² (262 144 Tiles): `tiles`
  2,1 MB ⇒ Ring aus drei Snapshots ~6,3 MB, publish-memcpy grob **0,1 ms**; Scratch je Thread
  ~15,5 MB; `overlay_` 0,26 MB — zusammen ~22 MB über dem Ist-Stand, gegen ~600 MB Atlanten nichts.
  **Erwartung: nicht bauen.** Falls doch: `World::tileEpoch` (u64), erhöht von genau
  `placeBuilding`/`demolish`/`PlantForest`, **aus `worldHash` ausgenommen und nicht gespeichert**
  (beim Laden 1); übersprungen wird **je Slot gemerkt**, nicht global — sonst hielte ein zehn Ticks
  nicht beschriebener Ring-Slot veraltete Tiles.
- **18.7 Atlas-Speicher (optional, kartengrößen-*unabhängig*).** `gfx/atlas.cpp:41` alloziert je Seite
  4096²·4 = **64 MB** CPU-Schattenkopie, genutzt nur von `blit` und dem F2-Dump. Hebel 1 (empfohlen,
  mechanisch): statt Blit in die Seiten-Bitmap eine **Liste ausstehender Uploads** (Region + Bitmap)
  sammeln und je Region hochladen — der heutige Dirty-Rect ist die Hülle über alle Blits eines Frames
  und lädt viel Unbeteiligtes mit, die Umstellung spart womöglich auch Bandbreite; F2-Dump hinter
  einen Schalter, der die Kopie behält. Hebel 2 (vertagt): ungenutzte Zoomstufen freigeben —
  `SpriteRegion` trägt einen rohen `SDL_GPUTexture*`, den HUD und Batch innerhalb eines Frames halten,
  Freigabe also nur an der Frame-Grenze, `lastLevel_` mitführen, `prewarmStep` mit Hysterese.
  Lebenszeit-Fehler am GPU-Rand für Speicher, den 512² nicht braucht.
- **18.8 Der Bruch.** `islands.json` auf 512² mit mehr und größeren Inseln (`center` ist normiert,
  `radius` steht in **Tiles**; die Noise-Frequenzen sind absolut, Küsten- und Waldstruktur skalieren
  also korrekt mit), Szenarien auf die neuen Segelzeiten. Klimazonen Nord/Süd bleiben Daten
  (breitengradabhängige Schwellen + `fertility`) und passen jederzeit dazwischen.
  **Wichtiger Befund zum Save: ein Formatbruch ist gar nicht nötig** — die Kartengröße steht im
  Spielstand, nicht in den Defs (`data/save.cpp:433` erlaubt bis 4096²). Die Version wird deshalb
  nicht *für* einen Bruch ausgegeben, sondern um den **Migrationspfad zu belegen**:
  `kMinReadableVersion`, Version durch `decodeSave`/`worldFromJson` **durchreichen** statt verwerfen,
  eine Kette `migrate5to6(json&)` vor `readWorld`, und als echter Inhalt `SaveMeta.mapName`/`mapSize`
  (v5-Stände füllen „unbekannt"). Damit ist „falsche Karte" erklärbar statt ein `HashMismatch`.
  **Regel, die dabei nicht weich werden darf:** für `version == kSaveVersion` bleibt die
  `worldHash`-Selbstprüfung **hart**; nur auf dem Migrationspfad gilt der gespeicherte Hash als nicht
  vergleichbar (Absicherung dort: Container-Prüfsumme vor der Migration + Strukturprüfungen in
  `readWorld`), protokolliert und über ein `migrated`-Flag sichtbar.

**Abnahme:** 512²-Karte mit mehreren Inseln und Gegner läuft 60 Spielminuten; neue Referenz-Hashes je
dreimal identisch, `neuland --demo --skip N` bitgleich mit `sim_headless`, **mit und ohne**
`--sync-sim`/`--sync-ai`; Minimap sichtbar, klickbar und deckungsgleich mit der Kamera; die
Skalierungsprobe aus Devlog 017 (drei Szenarien, Zeit je Tick) hat ihre **Superlinearität verloren**;
teuerster einzelner Tick (nicht nur Mittel), `roadPathCalls`, `producerScans`, `navNodes`, Ticks/s und
Peak Working Set vorher/nachher notiert; Sichtprüfung Zoomstufen und DPI 100–200 %.

---

### ✅ M19 — Straßen sind keine Gebäude mehr (der alte M12b, fertig)

**Ist-Stand (2026-09-02, [Devlog 025](docs/devlog/025-m19-strassen-im-tile.md)):** Straßen sind ein Byte im
Tile (`Tile::roadOwner` an Offset 2, im bisherigen Padding — `sizeof(Tile)` bleibt 8, per `static_assert`),
keine `Building`-Instanz mehr. Eine Wahrheit in `roads.h` (`roadOwnerAt`/`isRoadAt`/`isRoadOfAt`,
`placeRoad`/`removeRoad`, alle **ohne** `BuildingDefs`), `placeAny` als Dispatcher für Command, KI-Sandkasten und
Szenario, `World::ownerAt` gelöscht, `Occupied` beidseitig, `Demolish` mit Straßenzweig; `PlaceBuilding{roadDef,
tile}` und die Command-Journale unverändert. **Save v7**: `world["roads"]` als RLE-Paare, Terrain-RLE unangetastet,
`migrate6to7` legt Straßen-Gebäude als tote Slots vor die Free-List (kein Handle-Remap), v5 und v6 lesbar, echte
Fixtures für beide (`tests/fixtures/v5_demo.sav`, `v6_demo.sav`). Rendering in der Kachelschleife (Byte-Early-out,
Arme aus vier Byte-Lesezugriffen), Debug-Panel zählt Straßen-Tiles getrennt. **Hash einmalig gebrochen:**
`36801cf12a4f7d9b` → **`1d31b5dadfe6c00f`**, `bed6175456f51221` → `2cfba0c918148a2e`, `6fda83231bdee897` →
`981fc02dd0ce81e5`, 512² `d4ba66e4726a604a` → `858a2d419bc94f97`; alle je dreimal, Debug = Release, Spiel =
Headless (mit und ohne `--sync-sim --sync-ai`), F5/F9 rund. **Kennzahlen (`--report --csv`) vorher/nachher
byteidentisch** — die erwartete Handle-Verschiebung trat nicht ein, weil die relative Ordnung der übrigen Gebäude
gleich bleibt. 144/144 Tests (10 neu, einer aufgeteilt).

Gate-Entscheidung (Rückfrage 2026-09-02): gemessen auf einer **Stresskarte** (`sim_headless --fill-roads`:
Startinsel voll Straßen, 160² 1 955 / 512² 3 562 Straßen). Tickzeit dort **−49 % / −42 %**, Save **−90 %**
(normale Demo: +23 % Ticks/s, Save −36 %); Working Set nur −1 … −2 % (Speicher-Gate nicht erreicht, war nach
der Regel „Tick **und** Speicher" kein Abbruchgrund). Argument (1) unten („O(B²)") war seit M18.4 hinfällig —
der Spatial Index kannte nie Straßen; getragen hat der Umbau die 18 O(B)-Läufe je Tick, den Handle-Raum, das
Save-Format und die eine Wahrheit. Zeilenzitate im folgenden Plantext stammen von vor M18 (Korrekturen und
weitere Abweichungen — `log::warn` statt `log::error`, tote Slots statt Handle-Remap, 19.2+19.3 als ein Gate —
im Devlog).

**Sichtbar:** nichts — und genau das ist die Abnahme.

**Warum, ehrlich begründet:** *nicht* wegen Speicher. Der Gewinn dort ist ~70 B je Straßentile, bei
28 000 Straßen auf einer ausgebauten Karte ~2 MB gegen ~600 MB Atlanten. Die tragenden Argumente
sind: (1) `dispatch`/`pickProducer` ist `O(B²·…)`, und Straßen sind ~70 % von `B` (Devlog 006: 35 von
49) — B um 70 % senken heißt hier **−91 %**, ohne neue Datenstruktur; (2) ~15 kartenweite Scans
filtern Straßen heraus, danach existiert der Filter nicht mehr; (3) vier Straßen-Prädikate an zwei
Orten werden **eine** Wahrheit; (4) Save-Größe: heute je Straße ein Objekt mit ~17 Schlüsseln;
(5) das Rendering wird einfacher, nicht komplizierter.

- **Entwurf: ein Byte im Tile, und es kostet nichts.** `Tile` ist heute `terrain@0`, `island@1`,
  Padding@2–3, `building@4-7` (Ausrichtung von `BuildingHandle = u32`). `u8 roadOwner` an Offset 2
  kostet **null Byte**, `sizeof(Tile)` bleibt 8 (`static_assert`), ein Byte bleibt frei (Kommentar:
  später `roadType`). **Kein** Typ-Nibble jetzt (es gibt genau eine road-Def; Bit-Fummelei im
  heißesten BFS-Prädikat ist der falsche Preis). **Felder/Weiden wandern nicht mit:** es sind vier
  Defs, `countResourceTiles` matcht per **Def-Index**, ihre Zahl ist durch die Hof-Radien beschränkt
  (`O(Höfe)`, nicht `O(Siedlungsfläche)`), und sie sind wählbar, haben Sprite-Varianten und färben die
  Minimap. Der Trick generalisiert später identisch (Byte @3), falls eine Messung ihn verlangt.
- **`World::ownerAt` wird gelöscht.** Es bedeutet heute faktisch „Straßenbesitzer" (einziger Aufrufer:
  `roads.cpp:116` in `hasRoadAccess`) und würde nach dem Umbau auf Straßentiles still 0 liefern — der
  klassische Silent-Break. Ersatz in `roads.h`: `roadOwnerAt`, `isRoadAt`, `placeRoad`, `removeRoad` —
  **ohne `BuildingDefs`** im Parameter, damit jede alte Aufrufstelle beim Kompilieren bricht. Die
  Signaturänderung *ist* die Migrationsgarantie.
- **Was Straßen verlieren** (Regel in `buildings.h`, geprüft in `data::loadBuildings` mit
  `log::error`): keine Produktion, keine Karren, kein `upkeep`, keine Puffer, keine Rotation,
  Footprint zwingend 1×1. Heute ist das alles 0 — nach M19 würde ein JSON-Wert dort **still**
  wirkungslos. **Was sie behalten:** ihre `BuildingDef` (Kosten, Terrain, Sprite, Kategorie,
  `road: true`). Nur die *Instanz* verschwindet, also bleiben `PlaceBuilding{roadDef, tile}`,
  `canPlace`, `payCost`, Ghost, Linien-Drag, KI-Pakete und das Command-Journal **unverändert** — kein
  neuer Command, kein Replay-Bruch.
- **Schritte, jeder einzeln grün.** **0)** Ein Prädikat, alte Speicherung — `isRoad`/`isRoadOf` raus
  aus `buildings.cpp`, alle Aufrufer (`layout.cpp:41,45,73,131`, `game.cpp:742`) auf `roads.h` — und
  der Hash muss dabei **unverändert** bleiben (`36801cf12a4f7d9b`). Rührt sich hier etwas, waren die
  vier Prädikate nicht äquivalent, und man weiß es, **bevor** ein Format bricht. **1)** Feld anlegen +
  **sparser** Straßenpass im `worldHash` (`if (roadOwner) hash(index, owner)`; **nicht** in
  `terrainHash` — das ist der Mapgen-Vertrag) — solange kein Tile das Feld setzt, ist auch dieser
  Schritt hash-neutral. **2)** Der Umschalter: `placeRoad`/`removeRoad`, `placeBuilding` lehnt
  road-Defs ab (`log::error` + 0), neuer Dispatcher `placeAny` für alle „setze, was die Def sagt"-
  Stellen (`commands.cpp:44`, `ai.cpp:84,90,110`, `scenario.cpp`, Test-Helper), `Demolish` mit
  Straßenzweig (`NotOwner` bleibt), `Occupied` beidseitig, `roads.cpp` komplett auf das Tile-Feld.
  **Hier bricht der Hash.** **3)** Save v7. **4)** Rendering: der `d.road`-Zweig verlässt
  `prepareBuildings` (`game.cpp:737-744`) und wandert in die Kachelschleife — Straßen sind Boden,
  werden dann nur im Sichtbereich betrachtet, und die vier Armabfragen sind vier Tile-Lesezugriffe
  statt vier Handle-Verfolgungen (Early-out `roadOwner != 0` ist Pflicht, sonst zahlt jedes
  Wasser-Tile mit). Dazu `minimap.cpp:40` und der Wegfall von totem Code (`game.cpp:479`,
  `info_model.cpp:69`, `sim_headless.cpp:250`). **5)** Messung + Devlog.
- **Verhaltensgleichheit trotz Hash-Bruch** wird an den Kennzahlen belegt, nicht am Hash: derselbe
  Lauf vorher/nachher mit `--report --csv`, verglichen werden Lagertabelle je (Insel, Ware),
  Status-Histogramm je Def, Karrenzahl und -zustände, Einwohner je Stufe, Gold, Gold/min, Tick des
  ersten Bürgers. **Erwartete Restabweichung: dieselbe Klasse wie die dokumentierte
  `--no-ai`-Abweichung** (Gold 8686 statt 8705, erster Bürger Tick 5723 statt 5725), weil `produce()`
  Handles aufsteigend mit Same-Tick-Sichtbarkeit läuft und sich die Handles verschieben. Mehr als
  ±1 % Gold, mehr als ±5 Ticks oder eine gekippte Ware ist ein **Fehler**, keine Handle-Verschiebung.
- **Save v7:** eigenes Feld `world["roads"]`, RLE-Paare `[owner, run]` über den Tile-Raum; die
  bestehende Terrain-RLE (`save.cpp:166-181`) bleibt **unangetastet** — Straßen würden ihre langen
  Wasser-/Gras-Läufe zerhacken, und als getrenntes Feld ist die spätere v6→v7-Transformation eine
  reine **Ergänzung** (Straßen aus der Gebäudeliste filtern, in RLE schreiben, Handles neu vergeben)
  statt eines Tile-Umbaus. Der Besitzer ist eine Zahl, kein Def-Verweis — nichts, was an der
  Defs-Reihenfolge hängt. Leseseite prüft `roadOwner != 0 ⇒ building == 0`,
  `roadOwner <= kMaxPlayers` und die Abdeckung der Karte, sonst `Corrupt`.
- **Tests:** der M12-Test „handle-raum ueber 65535" wird **aufgeteilt, nicht gelöscht** — die
  u32-Zusage bleibt mit 70 000 *Feldern* geprüft, dazu neu „70 000 Straßen belegen keinen
  Gebäude-Slot". Weiter: ein Prädikat für alle (inkl. Kartenrand), Straße und Gebäude schließen sich
  aus, Abriss trennt das Netz (Markthaus fällt auf `NoRoad`), fremde Straßen verbinden nichts und sind
  nicht abreißbar, Bauprüfungen und Kosten unverändert, eingefrorene Kennzahlentabelle nach 600
  Ticks, v7-Round-Trip mit Straßenmustern, Versionsgate + harte Hash-Prüfung, Def-Validierung.
- **Abbruchkriterien** (der Meilenstein darf scheitern, und dann wird das notiert): Schritt 0 bewegt
  den Hash ⇒ **sofort stoppen**, die Prädikate waren nicht äquivalent. Weniger als ~4 Aufrufstellen
  ohne Semantikdifferenz ⇒ Korrektheitsargument entfällt, erst messen. Messung auf einer
  straßenreichen Karte < 5 % Tick- **und** < 5 % Speichergewinn ⇒ Schluss nach Schritt 0 (die
  Konsolidierung ist für sich wertvoll und kostet nichts). Save-Größe sinkt nicht um ~50 % ⇒ v7
  rechnet sich nicht. `prepare()` wird durch Schritt 4 langsamer ⇒ zurückrollen. Diff über ~15
  Dateien ⇒ weiter aufteilen; die einzige Rechtfertigung gegenüber „gebündelt wie M12" ist, dass
  jeder Schritt für sich beweisbar ist.

**Abnahme:** neue Referenz-Hashes je dreimal, `verifyReplay()` grün, F5→F9 identisch,
`--sync-sim`/`--sync-ai` identisch; Screenshots gegen die Vorher-Bilder (Straßen-Kompositing,
Sortierung gegen Wald und 2×2, Radius-Overlay über Straßen); im `--report` neu ausgewiesen: belegte
`Building`-Slots, Straßen-Tiles, `sizeof(Tile)`/`sizeof(Building)`, Save-Größe.

---

### ✅ M20 — KI mit Tiefe (fertig)

**Ist-Stand (2026-09-02, [Devlog 026](docs/devlog/026-m20-ki-mit-tiefe.md)):** Die KI hat ein **Profil**
(`AiProfile {economy, expansion, combat}`, Stufen 1..3, in `AiState` — Hash und Save), die Zahlen dahinter stehen je Achse
und Stufe in `assets/defs/ai.json` (`economy[3]`, `expansion[3]`, `combat[3]`, `presets` leicht/normal/schwer). Schwierigkeit
ist nie Cheating: leicht = längerer Takt, höhere Reserve, `fieldTarget 60`, erster statt bester Bauplatz, kein Abriss, keine
See. `AiRule` kennt `belowStock`/`minEconomy`/`where`/`needsInputOnIsland`, der Fruchtbarkeitsfilter kommt aus den Defs.
**Mehrere Inseln je Partei** (Heimat = ältestes Kontor, `homeIslandOf`), **Abriss** nutzloser Betriebe mit Karenz ab
`Building::builtTick` und Cooldown, **Bauplatzqualität** (`spotSamples`, `resourceCheck`), **See-Automat** (`AiSea`, acht
Phasen, Auslöser „Aufstiegsbedarf auf keiner eigenen Insel herstellbar", Zielinsel nach neuen Fruchtbarkeiten,
`FoundKontor`/`Transfer`/`SetRoute`). **Territorium „wer zuerst da war"** in `territoryCheck` (ältester deckender Hub,
Tiebreak Handle) statt tote Zone. **`sim/match.h`**: eine Startsequenz (`MatchSetup`/`setupMatch`) für Spiel, Headless
und Tests, Startschiff auch für die KI, **Startpaket je Partei** (`population.json economy.startStock`, kartenweit
überschreibbar) statt `startStock` je Insel. **Save v8** (`builtTick`, `AiState.profile/sea/demolish`, `migrate7to8`),
echte Fixtures v5/v6/v7. Spiel: **Hauptmenü** (`game/game_menu.cpp`, Overlay über pausierter Welt; Neues Spiel mit
Karte, Startinsel, Rolle je Insel und drei Achsen; Laden/Optionen/Beenden; Esc → Menü), Parteifarben
(`ui/party_colors.h`, Wimpel am Mast), fremde Schiffe nur ansehen, F1 je Partei; `neuland --human-island/--opponent`,
`sim_headless --opponent/--ai-profile/--report-all/--csv-all/--ai-timing`. **Hash einmalig gebrochen:**
`1d31b5dadfe6c00f` → **`668405b7384f2267`**, `2cfba0c918148a2e` → `b0c665dfc0682000`, `981fc02dd0ce81e5` →
`f33badd33561cf69` (konstant seit 20.2), 512² `858a2d419bc94f97` → `ba449de8774f3b0f`, neu 512² mit 4 Gegnern 60 min
`5852a80cb5590488`; alle ×3, Debug = Release, Spiel = Headless (auch `--sync-sim --sync-ai`). `--no-ai --report`
vorher/nachher byteidentisch. **Abnahme erfüllt:** die normale KI erreicht auf der 160er-Karte Bürger über eine Kolonie auf
Südgold (als Test), 4 Gegner auf 512² laufen 60 Minuten dreimal bitgleich, Anti-Cheat-Test bleibt grün, Denkzeit je
Partei gemessen (0,1–0,2 ms; 4,3 ms bei einer Partei mit unanschließbaren Betrieben — offen). 161/161 Tests (17 neu).
Entscheidungen aus der Rückfrage (Startschiff statt Kauf, kein Würfeln, „wer zuerst" statt „nächster Hub", Menü in M20,
Startpaket je Partei) und Abweichungen (See-Phase vor der Versorgung, Abriss nur `NoResource`, Stufe 2 ≠ M14) im Devlog.
Der folgende Plantext ist der Stand vor der Umsetzung.

**Zwischenschritt Rodung (2026-09-02, [Devlog 027](docs/devlog/027-rodung.md)):** Wälder sind abholzbar — Werkzeug
„Roden" (`ClearForest`, Mal-Drag, nur im eigenen Baugebiet, kostenlos) und Bauen direkt auf Wald (`canPlaceDef` wertet
Wald als Gras, `placeBuilding`/`placeRoad` roden den Footprint). `findBuildSpot`/`findRoadRoute`/`kontorSpot` meiden Wald
in einem ersten Durchgang und roden erst, wenn es ohne Wald keinen Platz gibt — Demo, Startkontore und `--no-ai`-Hash
bleiben dadurch unverändert. KI: alle Stufen roden; `keepForest` (normal/schwer) schont den Wald eigener Holzfäller,
leicht bekommt `buildRange 10` (das große Fenster wurde mit Rodung zum Vorteil; **abgelöst** vom Zwischenschritt KI-Markthäuser, der `buildRange` ersatzlos streicht). Hash mit KI einmalig gebrochen:
`668405b7384f2267` → **`7c568185111f2488`**, `b0c665dfc0682000` → `bf14b2d2dfaded3c`, 512² `ba449de8774f3b0f` →
`377b9fcdb21c9a09`, 4 Gegner `5852a80cb5590488` → `fb6a8b3c1e0a4b6f`; `--no-ai` **`f33badd33561cf69` unverändert**; kein
Save-Bump (Terrain-RLE). Leicht/normal/schwer nach 90 min: 270/395/620 Steuern je Minute (M20: 324/377/461); die
512²-Partie mit 4 Gegnern läuft mit 29 800 statt 6 900 Ticks/s, der Denkzeit-Ausreißer aus M20 ist weg. 168/168 Tests.

**Sichtbar:** Ein Gegner, der seine Fehler korrigiert und über See handelt — und mehr als einer davon.

Die KI (M14) baut nur: kein Abriss, keine Korrektur einer verbauten Ecke, keine Schiffe; `AiRule`
kennt nur `atLeast`/`perHouses`/`atMost`, also keine Bedingung auf den Lagerbestand. `ai.opponents`
ist eine Liste und `setupOpponents` iteriert längst über sie — bespielt ist genau ein Gegner.

1. **Lagerbedingung in `AiRule`** (`sim/ai.h:22-27`, ausgewertet `ai.cpp:149-172`): neues Feld
   (z. B. `belowStock{good, amount}`), Default = altes Verhalten. `AiRule` ist **Def-Daten, nicht
   Weltzustand** ⇒ hash- und save-neutral; die Regeln danach in `assets/defs/ai.json`.
2. **Umplanen/Abriss:** neue Phase in `aiCommands` vor der Bauphase, die `Demolish{tile}` für
   nutzlose Bauten emittiert (Straße ohne Anschluss, Betrieb mit Effizienz 0 über N Ticks). Kein
   neuer Command — `Demolish` prüft Eigentum generisch (`commands.cpp:54-64`). Braucht ggf. ein Feld
   in `AiState` ⇒ dann Hash + Save.
3. **Mehrere Gegner bespielen:** weitere Inseln (passt zu M18), weitere IDs in `ai.opponents`;
   Determinismus mit 2–4 KI-Parteien, Territoriums-Kollisionen KI↔KI. Content + Messung, kaum Code.
4. **KI zur See** (der Brocken): Denkzweig, der `MoveShip`/`Transfer`/`SetRoute`/`FoundKontor`
   emittiert. Erst damit kommt die KI über das Siedler-Plateau — der Design-Anker aus M5/M7 (Bürger
   brauchen Alkohol oder Tabak) gilt für sie genauso. Zustand in `AiState` ⇒ Hash + Save.

**Nebenbei zu entscheiden** (Balancing, `sim/buildings.cpp: territoryCheck`): überlappende Baugebiete waren bis M19
**tote Zone** für beide Parteien. Empfehlung war „nächster Hub gewinnt"; **entschieden (2026-09-02): „wer zuerst da
war"** — der älteste deckende Hub (`Building::builtTick`, Tiebreak Handle) bekommt das Gebiet. Kein Einzeiler mehr, weil
es ein Alter am Gebäude braucht (das zugleich die Abriss-Karenz der KI und die Heimat-Bestimmung trägt). Mit M20 erledigt.

**Abnahme:** eine KI erreicht Bürger und hält sie über See versorgt; 2–4 Gegner laufen 60
Spielminuten deterministisch (dreimal derselbe Hash, `--sync-ai` identisch); der Anti-Cheat-Test aus
M14 auf mehrere Gegner erweitert (der Mensch bleibt bitgleich); Ticks/s und Denkzeit je Partei
gemessen.

---

### ✅ M21 — Handel & Preise (fertig)

**Ist-Stand (2026-09-03, [Devlog 028](docs/devlog/028-m21-handel-und-preise.md)):** Eingeborenendörfer sind Gebäude-Defs
aus `assets/defs/trade.json` (`BuildingDef::village`: verkauft/kauft mit Limit und Nachwuchs je Minute), gehören **einer**
neutralen Partei (Slot von oben) und stehen mit vier Dorfstraßen-Armen auf den Inseln aus `islands*.json` (`village`) bzw.
der Menürolle „Eingeborene". Handel läuft **nur über Land und physisch**: Kontor auf der Dorfinsel + eigene Straße an einer
Dorfstraße (`villageLinked`), Aufträge je Ware (`IslandCity::trade`, Command `SetTrade`), Hub-Karren kaufen am Dorf, Dorf-
Karren holen Verkäufe am Kontor (`logistics.cpp: pickTrade/tradeLoad`, `roadPath(viaOwner)`), Geld beim Aufladen, kein
Kredit, Dörfer buchen nie. Preise statisch (`goods.json price`, `trade.json sellPercent`). **Routen** mit 2..8 Stops und
Wartebedingung je Stop (`RouteStop::waitGood/waitAmount`), Editor mit Stop-Liste und Reglern. **Kleine Werft**
(`production.ship`, Inputs per Karren, Aufträge in `Building::residents`, Command `BuildShip`, Stapellauf in `updateTrade`).
**KI** (`ai.json expansion[].trade`, normal/schwer): Anschlussstraße + `SetTrade` für nicht herstellbare Aufstiegswaren, See-
Automat zählt Dörfer als Deckung und bevorzugt Dorfinseln. **Save v9** (`cities[].trade`, `route.stops` variabel mit `wait`,
`migrate8to9`, Fixture `v8_demo.sav`). Hash einmalig gebrochen: `7c568185111f2488` → **`666513704a7ecbb1`**,
`bf14b2d2dfaded3c` → `b78bf50b72a28f2b`, `--no-ai` `f33badd33561cf69` → `a1bc926d145a534d`, 512² `377b9fcdb21c9a09` →
`a7982b0f44e67306`, 4 Gegner `fb6a8b3c1e0a4b6f` → `aff2f7c7678f8d59`; alle ×3, Debug = Release, Spiel = Headless (auch
`--sync-sim --sync-ai`); `--no-villages` reproduziert die Zwischenreferenz ohne Dörfer, `--no-ai --report --csv` war nach dem
Routen-/Auftragsschritt byteidentisch. **Abnahme erfüllt** (als Test): Handelslauf mit Karren und Dreistopp-Route mit
Wartebedingung, Geldbilanz auf die Einheit vorgerechnet, dreimal identisch. 184/184 Tests (16 neu). Entscheidungen aus der
Rückfrage (nur Dörfer, nachwachsender Vorrat, Koexistenz, Handel nur über Land per Karren, Werft statt Schiffskauf) und
Abweichungen (Dorf-Karren holen Verkäufe, kein Dorfanleger, Menürolle exklusiv) im Devlog. Der folgende Plantext ist der
Stand vor der Umsetzung.

**Sichtbar:** Ein Eingeborenendorf, an dem man kaufen und verkaufen kann — und Routen, die mehr als
zwei Stationen kennen.

Der Sim kennt *keine Preise*: `transferAtDock` (`sim/route.cpp:20-38`) ist reiner Tausch gegen das
eigene Stadtlager, `validateRoute` verlangt auf beiden Stops ein **eigenes** Kontor, `ShipDef` hat
kein `cost`. `PlayerKind::Neutral` existiert und ist in `economy.cpp:27` von Steuer/Unterhalt
ausgenommen, wird aber **nirgends erzeugt** — es gibt kein `setupNatives`.

1. **Statisches Preismodell zuerst** (Def-Daten, hash-neutral): Kauf-/Verkaufspreis je Ware in
   `goods.json` oder einer neuen `trade.json`; `transferAtDock` bekommt den Zweig „Insel gehört nicht
   mir" (Geld statt Tausch), `validateRoute` erlaubt fremde Kontore als Stop.
2. **Eingeborenendörfer:** `setupNatives` analog `setupOpponents` — neutrale Partei mit Kontor +
   Anleger, kein Steuer-/Unterhaltsfluss. Bricht den Hash (neue Startlage) ⇒ mit der Inselliste aus
   M18 abstimmen.
3. **Routen:** `kRouteStops = 2` (`world.h:184`) → variable Stopliste, Wartebedingung je Stop
   („erst wenn 50 da sind" statt fester `kRouteDwellTicks`), freie Mengeneingabe statt der Stufen
   10/25/50. Variable Länge ⇒ Save-Bruch. **Mehrere Schiffe je Route bleibt offen:** dafür müsste die
   Route ein eigenes Weltobjekt werden statt eines Feldes in `Ship` — eigener Schnitt.
4. **Dynamische Preise** bewusst **nicht**: das wäre Sim-Zustand je (Insel, Ware) und ein weiterer
   Hash-/Save-Bruch. Erst, wenn statische Preise sich als zu flach erweisen.

**Abnahme:** ein Handelslauf zum Dorf ist über eine Route mit ≥3 Stops fahrbar, die Geldbilanz stimmt
auf vorgerechnete Beträge, Determinismus dreimal identisch.

**Zwischenschritt Flüsse und Brücken (2026-09-03, [Devlog 029](docs/devlog/029-fluesse-und-bruecken.md)):** siebtes
Terrain `River`, hinten im Enum (`isLand` true, `isWater` false — kein Schiff, keine Küste, Insel-ID bleibt). `carveRivers`
im Mapgen: Quelle am reliefhöchsten Berg (ohne Berg entsteht ein 3×3-Massiv), deterministischer Abstieg nach außen mit
Mäander-Rauschen, Unterlauf zwei Tiles breit; `rivers` je Insel (Loader-Default `radius >= twoRiversRadius ? 2 : 1`).
Brücke ohne eigenen Def und ohne Zustand: Straße auf Fluss, `bridge {money 40, wood 3}` an der Straßen-Def, Ufer-Regel
`hasBank`, `costAt`/`payCost` mit Ursprung. `findRoadRoute`/`findBuildSpot` brücken erst, wenn ohne Fluss kein Weg ist
(`hitRiver`), die KI jeder Stufe über dieselbe Suche. `hubSpot` meidet Fluss im Umkreis 5 — Flüsse laufen zur nächsten
Küste, genau dorthin setzte `kontorSpot` das Kontor. HUD reißt jetzt auch eigene Straßen/Brücken ab (Lücke aus
Devlog 027). Hash einmalig gebrochen: `666513704a7ecbb1` → **`a842243a1ecb0c9a`**, `b78bf50b72a28f2b` → `04064303312fd940`,
`--no-ai` `a1bc926d145a534d` → `7c36550235d6c541`, 512² `aff2f7c7678f8d59` → `24742b3e7ab3d393`; `--no-rivers` reproduziert
alle M21-Werte. Kein Save-Bump (Terrain-RLE, `"river"`). 192/192 Tests, 8 neue `fluss:`. Offen: Gebäude am Fluss
(`terrain`/`resource.terrain` `river` reichen), Demo setzt 4/5 Fischer und 11/12 Weiden.

**Zwischenschritt KI-Bautakt (2026-09-03, [Devlog 030](docs/devlog/030-ki-bautakt.md)):** Die Gegner bauten zu schnell auf.
Die Messung sagte, wie schnell: eine schwere KI stand nach **2** Spielminuten mit 8 Häusern und 13 Betrieben fertig da, eine
normale nach 3, eine leichte nach 8 — danach verwaltete sie nur noch. Geld war nie die Bremse (normal hielt in Minute 3–10
durchweg 3 000–3 900), die **Runden** waren es. Weil die Wachstumsphase je Denkrunde höchstens *ein* Gebäude setzt
(`ai.cpp:600-642`, `done = true; break;`), ist der Denktakt unmittelbar die Baurate — also **`thinkTicks` verdoppelt**:
60/40/30 → **120/80/60** (`assets/defs/ai.json`, drei Zahlen). `maxCommands`, `reserveMoney`, `spotSamples` und
`fieldTarget` bleiben unangetastet: die KI wird langsamer, nicht dümmer. Aufbau jetzt fertig in Minute 3 (schwer) / 6
(normal) / 6 (leicht), und in der entscheidenden ersten Minute hat schwer **2 statt 6** Häuser. Steuern je Minute nach
90 min 270 / 430 / 586 (vorher 270 / 353 / 678 — normal *gewinnt*, weil weniger überbaut wird), Runden 450 / 675 / 900,
`Bauplaetze` halbiert (882 k → 437 k bei normal, ein Nebengewinn an CPU). Verworfen: `maxCommands` senken (bricht das
Paket „Gebäude + ganzer Straßenweg", `ai.cpp:241`) und `reserveMoney` erhöhen (blockiert ab ~3 000 das Kolonie-Kontor,
`ai.cpp:446` — Stillstand statt Langsamkeit). Die See-Timeouts sind alle absolut in Ticks, `Colonizing`/`Trading` hat gar
keinen — der halbe Takt kann den Automaten also nicht in `Failed` drücken. Hash einmalig gebrochen:
`a842243a1ecb0c9a` → **`7c959a3dfb186abc`** (30 min), `04064303312fd940` → **`ad9589c38247ee11`** (15 min);
**`--no-ai` unverändert `7c36550235d6c541`** und `firstCitizenTick` 5751/5753 unverändert — der Beleg, dass nur die KI
sich bewegt hat. Alle vier Pfade bitgleich (Spiel mit Threads, `--sync-sim`, `--sync-ai`, beide), Debug = Release,
Spiel = Headless. Kein Save-Bump (Def-Daten). 192/192 Tests. Offen: 512² nicht neu vermessen (von keinem Test gepinnt).

**Zwischenschritt Arbeitsradius (2026-09-03, [Devlog 031](docs/devlog/031-arbeitsradius.md)):** Der `resource.radius` war
teilbar — zwei Fischer Schulter an Schulter zählten dieselben Wassertiles und liefen **beide** mit 100 %, zwei
Getreidefarmen übereinander ernteten dieselben zwölf Felder doppelt. Jetzt wird ein Ressourcen-Tile **beansprucht**:
`resolveResourceClaims` (`sim/buildings.h`) läuft einmal je Tick aus `produce()`, gruppiert die Betriebe **nach Def**
(nur gleiche konkurrieren, ein Holzfäller nimmt keinem Fischer etwas weg) und lässt sie in der Reihenfolge
`(builtTick, Handle)` — dieselbe Rangfolge wie `territoryCheck` — je bis zu `resource.tiles` freie Tiles nehmen. Wer
zuerst gebaut hat, nimmt zuerst; der Überschuss bleibt liegen, eine große Bucht trägt also weiter zwei Fischer.
**Kein Mindestabstand und keine neue `PlaceError`** — Bauen bleibt überall erlaubt, die Strafe ist allein die
Effizienz. Parteiübergreifend: Wald und Wasser gehören niemandem, ein fremder älterer Betrieb nimmt die Tiles
genauso; eigene Felder sieht ohnehin nur ihr Besitzer (der `owner`-Filter aus M12 bleibt). Weil ein Neubau immer der
jüngste ist, **senkt er die Effizienz eines bestehenden Betriebs nie** — die Strafe trifft den Neubau, und ein Abriss
gibt die Tiles im nächsten Tick von selbst frei. Kein neues Feld in `Building` (`sizeof` bleibt 72), kein Save-Bump;
der Anspruchslauf arbeitet auf einem `thread_local` Gitter mit Epochen-Stempel statt auf Weltzustand.
**Anzeige:** das Panel nennt jetzt die *beanspruchten* Tiles und, wenn welche fehlen, „N an ältere Betriebe"; das
Radius-Overlay tönt nur noch grün, was der Betrieb wirklich bekommt, und der Ghost zeigt die Effizienz **vor** dem
Bauen. **Balancing: keine Delle.** Die Demo-Siedlung ist unberührt (4 Fischer weiter je 100 %, Nahrung 78, erster
Bürger Tick 5753, `--no-ai`-Hash **unverändert**) — ein Fischer braucht nur 12 der ~40 Wassertiles seines Radius, und
die 512er-Karte hält ihre 5 Fischer ebenfalls bei 100 % (erster Bürger 12,2 min). Getroffen wird genau der Missbrauch:
die zweite Tabakfarm der KI auf denselben Feldern fällt auf 75 %. KI-Steuern je Minute nach 90 min 270 / 343 / 544
(vorher 270 / 430 / 586), Reihenfolge leicht < normal < schwer erhalten, **0 Abrisse** auf allen Stufen (kein
Bau-/Abriss-Pendeln). Der teuerste Tick sinkt von 340 auf **310 µs**: der Abbruch bei `resource.tiles` spart Scans.
Hash einmalig gebrochen: `7c959a3dfb186abc` → **`8c9e4b56a5662e4f`** (30 min), `25c0d277dc175a44` neu für 15 min;
**`--no-ai` `7c36550235d6c541` und `firstCitizenTick` 5751/5753 unverändert.** Alle vier Pfade bitgleich (Spiel mit
Threads, `--sync-sim`, `--sync-ai`, beide), Debug = Release, Spiel = Headless. 199/199 Tests (7 neue `arbeitsradius:`).
Offen: Reihenfolge innerhalb des Radius ist Zeilen-Ordnung, nicht „nächstes Tile zuerst"; `resourceCheck` der KI
verwirft nur Effizienz 0, nicht „zu wenig".

**Zwischenschritt KI-Markthäuser (2026-09-03, [Devlog 033](docs/devlog/033-ki-markthaeuser.md)):** Die Regel für das
Markthaus stand seit M20 in `ai.json` und war **wirkungslos** — leicht baute 0, normal und schwer je 1. Der Grund war
das Suchfenster: `kontor->origin ± eco.buildRange` (10/11) ist *kleiner* als der Kontorradius 12 und wuchs nie, die
geöffnete Fläche wurde also nie durchsucht (die schwere KI setzte ihr Markthaus auf 135/39, das Fenster endete bei
y = 40). Jetzt **ist das Fenster das Baugebiet**: je aktivem eigenem Hub ein `reachRect`, ältester Hub zuerst
(`builtTick`, Tiebreak Handle — wie `territoryCheck`), damit die Siedlung von innen nach außen wächst.
**`eco.buildRange` ist ersatzlos entfallen**: Baufläche und Häuserzahl hängen an der Insel, nicht an der Stufe
(Entscheidung 2026-09-03). Neue Phase **2c „Baugebiet erweitern"** für Regeln mit `AiRule::expand`: gesetzt wird nach
**Landgewinn** (`hubGain`, neu in `sim/buildings.h` — Bautiles, die heute in niemandes Gebiet liegen; fremdes Gebiet
zählt nicht, also erweitert die KI von selbst vom Gegner weg), und ein erfolgloser Versuch zählt **nicht** als
`st.fails` (in Phase 3 würde er die Wachstumsphase blockieren). Die Obergrenze kommt aus der Insel: `AiRule::minGain`
40 — auf den 512²-Inseln entstehen dadurch **4** Markthäuser je Partei, auf dem kleineren Ostwacht **2**, mit
derselben Regel. Aggressivität = Takt (`thinkTicks`); ein `minLandGain` je Expansionsstufe wurde verworfen, weil es
zwischen 15 und 90 messbar nichts änderte. `AiGoal::Expand` neu (`kAiGoalCount` 9 → 10, Id-Tabelle in `data/save.cpp`
mitgezogen — sie ist über die Enum-Größe dimensioniert, aber handgefüllt).
**Nebenbefund, mitgenommen (Rückfrage):** ein Verarbeiter, dessen Produzent im `fetchRadius` liegt, aber über Straßen
nicht erreichbar ist, gab auf, statt aufs Insellager zurückzufallen — „im Radius" heißt nicht „auf demselben
Straßennetz" (die Hub-Kette verbindet über das *Gebäude*). Weberei „Rohstoff fehlt" bei Wolle 100 im Lager.
`pickStockFallback` in `sim/logistics.cpp` macht wahr, was README.md:361 längst beschrieb. Der Defekt ist älter als
dieser Schritt, skaliert aber mit der Siedlungsgröße. **Bricht den `--no-ai`-Hash.**
Versorgungsregeln wachsen mit (`mill`/`bakery` `perHouses 8`, `weaver` 6, Höfe 5 — mit 16 Häusern reichten die alten
Deckel 1–2 nicht), schwer lädt `tools: 8` statt 9 (Ostwacht hält genau 8, deshalb fuhr sie nicht mehr zur See).
**Zahlen (90 min, Heimatinsel der KI):** Markthäuser 0/1/1 → **4/2/2**, Häuser 5/7/8 → **16/15/14**, Steuern je
Minute 270/343/544 → **835/700/933**, Bürgerhäuser der normalen KI 2 → **4** (leicht bleibt ohne See bei 0, wie
vorgesehen; schwer erreicht 4). Der Maßstab für die Stufe ist jetzt
das **Tempo**: Gebäude nach 10 min 39/90/103, nach 15 min 69/107/113 — schwer ist nach 15 Minuten fertig, leicht nach
30; nach 90 Minuten hat jede Stufe dieselbe Insel ausgereizt, was die direkte Folge der Entkopplung ist. `m20:
profil-wirkung` misst deshalb bei Minute 20 statt der Steuerrate bei Minute 90. `Bauplaetze` normal 433 k → 568 k;
`maxPlaceTries` gilt jetzt als Budget *einer* Platzsuche und wird auf die Fenster verteilt, die Erweiterungsphase
nimmt ein Viertel. Teuerster Tick 350/514/580 → 2741/1007/2121 µs. **Hash zweimal absichtlich gebrochen:**
KI `8c9e4b56a5662e4f` → **`f53c7f5f2484c130`** (30 min), `25c0d277dc175a44` → **`6c120d1977f7ba8f`** (15 min),
512² mit 4 Gegnern 60 min **`bc4313bab0e6b1c3`**; `--no-ai` `7c36550235d6c541` → **`5323d1e69719bc58`** (Logistik),
**`firstCitizenTick` 5751/5753 unverändert**. Alle vier Pfade bitgleich (Spiel mit Threads, `--sync-sim`, `--sync-ai`,
beide), Debug = Release, Spiel = Headless, 512² dreimal identisch. Kein Save-Bump (`AiState` unverändert, v5-Fixture
lädt). 215/215 Tests (6 neue `markthaus:`). Offen: die 18 ms auf 512² mit vier Gegnern sind die gleichzeitige
Koloniegründung (ohne See 3,0 ms), nicht die Erweiterung; nach 90 min liegt leicht bei den Steuern vor normal, weil
normal für seine Kolonie zahlt — das ist eine Frage der Kolonie, nicht des Baugebiets.
Spiel = Headless. Kein Save-Bump (Def-Daten). 192/192 Tests. Offen: 512² nicht neu vermessen (von keinem Test gepinnt).
(`terrain`/`resource.terrain` `river` reichen), Demo setzt 4/5 Fischer und 11/12 Weiden.

---

### ✅ M22 — Bedienung: die fehlenden Widgets (fertig)

**Sichtbar:** Alles, was man erwartet, ist da — Häkchen, ziehbare Balken, Tastatur, freie Namen.

Alle Lücken waren mit dem vorhandenen Immediate-Mode-HUD schließbar; `behave()` trug Hit-Test, Hover
und Klick schon. Fünf Teilschritte, kein Hash- und kein Save-Bruch
([Devlog 032](docs/devlog/032-m22-bedienung.md)):

- **M22.1 Checkbox, ziehbarer Scrollbalken, Gruppenspalte.** Reine Mathe zuerst in `ui/ui_layout.h`
  (`scrollThumb`, `scrollOffsetFromThumb`, `checkBoxRect`) — header-only, SDL-frei, in `sim_tests`
  geprüft. `endScroll` legt ein `behave()` auf den Balken (Greifpunkt in `scrollGrab_`, Klick in die
  freie Spur springt eine Seite); `Hud::checkbox` mit `assets/svg/ui/icon_check.svg` und
  Kästchen-Fallback. Der Rundlauf Offset→Daumen→Offset ist pixelquantisiert, nicht exakt — der Test
  prüft Enden exakt, dazwischen Monotonie. Mitgenommen: `endScroll` stellte den Clip hart auf die
  Seitenleiste zurück, `sliderInt` hielt seinen Druck-Wert in einem funktionslokalen `static`,
  `tooltipAnchor_` war toter Code.
- **M22.2 Fokus und Tastatur.** `focused_` neben `active_`, Tastenschlange doppelt gepuffert wie die
  Maus-Flanken, `focusable()` meldet die Tab-Ordnung an. Tab wirkt in `onKey` (Event-Zeit) gegen die
  Liste des Vorframes — sonst verfällt eine Taste, die im selben Frame nachkommt. Tab bleibt im Spiel
  „nächstes Schiff": das HUD beansprucht es nur bei offenem Fenster oder gesetztem Fokus, und die
  Tab-Runde endet dann im Overlay. Die Kamera weicht zurück, solange `hud_.wantsKeyboard()` gilt.
  Der Zehnerblock zählt als Zweitbelegung der Navigation (Windows liefert für `VK_RIGHT` die
  KP-Taste; `navScancode()` normiert die Pfeil-Keycodes).
- **M22.3 Texteingabe.** Kern in `ui/text_edit.h` (SDL-frei, geprüft): Caret und Auswahl als
  Byte-Positionen, alles über `utf8Next` und das neue `utf8Prev` — der Caret landet nie mitten in
  einer UTF-8-Folge. `Hud::textField` steuert Caret-x (`font_->measure`), Rollen, Blinken und
  Zwischenablage bei; `SDL_StartTextInput` folgt `hud_.wantsTextInput()`, und ein fokussiertes
  Textfeld schluckt alle Tasten außer den F-Tasten.
- **M22.4 Freie Spielstandsnamen.** Der Name wohnt im Stand (`SaveMeta::name`, optional angehängt —
  v5…v9 lesen ihn leer, **kein** Versionssprung), die Datei heißt `data::saveSlug(Name) + ".sav"`
  (asciiFold, alles außer `[A-Za-z0-9-_ ]` → `_`, 48 Byte, nie `quick`/`autosave`). Grund für die
  Trennung: MSVC deutet einen engen `std::string` in `std::filesystem::path` als ANSI. Das Panel
  zeigt die zwei festen Stände oben und darunter die gefundenen (`Game::scanSaves()`), je Zeile Laden
  und Löschen, unten Textfeld + Speichern. `quick.sav`/`autosave.sav` standen dreifach im Code und
  stehen jetzt an einer Stelle.
- **M22.5 Keymap, Fenster, VSync.** `platform/keymap.h/.cpp` — 27 Aktionen, je zwei Belegungen,
  `bind` räumt die Taste aus jeder anderen Aktion, `conflicts` warnt, JSON in `settings.json`.
  Gespeichert werden **Keycodes**, nicht Scancodes (auf QWERTZ liegt „+" anders als auf QWERTY); nur
  die gehalten abgefragten Kameratasten rechnen per `SDL_GetScancodeFromKey` um. Die Datei includet
  nur `<SDL3/SDL_keycode.h>` und kommt darum wie `sim_host`/`sim_runner` direkt in `sim_tests`.
  Nicht belegbar: `Esc` (mehrschichtig) und `F1`/`F2`; neu ist `F3` für das Spielstand-Panel.
  Hilfe-Übersicht und Top-Bar-Tooltips werden aus der Keymap **erzeugt**. Gruppen „Anzeige"
  (Fenstergröße, Vollbild, VSync) und „Tasten" dazu; `main.cpp` liest `settings.json` jetzt **vor**
  dem Fenster (SDL_Init + `paths::init()` + `load()`), damit Größe und VSync nicht nachträglich
  springen — `--size`/`--novsync` behalten Vorrang.

**Nebenbei erledigt:** `settings::load` hing an `--nosound` — ohne Ton wurden Autosave,
Rand-Scrollen, Tempo und HUD-Größe nie gelesen. Jetzt lädt `main.cpp` immer; `audio.json` liefert die
Lautstärke-Vorgaben nur noch, wenn die Datei keinen `volumes`-Block hatte (`volumesFromFile`).

**Ist-Stand:** 209 Tests (vorher 199), 10 neue mit `m22:`-Präfix. `worldHash 8c9e4b56a5662e4f` vor
und nach M22 (30 Spielminuten, Standardkarte) — die Sim wird nicht angefasst, Gleichheit ist hier
hartes Kriterium. `kSaveVersion` bleibt 9, `tests/fixtures/v5_demo.sav` lädt, ein v7-Stand migriert.
Sichtprüfung bei HUD-Skalierung 1,25 und 2,0.

**Abweichung vom Plan: VSync wirkt erst beim Neustart.** Der D3D12-Backend lehnt für ein Fenster, das
schon gezeichnet hat, jede neue Swapchain ab („Could not create swapchain! Zugriff verweigert
0x80070005") und lässt es danach **ohne** Swapchain zurück — der Prozess stirbt im nächsten Frame.
`SDL_WaitForGPUIdle` davor hilft nicht, Release + neuer Claim scheitert genauso; `--novsync` beim
Start funktioniert einwandfrei. `GpuDevice::setVsync` ist darum init-only, das Häkchen speichert den
Wunsch, und die Gruppe „Anzeige" sagt es in einer Warnzeile. Fenstergröße und Vollbild wirken sofort.
**Erledigt in M23** ([Devlog 048](docs/devlog/048-vsync-schalter.md)): auf Vulkan baut `GpuDevice::setVsync` die
Swapchain im Betrieb neu — verzögert auf den Frame-Anfang, weil das Optionen-Fenster in `prepare()` mit geholter
Swapchain-Textur läuft. D3D12 bleibt bei „wirkt nach dem Neustart" (`canSwitchVsyncLive()` sagt es dem Fenster).

**Offen:** ~~Sprache/Textkatalog~~ (erledigt, [Devlog 069](docs/devlog/069-uebersetzung.md)).
`beginScroll` ist nicht verschachtelbar (ein `inScroll_`). Tab läuft in Zeichenreihenfolge, nicht
räumlich.

---

### ✅ Kartendrehung — Zwischenschritt nach M22 (fertig)

**Sichtbar:** `Q`/`E` (oder `Bild ↑`/`Bild ↓`) drehen das Spielfeld in 90°-Schritten; der Weltpunkt unter der
Mitte des freien Viewports bleibt stehen, vier Schritte ergeben das Ausgangsbild. Tor, Steg, Slip und Netze
der asymmetrischen Gebäude wandern auf die richtige Seite, alles andere wird gespiegelt oder bleibt.

Details in [Devlog 034](docs/devlog/034-kartendrehung.md). Kern: **eine** Naht `gfx::ViewRot` (`gfx/iso.h`)
bildet Welt-Tiles bijektiv auf View-Tiles ab (Drehung um die Kartenmitte, Koordinaten bleiben in
`[0, viewSize)`); alle Tiefen-/Footprint-Funktionen blieben unverändert und rechnen in View-Tiles. Die
Drehung ist Kamerazustand (`Camera::rot`, `SaveMeta::camRot` optional angehängt), kein Sim-Zustand —
Regel 2/7 bleiben unberührt, `worldHash` ist identisch. Sprite-Seite: `SpriteLibrary::findRotated` liefert
`RotatedSprite{id[4], mirror[4]}` — gezeichnete `_r1.._r3.svg`, sonst 180° = Basis, 90°/270° = Basis
horizontal gespiegelt (Ecke bei `h*32` = Konvention des transponierten Footprints), `drawFootprint(…, mirror)`
kehrt die Streifen um und tauscht `u0/u1`. Fünf Gebäude (Kontor, Fischer, Mühle, Werft, Anleger) haben alle
vier Ansichten aus `tools/gen-sprites/gen_rot.py`. Der Wert für die Auswahl ist schon `(b.rot + cam.rot) & 3`
— die Gebäude-Rotation aus M23.5 braucht damit nur noch den Sim-Teil.

Bedienung mit der Maus: eine **Kompass-Leiste** über der Minimap (`HudLayout::compass`) mit Drehknöpfen und
einer Rose (`ui/compass_0..3.svg`), die nach Welt-Nord zeigt; Klick auf die Rose springt zurück auf Norden.

**Ist-Stand:** 225 Tests (vorher 215), 10 neue mit `drehung:`-Präfix (Bijektion/Komposition, Footprint-Menge,
`heading8` gegen `kDir8`, Pixel-Ganzzahligkeit, Picking-Rundlauf, Pivot-Invarianz, Save-Rundlauf, Panorama,
Spiegel-Streifen, Kompass-Layout). `worldHash` 30 min `f53c7f5f2484c130` (= Devlog 033), `kSaveVersion` 9.

---

### ✅ Gebäude-Drehung — M23.5 vorgezogen (fertig)

**Sichtbar:** Im Baumodus drehen `,`/`.` das Gebäude unter der Maus; der Ghost zeigt es sofort. Die
Bauleiste nennt die Ausrichtung und hat zwei Knöpfe. Bei der Werft (3×2, als einzige nicht quadratisch)
dreht der **Footprint** mit — sie passt sich damit der Küstenlage an. Tempo liegt jetzt auf `Bild ↑`/`Bild ↓`.

Details in [Devlog 035](docs/devlog/035-gebaeude-drehung.md). Kern: **eine** Naht `sim::footprintOf`
(`sim/buildings.h`) beantwortet „welche Fläche belegt dieses Gebäude"; 35 Fundstellen, die vorher
`defs[b.def].footprint` roh lasen, fragen jetzt dort. `origin` bleibt oben-links des belegten Rechtecks —
dieselbe Konvention wie `ViewRot::toViewRect`, deshalb komponieren Gebäude- und Kartendrehung zu dem
Variantenindex `(b.rot + cam.rot) & 3`, den die Renderseite seit Devlog 034 schon wählte. `rot` wandert
als angehängter Parameter mit Vorgabe 0 durch die Platzierungs-API und als drittes Feld in
`PlaceBuilding`/`FoundKontor` — jeder bestehende Aufruf blieb gültig.

Wie viele Stufen ein Def anbietet, sagt `buildRotSteps` (`game/build_mode.h`, reine Funktion, geprüft):
**1** für richtungslose Defs (Straße, Feld), **4** bei gezeichneten Ansichten oder nicht-quadratischem
Footprint, sonst **2** (Basis ↔ Spiegelung — `rot 2` wäre ohne eigenes Bild wieder die Basis).

**Warum der Hash hält:** alle Defs außer der Werft sind quadratisch, dort ist `rotFootprint` die
Identität; KI, Szenario und Startaufbau drehen nicht. Der Anleger wird deshalb bewusst **nicht** zum
Wasser ausgerichtet — das trüge `rot != 0` in den Startaufbau.

**Ist-Stand:** 232 Tests (vorher 225), 7 neue mit `m23:`-Präfix (Transposition, gedrehte Werft in
`canPlace`/Tiles/Abriss, `rot` im Command **mit Gegentest am Hash**, Save-Rundlauf gegen
`save.cpp:518`, `buildRotSteps`, Zyklen/`clampRot`, Keymap-Migration). `worldHash` 30 min
`f53c7f5f2484c130`, `--no-ai` `5323d1e69719bc58` — beide unverändert. `kSaveVersion` 9.

---

### ✅ KI-Produktionsketten — Zwischenschritt nach M23.5 (fertig)

**Auftrag (2026-09-05):** Die Gegner sollen Kettengebäude möglichst nah beieinander bzw. mit möglichst wenig
Transportweg bauen, und je höher die Stufe, desto besser. Details in
[Devlog 037](docs/devlog/037-ki-produktionsketten.md).

**Kern (`sim/ai.cpp`):** `chainPartner` sucht für die zu setzende Def den eigenen Betrieb auf der Insel, der einen
Input liefert oder den Output verbraucht — gewählt wird der mit den **wenigsten** Gebäuden dieser Def in seinem
`fetchRadius` (die zweite Mühle geht zum Hof ohne Mühle), Tiebreak `builtTick`, Handle. `placeInTerritory` sucht
zuerst in **Kettenfenstern** (`reachRect(Partner, r)` je `economy[].chainRadii`, geschnitten mit den Hub-Fenstern),
dann wie bisher im Baugebiet; `findSpot` bewertet mit Partner nach dem **Transportweg**, so wie ihn der Karren fährt:
neue Straße plus `roadPath` vom Routenende zum Partner, nur im `fetchRadius` und nur mit Straßenweg (sonst „geht übers
Lager", Strafe 200 + Luftlinie). Kein neues Feld in `AiState`, kein Save-Bump; leicht (`chainRadii` leer) nimmt den
Pfad von M20. Nebenbefund, behoben: der **Markthaus-Score** `Weg×1000 − Landgewinn` ließ ein gespartes Straßentile
100 Tiles Land überstimmen (Gewinn 57 statt 166 → Insel mit 11 Häusern „ausgereizt", Wachstum stand); jetzt
`Weg×20 − Gewinn`, für alle Stufen.

**Zahlen (Heimatinsel, 90 min):** Verarbeiter mit direktem Karrenweg normal 2/8 → **6/7**, schwer 4/7 → **8/10**,
mittlerer Abstand schwer 5,0 → **3,3**; Gold normal 48,0 k → 50,3 k, schwer 45,0 k → **57,6 k**, Steuern/min schwer
826 → 967. Tempo bei Minute 20 unverändert (Häuser leicht/normal/schwer 12/15/15 → 12/15/16). Denkzeit je Runde
0,06–0,08 ms wie vorher; `roadPath`-Aufrufe der Karren **sinken** (schwer 22,7 k → 11,2 k), weil mehr Karren direkt
fahren. Untersucht und **verworfen**: eine Ladungsreserve, damit die KI ihr Holz nicht verbaut, bevor die
Kolonie-Ladung (60) zusammen ist — sie brachte nach 90 min nochmals +5 %/+4 % Gold, kostete aber bei Minute 20 sechs
Häuser und damit das Tempo-Versprechen der Stufen (Zahlen im Devlog, Offen).

**Ist-Stand:** 242 Tests (vorher 237), 5 neue `kette:` (Mühle am Hof mit Straßenweg + Gegenprobe ohne Radien;
Partnerwahl; Transportweg schlägt Kontornähe an der Hub-Topologie aus Devlog 033; Arbeitsgrenze mit Kettenfenstern;
Abnahme auf der 160er-Karte: schwer steht dichter als leicht, ≥ ⅔ direkt). Hash **einmalig gebrochen:**
`6c120d1977f7ba8f` → **`d82f95beabe8bfb6`** (15 min), `f53c7f5f2484c130` → **`d46d4363444f21c5`** (30 min);
`--no-ai` `5323d1e69719bc58` **unverändert**. Spiel `--demo --skip 9000` mit Threads, `--sync-sim`, `--sync-ai`, beide
= Headless 15 min; 512² mit vier Gegnern 60 min `6a6cf168562c2bb0` ×2. `sim_headless --list` zeigt je KI-Partei
„Ketten: N Verarbeiter, M mit direktem Weg, Abstand" und listet die ohne Weg. `kSaveVersion` 9.

---

### ✅ Auswahl per Sprite — Zwischenschritt nach den KI-Produktionsketten (fertig)

**Auftrag (2026-09-05):** Ein Klick soll das Gebäude treffen, dessen **Sprite** man sieht — nicht das Boden-Tile.
Bisher war nur der Grundriss anklickbar, und genau die vom Dach verdeckten Tiles fingen den Klick. Der
Auswahlmarker soll dem Umriss des Sprites folgen. Details in
[Devlog 038](docs/devlog/038-auswahl-per-sprite.md).

**Kern:** `gfx::footprintStripAt`/`footprintHitTest` (`gfx/footprint_draw.h`) kehren die Streifenzerlegung von
`drawFootprint` **exakt** um — einschließlich Spiegelung bei 90°/270° und der Restbreite bei
nicht-viertelzahliger DPI-Skalierung; beide Seiten teilen sich dieselben Helfer, damit Bild und Treffer nicht
driften können. Das Alpha kommt aus der ohnehin vorhandenen CPU-Kopie des Atlas
(`SpriteAtlas::alphaAt`) — kein GPU-Readback, keine zweite Rasterisierung. `Game::pickBuilding` läuft über alle
lebenden Gebäude hinter einem rein arithmetischen Grobfilter (kein Cache aus dem Vorframe: `event` kommt vor
`prepare`) und nimmt den Kandidaten mit der größten Streifentiefe — derselben, mit der der Renderer sortiert.
`ShipRenderer::hit` testet ebenfalls Alpha und liefert `entityDepth` zurück, sodass Schiff gegen Gebäude über
die Tiefe entschieden wird statt über die Reihenfolge. Der Abrissmodus bekommt das getroffene Gebäude als
Ziel gereicht; die Bauplatzierung bleibt bewusst tile-basiert.

**Kontur:** `shaders/outline.frag.hlsl` als dritte `SpriteBatch`-Pipeline (`kFlagOutline`, `OutlineParams`,
`hasOutline()` als Pflicht-Prüfung — Maskieren wäre hier ein deckender Klecks statt eines stillen Rückfalls).
Ein Quad je Auswahl, Region um `kOutlineRadius` aufgeblasen (`gfx::inflate`). Dafür muss der Atlasrand
stimmen: `SpriteAtlas::add` markiert jetzt die **ganze Zelle** als dirty statt nur des Sprite-Rechtecks — das
Padding stand auf der GPU vorher uninitialisiert, was erst auffällt, wenn ein Shader dorthin tastet.
`SpriteLibrary` legt seine Atlanten mit Padding 4 an (Invariante `padding >= kOutlineRadius`).

**Nebenbefund:** `drawFootprint` rundete je Streifen einzeln; wegen „half away from zero" klaffte bei
`rc.x == -0.5f` ein Pixel zwischen Streifen 0 und 1. Jetzt wird einmal gerundet.

**Ist-Stand:** Klick auf Dach/Turm wählt das Gebäude, Klick daneben hebt auf; Kontur sitzt in allen vier
Kartendrehungen und bei den gespiegelten Varianten am Sprite-Rand; Bildrate unverändert (der Treffertest
läuft nur beim Klick, im Abrissmodus zusätzlich je Frame für die Markierung). Hash und Save-Format
unberührt — es wurde keine Datei aus `src/sim`, `src/data` oder `src/core` angefasst.

### ✅ KI-Anschluss und Brücken — Zwischenschritt nach der Auswahl per Sprite (fertig)

**Auftrag (2026-09-06):** Im Spielstand „rene22" baute der Gegner *normal* keine Markthäuser mehr, und beim
Gegner *leicht* fehlte eine Brücke über den Fluss, sodass der halbe Ort ohne Anschluss dastand. Zwei
Beobachtungen, drei Ursachen. Details in [Devlog 039](docs/devlog/039-ki-anschluss-und-bruecken.md).

**Kern:** Der Ziel-Test der Wegsuche (`sim/layout.cpp`) akzeptierte **jede** eigene Straße und **jeden**
eigenen Hub — auch abgehängte. Ein Gebäude, das an seinem eigenen toten Straßenstummel klebt, bekam damit eine
*leere* Route: die Anbindungsphase baute nichts, das Gebäude blieb für immer `NoRoad`, die fehlende Brücke
entstand nie. Ziel ist jetzt **Anschluss** — `isConnectedRoadAt` (neu in `sim/roads.h`, dieselbe Bedingung wie
`hasRoadAccess`) oder ein Tile neben einem **aktiven** Hub. Kostenlos, weil `s.roads` an beiden Einstiegen
schon durch `roadReach` gefüllt ist.

**Bezahlt wird als Paket:** `packageAffordable` (`sim/ai.cpp`) rechnet Gebäude und ganzen Weg vorher zusammen
— Brücken kosten 40 Gold **und 3 Holz**, `payCost` klemmt das Insel-Lager bei 0, und der Sandkasten merkte
einen Fehlbetrag deshalb nicht. Genau so entstehen Straßen, die am Ufer enden. Gilt für `place()`, die
Erweiterungsphase, die Anbindung und den Dorfanschluss.

**Zwei Deckel weg:** Die Erweiterungsphase zählte auch *inaktive* Markthäuser als erfüllt (Partei 3 hielt sich
mit zwei toten Hubs für fertig); gezählt wird jetzt nur, was `Building::status` als angeschlossen ausweist.
Und `keepForest` galt als absolutes Veto — auf einer zugebauten Insel lagen alle verbliebenen Bauplätze auf
eigenem Holzfäller-Wald, also baute die normale KI gar nichts mehr. Für **Hubs** gilt die Schonung nicht mehr:
das Markthaus ist die Grenzverschiebung und darf roden, alle anderen Gebäude schonen weiter.

**Balancing (Grundsatz 4):** `house.atMost: 16` ist aus `assets/defs/ai.json` entfallen — es deckelte über
`markthaus.perHouses: 4` auch die Markthäuser bei 4, und beide KI-Parteien standen exakt darauf. Die
Schwierigkeit läuft nicht über feste Obergrenzen; gedeckelt wird von der Insel über `minGain`.

**Ist-Stand (rene22, 20 Spielminuten vorher/nachher):** Partei 2 „normal" 14 → 189 Commands, 16 → 53 Häuser,
2 → 8 Markthäuser; Partei 3 „leicht" 0 → 61 Commands, 16 → 32 Häuser, 1/9 → 4/9 Verarbeiter mit direktem Weg.
Gebäude im Status „Keine Straße" auf der ganzen Karte: 6 → **0**. Brücken: Insel 5 von 1 auf 2, Insel 3 von 0
auf 1. Der Spielstand heilt beim Weiterspielen von selbst, keine Migration nötig.

**Hash (Verifikation 7):** Die KI-Referenzen der 160er-Karte brechen absichtlich —
`d82f95beabe8bfb6` → `358835ef457d4f3c` (15 min), `d46d4363444f21c5` → `0b15989fcec9f0df` (30 min).
Der `--no-ai`-Lauf (`5323d1e69719bc58`) und beide `firstCitizenTick` bleiben unverändert; Save-Format
unberührt.

### ✅ Puffer sind Obergrenzen — Zwischenschritt nach KI-Anschluss und Brücken (fertig)

**Auftrag (2026-09-06):** „bei den häusern scheint noch ein bug zu sein, diese können normal nur 6 stück
lagern, oft ist das aber drüber." Details in [Devlog 040](docs/devlog/040-puffer-sind-obergrenzen.md).

**Befund:** `houseBuffer` (6) und `inputBuffer` (4) waren nur Nachbestellschwellen, keine Obergrenzen.
`pickForResident`/`pickForProcessor` schicken den Karren los, *solange* der Puffer darunter liegt;
`load()` lud dann aber immer `cartCapacity`, und `unload()` buchte ungeklemmt auf. Aus 5 + 4 werden 9. Im
Spielstand „rene22": 22 Haus-Slots über 6, sechs Verarbeiter über 4. `README.md` behauptete seit jeher
„max `houseBuffer`" — die Doku beschrieb eine Invariante, die der Code nie hatte. Entstanden in Devlog 014,
als `walkerCapacity` 2 → 4 und `houseBuffer` 4 → 6 ging: vorher teilte 2 die 4 glatt auf.

**Kern:** `roomFor` (`sim/logistics.cpp`) als dritter Summand im `std::min` — beim Beladen aus dem Lager,
beim Beladen beim Produzenten und schon bei der **Reservierung** in `dispatch()`. Geklemmt wird beim
Beladen und nicht beim Abladen: die Ware ist dort schon aus dem Lager genommen und beim Handel bezahlt, ein
Clamp würde sie vernichten (zwei bestehende Erhaltungstests halten das fest). Für Hub und Handel
(`inputSlot < 0`) bleibt alles wie bisher — dort klemmt `unload()` auf die Inselkapazität.

**Leitplanke:** `data/defs.cpp` hebt beim Laden einen `inputBuffer` an, der unter dem Bedarf eines Zyklus
liegt (`log::warn`) — sonst könnte so ein Betrieb mit dem Deckel nie starten. Keine ausgelieferte Def ist
betroffen (Werft trifft mit Puffer 12 bei Bedarf 12/8 exakt).

**Ist-Stand:** Frisches 30-Minuten-Spiel — kein Haus über 6, kein Verarbeiter über 4. Balancing praktisch
unverändert: Einwohner im Mittel 227,3 → 223,3 (−1,7 %, im Rauschen), Betriebe „aktiv" 0,802 → **0,820**
(Rohstoffe bleiben im Insel-Lager statt in übervollen Eingangspuffern), Gold nach 30 Minuten 8653 → 8657,
erster Bürger unverändert Tick 5751. `houseBuffer` bleibt 6. Alte Spielstände werden nicht migriert; ihre
Überbestände zehren sich ab.

**Hash (Verifikation 7):** Diesmal bricht auch der Menschen-Pfad. 15 min `358835ef457d4f3c` →
`c727504e883af865`, 30 min `0b15989fcec9f0df` → `393f62b2ef1ae9f2`, 30 min `--no-ai`
`5323d1e69719bc58` → `ffc1147572d42e9c`. Beide `firstCitizenTick` unverändert; Save-Format unberührt.

### ✅ KI-Felder — Zwischenschritt nach „Puffer sind Obergrenzen" (fertig)

**Auftrag (2026-09-13):** „wenn die KI Gegner Produktionsgebäude bauen die Resourcenfelder benötigen wie zb
die Farm die Getreidefelder sollen diese resourcenfelder von der KI bevorzugt gebaut werden … soll aber mit
der schwierigkeitsgrad skalieren. gilt für alle produktionsgebäude mit resourcenfeldern." Details in
[Devlog 041](docs/devlog/041-ki-felder.md).

**Befund:** Die Effizienz-Phase setzte genau **ein** Feld je Hof und Denkrunde. Zwölf Tiles für 100 %
hießen zwölf Runden, aus demselben `maxCommands`-Budget wie alles andere — gemessen 3–4 Spielminuten von
8 % auf Vollausstoß, dazu Höfe, die dauerhaft bei 83 % hängen blieben. In dieser Zeit steht der Hof auf
`NoResource`, also genau auf dem Abriss-Kriterium der Phase 0: die KI riss ihre frischen Höfe wieder ein.
Die Schwierigkeit wirkte kaum — `fieldTarget` (60/100/100) war der einzige feldbezogene Knopf,
`spotSamples`/`chainRadii`/`resourceCheck` hängen alle an `withRoads` und greifen für Felder nicht.

**Kern:** Felder bekommen ein **eigenes Rundenbudget** (`fieldsPerRound`, leicht 2 / normal 6 / schwer 12),
das nicht gegen `maxCommands` zählt — der Feldkranz konkurriert nicht mehr mit Häusern und Markthäusern
und bremst sie auch nicht. Die Platzwahl läuft nicht mehr über `findSpot`/`findBuildSpot` (das zog je Feld
einen kartenweiten `roadReach`-BFS und einen Zufallsoffset), sondern über eine einmal je Hof gebaute
Kandidatenliste, ringweise von innen nach außen, mit Cursor. Rodungskaskade und `keepForest` (Devlog 027)
gelten dort unverändert. Nach jedem Feld wird die Effizienz im Sandkasten **nachgerechnet**: der
Arbeitsradius ist unteilbar, ein älterer Hof derselben Def kann das frische Feld beanspruchen
(`resolveResourceClaims`) — dann hört die KI auf, statt für den Nachbarn zu kaufen. Ein Hof, der in der
Wachstumsphase entsteht, bekommt seine Felder in **derselben** Runde (Command-Reihenfolge Hof → Felder).

**Der Straßenkragen:** Ring 1 um einen 2×2-Hof sind genau zwölf Tiles — verlockend, aber ein geschlossener
Ring mauert den Hof ein, und die Mühle findet keinen Karrenweg mehr zu ihm. Der Abnahmetest aus Devlog 037
zeigte es: 5 von 9 Verarbeitern der schweren KI erreichten ihren Produzenten noch direkt. Die acht Tiles,
die den Footprint 4-adjazent berühren, kommen deshalb zuletzt — damit **9 von 9**, besser als vorher (6/9).

**Hofplatz:** `resourceCheck` schließt Höfe aus (ohne Felder immer 0). Mit `fieldRoom` (leicht aus,
normal/schwer an) schlägt stattdessen die freie Feldfläche jedes andere Kriterium der Bauplatzbewertung;
gezählt wird gegen `canPlace` für das Feld, wobei `NoResourceOwner` als „geht, sobald der Hof steht" zählt.
Kein hartes Verbot — hat kein Kandidat genug, gewinnt der beste. Die Kandidaten**zahl** bleibt bewusst
`spotSamples`: sie für Höfe anzuheben verschob gemessen die Ketten-Platzwahl.

**Ist-Stand (30 min, 160er-Demokarte):** normal und schwer haben **keinen** Hof mehr unter 100 % (vorher:
Höfe minutenlang bei 8–25 %, einer dauerhaft bei 83 %); leicht liegt im Mittel bei 75 %, also auf ihrem
`fieldTarget 60` — das ist Absicht, nicht Trägheit. Kein Gebäude auf „Keine Straße". Die Wirtschaft ist
größer (5 Getreidefarmen statt 4, 4 Mühlen statt 3, 10 Fischer statt 9).

**Hash (Verifikation 7):** Nur die KI bewegt sich. 15 min `c727504e883af865` → `2bb7d3587191a7cc`, 30 min
`393f62b2ef1ae9f2` → `ace191ebcb6b1efd`, 30 min `--no-ai` **unverändert** `ffc1147572d42e9c`; beide
`firstCitizenTick` (5751 / 5753) bleiben stehen, Save-Format unberührt. Der Bruch ist unvermeidbar: der
alte Pfad zog je Feld eine Zufallszahl, der neue keine — was nebenbei die Bauplatzwahl aller anderen Phasen
davon entkoppelt, wie viele Höfe gerade Felder brauchen (eigener Testfall).

### ✅ Nahrungsverbrauch nach dem Vorbild — Zwischenschritt nach „KI-Felder" (fertig)

**Auftrag (2026-09-13):** „wir müssen den nahrungsverbrauch pro wohnhaus/einwohner anpassen, dieser ist
noch viel zu hoch. als basiswert soll der vom Vorbild genommen werden." Details in
[Devlog 042](docs/devlog/042-nahrungsverbrauch.md).

**Befund:** Das Vorbild verbraucht **0,95 t Nahrung je 80 Einwohner je Zyklus, flach über alle fünf
Stufen** (Charlie/Tim-Howgego-FAQ, drei unabhängige Messreihen ±2 %) — die Versorgungsliste der
Community (Fischerhütte 63 Einwohner, Bäckerei 252) ist exakt `Produktionsrate ÷ 0,011875`. Unsere
0,12/0,15/0,20 ließen einen Fischer 12,5 Bürger tragen statt 63. Die Messung zeigte aber, dass nicht
Nahrung der Engpass war, sondern **Stoff**: ein volles Bürgerhaus zog 8,25 Waren/min durch einen
einzigen Einwohner-Karren mit Kapazität 4, das Insel-Lager Stoff stand auf 0 und ein Bürgerhaus stieg
ab. Beide Seiten hatten dieselbe Ursache.

**Kern:** Übernommen ist das **Verhältnis** des Vorbilds, nicht seine Absolutzahl — unsere Produktionsraten sind
anders skaliert und in Devlog 014 auf den Karren-Durchsatz getrimmt. `2,5 ÷ 63 = 0,0397` ⇒ **0,04
Nahrung je Einwohner und Minute, flach**; 100 Bürger brauchen damit 1,6 Fischer, im Vorbild
ebenfalls 1,6 Fischerhütten. Die Sekundärgüter sind mit demselben Faktor gezogen (Tuch ≈ 0,53 ×
Nahrung, Alkohol ≈ 0,47 ×): Stoff 0,008/0,019/0,021, Alkohol 0,015/0,019. Flach ist die Mechanik des Vorbilds —
der Aufstiegsdruck kommt dort über zusätzliche *Warenarten*, und unsere wachsenden `maxResidents`
(8 → 15 → 25) erzeugen den Mehrverbrauch je Haus von allein.

**Tausendstel statt Hundertstel:** Die Sekundärwerte wären auf der 0,01er-Rasterung des Loaders zu
0,01–0,02 kollabiert. Also `rateH` → `rateM`, `kNeedScale` 60 000 → 600 000, Loader × 1000 (drei
Dateien, sechs Zeilen). Erwartungstreu, weil Skala und Raten gemeinsam ×10 gehen: in `makeTestPop`
wurde aus 25 eine 250 und **alle** Tick-Erwartungen der Bevölkerungstests blieben stehen. Bewusst
**keine** Save-Migration: sie kostete eine Save-Version und vier gepinnte Fixture-Hashes, gegen einen
einmalig neu beginnenden Verbrauchszyklus je Altstand-Haus (höchstens eine Spielminute, selbstheilend).

**Ist-Stand (30 min, 160er-Demokarte):** Der Mensch hält jetzt **4 versorgte Bürgerhäuser mit 100
Einwohnern** statt 3 Bürgerhäusern plus einem abgestiegenen, unversorgten Siedlerhaus (89). Insel-Lager
Stoff **0 → 99**, Nahrung 80 → 99, Alkohol 3 → 25. Über alle Parteien: Einwohner 285 → **390**,
Gold +754/min → **+1130/min**, Häuser 25 → 32, Fischer 10 → 9. Bäckerei und Fischer stehen auf „Lager
voll" statt „Rohstoff fehlt" — die Produktion limitiert, nicht der Hunger.

**Zwei Nebenwirkungen, beide gemessen:** Die KI-Regel `belowStock food 60` ist **inert** geworden (der
KI-Inselvorrat geht von 26 auf 98); Absenken hilft nicht, weil die Getreidekette über `perHouses` mit
der Hauszahl mitwächst und die Nahrung allein trägt — die Regel bleibt unverändert stehen, der offene
M20-Punkt „Nahrung wird bei Bürgern knapp" ist damit erledigt. Und die dichtere Siedlung kostete die
**schwere KI ihre Kettenabstände**: `chainRadii [5, 10]` fand keinen Platz mehr und sprang aufs ganze
Baugebiet (Ø 3,22 → 3,56 Tiles, direkte Wege 9/9 → 8/9), womit das Abnahmekriterium aus Devlog 037
erstmals umfiel. `chainRadii [5, 8, 12]` ⇒ **3,11** Tiles, besser als vor der Änderung; reiner
Datenwert in `ai.json`. Mit *nur* der Nahrungssenkung war der Schaden mit 4,44 deutlich größer — die
Sekundärgüter mitzuziehen hat den Großteil selbst repariert.

**Hash (Verifikation 7):** Es bricht auch der Menschen-Pfad, `population.json` trifft beide Seiten.
15 min `2bb7d3587191a7cc` → `9c9e40eada07ed22`, 30 min `ace191ebcb6b1efd` → `ba250e292b67e995`,
30 min `--no-ai` `ffc1147572d42e9c` → `3c75568bcac2419a`. Beide `firstCitizenTick` (5751 / 5753)
bleiben stehen, Save-Format unberührt. `chainRadii` bewegt die Referenzläufe **nicht** — die
Demo-Gegner spielen nicht auf „schwer". Gegenprobe: `neuland --demo --skip 9000` liefert mit Threads
denselben Hash wie `--sync-sim --sync-ai`.

### ✅ Warenverteilung auf Wohnhäuser — Zwischenschritt nach „Nahrungsverbrauch" (fertig)

**Auftrag (2026-09-13):** „die resourcenverteilung unter den häusern/einwohnern soll besser distributed
werden. derzeit kann es sein das ein haus zb 6 nahrung auf lager hat und ein anderes aber 0", umzusetzen als
**Stufenplan pro Insel**. Details in [Devlog 043](docs/devlog/043-warenverteilung.md).

**Befund:** Kein Versorgungsproblem. Auf der KI-Insel lagen **98 von 100** Nahrung im Lager, während **5 von
26 bewohnten Häusern auf null** standen; auf der Menscheninsel saß ein Haus auf 6/6, während das Nachbarhaus
bei 1/0 abstieg. Vier Ursachen in `sim/logistics.cpp`: Einwohner reservierten **nichts** am Insel-Lager
(`stock > 0` war ein wertloses Versprechen — N Karren fuhren auf dieselbe Einheit, N−1 leer heim), die Ware
wird erst bei *Ankunft* genommen (ein Haus 2 Kacheln vom Markt holt 7× so oft wie eines 20 Kacheln weit),
keine Hysterese an der Nachbestellschwelle, und ein Phasen-Lock (`(tick + cartIndex) % retryTicks` bei
`cycleTicks` als Vielfachen von `retryTicks`) ließ immer *dasselbe* Haus gewinnen.

**Der eigentliche Bug zuerst:** `pickHub` nimmt den nächsten Hub im Radius, `dispatch` gab auf, wenn dorthin
kein Karrenweg führte. „Im Radius" heißt aber nicht „auf demselben Straßennetz" (`roadReach` kettet über
Markthaus-Footprints, `roadPath` nicht — der Devlog-033-Fall). Fünf Häuser lagen im Radius von Hub A, hatten
aber nur zu Hub B einen Weg und standen dort außerhalb des Radius: dauerhafter Hunger bei vollem Lager. Da am
Insel-Lager **alle** eigenen Hubs einer Stadt gleich hängen, geht `dispatch` jetzt zum nächsten Hub weiter und
fällt zuletzt auf den nächsten per Straße erreichbaren zurück. Allein das brachte 390 → 447 Einwohner.

**Kern — drei Regeln:** **Anspruch** (der Karren bucht beim Losfahren, was er nehmen wird; Träger ist
`Cart::reserved`, das bei `fromStock` immer 0 war, aber längst gehasht und gespeichert wird — **kein neues
Feld, keine Save-Version, keine neue Hash-Fläche**; der Index dazu liegt im `ProduceScratch`, je Tick
bedingungslos neu). **Rationierung** (reicht der Bestand nicht für alle Ansprüche, wird integer-proportional
aufgeteilt, mindestens 1 je Karren; bei einem einzigen Karren bitgleich zu vorher — deshalb wackelte kein
bestehender Test). **Stufenplan** (`houseShareStep`: niemand läuft dem ärmsten *bedienbaren* Haus der Stadt um
mehr als eine Stufe voraus, `level` = Vorrat + schon unterwegs).

**Zwei Dinge, die die Messung erzwungen hat:** Aufstiegswaren (`forAdvance`) sind ausgenommen — knappen Alkohol
gleichmäßig zu verteilen hieß, dass **kein** Haus ihn die `advanceTicks` am Stück hält und die normale KI gar
keine Bürger mehr erreichte (`m20: profil-wirkung` fiel um). Und die Stufe deckelt zugleich die Lademenge je
Fahrt: bei Stufe 1 schafft ein fernes Bürgerhaus 1,43 Waren/min gegen 2,0 Bedarf — das wäre der Karren-Engpass
aus Devlog 014/042 zurück. Gesetzt ist **4** (= `walkerCapacity`); entscheidend ist ohnehin nicht Gleichheit,
sondern dass kein Haus auf 0 fällt, solange Ware da ist (`needMet` ist `inStock > 0`).

**Ist-Stand (30 min, 160er-Demokarte):** Leerfahrten 22 → **0**. Einwohner gesamt 390 → **503**, Gold
+1130/min → **+1543/min**. KI-Insel: **0 statt 5** Häuser ohne Nahrung, Verteilung 2×3 / 12×4 / 6×5 / 9×6 statt
5×0 / 3×5 / 18×6. Unter künstlicher Knappheit Menscheninsel 1/2/3/6 → 2/3/4/4, Leerfahrten 218 → 0, und
`cartBlockedShare` 202 gegen 0 bei normaler Versorgung — die Stufe bindet genau dann, wenn es knapp wird.
Neuer Testfall mit vier Häusern in 1/5/9/11 Kacheln Abstand am selben Kontor (vorher gab es **keinen** Test
mit mehr als einem Haus am selben Hub — deshalb fiel es nie auf). `chainRadii` der schweren KI nachgezogen,
`[5, 8, 12]` → `[5, 7, 9, 12]`: Ø 2,89 Tiles bei 9 von 9 direkten Wegen, bester bisher gemessener Wert.

**Hash (Verifikation 7):** 15 min `9c9e40eada07ed22` → `e687813120e35127`, 30 min `ba250e292b67e995` →
`b9a54ad89716d61d`, 30 min `--no-ai` `3c75568bcac2419a` → `751da207cb6df018`. Beide `firstCitizenTick`
(5751 / 5753) bleiben stehen, **Save-Format unberührt**. Gegenprobe: `neuland --demo --skip 9000` liefert mit
Threads denselben Hash wie `--sync-sim --sync-ai`.

### ✅ KI-Markthäuser aus Logistikgründen — Zwischenschritt nach „Warenverteilung" (fertig)

**Auftrag (2026-09-13):** „der normale KI Gegner hat im süden straßen seines kontores probleme alle waren von
den betrieben abzuholen, hier müsste er sonst zusätzliche markthäuser bauen", dazu „muss aber natürlich auch
für leichte und schwere ki gegner gelten" und „markthäuser sollen auch 2 karren erhalten". Ausdrücklich ein
**neuer** Spielstand rene22 — der gleichnamige Befund aus Devlog 039 gilt nicht. Details in
[Devlog 044](docs/devlog/044-ki-markthaeuser-logistik.md).

**Befund:** 13 Pionierhäuser, nur **3 versorgt**; 4 von 6 Bäckereien „Lager voll" bei **0 Brot** im Lager;
Nahrung 3/100 bei vollen Fischern. Der Südast hängt allein am Kontor (sieben Betriebe in keinem
Markthausradius), und 17 der 24 Betriebe der Insel teilen sich dessen **2 Karren**. Kein Betrieb stand auf
„Nicht verbunden" — der Radius war nie das Problem, **Durchsatz und Weglänge** waren es.

**Die Unterscheidung, an der alles hängt:** „Lager voll" heißt entweder **Transportstau** (Puffer voll,
Insel-Lager hat Platz — ein Hub hilft) oder **Überproduktion** (Lager auf 100/100, `pickProducer` sperrt die
Abholung ohnehin — ein Hub hilft nicht, er bringt `storage: 0`). Die leichte KI war die Gegenprobe: dort war
fast jedes „Lager voll" Überproduktion.

**Drei Ursachen, drei Antworten.** (1) **Der Hub blieb an einem unerreichbaren Betrieb hängen** — der größte
Posten: `dispatch` wählt genau einen Betrieb, und ohne `roadPath` gab er auf; weil die Wahl deterministisch
ist, traf er im nächsten Versuch dieselbe. Ein einziger Betrieb legte die ganze Abholung eines Hubs still,
während daneben Ware verdarb. „Angebunden" schützt nicht: `roadReach` kettet über Hub-Footprints, `roadPath`
nicht. `pickProducer` bekommt einen **Cursor** in seiner Auswahlordnung (Bauform wie `nextHub`, Devlog 043),
`dispatch` hängt sich daran entlang. (2) **`markthaus.carts` 1 → 2** — reine Daten, und der einzige Hebel, der
auch dort wirkt, wo schon ein Markthaus steht. Karren entstehen nur beim Bauen, deshalb gleicht
`worldFromJson` sie beim Laden an die Defs an — **hinter** der `worldHash`-Prüfung und idempotent, also ohne
Save-Bump. (3) **`hubRelief`** als logistisches Gegenstück zu `hubGain`: Phase 2c baut jetzt bei
`gain >= minGain` **oder** `relief >= minRelief`. Innerhalb des eigenen Kontorradius ist `hubGain` 0 — dort
war ein Markthaus aus Logistikgründen strukturell unbaubar, und keine KI-Phase las je `StorageFull`.

**Für alle drei Stufen:** eine einzige Markthaus-Regel mit `minEconomy: 1`, die Zahlen auf keiner
Profil-Achse (Linie aus Devlog 033); der Stufenunterschied bleibt der Takt.

**Ist-Stand (rene22, 30 min, Partei „normal"), Hebel einzeln zugeschaltet:** Steuern/min 2560 → 3048
(Hub-Rückfall) → **3586** (zweiter Karren); Einwohner 730 → 851 → **1002**; versorgte Häuser 37/60 →
**69/71**; gestaute Betriebe 9 → **4**, ohne Karrenweg 1 → **0**; Mehl im Lager 0 → 38. Leichte KI: Stau
4 → 1. **Ehrlich:** Baustein (3) trägt auf rene22 **nichts** bei — er greift auf der Standardkarte bei
normal/60 min (Stau 2 → 0, Einwohner 420 → 435, Gold netto −2,6 %) und bleibt, weil er eine strukturelle
Lücke schließt und sonst inert ist. Der große Posten ist der Hub-Rückfall. Neue `--list`-Diagnose „Betrieb
ohne Abholung" + „Hub-Last" (Betriebe je Hub-Karren), hash-neutral — sie hat den Auftrag erst messbar
gemacht. 264 Tests (vorher 261). Teuerster Tick 18,5 → 18,3 ms, `firstCitizenTick` 5751 unverändert.
`chainRadii` der schweren KI nachgezogen (`[5, 7, 9, 12]` → `[5, 7, 9, 11, 12]`, Ø 2,9 bei 9 von 9 direkten
Wegen) — nachweislich wegen des **zweiten Karrens**, nicht wegen der neuen Regel.

**Hash (Verifikation 7):** 15 min `e687813120e35127` → `88a0da3e33ea6b87`, 30 min `b9a54ad89716d61d` →
`f8302b6a78946b38`, 30 min `--no-ai` `751da207cb6df018` → `df1e7446f9c4e8a0` (der zweite Karren ändert die
Logistik jeder Partie, Mensch eingeschlossen). Vier Fixture-Hashes (v5/v6/v7/v8) brechen durch den
Karren-Abgleich beim Laden. `kSaveVersion` bleibt **9**, Save-Format unberührt. Gegenprobe:
`neuland --demo --skip 9000` mit Threads = `--sync-sim --sync-ai` = Headless 15 min.

### ✅ Animationen, erste Stufe — Zwischenschritt nach „KI-Markthäuser" (fertig)

**Auftrag (2026-09-13):** „ich möchte jetzt eine erste vorstufe von animationen hinzufügen. als erste stufe
sollen mal marktkarren, bürger und die mühle animiert werden. es soll natürlich so modular geplant sein das es
später auf alle nötigen element des spiels leicht erweitert werden kann". Details in
[Devlog 045](docs/devlog/045-animationen.md).

**Abgestimmt vorab:** „Bürger" sind die vorhandenen Wohnhaus-Läufer, keine neuen Passanten; Karren und Läufer
bekommen **vier echte Blickrichtungen** statt einer Spiegelung; das System wird auf Rauch, Drehteile, Flaggen
sowie Schiffe und Felder vorbereitet.

**Der Kern: die Phase ist eine Funktion, keine Variable.** Der erste Entwurf hatte einen Phasenspeicher im
Main-Thread (`std::vector<f32>` je Handle, jeden Frame fortgeschrieben) — mitsamt Handle-Wiederverwendung,
`clear()` beim Laden, `--skip`-Sonderfall und einer neuen `.cpp` in zwei CMake-Listen. Er ist überflüssig:
`sim/production.cpp` rechnet je Tick `b.progress += b.efficiency` und macht in jedem Fehlerfall `continue`
**vor** der Addition. `Building::progress` steht damit still, sobald nicht gearbeitet wird, skaliert mit der
Effizienz, friert bei Pause ein, läuft bei Tempo 4 vierfach — und liegt im Snapshot. Drei Antriebe, alle
zustandslos: `work` (Produktionsfortschritt), `distance` (zurückgelegte Strecke, fällt in
`CartRenderer::position` ohnehin an), `time` (`realTime_` mit Versatz je Objekt, Muster des Status-Icon-Bobs).
Was zustandslos aus dem Snapshot folgt, kann den Determinismus nicht erreichen.

**Die Namenskonvention ist die Registrierung:** `<name>[_<dir>][_a<frame>][_r<rot>].svg`. `SpriteLibrary::init`
scannt `assets/svg` rekursiv, also ist jede neue Datei automatisch ein Sprite; die drei Achsen (Blickrichtung,
Bild, Kartendrehung aus Devlog 034) sind orthogonal und komponieren, jede hat ihren Rückfall. Ein Sprite ohne
`_a1` ist eine Bildfolge der Länge 1 und verhält sich exakt wie vorher — die vorhandenen `units/ship_0..7`
erfüllen die Konvention bereits, Segelbilder wären `ship_3_a1.svg` ohne eine Zeile C++. Tempo und Ankerpunkt
stehen in der neuen `assets/defs/animations.json` (Eiserne Regel 4).

**Zwei Platzierungen, ein Kern:** *Frame-Swap* ersetzt das Basis-Sprite (Karren, Läufer; vorbereitet für Felder
und Gebäude), *Overlay* zeichnet ein mittenverankertes Billboard darüber (Mühlenflügel; später Rauch,
Sägeblatt, Flagge). Der Anker steht in Footprint-Koordinaten plus Welt-Pixel-Höhe — dieselbe Beschreibung wie
`billboard()` in `gen_rot.py` — und dreht damit bei Karten- *und* Gebäudedrehung von selbst mit.
Sortiertiefe: `tileDepth(vOrigin + vFp - {1,1}) + 0.75`, das einzige Fenster über allen eigenen Streifen und
unter allem im Band davor.

**Warum Overlay und nicht Frame-Satz:** 8 Bilder × 4 Drehvarianten des ganzen 128×112-Gebäudes wären bei
Zoom 3× rund 4,1 Mio. zusätzliche Atlas-Pixel je Zoomstufe gewesen — und Atlas-Speicher ist mit 64 MB CPU
*und* 64 MB GPU je 4096²-Seite je Stufe der teuerste Posten des Projekts (M18.7, „Offene Punkte"). Als
eigenes 80×80-Sprite kosten dieselben 8 Bilder ~0,46 Mio., und weil das Kreuz ein Billboard ist, braucht es
keine `_r`-Varianten.

**Fünf Stellen fassen das Gebäude-Sprite an.** Als die Flügel aus `mill.svg` verschwanden, fielen vier auf:
Treffertest (das auffälligste Teil war nicht mehr anklickbar), Auswahl-Kontur, Bau-Ghost und Bau-Menü-Kachel.
Die ersten drei zeichnen bzw. prüfen das Overlay jetzt mit; die Kachel bekommt ein statisches `mill_icon.svg`
über die Konvention `<sprite>_icon`. Damit das nicht wieder driftet (Devlog 038 hat vorgeführt, was das
kostet), geht das Bild eines Gebäudes durch **einen** Helfer `Game::buildingFrame`, den `prepareBuildings`,
`pickBuilding` und die Kontur gemeinsam benutzen.

**Ist-Stand:** 106 → **145** SVG-Sprites (+30 Einheiten mit 4 Richtungen × 4 Bildern, +8 Flügelbilder,
+1 Menü-Icon), und trotzdem weiterhin **eine** 4096²-Atlas-Seite je Scale-Stufe, auch bei Zoom 7 — genau hier
wäre der Frame-Satz gekippt. 273 Tests (vorher 264), davon 9 neue unter `anim:`/`drehung:`/`defs:`.
`CMakeLists.txt` **unberührt**: `gfx/anim.h` und `game/anim.h` sind header-only (Präzedenzfall
`game/build_mode.h`), der Def-Loader liegt in `data/defs.cpp`. Neu `tools/gen-sprites/gen_units.py`
(die handgeschriebenen Vorgänger waren nicht animierbar — das Karrenrad hatte keine Speichen).

**Hash (Verifikation 7):** `worldHash` **unverändert** — 15 min `demo` = `88a0da3e33ea6b87`, der Referenzwert
aus dem README, zweimal reproduziert; Save-Round-Trip `f8da3649f2b9d108` → `f8da3649f2b9d108`,
`kSaveVersion` bleibt **9**, keine Fixture bricht. Keine Zeile schreibt in `sim::World`.

### ✅ Vorwärmen aller Zoomstufen — Zwischenschritt nach den Animationen (fertig)

**Auftrag (2026-09-13):** „ich will aber das gleich bei spielstart alles durchgerastert wird für alle zoom
stufen, natürlich auf einen eigenen thread damit nichts blockiert", nachgereicht „du kannst auch mehrere
threads verwenden wenn möglich". Details in [Devlog 046](docs/devlog/046-vorwaermen.md).

**Der Befund, der die Speicherfrage entschärft hat:** Stufen werden **nie freigegeben** (`levels_` wächst nur,
keine LRU, kein Eviction). Wer vorher einmal durch alle acht Zoomstufen zoomte, hielt die 512 + 512 MB
ebenfalls — bis zum Programmende. Vorwärmen verschiebt nicht die Obergrenze, nur den Zeitpunkt. Und die in
Devlog 036 verbliebenen 18 ms je neuer Stufe sind kein Rastern, sondern `SpriteAtlas::newPage` auf dem
Main-Thread; sie lassen sich nur dorthin verlegen, wo noch kein Frame läuft — nach `Game::init`.

**Was gebaut wurde:** `Game::init` legt alle acht Stufen an und reiht sie von der Startstufe nach außen ein;
`Game::prepare` wärmt statt ±1 alle Stufen vor, aber höchstens **eine neue je Frame** (der Fall, für den die
Schleife noch existiert, ist der DPI-Wechsel zur Laufzeit). `RasterWorker` wird ein **Pool**: `bool busy_` →
`u32 inFlight_`, Thread-Vektor, Rasterizer-**Fabrik** (einer je Thread, R7), `--raster-threads N`. Der
Inline-Pfad `--sync-raster` bleibt unangetastet — er ist die A/B-Referenz.

**Die Stelle, an der eine harmlose Drosselung 64 MB kostete:** das Byte-Budget für `integrate` zerlegte das
Vorwärmen in Teilstapel, und die Höhensortierung (FFDH gegen den Shelf-First-Fit in `packInto`) wirkte dann
nur noch innerhalb eines Stapels — **9 Atlas-Seiten statt 8, 576 statt 512 MB**. Auflösung: die Packdichte
hängt an der *Reihenfolge* der `add()`-Aufrufe, nicht an der Zahl je Frame. Eine Stufe wird deshalb erst
gepackt, wenn sie vollständig ist (dann liegt sie als Ganzes sortiert vor), und das Budget verteilt diese
fertige Reihenfolge über Frames. Ausnahme: die gerade gezeigte Stufe wird sofort gepackt.

**Ist-Stand (Release, 16 Kerne, DPI 1,25), Zeit bis „alle 8 Stufen vorgewärmt":** kalter Cache
`--sync-raster` 0,814 s → 1 Thread 0,723 s → 2 Threads 0,542 s → **4 Threads 0,529 s** → 8 Threads 0,548 s;
warmer Cache 0,253 / 0,179 / **0,153 s**. **Ehrlich:** Faktor 1,37 gegenüber einem Thread, und oberhalb von
vier wird es wieder langsamer — der Rest hängt am Schreiben von 118 MB Disk-Cache und am Einpacken auf dem
Main-Thread, nicht an plutosvg. Deshalb ist die Voreinstellung `min(Kerne − 1, 4)`. Bei warmem Cache merkt
das niemand; der Pool ist für den kalten Start da. Speicher: 8 Stufen, 8 Seiten, **631 MB Working Set /
1234 MB Private Bytes** (Referenz mit 3 Stufen: 319 / 600 MB). Startzeit +~126 ms (7 × `newPage`), größte
Frame-Lücke beim Vorwärmen 18 ms (keine über 20 ms). 274 Tests (vorher 273).

**Verworfen und dokumentiert:** Temp-Datei plus Rename beim Cache-Schreiben kostete einen kalten Start 0,3 s
(+30 %) und schützte vor nichts — halbe Dateien fängt die exakte Längenprüfung ab, und zwei Schreiber treffen
denselben Pfad nur bei inhaltsgleichen SVGs, schreiben dann aber dieselben Bytes.

**Hash (Verifikation 7):** `worldHash` **unverändert** (15 min `demo` = `88a0da3e33ea6b87`), Save-Format v9
unberührt, kein `neuland_core`-Quelltext angefasst.

### ✅ 3D-Spike `--render3d` — Zwischenschritt nach dem Review (fertig)

**Sichtbar:** `neuland --render3d` zeigt dieselbe Welt als 3D-Szene: Mausrad zoomt stufenlos auf den Punkt unter der Maus,
rechte Maustaste schiebt, mittlere (oder `Strg` + rechte) dreht und neigt frei, `Q`/`E` drehen weich um 90°. HUD,
Minimap, Bauen, Auswahl und Ton laufen unverändert darüber. Ohne den Schalter ist alles wie vorher.

**Ist-Stand** ([Devlog 052](docs/devlog/052-render3d-spike.md)): ein **Spike** — er beantwortet, ob der Look trägt, nicht
mehr. `neuland_core` ist unberührt. Neu sind `gfx/math3d.h` (legt die Konventionen fest: rechtshändig, x = Tile-x,
z = Tile-y, Yaw 0 = Kartendrehung 0), `gfx/camera3d.h`, `gfx/mesh_builder.h`, `gfx/mesh_renderer.*`,
`game/terrain3d.*`, `game/game_render3d.cpp`, drei Shader und der Szene-Pass in `GpuDevice` (Farbe + Tiefe + MSAA, **vor**
dem Haupt-Pass; Sprite-Batch und ImGui behalten ihre Pipelines ohne Tiefenziel). Kamera, Footprint-Drehung und Gelände
sind SDL-frei und in `sim_tests` geprüft (`tests/test_render3d.cpp`).

Drei Nähte trennen die Renderpfade, alles andere ist gemeinsam: `Game::prepareWorld2d`/`prepareWorld3d` (Weltbild),
`Game::tileUnderPx` (Bildschirm → Welt-Tile für Minimap, Ton, Kamera-Insel) und `BuildMode::describeGhost` (was der
Ghost zeigt, getrennt vom Zeichnen). **Wer am Sprite-Pfad eine Bauregel oder Markierung ändert, ändert sie dort** — sonst
laufen die Pfade auseinander.

**Gemessen** (Linux/GCC Debug, RTX 5070 Laptop, Vulkan, 2560×1600, MSAA ×4): 165 fps (VSync) auf der Standardkarte und
auf 512² im Überblick (120 Chunks, 2,9 MB Gelände), `Prepare` 2,2–2,3 ms. `worldHash` nach `--demo --skip 6000` mit und
ohne `--render3d` gleich.

**Offen, bevor daraus ein Renderer wird:** echte Modelle statt Körpern im Code (Format, Lader oder Generator aus
`tools/gen-sprites/gen_rot.py`), Instancing statt Neuaufbau je Frame, Schatten, Auswahl-Kontur, Treffertest gegen
Silhouette und Höhenfeld. **Ungeprüft:** D3D12 (Blobs sind gebaut; MSAA-Auflösen in die Swapchain ansehen, `--msaa 1`
umgeht es) und die Maus-Bedienung im 3D-Pfad (Ziehen, Ghost, Auswahl, Abriss).

### ✅ 3D-Modelle und Instancing — erster Schritt zum 3D-Hauptpfad (fertig)

**Entscheidung (2026-11-21):** 3D wird der Hauptpfad, **der Sprite-Pfad fliegt raus.** Am Sprite-Pfad wird nichts mehr
gebaut; was von M23 noch offen ist und ihn betrifft, entfällt mit ihm.

**Sichtbar:** mit `--render3d` hat jedes Gebäude ein eigenes Modell mit Türen und Fenstern, die Wohnhäuser sehen je
Stufe anders aus, die Mühle dreht ihre Flügel mit der Produktion, Karren rollen auf drehenden Rädern, der Wald ist
gemischt. `--model-sheet` zeigt alle Modelle nebeneinander.

**Ist-Stand** ([Devlog 053](docs/devlog/053-modelle-und-instancing.md)): `assets/defs/models.json` (31 Modelle) →
`data/model_defs` (Parser, in `neuland_core`, die Sim liest nichts davon) → `gfx/model_mesh` (ein Netz für alle,
Teilbereiche, Hüllboxen) → `gfx::MeshRenderer` (Instanzpuffer, `shaders/model.vert.hlsl`). `game_render3d.cpp` sammelt
je Frame Instanzen `{Teilnetz, Matrix, Tönung, Parteifarbe}`; Auswahl, Rohstoff-Treffer und Ghost sind Tönungen.
Rotoren nutzen `workPhase`/`distancePhase`/`timePhase` aus `game/anim.h` — kein neuer Zustand. Bäume werden in die
Gelände-Chunks gebacken (`terrain3d::buildChunk`, Varianten aus dem Koordinaten-Hash).

**Ein neues Gebäude braucht jetzt einen Eintrag in `models.json`** (Schlüssel = Def-ID). Der Test „models:
assets/defs/models.json deckt alle …" schlägt an, wenn er fehlt; im Spiel erschiene ein lila Ersatzquader.

**Gemessen** (Debug, 2560×1600, MSAA ×4): `Prepare` 2,19 → 1,51 ms, `Tiles` 1,47 → 0,50 ms auf der Standardkarte;
512² im Überblick 2,29 → 1,60 ms. Gelände 2,9 → 7,7 MB (Bäume mit Stamm und Kronen).

**Danach:** Sprite-Renderer entfernt (nächster Abschnitt).

### ✅ Sprite-Renderer entfernt — die 3D-Szene ist der Renderer (fertig)

**Sichtbar:** `neuland` startet ohne Schalter in der 3D-Szene. Das Bau-Menü zeigt die Modelle selbst statt eigener
Bilder; in der Top-Bar stehen die Wohnstufen als kleine Modellbilder. Alte Spielstände laden und schauen auf dieselbe
Stelle wie beim Speichern.

**Ist-Stand** ([Devlog 054](docs/devlog/054-sprite-pfad-entfernt.md)): Es gibt **einen** Renderer der Welt
(`game/game_render3d.cpp`) und darüber das HUD als Sprite-Schicht. Entfernt: `gfx/iso.h` (Iso-Projektion, `Camera`,
`ViewRot`, Sichtband, Zoomstufen), `gfx/footprint_draw.h`, `gfx/anim.h`, `game/carts.*` und `game/ships.*` (die
Positionsrechnung lebt in `game/units.*` weiter), `BuildMode::drawGhost`, die Wasser- und Kontur-Pipeline des
`SpriteBatch` samt Shadern, `RotatedSprite`, die Alpha-Kopie des Atlas (16 MB je Seite, nur für den
Silhouetten-Treffertest), `animations.json` mit Lader, die `sprite`-Felder in `buildings.json`/`population.json`/
`ships.json`, alle Welt-SVGs und `tools/gen-sprites`. Dazu 26 Testfälle, die diesen Code prüften.

Neu: `gfx/icon_atlas.*` zeichnet je Modell ein Vorschaubild in eine Textur (beim Start und nach „Modelle neu laden");
`Hud::gridCell`/`Hud::icon` nehmen dafür einen Ausschnitt statt einer Sprite-ID. Der Spielstand trägt die 3D-Kamera
optional unter `meta.camera.view3d`; Stände davor werden über `gfx::legacyIsoCameraTarget` umgerechnet — der eine
Rest der Iso-Projektion, mit Test. `kSaveVersion` bleibt 9.

**Was sich für die Arbeit ändert:** Regel 5 in CLAUDE.md (Zoomstufen in 0,25-Schritten) gibt es nicht mehr; an ihrer
Stelle steht, dass Aussehen in `models.json` gehört. Aus M23 ist Punkt 3 (Kachelschleife, Devlog 050) mit dem Code
entfallen. Sprites — SVG, zur Laufzeit gerastert, ein Atlas — gibt es nur noch für HUD, Waren-Icons und die
Status-Icons über den Gebäuden.

**Gemessen:** GPU-Speicher für Sprites 512 MB (acht Zoomstufen) → 64 MB (eine Atlas-Seite), 38 statt 145 SVGs,
Start ohne Vorwärmen der Zoomstufen. `worldHash` unverändert.

**Offen:** D3D12 ist weiterhin nicht gelaufen — und es gibt jetzt keinen Sprite-Pfad mehr als Rückfall. Maus-Bedienung
(Ziehen, Ghost, Auswahl, Abriss) ist nur am Code geprüft.

**Danach:** Interaktion (nächster Abschnitt).

### ✅ Interaktion in der 3D-Szene — Kontur, Treffer auf die Form, Bodentreffer (fertig)

**Sichtbar:** Ein gewähltes Gebäude oder Schiff trägt einen weißen Ring um seine Silhouette, auch hinter Bäumen. Im
Abriss-Modus ist das Gebäude unter der Maus rot umrandet (grau: unzerstörbar). Ein Klick trifft, was man sieht —
neben dem Mühlenturm hindurch das Gebäude dahinter. Die Kachel unter der Maus stimmt auch über Wasser und an Bergen.

**Ist-Stand** ([Devlog 055](docs/devlog/055-interaktion.md)): `gfx/outline_pass.*` zeichnet die markierten Instanzen
in eine Maske und daraus im Haupt-Pass einen Ring (`fullscreen.vert`, `mask.frag`, `outline.frag`).
`Game::pickBuilding`/`pickShip` testen den Mausstrahl gegen die Dreiecke des Modells (`gfx::rayRange`, Strahl über
die Umkehrung der Instanzmatrix), `Game::hoveredTile` gegen das Gelände und die Wasserfläche (`terrain3d::rayHit`).
Die Kamera rechnet weiter gegen die Ebene y = 0.

**Regel für die Zukunft:** `Game::buildingInstances3d` und `shipInstances3d` sind die eine Stelle, die sagt, wo ein
Gebäude oder Schiff steht und wie seine Rotoren stehen. Zeichnen, Kontur und Treffertest nehmen alle diese Liste —
wer daran vorbei zeichnet, bekommt einen Treffertest, der nicht zum Bild passt.

**Sichtprüfung ohne Maus:** `--select x,y` (Gebäude wählen, Kamera darauf) und `--demolish-at x,y` (Abriss-Modus,
Maus über dem Tile). Beide laufen durch die normalen Wege (`selectTile`, `pickBuilding`, `BuildMode::hover`).

**Offen:** Ziehen, Bauen per Klick und Schiffsbefehl mit der echten Maus; D3D12; MSVC-Build.

**Danach:** Licht, Schatten, Texturen (nächster Abschnitt).

### ✅ Licht, Schatten, Texturen (fertig)

**Sichtbar:** Gebäude, Bäume und Berge werfen weiche Schatten, auch aufs Wasser. Die Sonne steht links hinten: eine
sichtbare Wand im Licht, eine im Schatten. Dächer tragen Schindeln, Mauern Quader oder Ziegel, Holzbauten Bretter,
Straßen Pflaster; Gras, Sand, Fels und Waldboden haben Struktur und gehen ineinander über.

**Ist-Stand** ([Devlog 056](docs/devlog/056-licht-schatten-texturen.md)):

- **Schatten:** `MeshRenderer::beginShadow` zeichnet vor dem Szene-Pass eine Tiefenkarte aus Sicht der Sonne
  (`mesh.vert`/`model.vert` + `depth.frag`), `shaders/shadow.hlsli` fragt sie mit neun Vergleichen ab. Den Ausschnitt
  rechnet `gfx/shadow_fit.h`: Sichtpyramide bis zum 3,2-fachen Kameraabstand, beschnitten auf die Schicht
  Meeresboden..`kMaxY`, in Texelschritten eingerastet. In die Karte gehen auch Chunks und Gebäude neben dem Bild.
- **Licht:** `light` in `models.json` (`data::LightDef`) → `gfx::SceneParams`.
- **Texturen:** `materials` in `models.json` (`data::MaterialDef`) → `gfx::buildMaterialAtlas` → ein 2D-Array (R8,
  256², mit Stufen). Schicht 0 ist „keine", Schicht 1..4 sind fest Gras, Sand, Fels, Waldboden.
- **Material im Vertex:** `MeshVertex::mat` (Art + Schicht bzw. Gewichte), gesetzt über `MeshBuilder::setMaterial`.

**Regeln für die Zukunft:**

- Eine Textur **moduliert** die Farbe und hat den Mittelwert 0,5. Wer eine Fläche heller oder dunkler will, ändert
  die Farbe, nicht die Textur.
- Texturen **in der Fläche** (`kMatAuto`) nur in Modellkoordinaten. Was in Weltkoordinaten im Geländenetz liegt, nimmt
  `kMatPlanar`, `kMatSplat` oder `kMatBox` — die Normale aus Bildschirm-Ableitungen ist weit vom Ursprung zu ungenau
  als Achse einer Textur.
- `shaders/scene.hlsli` und `FragUniforms` in `gfx/mesh_renderer.cpp` sind dasselbe Layout in zwei Sprachen.
- Was Schatten werfen soll, muss in `drawScene3d` auch in den Tiefen-Pass.

**Offen:** D3D12 (Pass ohne Farbziel, lesbare Tiefentextur, Vergleichs-Sampler, R8-Array — alles neu und ungeprüft);
MSVC-Build; Schatten in Bewegung (nur Standbilder gesehen); integrierte Grafik; Maus-Bedienung wie bisher.

**Als Nächstes (Vorschlag):** ein Lauf unter Windows/D3D12, bevor mehr darauf aufbaut.

### ✅ Grafik-Einstellungen im Menü (fertig)

**Sichtbar:** Einstellungen (`O`) → „Grafik": Schatten Aus/Mittel/Hoch, Kantenglättung Aus/2/4/8-fach (nur was die
Grafikkarte kann), Texturen an/aus. Wirkt sofort, wird gespeichert.

**Ist-Stand** ([Devlog 057](docs/devlog/057-grafik-einstellungen.md)): `settings::Graphics` (`platform/settings.h`,
feste Stufen mit Rundung). `Game::hudSettingsGraphics` merkt Änderungen nur vor (`graphicsPending_`);
`Game::applyGraphics3d` wendet sie in `frame()` vor dem GPU-Frame an: `MeshRenderer::setShadowSize` (nur die
Tiefentextur), `GpuDevice::initScene` + `MeshRenderer::setSamples` + neuer Icon-Atlas (Kantenglättung). Chunks,
Modellnetz und Texturschichten bleiben. Was gilt, sagen `Game::gfxMsaa/gfxShadowSize/gfxTextures`: der Startschalter,
sonst die Einstellung.

**Regel für die Zukunft:** Grafik-Einstellungen nie aus dem HUD heraus anwenden — dort ist der Render-Pass offen.
Vormerken, in `frame()` anwenden.

**Offen:** echte Klicks im Fenster; Speichern/Wiederlesen über einen Neustart; D3D12.

### ✅ Wasser und Küste (fertig)

**Sichtbar:** Die Küste läuft rund statt in Treppenstufen, Flüsse haben runde Biegungen, der Übergang ins tiefe
Wasser ist ein weicher Verlauf. Im Flachen läuft Brandung aufs Ufer zu, der Sand an der Wasserlinie ist nass. Das
Meer zeigt auch bei flacher Kamera und in der Totalen keine Streifen mehr.

**Ist-Stand** ([Devlog 058](docs/devlog/058-wasser-und-kueste.md)): `game/terrain3d.*` liest „Land oder Wasser" als
Feld (1/0 in der Kachelmitte, bilinear dazwischen); die Uferlinie ist dessen 0,5-Linie, die Höhe
`Profil(Landanteil) + Relief`. Kacheln mit gemischter 3×3-Umgebung sind fein vernetzt (`kFine` = 4), der Rest bleibt
Fächer. `tileSurface` liefert die Fläche einer Kachel für `buildChunk`, `groundHeight`/`walkHeight` und `rayHit`.
Wellen, Brandung und nasser Sand stehen in `water3d.frag` und `mesh.frag`.

**Regeln für die Zukunft:**

- Jeder Punkt des Geländenetzes ist ein **Knoten** des weltweiten Rasters und hängt nur an ihm (`nodeHeight`,
  `nodeLook`). Wer eine Höhe aus der Kachel heraus rechnet statt aus dem Knoten, bekommt Risse.
- Grenzt ein Fächer an eine feine Kachel, braucht seine Kante deren Zwischenknoten (kein T-Stoß). Der Test „das Netz
  ist dicht" fängt das.
- Die Küste der Szene ist **Darstellung**. Was die Sim über eine Kachel sagt (Land, bebaubar), gilt für die ganze
  Kachel, auch wo ihre Ecke im Bild unter Wasser liegt.
- Regelmäßige Muster im Wasser (gerade Sinuszüge, Produkte zweier Sinus) erscheinen aus der Ferne als Streifen.

**Offen:** Brücke aus der Nähe; Flächen auf Kacheln (Radius, Ghost) sind an runden Ecken weiter quadratisch; die
Minimap zeigt das Kachelraster; D3D12, MSVC, Maus.

### ✅ Abholreihenfolge der Karren, Auslastung der Hubs (fertig)

**Auftrag (2026-11-22):** Spielstand test123 — eine Mühle der KI direkt am Kontor, deren Mehl nie abgeholt wird;
dazu eine Anzeige der Karren-Auslastung bei Kontor und Markthaus, die auch die KI einbezieht. Details in
[Devlog 059](docs/devlog/059-abholreihenfolge-und-auslastung.md).

**Befund:** kein Wegproblem. Zwei Karren, zwölf Betriebe, und bei gleich vollem Puffer gewann immer der kleinere
Handle — also die zuerst gebauten Betriebe, egal wie weit weg.

**Ist-Stand:**

- `pickProducer` ordnet nach Puffer, **Abstand**, Handle; der Cursor aus Devlog 044 läuft in derselben Ordnung.
- `sim/logistics.cpp` schreibt je Hub die Auslastung der Karren fort (`sim/world.h`: `hubCartLoad`), Träger ist
  `Building::needAcc[0]` — bei einem Hub bisher ungenutzt, schon gehasht und gespeichert.
- Info-Panel: Auslastung mit Balken, wartende Betriebe, Hinweis bei Überlast (`ui/info_model.cpp`).
- KI (`ai.json`, Regel `markthaus`): `maxHubLoad`, `minHubJam`, `minLoadRelief` — ein überlasteter Hub erlaubt ein
  Markthaus über die Häuserzahl hinaus, wenn es ihm genug Betriebe abnimmt (`sim/buildings.h`: `hubOverloaded`,
  `hubLoadRelief`). `holdRounds`/`holdCycle` (Sparen) stehen auf 0.

**Regeln für die Zukunft:**

- Die Auslastung allein ist kein Überlast-Befund: Hub-Karren fahren auch für eine Einheit. Überlastet heißt
  ausgelastet **und** wartende Betriebe mit vollem Puffer bei Platz im Lager.
- Auf die Auslastung nur über `hubCartLoad`/`hubCartLoadPercent` zugreifen, nie über `needAcc`.
- KI-Regeln an **vielen** Partien messen. Eine einzelne Partie kippt an einer Entscheidung um ±30 %; die Abnahmetests
  über 90 Minuten reagieren auf jede Verschiebung.

**Hash (Verifikation 7):** 15 min `88a0da3e33ea6b87` → `2388e97031de06fc`, 30 min `f8302b6a78946b38` →
`3ae014a3897496bb`, 30 min `--no-ai` `df1e7446f9c4e8a0` → `8d90aa0a6cd027ee`, Demo 6000 Ticks `c48f74944c382ee2` →
`7fa2ae14ebce5665`. `kSaveVersion` bleibt **9**.

**Offen:** die KI-Regel ist ohne Sparen auf der Standardkarte wirkungslos und mit Sparen unzuverlässig — sie braucht
eine Messreihe. Die normale KI hält ihre Bürger über See nur knapp (vorher schon; jetzt sichtbarer, weil sie mehr
Häuser baut). Zwölf Betriebe an zwei Karren bleiben zu viel.

### ✅ Modelle aus Blender — Karren und Einwohner, mit Animation (fertig)

**Auftrag (2026-11-22):** die Modellerstellung mit Blender über das MCP testen: je ein Modell für den Karren und die
Menschen auf den Straßen, samt Animationen. Details in [Devlog 060](docs/devlog/060-modelle-aus-blender.md).

**Ist-Stand:**

- Quellen `art/models/cart.blend`, `walker.blend` (Meter, z oben, +x vorn, Sammlung `modell`); Bausteine und Export
  in `tools/blender/` (`modelkit.py`, `export_glb.py`). Was das Spiel liest, liegt in `assets/models/*.glb`.
- `models.json`: ein Modell darf `mesh` (Datei), `scale` (Tiles je Meter), `clip { name, drive, period, cycles }` und
  `colors { Material: Farbe }` nennen — statt oder neben `parts`.
- `data/mesh_asset.{h,cpp}`: glTF-Leser (Knoten, Dreiecke je Material, Grundfarbe, Kurven auf Lage/Drehung/Größe).
- Animation = starre Teile. Beim Laden je bewegtem Knoten `kClipSamples + 1` Lagen über einen Umlauf
  (`data::ModelMeshPart::frames`), stille Knoten verschmelzen zum Rumpf; je Bild mischt `gfx::ModelSet::pose`.
  Der Antrieb (`gfx::AnimSource`) ist derselbe wie bei den Rotoren.
- `unit:cart` und `unit:walker` (+ drei Farbvarianten) sind umgestellt; alles andere ist weiter aus `parts`.

**Regeln für die Zukunft:**

- **Die `.blend` ist die Quelle, die `.glb` das Erzeugnis.** Nach jeder Änderung in Blender neu exportieren — mit
  `export_glb.py`, nicht mit dem Export-Dialog (dessen Voreinstellungen schreiben Normalen, UVs und weniger Stützstellen).
- **+x ist vorn, die Füße stehen auf z = 0, 1 Tile = 5 m** (`scale` 0.2). Ein Umlauf muss sich schließen: das letzte
  Bild wiederholt das erste — oder das Teil ist so symmetrisch, dass es gleich aussieht (Räder).
- **`period` aus der Geometrie rechnen** (Schrittlänge, Radumfang), nicht nach Gefühl — sonst rutschen die Füße.
- **Starre Teile, keine Knochen.** Wer Skinning braucht, braucht einen neuen Vertex-Shader und ein neues
  Vertexformat; das ist ein eigener Schritt.
- Der Leser bleibt in `neuland_core` und SDL-frei; jede Angabe einer Datei wird gegen ihre Grenzen geprüft
  (Test „glb: kaputte Dateien …", auch unter ASan).

**Offen:** Windows/MSVC-Bau, das interaktive Blender-MCP (nur der Hintergrund-Weg ist benutzt), Parteifarbe an den
Einwohnern, Karren, die sich auf einer Kachel überlappen.

### ✅ Schoner aus Blender (fertig)

**Auftrag (2026-11-22):** auch das Schiff mit Blender modellieren. Details in
[Devlog 061](docs/devlog/061-schoner-aus-blender.md).

**Ist-Stand:** `art/models/schooner.blend` → `assets/models/schooner.glb`; `models.json` nennt `mesh`, `clip`
(`segeln`, `drive: time`) und `colors` (Planken, Tuch). `tools/blender/modelkit.py` kann jetzt auch Rümpfe (`loft`)
und gewölbte Segel (`sheet`). Bewegte Netz-Teile liegen in Tiles, ihre Matrizen drehen und verschieben nur.

**Offen:** eingeholte Segel am Anleger (bräuchte einen zweiten Clip je Modell), Steg und Rumpf überschneiden sich.

### ✅ Kontor und Markthaus aus Blender (fertig)

**Auftrag (2026-11-22):** Kontor und Markthaus mit Blender modellieren, gern detaillierter. Details in
[Devlog 062](docs/devlog/062-kontor-und-markthaus-aus-blender.md).

**Ist-Stand:** `art/models/kontor.blend`, `markthaus.blend` → `assets/models/*.glb`; erzeugt von
`tools/blender/build_kontor.py` / `build_markthaus.py`. Clip `wehen` mit `drive: time`.

**Regeln für die Zukunft:**

- Gebäude in Blender: Footprint x ∈ [0, W], y ∈ [−H, 0], Vorderseite nach −y. Alles, was sich bewegt, muss über den
  **ganzen Umlauf** im Footprint bleiben (der Abdeckungstest prüft die Hüllbox aller Stützstellen).
- Gibt es ein Bauskript, ist **das Skript** die Quelle: Änderungen dort, dann neu bauen und exportieren.

**Offen:** Dreiecke (die beiden sind die teuersten Modelle; nicht in einer großen Stadt gemessen, keine gröbere Stufe
für die Ferne).

### ⬜ M23 — Render-Feinschliff, Plattform, Politur

Alles ohne Hash-/Save-Wirkung, nach Verhältnis Nutzen/Risiko:

1. ✅ **`SpriteBatch::upload` entschlacken** — fertig, [Devlog 049](docs/devlog/049-sprite-sort.md). Vorher
   `stable_sort` über die **Nutzlast** (56 B je Sprite, ~N/2 Temp je Frame) plus 1-MB-`memcpy`. Jetzt: `gfx/sprite_sort.h`
   (SDL-frei, in `sim_tests` gegen `std::stable_sort` geprüft) sortiert `{depthKey, idx}`-Paare per stabilem LSD-Radix
   (4×8 Bit, Pass-Skip bei gleichem Byte); die 36-B-Nutzlast (`SpriteGpu` — nur `rect`, `uv`, `color` liest der Shader)
   wird in Sortierreihenfolge direkt in den gemappten Transfer-Buffer gesammelt, `SpriteMeta` liefert die Runs. Gleiche
   Tiefe bleibt Einfügereihenfolge (HUD-Layer, Schiff über Anleger, Radius-Raute unter Overlay). **Ist-Stand** (Release,
   Linux/GCC, 2560×1600, DPI 1,25, Zoom 0, Sim pausiert, 9458 Sprites / 13 Draw-Calls in allen Läufen identisch):
   `Sort` 0,19 → **0,06 ms**, ganzes `upload()` (neu `Upload`) 0,10 ms, `Prepare` 0,49 → **0,34 ms**. Zoom 4 (2356
   Sprites): `Sort` 0,05 → 0,02, `Prepare` 0,27 → 0,25. **Kein** Bucket-Sort auf Viertelschritte: `gfx::entityDepth`
   ist für Karren und Schiffe stetig — das Radix braucht es nicht.
2. ✅ **Rasterizer-Thread** (Devlog 017, [THREADING.md](THREADING.md) §12 „jederzeit einschiebbar") —
   fertig, [Devlog 036](docs/devlog/036-rasterizer-thread.md). Anlass: `prewarmStep` rasterte einen SVG
   (~1 ms) mitten in `prepare()`, und ein Wechsel auf eine kalte Stufe rasterte alle sichtbaren Sprites
   synchron im Frame. Jetzt: `gfx::RasterWorker` (ein Thread, SDL-frei, in `sim_tests` geprüft) macht aus
   SVGs Bitmaps — Disk-Cache lesen, sonst plutosvg — und der Main-Thread packt sie in `integrate()` in den
   Atlas; `get()` fordert Fehlendes *dringend* an und liefert bis zur Ankunft eine ungültige Region,
   `prewarm()` reiht die Nachbarstufen (weiter nur ±1, Speicher) als Hintergrund ein, der Start wärmt
   synchron (`warmBlocking`). `--sync-raster` ist die Inline-Referenz. **Ist-Stand** (Release, 1600×900,
   DPI 1,25, kalter Cache, Mausrad zwei Stufen in 60 ms): `Prepare` direkt nach dem Wechsel 1,32 → **0,23 ms**,
   eine Sekunde später 0,62 → 0,23 ms (der alte Prewarm lief noch); längster Frame 23 → **18 ms** — und
   die 18 ms sind kein Rastern mehr, sondern `SpriteAtlas::newPage` (64-MB-Schattenkopie nullen + 4096²-Textur
   anlegen) auf dem Main-Thread, der nächste Hebel liegt also bei **M18.7** (Atlas-Speicher), nicht im
   Renderpfad. Eine ganze Stufe (106 Sprites) ist ~75 ms nach dem Wechsel komplett (0,4 ms je Sprite bei
   Skala 0,94). `worldHash` nach `--demo --skip 600` in allen Läufen `7eb2aee0d9153b1f`.
3. ✅ **Kachelschleife exakt statt AABB** — fertig, [Devlog 050](docs/devlog/050-kachelschleife.md); **mit dem
   Sprite-Renderer entfallen** (Devlog 054). Die Schleife lief
   über die achsenparallele Box um das gedrehte Sichtfeld (±2 Zuschlag) und verwarf per Cull **13 871 → 7857** Kacheln
   (Zoom 0) bzw. 2862 → 1239 (Zoom 4). Jetzt rechnet `gfx::visibleBand`/`bandRows`/`rowSpan` (iso.h, SDL-frei) das
   Sichtband in (u = vx−vy, v = vx+vy) geschlossen aus — mit dem größten Terrain-Sprite (64×48) als Rand — und die
   Schleife besucht **7907** bzw. **1260** Kacheln; die 50 bzw. 21 Extra sind flache Kacheln im Rand, den nur hohe
   Sprites füllen, der Kachel-Cull bleibt dafür stehen und macht das Ergebnis bitgleich (Sprite-Zahl identisch).
   Oracle-Test über 4 Drehungen × 8 Zoom × 5 DPI × 3 Viewports × 4 Kamerapositionen: „genau dann, wenn". `Tiles`
   0,18 → **0,15 ms** (Zoom 0), 0,06 → 0,04 (Zoom 4); das F1-Panel zeigt jetzt „durchlaufen" neben „Sichtbar".
   `drawRect`/`draw` liegen inline im Header — **ohne messbaren Effekt** auf GCC (`Tiles` blieb 0,15), der Kachelkörper
   dominiert; LTO bleibt aus (PLAN.md: gemessen, verworfen). Die Ecken-AABB lebt weiter, aber nur noch für
   `visibleWorld` (Karren-Culling, Ton).
4. **Linux/WSL2:** ✅ `linux-gcc-tsan` **gefahren** (2026-09-20, [Devlog 047](docs/devlog/047-sanitizer-linux.md)):
   ein Race im Test-Jitter (`jitterState_`, jetzt `thread_local`), sonst nichts — auch das volle Spiel unter TSan
   (Mesa-Treiber; NVIDIA lässt die TSan-Laufzeit abstürzen) ist frei von Funden in `src/`. ✅ Linux-ASan+UBSan mit
   dem *Spiel*: sauber, LSan nur SDL/X11. Distro: Ubuntu, GCC 15.2, Kernel 7.0, Vulkan NVIDIA + Intel Mesa.
   ✅ **VSync im Betrieb umschaltbar** (Vulkan, [Devlog 048](docs/devlog/048-vsync-schalter.md)):
   `SDL_SetGPUSwapchainParameters` geht durch, wenn keine Swapchain-Textur geholt ist — der Haken wird darum
   vorgemerkt und in `Game::frame()` vor dem GPU-Frame angewandt. D3D12 bleibt Start-Einstellung, das Fenster
   sagt es weiterhin (`GpuDevice::canSwitchVsyncLive()`).
5. ✅ **Gebäude-Rotation** — vorgezogen und fertig, siehe eigener Abschnitt unten
   ([Devlog 035](docs/devlog/035-gebaeude-drehung.md)).
6. **Ton/Assets:** Ducking der Musik unter lauten Effekten, Ereignis-Jingles über den Aufstieg hinaus,
   Stil-Pass Grafik.

### ✅ M24 — Neuland im Browser (fertig)

[Devlog 110](docs/devlog/110-browser.md). Dritte Plattform aus demselben Code: Emscripten, WebGPU über den Main-Branch von SDL (fester
Commit + Patch, **nur** im Web-Build), JSPI statt Umbau der Hauptschleife. Abnahme: `worldHash` auf allen drei Karten bitgleich mit
Windows, mit und ohne Threads; Bilder gleich bis auf die Phase der Animationen; geprüft in Chrome, Edge und Firefox 162.

Seit 2027-01-01 auf einem eigenen Server veröffentlicht (`packaging/web/`, `tools/deploy-web.mjs`). Der CI-Job
`web` baut die Fassung bei jedem Push und fährt `sim_tests` unter Node (erster Lauf grün, rund 4 min).

**Offen:** Ton im Browser und Vollbild in Chrome/Edge von Hand, Patch mit SDL 3.6 neu prüfen.

## Verifikation (jeder Meilenstein)

1. `tools\build-win.cmd debug` → Build + `ctest` grün (Windows); Linux-Preset baut auf der Linux-Box
2. Neue Sim-Features bekommen doctest-Fälle (headless, ohne GPU)
3. Determinismus: gleicher Seed + gleiche Command-Liste ⇒ identischer World-Hash (ab M3 Pflicht)
4. Sichtprüfung über Fenster-Screenshots (Zoomstufen, DPI 100/125/150/200 %)
5. Ab M4: `sim_headless --minutes 30 --csv out.csv` für Balancing-Regression; zwei Läufe müssen denselben
   `worldHash` liefern
6. Seit M12: neue Testfälle tragen das Meilenstein-Präfix (`m18: …`), damit man sie einem Schritt
   zuordnen kann; seit M15/M16 gehört zu jeder Determinismuszusage ein **Gegentest** (etwas absichtlich
   verdrehen ⇒ *anderer* Hash), sonst zeigt die Wiederholung nur, dass der Test nichts bemerkt
7. Bricht ein Meilenstein den Hash oder das Save-Format **absichtlich** (M12, M14, M19, M20, Rodung als Zwischenschritt nach M20, M21, Flüsse, KI-Bautakt, Arbeitsradius und KI-Markthäuser als Zwischenschritte nach M21, KI-Produktionsketten nach M23.5, Nahrungsverbrauch nach dem Vorbild, Warenverteilung und KI-Markthäuser aus Logistikgründen als Zwischenschritte danach; M18, M22, die Kartendrehung und die Gebäude-Drehung blieben unverändert; der `--no-ai`-Hash brach zuletzt beim zweiten Markthaus-Karren, davor bei der Warenverteilung, davor beim Nahrungsverbrauch und beim Puffer-Deckel, bei den Flüssen und beim Logistik-Rückfall der KI-Markthäuser):
   alter und neuer Referenzwert werden in PLAN.md und im Devlog festgehalten, alte Werte bleiben als
   historischer Messwert stehen und gelten nur für ihren Stand. Verhaltensgleichheit wird dann nicht
   am Hash, sondern an den Kennzahlen aus `sim_headless --report --csv` belegt

## Optimierung — Messstand und Bewertung

Entstanden aus einem Fehlalarm: ein F1-Screenshot zeigte `Prepare 4.85 ms` bei 4K/Zoom 0 und den
Verdacht, die Sprite-Vorbereitung trage die 240 Hz nicht mehr und brauche Threads. Der Wert stammte
aus dem **Debug**-Build. Release lag bei ~0,8 ms. Der Abschnitt hält fest, was danach tatsächlich
gemessen wurde — damit die nächste Optimierungsfrage nicht wieder bei null anfängt.

**Messbasis** (Release, 4K, Zoom 0 = x0.50, DPI 1,25, `--demo --skip 600 --novsync --nosound`,
14 479 Tiles / 16 196 Sprites / 12 Draw-Calls, je 4 Läufe):

| CPU ms | Stand heute |
|---|---|
| `Tiles` | 0,19–0,21 |
| `Sort` | 0,17–0,19 |
| `HUD` | 0,07 |
| `Prepare` gesamt | **~0,51 von 4,17 ms Budget** |

**Nachtrag M23.1/M23.3** (Devlog 049/050; andere Box: Linux/GCC 15 Release, 2560×1600, DPI 1,25, Zoom 0, Sim
pausiert mit `--speed 0`, `--debug` öffnet das Panel — 7857 Tiles / 9458 Sprites / 13 Draw-Calls, in allen Läufen
identisch; Werte nach 16 s EMA):

| CPU ms | vorher | nach M23.1 (Radix + Gather) | nach M23.3 (Sichtband, inline `drawRect`) |
|---|---|---|---|
| `Tiles` | 0,16–0,18 | 0,16–0,18 | **0,15** |
| `Sort` | 0,19 | **0,05–0,06** | 0,05–0,06 |
| `Upload` (ganzes `upload()`, neu) | — | 0,09–0,10 | 0,09–0,11 |
| `HUD` | 0,08 | 0,07–0,08 | 0,07–0,08 |
| `Prepare` gesamt | 0,49 | **0,34** | **0,30–0,32** |
| durchlaufene Kacheln | 13 871 | 13 871 | **7907** |

**Zur Methode**, weil sonst jede Wiederholung anders ausgeht: der **erste Lauf einer Serie ist
reproduzierbar ein Ausreißer** (kalt, bis Faktor 2 bei `Sort`) — eine einzelne F1-Ablesung direkt
nach dem Start taugt nicht als Messwert. Und seit `prepareMs_` über `addMs` läuft, sind `Prepare` und
die Zeilen darunter gleich geglättet und damit erstmals gegeneinander lesbar; vorher war `Prepare`
der einzige rohe Einzelframe-Wert und streute 0,66–0,96 statt 0,50–0,62.

**Was der Anlass gebracht hat** (bereits umgesetzt): `sin()` nur an echten Küstenkanten statt je
Wasserkachel, Sprite-Regionen einmal je Frame statt ~20 000 `sprites_.get()`-Aufrufe, Merker in
`SpriteLibrary::level()`. `Tiles` fiel von 0,39 auf 0,21 ms (−47 %, Verteilungen ohne Überlappung);
`Sort` blieb unverändert und diente als Kontrolle, dass die übrigen Zahlen keine Tagesform sind.

### Wo noch etwas liegt, nach Hebelwirkung

1. **Speicher ist die eigentliche Baustelle, nicht Rechenzeit.** Siehe den Spiegelstrich zu den
   Sprite-Atlanten unter „Offene Punkte" und **M18.3**: 3 aktive Zoomstufen ≈ 192 MiB RAM + 192 MiB
   VRAM **für 79 Sprites**, Seiten zu 1–2 % gefüllt, reiner Fixaufwand ohne Bezug zur Kartengröße.
   Das ist Faktor 4, während der ganze Renderpfad um 0,05 ms streitet.
2. **Renderpfad** → **M23.1–M23.3**. Dort steht das Vollständige (Radix statt `stable_sort`,
   36-Byte-Nutzlast, exakte Kachelschleife; der Rasterizer-Thread ist seit Devlog 036 fertig); hier
   nicht wiederholt.
3. **Latenz: die Eingabe wird vor der Frame-Wartezeit gelesen.** In `platform/app.cpp` laufen
   `pollEvents` und `game.frame` vor `gpu_.beginFrame`, das erst in
   `SDL_WaitAndAcquireGPUSwapchainTexture` blockiert (`gfx/gpu_device.cpp:58`). Die Eingabe ist beim
   Bauen des Bildes damit bis zu ein Frame-Intervall alt; latenzfreundlich wäre erst warten, dann
   lesen, dann bauen. Bei 240 Hz ≤ 4,2 ms, spürbar erst bei 60 Hz. Dazu ein ungenutzter Knopf:
   `SDL_SetGPUAllowedFramesInFlight` wird nirgends gerufen, steht also auf SDL-Default; auf 1 gesetzt
   tauscht es Durchsatz gegen Latenz. Richtig gemacht ist dagegen die Präsentation: VSYNC als
   Standard, bei `--novsync` **MAILBOX vor IMMEDIATE** (`gfx/gpu_device.cpp:26-30`). Die 10-Hz-Sim
   (ein Befehl wartet bis zu 100 ms auf seinen Tick) ist bewusst und durch die Interpolation
   unsichtbar — **kein** offener Punkt.
4. **Build-Flags: erledigt und gemessen.** `windows-msvc-release` setzt jetzt `/Ob2` — CMakes
   RelWithDebInfo-Default `/Zi /O2 /Ob1` überschreibt das `/Ob2` aus `/O2` und bettet nur ein, was
   explizit `inline` oder im Klassenrumpf steht. Gemessen `Prepare` 0,56 → 0,51 ms, `HUD` 0,09 → 0,07
   (viermal glatt 0,07 gegen 0,08–0,10, das sauberste Signal der ganzen Messreihe). **LTCG obendrauf
   gemessen und verworfen:** 0,52 gegen 0,505 ms, also nichts — nach dem Vorabauflösen der
   `sprites_.get()`-Aufrufe gibt es kaum noch TU-Grenzen zu überwinden, und `batch_.draw()` ist mit
   Clip-Test und 56-Byte-Konstruktion groß genug, dass MSVC es auch mit `/GL` nicht einbettet.
   Nebenbei: die IDE-Profile in `cmake-build-*` sind **nicht** preset-basiert, `cmake-build-release`
   steht auf `Release` und hatte `/Ob2` ohnehin schon — nur der Kommandozeilenweg über
   `tools\build-win.cmd` war gebremst.

### Was geprüft und verworfen wurde

- **Threads im Renderpfad: nein.** [THREADING.md](THREADING.md) §11 verlangt eine Messung vor
  Threads; sie liegt jetzt vor und sagt bei 0,51 ms von 4,17 ms nein. Die vorhandene Nebenläufigkeit
  (Sim-Thread, KI-Threads mit Barriere) ist architektonisch in Ordnung, trägt aber gemessen nichts —
  Tick 3,4 µs, KI-Denkzeit 0,02 ms — und ist Vorsorge für M18/M20, nicht Leistung. Der einzige
  sachlich begründete Render-Thread war der Rasterizer aus **M23.2**, und der gegen *Ruckeln* — seit
  Devlog 036 gebaut; er hat den Rasteranteil aus dem Frame genommen und dabei gezeigt, dass der
  verbleibende Ausreißer beim Stufenwechsel das Anlegen der Atlas-Seite ist (→ M18.7).
- **SIMD/AVX2/AVX-512: bringt hier wenig.** Der Sortierer ist speicher-, nicht rechenlimitiert
  (56-Byte-Records über ~14 Merge-Durchläufe); der Gewinn kommt aus O(n) statt O(n log n), nicht aus
  breiteren Registern. Die Kachelschleife wäre vektorisierbar, müsste dafür aber erst auf SoA
  umgestellt sein — also **M23.1 ist die Voraussetzung, nicht die Alternative**. Reihenfolge der
  Hebel: weniger Arbeit tun > Datenlayout > Autovektorisierung > Intrinsics > Assembly.
- **Neueres MSVC-Toolset: ungetestet, Erwartung niedrig.** Aktuell 14.44 (VS 2022 17.14er-Reihe), also
  kein alter Compiler; ein Sprung auf 14.5x wäre eine Generation. Für den Debug-Build wirkungslos —
  dessen Kosten kommen aus `/Od` und `_ITERATOR_DEBUG_LEVEL=2`, nicht aus der Codegen-Qualität. Der
  lohnendere Versuch wäre **clang-cl** (gleiche ABI und STL, von CMake unterstützt) — bisher nicht
  angefasst.

## Offene Punkte

- ~~Minimap fällt über 256×256 Tiles still aus~~ — **erledigt in M18.2** (`ui/minimap_image.*`: Block =
  `ceil(max/256)`, Dominanzregel, Sichtprüfung 512² inkl. Klick). Der alte Befund: `Minimap::rebuild` stieg kommentarlos aus, wenn
  `w.size.x > 256 || w.size.y > 256` (`game/minimap.cpp:26`) — kein Log, keine Meldung, einfach keine
  Minimap. Für das 1024×1024-Ziel muss die Karte auf die 256er-Textur heruntergerechnet werden
  (Downsampling mit Dominanz-Farbe je Block statt Punktabtastung, sonst verschwinden schmale Inseln).
  Bis dahin ist die Minimap oberhalb 256 nicht benutzbar.
- **Überlappende Baugebiete sind tote Zone** (M12; Entscheidung in → **M20**): `territoryCheck` lässt einen fremden aktiven Hub in
  Reichweite immer gewinnen, also darf dort *keine* der beiden Parteien bauen — wer zuerst ein Markthaus
  setzt, friert das Nachbargebiet ein. Das ist die wörtliche Umsetzung der Vorgabe „man kann nicht im
  Baugebiet des anderen bauen". Die Alternative „nächster Hub gewinnt" (keine tote Zone, Grenze in der
  Mitte) wäre ein Einzeiler in `sim/buildings.cpp: territoryCheck` — offene Balancing-Entscheidung.
- **Snapshot kopiert die Tiles voll** (M13/M15; M18.6 **gemessen, nicht gebaut**: publish 0,03 ms bei 160², **0,22 ms
  bei 512²**, Working Set +23 MiB — Schwelle für `tileEpoch` war 1 ms, bei 1024² erneut messen). Ursprüngliche
  Rechnung: 0,01 ms je publish bei 160×160, bei 1024² grob
  0,4 ms. Seit M15 sind es **drei** Puffer im Ring — gemessen +0,7 MB bei 160×160, hochgerechnet ~+17 MB
  bei 1024². Dann lohnt „Tiles nur bei Änderung kopieren" (`tileEpoch` in `World`, aus `worldHash`
  ausgenommen, von `placeBuilding`/`demolish`/`PlantForest` erhöht). Bewusst noch nicht gebaut: erst
  messen, dann verschlanken ([THREADING.md](THREADING.md) §4/§14).
- **Handel mit neutralen Parteien** (→ **M21, erledigt**): Eingeborenendörfer mit statischen Preisen, Karrenhandel über
  Land. Offen aus M21: KI setzt keine Verkaufsaufträge (Werft: erledigt, Devlog 108); auf den Standardkarten kauft die KI selten,
  weil ihre Kolonie neben dem Dorf dieselben Waren anbaut; mehrere Schiffe je Route (Route als Weltobjekt) bleibt ein
  eigener Schnitt; dynamische Preise bewusst nicht.
- ~~**Speicher wird von den Sprite-Atlanten dominiert, nicht von der Karte.**~~ **Erledigt** mit
  [Devlog 054](docs/devlog/054-sprite-pfad-entfernt.md) und [070](docs/devlog/070-hud-grafik-verkleinert.md): heute 4 MB GPU,
  0 CPU. Der Stand davor (→ **M18.7**): Gemessen (Release, Demo,
  160×160): 319 MB Working Set / 600 MB Private Bytes. Jede Zoomstufe legt einen 4096²-RGBA-Atlas an,
  dessen CPU-Schattenkopie sofort in voller Größe alloziert wird (`gfx/atlas.cpp:41`) — **64 MB je
  Seite**, plus die GPU-Textur; bei 3 aktiven Stufen ~192 MB CPU + ~192 MB GPU.
  **Seit [Devlog 046](docs/devlog/046-vorwaermen.md) ist das nicht mehr der schlimmste Fall, sondern der
  Ist-Stand:** alle 8 Zoomstufen werden beim Start vorgewaermt, also 512 MB CPU + 512 MB GPU ab Sekunde eins
  (gemessen: 631 MB Working Set / 1234 MB Private Bytes). Zu bedenken: Stufen werden **nie freigegeben** —
  dieses Dach wurde vorher ebenso erreicht, nur erst nach einmaligem Durchzoomen. Hebel, nach Ertrag:
  **(1)** Schattenkopie nach dem Upload verwerfen — sie dient Dirty-Rect-Uploads, `blit`, dem `F2`-Dump
  **und seit [Devlog 038](docs/devlog/038-auswahl-per-sprite.md) `alphaAt`** (Silhouetten-Treffertest); damit
  ist der Hebel nicht mehr rein mechanisch, aber Treffertests laufen immer nur auf der *Kamerastufe*, was den
  Weg vorzeichnet — 448 der 512 MB. **(2)** Atlanten unbenutzter Stufen freigeben (weiter vertagt).
  Die Kartengröße kostet dagegen wenig: 160×160 → 1024×1024 hebt die Sim-Seite nur von 6,3 auf
  52,1 MB (gemessen mit `sim_headless`), Details in [THREADING.md](THREADING.md) §14.
- **ThreadSanitizer ist gelaufen** (M15 vorbereitet, gefahren 2026-09-20, [Devlog 047](docs/devlog/047-sanitizer-linux.md)):
  `sim_tests` und das volle Spiel unter TSan, ein Fund im Test-Jitter (behoben), sonst keiner. Unter MSVC gibt es
  TSan weiterhin nicht (THREADING.md §9) — jede Änderung an `SimRunner`/`RasterWorker` sollte einmal durch
  `linux-gcc-tsan`.
- **`buildFeedback` sagt voraus, statt zu berichten** (seit jeher, mit M15 spuerbarer; bleibt bewusst offen): Toast und Blitz
  pruefen ein gerade eingereihtes Command sofort gegen den aktuellen Snapshot, angewendet wird es erst
  im naechsten Tick. Mit der Uebergabe-Queue kann die Vorhersage seltener danebenliegen. Ein Rueckkanal
  aus der Sim waere Sim-Zustand und damit hash-relevant (THREADING.md §6).
- **Die KI plant seit M20 um, fährt zur See und hat ein Profil** (→ **M20, erledigt**). Offen aus M20 (Nahrungsknappheit erledigt, Devlog 042 — der Verbrauch liegt seither auf dem Verhältnis des Vorbilds, `belowStock food 60` ist dadurch inert):
  ~~eine Kolonie mit einem Schiff hält Bürger nur teilweise versorgt~~, ~~`maxColonies` > 1 nicht bespielt~~ (weitere Schiffe
  und zweite Kolonie seit Devlog 108), Straßen ohne Netz werden nicht abgerissen
- Linux-Zielsystem: erstmals konkret getestet (Ubuntu, GCC 15.2, Vulkan NVIDIA + Intel Mesa; Devlog 047) — Spiel läuft,
  unter TSan nur auf Mesa. Offen: weitere Distros/Treiber, Wayland nativ (SDL wählt X11/XWayland)
- Rechtsklick-Prioritäten seit M6: Baumodus aktiv → abbrechen, sonst Schiff gewählt → fahren, sonst Auswahl aufheben.
  Seit M9 fährt ein Rechtsklick auf ein Gebäude einer besiedelten Insel zu deren Anleger (`islandPier`); Klick ins
  Inselinnere ohne Gebäude bleibt „nächstes Wasser-Tile"
- Seehandel: manuell (Umladen +10/+50/−10/alle) **oder** per Handelsroute (M9, zwei Stops, Laden/Entladen je Ware bis
  Zielmenge). Nicht gebaut: mehr als zwei Stops, Wartebedingungen („erst wenn 50 da sind"), mehrere Schiffe je Route.
  Der Laderaum lässt eine Ware in mehreren Slots zu — eine „ein Slot je Ware"-Regel wie im Vorbild wäre eine Balancing-Entscheidung; mehr Stops und Wartebedingungen → **M21, erledigt** (2..8 Stops, `waitGood/waitAmount`)
- Kontor B hat kein Startlager; Baumaterial muss per Schiff kommen. Ein Kontor je Insel (`Island::kontor`), Abriss des
  Kontors ist unmöglich (indestructible) — „Insel aufgeben" gibt es nicht
- Anzeigenamen/Sim-Strings tragen seit M9 Umlaute (Bäckerei, Mühle, Bürger, Straße, „Keine Straße" …); das
  ImGui-Debug-Panel faltet per `asciiFold`, die Konsole steht auf UTF-8
- Einstellungen (M11, erweitert in **M22**): vier Gruppen — Allgemein, Anzeige (Fenstergröße, Vollbild, VSync),
  Tasten (Belegung ändern) und Sound; die Gruppenspalte scrollt. **Sprache** seit
  [Devlog 069](docs/devlog/069-uebersetzung.md): Textkatalog mit englischen Schlüsseln, Deutsch als Sprachdatei.
  **VSync wirkt sofort** auf Vulkan (M23, Devlog 048); auf D3D12 erst beim Neustart — der Backend lässt für ein Fenster,
  das schon gezeichnet hat, keine neue Swapchain zu (Details im M22-Abschnitt). Ohne VSync begrenzt ein Regler die Bildrate
  ([Devlog 107](docs/devlog/107-framelimiter.md)): Vorgabe 60, 30 bis Bildwiederholrate; `--novsync` läuft unbegrenzt
- HUD-Feinheiten seit **M22**: Checkbox, ziehbarer Scrollbalken, Fokus + Tastatur (Tab/Space/Pfeile), Texteingabe und
  freie Spielstandsnamen sind da. Offen: `beginScroll` ist nicht verschachtelbar (ein `inScroll_`), Tab läuft in
  Zeichen- statt räumlicher Reihenfolge
- Balancing-Stand (M9, Demo): 100 Bürger ab Minute 14 stabil, +308 Gold/min — die Versorgung hängt an Karren-Kapazität
  (4) und den Zykluszeiten der Rohstoffketten; mehr Häuser als vier brauchen mehr Betriebe (Spielerentscheidung), das
  Szenario `start.json` zeigt den Pionier-Plateau ohne Stoff (32 Einwohner, +49/min)
- Stabilität: MSVC-ASan (`windows-msvc-asan`) deckt nur `neuland_core`/Tests/Headless ab (kein SDL_GPU); Linux-ASan+UBSan
  mit dem Spiel selbst ist gefahren (Devlog 047: sauber, LSan nur SDL/X11)
- Save-Format: `worldHash`-Prüfung lehnt jede Änderung an Defs ab, die den Hash beeinflusst (Waren-/Def-Reihenfolge);
  Spielstände bleiben an die Def-Version gebunden (`UnknownId`). Die **Migrationsnaht steht seit M18.8**: Save v6,
  `kMinReadableVersion = 5`, `migrateChain` vor `readWorld`, `worldHash` auf dem Migrationspfad nur protokolliert
  (hart für die aktuelle Version), echter v5-Fixture im Test. Version 4 (vor M14) bleibt abgelehnt; Format-Disziplin
  (v7, Straßen) → **M19, erledigt**: v7 seit M19 (`world.roads` als RLE, `migrate6to7` legt Straßen-Slots tot, kein Handle-Remap),
  v5 und v6 lesbar, echte Fixtures fuer beide (`tests/fixtures/v5_demo.sav`, `v6_demo.sav`)
- Wald wird nicht verbraucht (Holzfäller braucht Wald nur im Radius); pflanzen geht (`PlantForest`). **Rodung seit
  2026-09-02 ([Devlog 027](docs/devlog/027-rodung.md))**: Werkzeug „Roden" (`ClearForest`, nur im eigenen Baugebiet,
  kostenlos) und Bauen direkt auf Wald (Footprint wird Gras). Bauplatz- und Kontorsuche meiden Wald, solange es Gras
  gibt; die KI rodet auf jeder Stufe, normal/schwer schonen den Wald ihrer Holzfäller (`keepForest`). Kein Save-Bump
- **Flüsse seit 2026-09-03 ([Devlog 029](docs/devlog/029-fluesse-und-bruecken.md))**: `Terrain::River` vom Berg zum
  Meer, Brücke = Straße auf Fluss (40 Gold + 3 Holz, Ufer-Regel), nicht schiffbar, kein Save-Bump. Offen: Gebäude, die
  Flüsse nutzen — `terrain: ["river"]` bzw. `resource.terrain: ["river"]` genügen, die Sim kennt das Terrain
- Sim-Tempo: **288 k Ticks/s im Release** (~3,4 µs je Tick, ~29 000× Echtzeit), ~17 k im Debug. Der Sim-Tick ist
  damit kein Engpass — der Sim-Thread aus M15 bringt gemessen **null** Performance (240 fps mit wie ohne) und ist
  Vorsorge für M16/M17, kein Fix; lohnen würde er sich erst ab ~30 ms je Tick. Skalierungsanalyse für 1024×1024,
  Threading-Bewertung und die harten Grenzen (u16-Handles = 65 534 Gebäude inkl. Straßen) siehe
  [docs/devlog/017-skalierbarkeit.md](docs/devlog/017-skalierbarkeit.md). Der dort offene Spatial Index ist
  **seit M18.4 gebaut** (`ProduceScratch`: Hub-Listen + Gitter, `dispatch()` skaliert mit der lokalen Dichte
  statt mit B); auf dieser Maschine (zweiter PC) liegt die 160²-Demo bei ~7,5 µs je Tick (~135 k Ticks/s), also
  etwa Faktor 2 unter den Devlog-017-Zahlen — Maschine, nicht Code (HEAD-Baseline dort gemessen, Devlog 024)
- Ohne Verbraucher ist das Lager (100/Ware) nach ~10 Minuten voll — M5 (Bevölkerung, Baukosten) ist die
  Senke; falls das nicht reicht, Kapazität/Markthaus-`storage` per JSON tunen
- Logistik: Überschuss beim Abladen verfällt (Karren, deren Ware während der Fahrt keinen Platz mehr fand);
  Pufferinhalt geht beim Abriss verloren. Alles bewusst einfach — bei Bedarf in M9 verfeinern
- Schrift im HUD: Inter Regular (SIL OFL, `assets/fonts/OFL-Inter.txt`), ungehintet bei 12–14 px — falls zu weich,
  `stbtt_MakeCodepointBitmapSubpixel` mit 2× x-Oversampling (API bleibt); SemiBold liegt bei, wird noch nicht genutzt
- Ton (M10): keine Sprachausgabe, keine Ereignis-Jingles über den Aufstieg hinaus, kein Ducking der Musik unter
  lauten Effekten. Die Ambiente-Schleifen sind KI-erzeugt (Stable Audio 3) und tragen deren Grenzen —
  gelegentlich hörbare Wiederholung; ein Stil-Pass mit echten Aufnahmen bliebe nach dem POC. Die impulsiven
  Arbeitsgeräusche liegen seit der Neuerzeugung 4,5–7,4 dB leiser als die Flächenbetten (sparse Transienten
  lassen sich nicht auf −18 LUFS bringen, ohne über 0 dBFS zu laufen) — wenn das im Spiel stört, ist der Hebel
  `gain` in `assets/defs/audio.json`. Panorama folgt der Iso-Achse (Politur → **M23**), eine echte Entfernungsdämpfung (Tiefpass)
  gibt es nicht
- Assets-Stil-Pass (Grafik) nach dem POC (→ **M23**)
