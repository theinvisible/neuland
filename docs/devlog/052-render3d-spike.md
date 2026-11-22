# 052 — `--render3d`: die Welt als 3D-Szene (Spike)

**Auftrag (2026-11-21):** „Wie viel Aufwand wäre es, das Game in echtem 3D zu rendern, mit freiem Zoom und freier
Rotation?" — und danach: „Mach den Spike mit `--render3d`." Ziel des Spikes ist eine Antwort auf die Frage, ob der Look
trägt, **bevor** Arbeit in Modelle fließt: zweiter Renderer hinter demselben Snapshot, Gelände als Netz, Gebäude als
einfache Körper aus dem Footprint. Der Sprite-Pfad bleibt unverändert der Standard.

![Startsiedlung der Demo im 3D-Pfad, Blick wie die 2D-Ansicht](img/052-render3d-start.png)

![Dieselbe Welt frei gedreht und flach geneigt — das kann der Sprite-Pfad prinzipiell nicht](img/052-render3d-frei.png)

## Was entstand

| Teil | Datei | Inhalt |
|---|---|---|
| 3D-Mathe | `gfx/math3d.h` | `Vec3`, `Mat4`, Perspektive, Sichtkörper. **Legt die Konventionen fest** (s. u.) |
| Kamera | `gfx/camera3d.h` | Orbit-Kamera: Ziel auf der Bodenebene, Yaw frei, Pitch 22°–85°, Abstand 6–400 Tiles stufenlos |
| Netzbau | `gfx/mesh_builder.h` | Vertex = Position + Farbe (16 B), Quader, Sattel-/Zeltdach, Kegel, `Xform` für gedrehte Footprints |
| GPU | `gfx/mesh_renderer.*` | drei Pipelines (opak, Wasser, halbtransparent), statische Netze + ein dynamischer Puffer |
| Szene-Pass | `gfx/gpu_device.*` | eigener Render-Pass mit Tiefenpuffer und MSAA ×4, **vor** dem Haupt-Pass |
| Gelände | `game/terrain3d.*` | Höhenfeld aus dem Tile-Gitter, 32×32-Chunks, Straßen, Brücken, Wald, Berge |
| Spiel | `game/game_render3d.cpp` | Modelle, Auswahl, Ghost, Overlays, Treffertest, Kamerasteuerung |
| Shader | `mesh.vert`, `mesh.frag`, `water3d.frag` | facettierte Schattierung, Wassertiefe, Schaumsaum, Wellen |

Alles bis auf `mesh_renderer` und `game_render3d` ist SDL-frei; Kamera, Footprint-Drehung und Gelände sind in
`sim_tests` geprüft (`tests/test_render3d.cpp`, 10 Fälle).

### Die Naht: was der 3D-Pfad vom Spiel wissen muss

Die Sim ist unberührt — `neuland_core` hat keine Zeile abbekommen, der `worldHash` nach `--demo --skip 6000` ist mit und
ohne `--render3d` derselbe (`c48f74944c382ee2`). Das war die Wette der Aufwandsschätzung und sie ging auf: der Renderer
liest `const sim::Snapshot&` und sonst nichts.

Im Spielcode sind es genau diese Stellen, an denen sich die Pfade trennen:

- **`Game::prepare`** ruft `prepareWorld2d` oder `prepareWorld3d`; beide liefern den sichtbaren Kachelbereich.
  Minimap, Ton, HUD und Uploads danach sind gemeinsam. `prepareWorld2d` ist der alte Rumpf von `prepare`, nur
  ausgeschnitten.
- **`Game::tileUnderPx`** — „welches Welt-Tile liegt unter diesem Pixel" für alles, was nicht selbst zeichnet:
  Minimap-Rahmen (im 3D-Pfad ein Trapez), Kamera-Insel, Hörer, Drehpunkt. Vorher stand dieselbe Formel viermal da.
- **`BuildMode::describeGhost`** — *was* der Ghost zeigt (Tiles, Gültigkeit), getrennt davon, *wie* er gezeichnet
  wird. `drawGhost` zeichnet daraus Sprites, der 3D-Pfad Netze. Die Bauregeln stehen damit weiter an einer Stelle.
- **Treffertest:** Strahl gegen die Quader der Gebäude und Schiffe statt Pixel gegen die Sprite-Silhouette. Die
  „Tiefe" ist der negative Strahlparameter, die Abwägung Schiff gegen Gebäude in `Game::event` bleibt dieselbe.
