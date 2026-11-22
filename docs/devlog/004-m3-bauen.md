# Devlog 004 — M3: Bauen (Gebäude, Commands, Ghost, Straßen, Abriss)

**Datum:** 2026-08-28 · **Stand:** Kontor + Anleger beim Start, Baumenü, Ghost, Straßen-Drag, Abriss;
Build warnungsfrei, 13/13 Tests grün — Sichtprüfung wegen Smart App Control erst mit M4 nachgeholt
(Screenshots in Devlog 005: Sortierung 2×2/3×3 gegen Wald und untereinander korrekt)

## Vorspiel: Build auf dem zweiten PC

Der erste Build hier scheiterte im Shader-Schritt: `dxc failed : SPIR-V CodeGen not available`.
Ursache war der PATH-Fallback in `cmake/Shaders.cmake` — vcvars legt `Windows Kits\10\bin\...` in den
PATH, und dort liegt ein dxc **ohne** SPIR-V-Backend, der `-spirv` trotzdem in `--help` auflistet. Dass die
Custom-Command überhaupt lief, obwohl die Blobs eingecheckt sind, lag an Git: die `.hlsl` waren beim
Checkout eine Millisekunde jünger als die `.spv`. Fix: `Windows Kits`-Pfade verwerfen, gefundenen dxc per
Probe-Compile prüfen (Ergebnis im Cache), sonst Blobs. Der GitHub-Release liegt jetzt unter `tools/dxc/`
(gitignored) — die neu kompilierten Blobs waren byte-identisch.

## Was entstanden ist

- **Daten:** `assets/defs/buildings.json` (12 Defs: kontor, pier, road, markthaus, house, woodcutter,
  fisher, farm_grain, farm_sheep, mill, bakery, weaver) mit Footprint, Sprite, Kategorie, Kosten,
  Radius, Produktion, bebaubarem Terrain, Küsten-/Fruchtbarkeitsbedarf und Flags. `data::Defs::loadBuildings`
  füllt `sim::BuildingDef` (Plain-Struct in der Sim, wie `IslandGenDef`) — keine zweite Registry.
- **Sim:** `World::buildings` (Slot 0 reserviert, Free-List), `Tile::building` als Handle.
  `canPlace()` liefert einen `PlaceError` (Untergrund, belegt, mehrere Inseln, kein Land angrenzend,
  Fruchtbarkeit, Küste, nicht baubar) — derselbe Code färbt den Ghost und validiert den Command.
  `placeStartKontor()` sucht deterministisch das 3×3-Feld mit Strand + Wasser-Nachbar, das der
  BBox-Mitte am nächsten liegt (Nordland: 68/33), und setzt den Anleger auf ein angrenzendes Wasser-Tile;
  der Anleger gehört per `Building::island` zur Insel, obwohl sein Tile `island == 0` hat.
  `worldHash()` hasht Terrain, Gebäude (feldweise, kein `sizeof` wegen Padding), Kontore, Tick.
- **Commands:** `std::variant<PlaceBuilding, Demolish>`; Demolish adressiert das Tile, nicht das Handle,
  damit Replays trotz Handle-Wiederverwendung stabil bleiben. `step(World&, BuildingDefs, span<Command>)`
  wendet sie am Tick-Anfang an; ungültige werden geloggt und ignoriert. Kein eigener `PlaceRoad`:
  Straßen sind 1×1-Gebäude, der Drag erzeugt pro Tile einen `PlaceBuilding` — blockierte Tiles fallen
  einzeln aus (Teil-Straße wie im Vorbild).
- **Rendering:** Mehr-Tile-Sprites folgen der Konvention `viewBox (w+h)*32 × H` (H % 16 == 0), Boden-Raute
  unten, untere Ecke bei `x = w*32`. Gezeichnet wird in **(w+h) Streifen à 32 Welt-Pixel** mit eigener
  Tiefe (`footprintStripDepth`): Tiefe = größte Tile-Summe der Footprint-Tiles in den beiden Spalten, die
  der Streifen überdeckt, + 0.5. Straßen werden aus `road_base` + bis zu vier Halbarmen komponiert
  (Nachbarschaft zur Render-Zeit, kein Sim-Zustand). Ghost-Tint ist CPU-seitig vormultipliziert
  (`rgbaPremul`), Ghost-Tiefe `1e6−1` (unter dem Cursor).
