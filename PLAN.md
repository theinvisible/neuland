# anno-poc — Entwicklungsplan

Anno-1602-artiger Proof-of-Concept mit eigener Engine. C++20, SDL3 + SDL_GPU (Vulkan/D3D12),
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

1. **Sim ist headless.** `src/sim` + `src/data` + `src/core` (= Target `anno_core`) includen kein SDL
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
src/gfx       GpuDevice, Shader-Loader, SvgRasterizer (Interface+plutosvg),
              Atlas (Shelf-Packer), SpriteLibrary, SpriteBatch, Iso/Camera  — SDL_GPU
src/game      Game (IGame-Impl), BuildMode, Picking, Karren-/Schiff-Renderer,
              HUD-Aufbau (game_hud.cpp), Quick-Save/-Load, SimHost (einziger
              Besitzer der Welt, ab M13)                                    — alles darüber
src/ui        Sprite-HUD (hud, ui_layout, info_model), ein ImGui-Debug-Panel (F1)
src/audio     Device/Voices (SDL_AudioStream), OGG (stb_vorbis), Musik-Playlist,
              Soundscape (Blick -> Layer-Pegel, SDL-frei und getestet)      — SDL_Audio
```

Targets: `anno` (Spiel) · `anno_core` (Lib) · `sim_tests` (doctest) · `sim_headless` (Balancing-CLI, ab M4).

## Werkzeuge / Build

- CMake ≥ 3.24 + Ninja, Presets: `windows-msvc-{debug,release}`, `linux-gcc-{debug,release}`, `linux-clang-asan`
- Alle Deps per FetchContent, statisch: SDL3 3.4.14, Dear ImGui 1.92.9, plutosvg 0.0.8/plutovg 1.3.3, nlohmann/json 3.12, doctest 2.5.3, stb
- Windows-Build ohne CLion: `tools\build-win.cmd [debug|release]`
- Shader: HLSL → dxc → SPIR-V + DXIL, Blobs eingecheckt in `shaders/compiled/`.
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

**Sichtbar:** Der komplette Anno-Loop bis zum ersten Bürger.

**Ist-Stand (2026-08-28, Devlog 012):** Laderaum `Ship::hold` (4 Slots × 50, gehasht), Command `Transfer{ship, good,
±amount}` am Anleger einer Insel mit Kontor (Bestand/Platz/Kapazität begrenzen, Rest verfällt), Command
`FoundKontor{ship, origin}` mit `canFoundKontor` (neue Fehler `IslandSettled`, `ShipTooFar`; `nav.foundRadius` 4;
Kontor-`cost` 500 Gold + 20 Holz + 5 Werkzeug aus dem Laderaum), `kontorSpot`/`placePierNextTo` aus `placeStartKontor`
herausgelöst. Insel B: `farm_tobacco`/`field_tobacco`, `farm_sugar`/`field_sugar`, `distillery`. **Zeitleiste** im
Szenario (`TimelineStep` Sail/Found/Load/Unload/Build mit symbolischen Insel-Zielen, `timelineCommands` für `--demo`,
`sim_headless`, Test). UI: Panel „Schiff" mit Laderaum + Umladen-Tabelle + „Kontor gruenden" (BuildMode `Found`,
Ghost per `canFoundKontor`), Lager-Panel mit Insel-Combo, Taste N → nächste Insel, `anno --skip N`.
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

**Ist-Stand (2026-08-28, Devlog 013):** **Save/Load** in `data/save.*` (anno_core, headless testbar): Dokument-Ebene
`worldToJson/worldFromJson` (Def-Verweise als String-IDs, Terrain RLE, Gebäude-Handles inkl. toter Slots/Free-List,
Karren/Schiffe 1:1, Insel-Metadaten mitgespeichert — kein Mapgen nötig), Datei-Ebene binär (`ANNOSAVE` + Version +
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
- **Abnahme:** POC komplett über HUD spielbar, stabil, fühlt sich nach Anno an.

## M10 — Sound & Ambiente ✅ fertig

**Ist-Stand:** Musik und ein kamera-getriebenes Ambiente, alle Klänge lokal erzeugt — ACE-Step 1.5 (MIT) für
die vier Titel und die Fanfare, Stable Audio 3 `small-sfx` für Schleifen und One-Shots —, reproduzierbar über
`tools/gen-audio/clips.json` (Prompt + fester Seed je Clip).
Die erste Fassung kam aus AudioCraft Plus; wegen dessen CC-BY-NC-Gewichten wurde im August 2026 alles neu
erzeugt (siehe `docs/devlog/023-audio-neuerzeugung.md`). **Keine neue Dependency:** SDL3 bringt das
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
`%APPDATA%\anno-poc\settings.json` (gehört zum Rechner, nicht zum Spielstand); `--nosound`; Pegel aller Layer
im Debug-Panel (F1) zum Abstimmen der Kurven. One-Shots hängen an `Game::buildFeedback` (Bauen/Abriss/Fehler),
der Aufstiegs-Jingle vergleicht `sim::tierStats` mit dem Vortick — **ohne Eingriff in die Sim**.

**Determinismus:** Audio liest die Welt nur und benutzt einen eigenen RNG (nie `core/rng.h`).
`sim_headless --minutes 30` lieferte unverändert `worldHash 32ee50c23f28b79a` (Stand M10 — durch den
M12-Bruch ungültig, aktuell `d14e2f8abdfec7bd`). Fehlt ein Ausgabegerät oder eine
Datei, läuft das Spiel stumm weiter — Ton ist nie eine Startbedingung.

- `assets/defs/audio.json`: Playlist, Ambiente-Layer mit Quelle/Kurve/Radius, Lautstärken (Regel 4: kein Balancing in C++)
- `src/audio/{soundscape,sound,device,audio}.*` + `vorbis_impl.c`, `src/platform/settings.*`
- `tools/gen-audio/{clips.json,gen.py,post.py}` — erstes Python im Repo, nur stdlib + ffmpeg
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

## Ausblick: Mehrspieler, Gegner-KI, Nebenläufigkeit (M12–M17)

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
| ⬜ **M17** | Netzwerk-Lockstep über dieselben Slots | ja | unverändert |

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
nicht dringlich. Bleibt als möglicher **M12b**.

### ✅ M13 — Snapshot-Layer (fertig)

**Ist-Stand (2026-08-29, Devlog 019):** `Game` hält keine veränderliche Welt mehr. Die lebende
`sim::World` liegt **privat** in `game::SimHost`; nach außen gibt es nur `const sim::Snapshot&`
(`sim/snapshot.h`, anno_core, headless testbar). „Ein Leser greift auf die lebende Welt zu" ist damit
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
der Weg durch die komplette Spielschleife: `anno --demo --skip 9000` ⇒ `1a928393a056b0cd`, bitgleich
mit `sim_headless --minutes 15` (der Startlauf loggt den Wert jetzt selbst). F5 → F9 liefert
denselben Hash.

**Nebenbei behoben:** `game_hud.cpp` reichte `cityIsland_` in den **Spieler**-Parameter von
`taxPerMinuteH` (Folgeschaden der M12-Signaturänderung) — mit Einwohnern auf zwei Inseln zeigte der
Stadt-Tab die Gesamtsumme für Insel 1 und 0 für Insel 2. Und `sim::tierStats` hatte gar keinen
Spielerfilter, hätte also die Einwohner eines Gegners mitgezählt.

---

### ✅ M14 — Gegner-KI als Command-Erzeuger (fertig)

**Ist-Stand (2026-08-29, Devlog 020):** Ein Gegner spielt nach denselben Regeln wie der Mensch.
`sim::aiCommands` (`sim/ai.h`, anno_core) liest die Welt `const`, nimmt den KI-Zustand **per Wert**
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
komplette Spielschleife: `anno --demo --skip 9000` ⇒ **`bed6175456f51221`**, bitgleich mit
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
`aiApply`, alle in `anno_core` und weiterhin ohne jede Threading-Primitive); der einthreadige Pfad
(`sim_headless`, Tests, `--sync-ai`) und die KI-Threads teilen sich damit denselben Code —
**Gleichheit ist Konstruktion, nicht Zufall.** 120/120 Tests (6 neu), Debug und Release warnungsfrei.

**`worldHash` unverändert, wie zugesagt:** `sim_headless --minutes 30` ⇒ **`36801cf12a4f7d9b`**,
`--no-ai` ⇒ **`6fda83231bdee897`**, `anno --demo --skip 9000` ⇒ **`bed6175456f51221`** (bitgleich mit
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

## Verifikation (jeder Meilenstein)

1. `tools\build-win.cmd debug` → Build + `ctest` grün (Windows); Linux-Preset baut auf der Linux-Box
2. Neue Sim-Features bekommen doctest-Fälle (headless, ohne GPU)
3. Determinismus: gleicher Seed + gleiche Command-Liste ⇒ identischer World-Hash (ab M3 Pflicht)
4. Sichtprüfung über Fenster-Screenshots (Zoomstufen, DPI 100/125/150/200 %)
5. Ab M4: `sim_headless --minutes 30 --csv out.csv` für Balancing-Regression; zwei Läufe müssen denselben
   `worldHash` liefern

## Offene Punkte

- **Minimap fällt über 256×256 Tiles still aus.** `Minimap::rebuild` steigt kommentarlos aus, wenn
  `w.size.x > 256 || w.size.y > 256` (`game/minimap.cpp:26`) — kein Log, keine Meldung, einfach keine
  Minimap. Für das 1024×1024-Ziel muss die Karte auf die 256er-Textur heruntergerechnet werden
  (Downsampling mit Dominanz-Farbe je Block statt Punktabtastung, sonst verschwinden schmale Inseln).
  Bis dahin ist die Minimap oberhalb 256 nicht benutzbar.
- **Überlappende Baugebiete sind tote Zone** (M12): `territoryCheck` lässt einen fremden aktiven Hub in
  Reichweite immer gewinnen, also darf dort *keine* der beiden Parteien bauen — wer zuerst ein Markthaus
  setzt, friert das Nachbargebiet ein. Das ist die wörtliche Umsetzung der Vorgabe „man kann nicht im
  Baugebiet des anderen bauen". Die Alternative „nächster Hub gewinnt" (keine tote Zone, Grenze in der
  Mitte) wäre ein Einzeiler in `sim/buildings.cpp: territoryCheck` — offene Balancing-Entscheidung.
- **Snapshot kopiert die Tiles voll** (M13/M15): gemessen 0,01 ms je publish bei 160×160, bei 1024² grob
  0,4 ms. Seit M15 sind es **drei** Puffer im Ring — gemessen +0,7 MB bei 160×160, hochgerechnet ~+17 MB
  bei 1024². Dann lohnt „Tiles nur bei Änderung kopieren" (`tileEpoch` in `World`, aus `worldHash`
  ausgenommen, von `placeBuilding`/`demolish`/`PlantForest` erhöht). Bewusst noch nicht gebaut: erst
  messen, dann verschlanken ([THREADING.md](THREADING.md) §4/§14).
- **Handel mit neutralen Parteien fehlt noch** (M12 liefert nur das Modell): der Sim kennt *keine Preise*
  — `transferAtDock` ist reiner Tausch, `ShipDef` hat kein `cost`. Umgeschlagen wird nur am eigenen
  Anleger einer Insel, auf der die Partei ein Kontor hat. Eingeborenen-Handel braucht zuerst ein
  Preismodell — in M14 bewusst verschoben (Rückfrage), weil es Wirtschaft und Save noch einmal anfasst.
- **Speicher wird von den Sprite-Atlanten dominiert, nicht von der Karte.** Gemessen (Release, Demo,
  160×160): 319 MB Working Set / 600 MB Private Bytes. Jede Zoomstufe legt einen 4096²-RGBA-Atlas an,
  dessen CPU-Schattenkopie sofort in voller Größe alloziert wird (`gfx/atlas.cpp:41`) — **64 MB je
  Seite**, plus die GPU-Textur; bei 3 aktiven Stufen ~192 MB CPU + ~192 MB GPU. Bei allen 8 Zoomstufen
  wären es 512 MB allein CPU-seitig. Hebel, falls es eng wird: Schattenkopie nach dem Upload verwerfen
  (sie dient nur Dirty-Rect-Uploads und `F2`-Atlas-Dump) oder Atlanten unbenutzter Stufen freigeben.
  Die Kartengröße kostet dagegen wenig: 160×160 → 1024×1024 hebt die Sim-Seite nur von 6,3 auf
  52,1 MB (gemessen mit `sim_headless`), Details in [THREADING.md](THREADING.md) §14.
- **ThreadSanitizer ist vorbereitet, aber nie gelaufen** (M15): der Preset `linux-gcc-tsan` liegt bereit;
  unter MSVC gibt es TSan nicht (THREADING.md §9). Die Race-Absicherung ruht damit auf Entwurf plus
  Determinismustests mit Jitter — ein Race, das den Hash zufaellig nicht aendert, bliebe unentdeckt.
  Gefahren wird er, sobald es eine Linux-Box oder WSL2 gibt.
- **`buildFeedback` sagt voraus, statt zu berichten** (seit jeher, mit M15 spuerbarer): Toast und Blitz
  pruefen ein gerade eingereihtes Command sofort gegen den aktuellen Snapshot, angewendet wird es erst
  im naechsten Tick. Mit der Uebergabe-Queue kann die Vorhersage seltener danebenliegen. Ein Rueckkanal
  aus der Sim waere Sim-Zustand und damit hash-relevant (THREADING.md §6).
- **Die KI (M14) baut nur, sie plant nicht um.** Kein Abriss, keine Korrektur einer verbauten Ecke, keine
  Schiffe — sie bleibt auf ihrer Insel und plateaut bei Siedlern. Ihre Prioritätsliste steht in
  `assets/defs/ai.json`; `AiRule` kennt nur `atLeast`/`perHouses`/`atMost`, also keine Bedingung auf den
  Lagerbestand. Mehrere Gegner sind vorgesehen (`opponents` ist eine Liste), aber nur einer ist bespielt
- Linux-Zielsystem konkret testen (Distro? Vulkan-Treiber?) — Presets sind vorbereitet
- Gebäude-Rotation (`Building::rot` ist Feld, ungenutzt) — braucht gespiegelte Sprites
- Rechtsklick-Prioritäten seit M6: Baumodus aktiv → abbrechen, sonst Schiff gewählt → fahren, sonst Auswahl aufheben.
  Seit M9 fährt ein Rechtsklick auf ein Gebäude einer besiedelten Insel zu deren Anleger (`islandPier`); Klick ins
  Inselinnere ohne Gebäude bleibt „nächstes Wasser-Tile"
- Seehandel: manuell (Umladen +10/+50/−10/alle) **oder** per Handelsroute (M9, zwei Stops, Laden/Entladen je Ware bis
  Zielmenge). Nicht gebaut: mehr als zwei Stops, Wartebedingungen („erst wenn 50 da sind"), mehrere Schiffe je Route.
  Der Laderaum lässt eine Ware in mehreren Slots zu — Anno-artige „ein Slot je Ware"-Regel wäre eine Balancing-Entscheidung
- Kontor B hat kein Startlager; Baumaterial muss per Schiff kommen. Ein Kontor je Insel (`Island::kontor`), Abriss des
  Kontors ist unmöglich (indestructible) — „Insel aufgeben" gibt es nicht
- Anzeigenamen/Sim-Strings tragen seit M9 Umlaute (Bäckerei, Mühle, Bürger, Straße, „Keine Straße" …); das
  ImGui-Debug-Panel faltet per `asciiFold`, die Konsole steht auf UTF-8
- Einstellungen (M11): nur zwei Gruppen; Tastenbelegung, Fenstergröße/VSync und Sprache sind nicht einstellbar.
  Kein Checkbox-Widget — An/Aus ist ein Knopf mit Zustand. Die Gruppenspalte scrollt nicht (passt bei zwei
  Einträgen); ab ~10 Gruppen bräuchte sie ein `beginScroll`
- HUD-Feinheiten: Slider nur per Maus (keine Tastatur), Scrollbereiche ohne ziehbaren Balken (Rad), kein
  Texteingabe-Widget (Spielstände sind feste Slots quick/1–3/autosave, keine freien Namen), Routen-Editor mit festen
  Mengenstufen 10/25/50
- Balancing-Stand (M9, Demo): 100 Bürger ab Minute 14 stabil, +308 Gold/min — die Versorgung hängt an Karren-Kapazität
  (4) und den Zykluszeiten der Rohstoffketten; mehr Häuser als vier brauchen mehr Betriebe (Spielerentscheidung), das
  Szenario `start.json` zeigt den Pionier-Plateau ohne Stoff (32 Einwohner, +49/min)
- Stabilität: MSVC-ASan (`windows-msvc-asan`) deckt nur `anno_core`/Tests/Headless ab (kein SDL_GPU); Linux-ASan mit dem
  Spiel selbst bleibt offen (keine Linux-Box)
- Save-Format: `worldHash`-Prüfung lehnt jede Änderung an Defs ab, die den Hash beeinflusst (Waren-/Def-Reihenfolge);
  ein Migrationspfad ist weiterhin nicht gebaut — Spielstände sind an die Def-Version gebunden, und der M12-Bruch
  (Version 4) hat alle älteren Stände entwertet
- Wald ist nicht bebaubar und wird nicht verbraucht (Holzfäller braucht Wald nur im Radius); pflanzen geht
  (`PlantForest`), Rodung wäre eine spätere Design-Entscheidung
- Sim-Tempo: **288 k Ticks/s im Release** (~3,4 µs je Tick, ~29 000× Echtzeit), ~17 k im Debug. Der Sim-Tick ist
  damit kein Engpass — der Sim-Thread aus M15 bringt gemessen **null** Performance (240 fps mit wie ohne) und ist
  Vorsorge für M16/M17, kein Fix; lohnen würde er sich erst ab ~30 ms je Tick. Skalierungsanalyse für 1024×1024,
  Threading-Bewertung und die harten Grenzen (u16-Handles = 65 534 Gebäude inkl. Straßen) siehe
  [docs/devlog/017-skalierbarkeit.md](docs/devlog/017-skalierbarkeit.md). Offen als nächster Schritt dort:
  Spatial Index für Gebäude — `dispatch()` ist heute O(B²·T) (`sim/logistics.cpp`)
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
  `gain` in `assets/defs/audio.json`. Panorama folgt der Iso-Achse, eine echte Entfernungsdämpfung (Tiefpass)
  gibt es nicht
- **Render-Pfad: was an `prepare()` noch offen ist.** Gemessen 4K/Zoom 0, 14 479 Tiles, 16 196 Sprites,
  Release: `Prepare` ~0,56 ms von 4,17 ms Budget — kein Engpass, deshalb bewusst liegen gelassen. Der
  Anlass war ein Debug-Messwert (4,85 ms), der nur die fehlende Optimierung zeigt; **Threads sind damit
  vom Tisch** ([THREADING.md](THREADING.md) §11 verlangt eine Messung, und die sagt nein). Was bliebe,
  nach Verhältnis:
  1. `SpriteBatch::upload` sortiert die Instanz-*Nutzlast* per `stable_sort` (16 196 × 56 B, dazu ~1 MB
     Temp-Allokation je Frame) — mit ~0,20 ms jetzt gleichauf mit der Kachelschleife (~0,21 ms) der
     **größte Einzelposten** in `prepare()`. Devlog 017
     nennt den Bucket-Sort als Ersatz; Vorsicht dabei: `gfx::entityDepth` ist für Karren und Schiffe
     *stetig*, ein Raster auf Viertelschritte verlöre deren Reihenfolge. Exakt und stabil ist ein Radix
     über den sortierbaren `u32`-Schlüssel des Floats mit dem Index als Tiebreak — und sortiert gehört
     eine Permutation, nicht die Nutzlast.
  2. 20 der 56 Byte je `SpriteInstance` (`depth`, `texture`, `clip`, `flags`) liest die GPU nie, sie
     werden aber mitsortiert und mithochgeladen. Nutzlast (36 B) und Metadaten trennen, die Permutation
     direkt sequenziell in den gemappten Transfer-Buffer schreiben — dann entfällt der 1-MB-`memcpy` ganz.
  3. Die Kachelschleife läuft über die achsenparallele Box um ein *gedrehtes* Sichtfeld (`game.cpp` um
     Zeile 571) und verwirft danach rund die Hälfte wieder. Das `tx`-Intervall je Zeile ist geschlossen
     ausrechenbar.
  4. `SpriteBatch::drawRect` ist über TU-Grenzen nicht inlinebar — Header oder `INTERPROCEDURAL_OPTIMIZATION`.
  5. `prewarmStep` rastert einen SVG (~1 ms) mitten in `prepare()` — der einzige Punkt hier, an dem ein
     Thread sachlich begründet ist, aber wegen **Ruckeln**, nicht wegen Durchsatz. Das ist genau der
     Rasterizer-Thread aus Devlog 017, den [THREADING.md](THREADING.md) §12 als „jederzeit einschiebbar" führt.
- Assets-Stil-Pass (Grafik) nach dem POC
