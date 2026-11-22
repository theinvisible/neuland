# 054 — Der Sprite-Renderer ist weg, die 3D-Szene ist der Renderer

**Auftrag (2026-11-21):** „Mach weiter mit Sprite-Pfad entfernen." Nach dem Spike (Devlog 052) und den Modellen
(Devlog 053) der dritte Schritt: der Iso-Sprite-Renderer, mit dem das Projekt 51 Devlogs lang gezeichnet hat, fliegt
raus. `neuland` startet ohne Schalter in der 3D-Szene.

![Start ohne Schalter: die Szene, im Bau-Menü rechts die Modelle selbst als Kacheln](img/054-ohne-schalter.png)

## Die eine Voraussetzung: Bilder fürs Bau-Menü

Das Bau-Menü zeigte die Gebäude-SVGs als Kacheln, die Top-Bar die Wohnhaus-Sprites je Stufe. Ohne Ersatz hätten
52 Gebäude-SVGs nur dafür überlebt — und das Menü hätte ein anderes Bild gezeigt als die Welt.

`gfx/icon_atlas.*` zeichnet stattdessen **je Modell ein Vorschaubild** in eine Textur aus 128-px-Zellen: beim Start
und nach „Modelle neu laden". Die Kamera dafür ist eine Parallelprojektion aus der alten Iso-Richtung (von +x/+z, also
auf die Tür), eng um die Hüllbox des Modells gelegt (`gfx::iconViewProj`). Gezeichnet wird mit denselben Pipelines und
demselben Netz wie die Szene, die Instanzen hängen in dem einen Frame hinten am Instanzpuffer.

- **Durchsichtiger Grund ohne Extra-Shader:** der Pass löscht auf (0, 0, 0, 0); das Auflösen des MSAA mittelt Farbe
  und Alpha gemeinsam, das Ergebnis ist also vormultipliziert — genau, was der Sprite-Batch erwartet.
- **Mip-Stufen:** die Kachel im Bau-Menü ist etwa 100 px groß, das Stufen-Icon in der Top-Bar 25. Der Atlas hat sechs
  Stufen (128 → 4 px je Zelle; darunter liefen Nachbarzellen ineinander), `SDL_GenerateMipmapsForGPUTexture` rechnet
  sie nach dem Pass. Der Sampler des Sprite-Batch bekam dafür `max_lod`; für Atlas-Seiten und Font, die nur Stufe 0
  haben, ändert das nichts.
- **Straße:** sie ist Gelände und wird nie als Gebäude gezeichnet. Ihr Modell `road` in `models.json` ist nur das Bild
  im Menü.

`Hud::gridCell` und `Hud::icon` nehmen dafür einen Ausschnitt (`gfx::SpriteRegion`) statt einer Sprite-ID.

## Was entfernt wurde

| Bereich | Weg |
|---|---|
| Projektion und Kamera | `gfx/iso.h`: Iso-Abbildung, `Camera`, `ViewRot` mit ihren Bijektionen, das Sichtband aus Devlog 050, acht Zoomstufen |
| Zeichnen | `Game::prepareWorld2d`/`prepareBuildings`, `gfx/footprint_draw.h` (Streifen-Sprites mit eigener Tiefe), `CartRenderer::draw`, `ShipRenderer::draw`, `BuildMode::drawGhost` |
| Treffertest | Pixel gegen Sprite-Silhouette (`pickBuilding`, `ShipRenderer::hit`, `SpriteLibrary::alphaAt`) samt der Alpha-Kopie jeder Atlas-Seite auf der CPU (16 MB je Seite) |
| Animation | `gfx/anim.h` (Bildfolgen, Overlays, Anker), `animations.json` mit Lader und `AnimDefs` |
| Sprite-Batch | Wasser- und Kontur-Pipeline, `shaders/water.frag`, `shaders/outline.frag`, Flags je Sprite |
| Sprite-Library | `RotatedSprite`/`findRotated`, das Vorwärmen aller Zoomstufen |
| Defs | `sprite` in `buildings.json`, `population.json`, `ships.json` und in `BuildingDef`, `PopulationDef::Tier`, `ShipDef` |
| Assets und Werkzeuge | 107 SVGs (`assets/svg/{buildings,tiles,units}`, vier Welt-Marker aus `ui/`), `tools/gen-sprites` |
| Tests | 26 Fälle, die genau diesen Code prüften (Iso, Drehung, Kachelband, Streifen, Silhouetten-Picking, Overlay-Anker, Bildfolgen) |

`src/game` und `src/gfx` sind zusammen von 11 406 auf 10 040 Zeilen geschrumpft — trotz Icon-Atlas.

**Geblieben** sind Sprite-Batch, Atlas, SVG-Rasterizer und Font: für das HUD, die Waren-Icons und die Status-Icons,
die als Billboards über den Gebäuden stehen (38 SVGs). Geblieben ist auch `--render3d` als Wort: es wird noch
angenommen und tut nichts, damit bestehende Aufrufe nicht mit „unbekanntes Argument" quittiert werden.