- **Spiel:** `BuildMode` (Menü mit Kategorien, Hotkeys 1–9, Tooltips mit Kosten/Bedarf, Abriss-Modus X,
  Abbruch per Esc oder Rechtsklick ohne Bewegung — Drag bleibt Kamera-Pan). Insel-Panel zeigt Gebäude
  unter der Maus und den `PlaceError` des aktuellen Ghosts. `--demo` reiht eine Siedlung als Commands ein.
- **SVGs:** 16 neue Platzhalter im Tile-Stil (flache Facetten, Anti-Seam-Raute).

## Warum Streifen statt einer Tiefe pro Gebäude

Der Plan sah `depth = (ox+w-1)+(oy+h-1)` vor. Durchgerechnet am 3×3-Kontor bei (5,5): ein Wald bei (8,5)
hat Summe 13, steht vor Tile (7,5), überlappt aber die rechte Gebäudewand — mit Gebäude-Tiefe 14(+0.5)
würde er dahinter verschwinden; mit 14−0.5 genauso (13 < 13.5). Kein Skalar löst das, weil das Gebäude
Tiles mit Summen 10…14 überspannt. Pro 32-px-Streifen ist die richtige Tiefe dagegen eindeutig (hier 12.5
für den Streifen über Spalte 2), und Gebäude untereinander sortieren nach demselben Prinzip
(2×2 bei (8,4) → 13.5 > 12.5). Kosten: 4–6 Instanzen statt einer pro Gebäude, ein Draw-Call bleibt.

## Tests (13 Fälle)

Neu: `defs: buildings laden` · `buildings: canPlace …` (synthetische 12×8-Welt mit zwei angrenzenden
Inseln, Wasserstreifen, Wald) · `demolish gibt tiles frei, free-list recycelt handles` · `startkontor …`
(echte Karte) · `commands: replay …` (gleiche Liste ⇒ gleicher Hash, vertauschte Reihenfolge ⇒ anderer,
Teil-Straße) · `iso: footprint-anker und streifen-tiefen`.

Erster Lauf 11/13 — die zwei roten waren falsche Test-Erwartungen (Forest-Tile im synthetischen
Kontor-Footprint; Fischer-Spot kollidierte mit der Straßenlinie). Nach Korrektur **13/13 grün**
(32 k Assertions, 0,9 s), nachdem Smart App Control das Binary mit ~10 Minuten Verzögerung freigab.

## Stolpersteine

- **Smart App Control** (Windows 11, `VerifiedAndReputablePolicyState = 1`) blockiert frisch gelinkte,
  unsignierte EXEs: `sim_tests.exe` und nach dem nächsten Relink auch `neuland.exe`
  („Eine Anwendungssteuerungsrichtlinie hat diese Datei blockiert", CodeIntegrity 3077/3118). Muster:
  direkt nach dem Linken blockiert, nach ~5–10 Minuten (Cloud-Reputation) freigegeben — für einen
  Build-Test-Zyklus unbrauchbar. Für die Entwicklung SAC ausschalten.
- Ghost-Tint: der Shader multipliziert die premultiplied Textur mit einem straight-Tint bei
  ONE/ONE_MINUS_SRC_ALPHA — ohne Vormultiplikation leuchtet der Ghost über. Da kein Shader-Neubau nötig sein
  sollte, ist die Vormultiplikation CPU-seitig (`rgbaPremul`).
- Sprite-Höhen müssen Vielfache von 16 sein (Zoom×DPI ∈ ℕ/16): der Anleger war zunächst 64×40 → 64×48.
- `data` hängt von `sim` ab (`defs.h` includet `sim/mapgen.h`); deshalb liegt `BuildingDef` in der Sim und
  wird von `data` befüllt — kein Zyklus, keine Kopie.