- **Spielstand:** im Stand steht weiter die 2D-Kamera. Der 3D-Pfad leitet sie beim Speichern ab (Ziel-Tile + nächste
  Vierteldrehung) und übersetzt sie nach dem Laden zurück. `kSaveVersion` unverändert.

Das HUD merkt nichts: es bleibt die Sprite-Schicht im Haupt-Pass. Der lädt das Bild jetzt, statt es zu löschen
(`gfx::Frame::sceneDrawn`). Die Status-Icons über den Gebäuden sind die 2D-Sprites als Billboards an der projizierten
Dachposition.

### Konventionen (`gfx/math3d.h`)

- Welt rechtshändig, y nach oben; **x = Tile-x, z = Tile-y**, 1 Einheit = 1 Tile. Von oben gesehen dreht x → z im
  Uhrzeigersinn — dieselbe Händigkeit wie die 2D-Ansicht, die Karte steht nicht gespiegelt.
- **Yaw 0 ist die 2D-Ansicht bei Kartendrehung 0, +90° ist Kartendrehung 1.** Ein Test prüft das gegen
  `gfx::ViewRot`: die Bildschirmrichtung jeder Tile-Achse hat in beiden Pfaden dieselben Vorzeichen. Daran hängen
  Kompass, Ton-Panorama und der Spielstand.
- Matrizen spaltenweise, Spaltenvektoren, Clip-Raum wie SDL_GPU (y nach oben, Tiefe 0..1).

### Gelände ohne Höhenkarte

Die Sim kennt nur sieben Terrain-Typen. Das Netz leitet Höhen allein aus Typ und Nachbarschaft ab: jede Kachel ist
ein Fächer aus vier Dreiecken, die Höhe einer **Ecke** hängt nur an den vier Kacheln, die sie teilen. Land liegt auf 0,
Ecken an Wasser tauchen knapp unter die Wasserlinie, Wasserkacheln bilden den Meeresboden. Darüber liegt **eine**
halbtransparente Wasserebene. Flüsse sind dadurch einfach Rinnen, Brücken ein flaches Deck darüber, Berge ein Gipfel
je Kachel auf einem Sockel, der mit der Zahl der Bergkacheln an der Ecke steigt.

Chunks entstehen, sobald sie ins Bild kommen (höchstens 6 ms je Frame), und werden neu gebaut, wenn ihre Prüfsumme über
Terrain und Straßen wechselt — reihum 16 sichtbare Chunks je Frame, ein gepflanzter Wald erscheint also nach wenigen
Frames. Reine Tiefsee baut kein Netz; eine große Bodenebene deckt sie.

### Keine Normalen im Vertex

Der Fragment-Shader leitet die Normale aus den Ableitungen der Weltposition ab und dreht sie zum Betrachter. Das gibt
die facettierte Low-Poly-Schattierung ohne doppelte Ecken, und die Umlaufrichtung der Dreiecke ist egal — gezeichnet
wird ohne Rückseiten-Culling. Für einen Spike ist das die billigste Art, nie ein unsichtbares Dreieck zu suchen.

## Messwerte

Linux/GCC **Debug**, RTX 5070 Laptop, Vulkan, 2560×1600, MSAA ×4, VSync 165 Hz:

| Szene | fps | `Prepare` | `Tiles` | Chunks | dynamisch |
|---|---|---|---|---|---|
| Standardkarte, `--demo --skip 6000`, Abstand 70 | 165 (VSync) | 2,19 ms | 1,47 ms | 12 | — |
| 512²-Karte, `--overview`, Abstand 330 | 165 (VSync) | 2,29 ms | 1,59 ms | 120 (2,9 MB) | 17 162 Vertices |

Zum Vergleich: der Sprite-Pfad lädt acht Zoomstufen vor (512 MB GPU laut F1). Der 3D-Pfad kennt keine Zoomstufen und
bleibt bei einer Atlas-Seite (64 MB) für HUD und Status-Icons.

## Stolpersteine

- **Zackenmuster im Wasser.** Die erste Fassung ließ den Meeresboden facettiert durch ein Wasser mit festem Alpha
  scheinen: jede Kachel war als Raute zu sehen. Die Wasserebene kennt ihre Tiefe nicht, der Boden schon — also rechnet
  jetzt `mesh.frag` am **Boden** die Absorption (flach scheint der Sand durch, tief bleibt die Wasserfarbe), kippt die
  Normale unter Wasser nach oben und malt den Schaumsaum an die Wasserlinie. Die Wasserebene trägt nur noch Wellen
  und Glanz.