## Was umgezogen ist

- **`game/units.{h,cpp}`** — `cartPose` und `shipPosition`, die Lage einer Einheit zwischen zwei Sim-Ticks. Sie
  standen als `CartRenderer::position`/`ShipRenderer::position` neben dem Zeichencode.
- **`game/anim.h`** — nur noch die Antriebe (`workPhase`, `distancePhase`, `timePhase`, `animPhase`), jetzt für die
  Rotoren der Modelle. `data/anim_defs.h` trägt nur noch das Enum dazu.
- **`BuildMode::describeGhost`** — war seit Devlog 052 die gemeinsame Quelle beider Renderer und ist jetzt die
  einzige Beschreibung des Ghosts.
- **Gebäude-Drehung:** `buildRotSteps` bekommt immer „jede Ansicht sieht anders aus". Bis hierher hatten nur fünf
  Gebäude vier Stufen (die mit gezeichneten Drehvarianten), alle anderen zwei (Basis und Spiegelung). Jetzt drehen
  **alle** in vier Stufen — ein Modell hat seine Tür auf einer Seite.

## Der Spielstand

Im Stand stand die Iso-Kamera: ein Punkt in „View-Welt-Pixeln", die Zoomstufe, die Kartendrehung. Neue Stände
schreiben die 3D-Kamera optional unter `meta.camera.view3d` (Ziel-Tile, Yaw, Neigung, Abstand) — angehängt wie
`name` und `rot` vor ihr, `kSaveVersion` bleibt 9.

Ältere Stände behalten ihre Blickposition: `gfx::legacyIsoCameraTarget` rechnet Punkt und Drehung zurück in das
Tile, auf das die Kamera schaute, der Yaw ist `rot * 90°`. Das ist der eine Rest der Iso-Projektion im Code, zwölf
Zeilen, mit Test für alle vier Drehungen. Geprüft auch im Spiel: `--load tests/fixtures/v8_demo.sav` schaut auf die
Siedlung.

## Messwerte

| | vorher (Sprite-Renderer) | jetzt |
|---|---|---|
| Sprite-Atlanten auf der GPU | 512 MB (acht Zoomstufen, Devlog 046) | **64 MB** (eine Seite fürs HUD) |
| Alpha-Kopien auf der CPU | 128 MB | **0** |
| SVGs | 145 | **38** |
| Testfälle | 304 | 280 (26 entfernt, 2 neu) |
| `worldHash` nach `--demo --skip 6000` | `c48f74944c382ee2` | **unverändert** |

Der Start rastert nur noch die HUD-Stufe; das Vorwärmen der sieben Nachbarstufen im Hintergrund entfällt.

## Stolpersteine

- **Regel 5 in CLAUDE.md gibt es nicht mehr.** „Zoomstufen müssen Vielfache von 0,25 sein" schützte die
  Pixelgenauigkeit der Kachelnähte. An ihrer Stelle steht jetzt, dass Aussehen in `models.json` gehört und wo die
  Koordinaten der Szene festgelegt sind.
- **Eine Zeile zu viel gelöscht.** Beim Ausschneiden der Zoom-Felder aus dem Debug-Panel ging `d.uiScale` mit; das
  F1-Panel zeigte „UI 1.00" bei 125 %. Aufgefallen am Screenshot des geladenen Spielstands, nicht am Compiler.
- **Tests, die nur Zahlen aus `iso.h` liehen.** Der Sortiertest des Sprite-Batch (`depthKey`, Radix) fütterte sich
  mit den Tiefenbändern des Sprite-Renderers. Er bleibt — der Batch sortiert weiter das HUD — und trägt die Werte
  jetzt selbst. Ebenso die Ton-Tests mit den acht Zoomstufen.
- **„Zoom" für den Ton.** `audio.json` dämpft das Ambiente über einen Zoomfaktor. Den gibt es nicht mehr als Stufe;
  er ist jetzt Vorgabe-Abstand geteilt durch den aktuellen Abstand der Kamera (`Game::audioZoom`).

## Nicht geprüft

- **D3D12.** Die 3D-Szene ist nie unter Windows gelaufen, und es gibt jetzt keinen Sprite-Pfad mehr als Rückfall.
  Scheitert der Aufbau (Tiefenformat, Shader), startet das Spiel nicht. Am ehesten heikel: das Auflösen von MSAA
  direkt in die Swapchain (`--msaa 1` umgeht es) und der Icon-Atlas im Swapchain-Format als Sampler-Textur.
- **Maus-Bedienung** (Ziehen, Ghost, Auswahl, Abriss, „Modelle neu laden"): weiterhin nur am Code.
- **MSVC-Build** mit `/W4 /WX`: gebaut ist unter GCC.

## Wie es weitergeht

1. Interaktion fertig: Auswahl-Kontur, Treffertest gegen die Modellform und gegen das Höhenfeld.
2. Licht: Schatten, eventuell Texturen fürs Gelände.