- **Gezahnte Küste.** Mit dem Kachelmittelpunkt fest auf 0 knickte die Uferlinie in jeder Kachel. Der Mittelpunkt ist
  jetzt das Mittel der Ecken (die Kachel ist nahezu eben), ausgenommen Berge und Landkacheln, die fast ganz im Wasser
  stehen — deren Mitte bleibt trocken (`kDryY`). Gebäude bekommen deshalb einen Sockel bis unter das Gelände.
- **Schiff unter dem Steg.** Ein angelegtes Schiff hält auf der Kachel des Anlegers; mit flachem Rumpf verschwand es
  unter dessen Deck. Der Freibord ist jetzt höher als der Steg.
- **Fremde Shader-Blobs.** Mit dxc im Pfad kompiliert CMake *alle* Shader neu; ein anderer dxc-Stand ändert die
  eingecheckten `.dxil` der Sprite-Shader (die `.spv` blieben bitgleich). Zurückgesetzt — beim nächsten Mal vor dem
  Commit `git status shaders/compiled` ansehen.
- **dxc unter Linux** liegt im Release unter `bin/dxc`, nicht `bin/x64/dxc`; `cmake/Shaders.cmake` sucht jetzt auch dort.

## Was der Spike nicht ist

- **Die Modelle sind Platzhalter.** Quader, Dächer und Farben stehen als Code in `game_render3d.cpp`. Für einen echten
  3D-Pfad gehört das in Asset-Dateien; `tools/gen-sprites/gen_rot.py` beschreibt fünf Gebäude schon als kleine
  3D-Szenen und wäre der naheliegende Startpunkt.
- **Kein Schatten, keine Texturen**, nur Vertexfarben und ein abgedunkelter Wandfuß als Ersatz für Kontaktschatten.
- **Keine Auswahl-Kontur:** das gewählte Gebäude wird aufgehellt und bekommt eine helle Fläche unter sich.
- **Treffertest gegen Quader**, nicht gegen die Silhouette; Bodentreffer gegen die Ebene y = 0 (an Bergen parallaktisch
  daneben — dort wird nicht gebaut).
- **D3D12 ist ungetestet.** Die DXIL-Blobs sind gebaut und eingecheckt, gelaufen ist der Pfad nur unter Vulkan
  (NVIDIA). Insbesondere das Auflösen von MSAA direkt in die Swapchain ist dort zu prüfen; `--msaa 1` umgeht es.
- **Maus-Bedienung im 3D-Pfad ist nicht durchgespielt.** Kamera-Mathe (Zoom und Drehen halten den Bodenpunkt, Grenzen)
  ist getestet, Bilder gibt es von festen Ansichten (`--cam3d`). Ziehen, Ghost, Auswahl und Abriss liefen in dieser
  Sitzung nicht unter der Maus.

## Bedienung

`neuland --render3d [--msaa 1|2|4|8] [--cam3d yaw,pitch,abstand]`

| Eingabe | 3D-Pfad |
|---|---|
| Mausrad / `+` `-` | stufenlos zoomen, der Bodenpunkt unter der Maus bleibt stehen |
| Rechte Maustaste + Ziehen | schieben — der gegriffene Bodenpunkt hängt an der Maus |
| Mittlere Maustaste + Ziehen (oder `Strg` + rechte) | frei drehen und neigen |
| `Q` / `E`, Kompass-Knöpfe | weich um 90° weiterdrehen, vom aktuellen Winkel aus |
| Kompass-Rose | zurück auf Norden |
| alles andere | wie im Sprite-Pfad |

## Wie es weitergehen kann

Der Aufwand aus der Schätzung, mit dem Wissen von jetzt:

1. ✅ Fundament und Gelände (dieser Spike).
2. **Modelle:** Format und Lader (oder Generator aus `gen_rot.py`), Instancing statt Neuaufbau je Frame, Animation.
3. **Interaktion fertig:** Kontur, Silhouetten-Treffer, Bodentreffer gegen das Höhenfeld.
4. **Licht:** Schatten (eine Kaskade reicht bei der begrenzten Neigung), eventuell Texturen fürs Gelände.

Ob sich 2–4 lohnen, entscheidet der Blick auf die beiden Bilder oben.
