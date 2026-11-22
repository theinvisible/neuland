# 060 — Modelle aus Blender: Ochsenkarren und Einwohner, mit Animation

**Auftrag (2026-11-22):** „Als Nächstes testen wir die Modellerstellung mit Blender mittels MCP. Bitte erzeuge für
den Karren und die Menschen auf den Straßen jeweils ein Modell mittels Blender-MCP." Dazu, während der Arbeit:
„inkl. Animationen".

![Zwei Ochsenkarren der roten Partei auf der Straße, mit Schatten](img/060-im-spiel.png)

## Ergebnis

Karren und Einwohner sind keine Quader aus `models.json` mehr, sondern in Blender gebaute Netze, die sich bewegen:

| | Objekte | Dreiecke | Animation | Datei |
|---|---|---|---|---|
| **Ochsenkarren** | 9 (Wagen, Räder, Ochse, Kopf, Schwanz, vier Beine) | 792 | `fahren`: Schritt im Viertakt, Räder rollen, Kopf nickt, Schwanz pendelt, Wagen wippt | `cart.glb`, 27 kB |
| **Einwohner** | 5 (Rumpf mit Kopf und Hut, zwei Arme, zwei Beine) | 168 | `gehen`: Beine und Arme gegengleich, Schultern drehen mit | `walker.glb`, 12 kB |

Der Ochse trägt eine Decke in **Parteifarbe** — man sieht jetzt, wessen Karren fährt. Die vier Einwohner-Varianten
sind dieselbe Datei mit umgefärbtem Kittel, Hut und Haar.

![Der Karren in Blender, drei Ansichten und drei Bilder des Umlaufs](img/060-blender-karren.png)
![Der Einwohner in Blender: Stand, Schritt, Seitenansicht, von oben](img/060-blender-einwohner.png)

## Der Weg von Blender ins Spiel

```
art/models/cart.blend  --export_glb.py-->  assets/models/cart.glb  <--"mesh"--  assets/defs/models.json
     (Quelle)                                  (was das Spiel liest)
```

**Blender über das MCP.** Die interaktive Verbindung (Blender mit Add-on auf Port 9876) lief nicht; benutzt wurde der
Hintergrund-Weg des MCP (`execute_blender_code_for_cli`): je Aufruf öffnet ein Blender 5.3 ohne Fenster die `.blend`,
führt Python aus und speichert. Die Modelle entstehen aus Quadern, Pyramidenstümpfen und Prismen; die Bausteine dafür
stehen in `tools/blender/modelkit.py` (Objekt mit Drehpunkt, Material aus sRGB-Hex, Keyframes, Probebild). Die
`.blend` ist ab jetzt die Quelle — man kann sie von Hand weiterbearbeiten und neu exportieren.

**Konventionen in Blender:** Meter, z oben, **+x = Fahrtrichtung**, Füße auf z = 0, Ursprung in der Mitte.
Alles in der Sammlung `modell` wird exportiert, Kamera und Licht für Probebilder liegen in `vorschau`.

**Export:** `tools/blender/export_glb.py` ruft Blenders glTF-Export mit festen Einstellungen (y oben, nur Position und
Material, Animation je Bild abgetastet):

```
blender -b art/models/cart.blend --python tools/blender/export_glb.py -- assets/models/cart.glb
```

**Im Spiel** nennt ein Modell statt `parts` eine Datei:

```json
"unit:cart": {
  "mesh": "cart.glb", "scale": 0.2,
  "clip": {"name": "fahren", "drive": "distance", "period": 0.157}
},
"unit:walker#2": {
  "mesh": "walker.glb", "scale": 0.2,
  "clip": {"name": "gehen", "drive": "distance", "period": 0.302},
  "colors": {"kittel": "#486eaa", "hut": "#6a5238", "haar": "#2e2620"}
}
```

- `scale`: Tiles je Meter. 0,2 heißt 1 Tile = 5 m — ein Mensch von 1,8 m ist 0,36 Tiles hoch, wie der alte Quader.
- `clip`: welche Animation der Datei läuft und was sie antreibt — dieselben Antriebe wie bei den Rotoren (`work`,
  `distance`, `time`). Ohne `clip` steht das Modell in seiner Ruhelage.
- `colors`: Materialname aus Blender → Farbe des Spiels (`#rrggbb`, Palette, `party`; als `{color, tex}` auch mit
  Textur). Ohne Eintrag gilt die Grundfarbe aus Blender. Ein Material namens `party` trägt die Parteifarbe.

`parts` und `mesh` dürfen nebeneinander stehen. F1 → „Modelle neu laden" liest auch die `.glb` neu.

## Wie die Animation funktioniert

**Starre Teile, keine Knochen.** Jedes Blender-Objekt ist ein starres Stück, das sich um seinen Ursprung (Schulter,
Hüfte, Achse) dreht oder verschiebt. Das passt zur Szene: sie zeichnet ohnehin Teilnetze als Instanzen mit je einer
Matrix — genau so drehen sich seit Devlog 053 die Mühlenflügel. Verformbare Haut (Skinning) bräuchte einen neuen
Shader und ist für Figuren dieser Größe nicht nötig.

**In Blender:** eine Action je Modell (`gehen`, `fahren`) mit einem Slot je Objekt, 24 Bilder, Bild 24 = Bild 0.
Der Export macht daraus *eine* glTF-Animation mit Kurven für Lage und Drehung der Knoten.

**Beim Laden** (`data/model_defs.cpp`): die Lage jedes Knotens im Modell wird an 49 Stützstellen über einen Umlauf
ausgerechnet. Knoten, die sich dabei nicht rühren, verschmelzen zu einem stillen Teil; jeder bewegte wird ein eigener
Teil mit seinen 49 Matrizen.

**Je Bild** (`Game::emitModel3d`): die Phase 0..1 kommt wie bei den Rotoren aus der gefahrenen Strecke; je bewegtem
Teil wird zwischen den zwei benachbarten Stützstellen gemischt und eine Instanz ausgegeben. Kein Zustand: Pause,
Tempo und Laden stimmen von selbst, die Sim weiß von nichts.

**Kein Rutschen:** `period` ist die Strecke eines Umlaufs.

- Einwohner: zwei Schritte von je 0,75 m (Bein 0,86 m, Ausschlag ±26°) = 1,51 m × 0,2 = **0,302 Tiles**.
- Karren: die Räder (Radius 0,5 m) haben vier Speichen und sehen nach einer Vierteldrehung aus wie vorher. Ein Umlauf
  ist deshalb *ein* Schrittzyklus des Ochsen und *eine Vierteldrehung*: 0,785 m × 0,2 = **0,157 Tiles**. Ein voller
  Radumlauf je Schrittzyklus hätte 3,1 m lange Ochsenschritte verlangt.

## Was im Code entstand

- `src/data/mesh_asset.{h,cpp}` — glTF-Leser für `.glb`, SDL-frei in `neuland_core`. Liest Knoten, Hierarchie,
  Dreiecke je Material, Grundfarbe (linear → sRGB), Animationskurven (LINEAR, STEP; CUBICSPLINE angenähert).
  Liest nicht: Normalen, UVs, Bilder, Skins, Morph-Targets. Jede Angabe wird gegen die Puffergrenzen geprüft.
- `src/data/model_defs.{h,cpp}` — `mesh`, `scale`, `clip`, `colors`; `ModelMeshPart`, `ModelClip`; `MeshLoader`
  (Dateien aus `assets/models`, nur bloße Dateinamen).
- `src/gfx/model_mesh.{h,cpp}` — `CompiledClipPart`, `ModelSet::frames`, `ModelSet::pose`; `AnimSource` als
  gemeinsamer Antrieb von Rotoren und Clips.
- `src/game/game_render3d.cpp` — `emitModel3d` gibt die bewegten Teile aus. Schatten und Vorschaubilder laufen
  über dieselbe Instanzliste und brauchten keine Änderung.
- `tools/blender/modelkit.py`, `tools/blender/export_glb.py`.
- Zwei Helfer für Sichtprüfungen: `--cam3d yaw,pitch,abstand,x,z` richtet die Kamera auf ein Tile;
  `sim_headless --list` nennt die Kachel jedes fahrenden Karrens und Läufers.

## Messwerte

- Modellnetz gesamt: 29 Modelle, 54 Teilnetze, 3279 Dreiecke (Karren 792, Einwohner 4 × 168).
- Je sichtbarem Karren 9 Instanzen statt 2, je Einwohner 5 statt 1. Gezeichnet wird je Teilnetz instanziert: das
  sind rechnerisch 9 + 4 × 5 = 29 Draw-Calls für alle Einheiten zusammen statt 6, unabhängig von ihrer Zahl
  (nicht im F1-Panel nachgemessen).
- Dateien: `cart.glb` 27 kB, `walker.glb` 12 kB; die `.blend`-Quellen je rund 100 kB.
- Tests: 310 Fälle (7 neu), alle grün; die neuen auch unter ASan.
- Sim unberührt: Welt-Hash und Spielstand unverändert (die Hash-Tests laufen mit).

## Stolpersteine

- **Flatpak-Blender sieht `/tmp` nicht.** Die Sandbox hat ein eigenes `/tmp`; Dateien für Blender müssen unter dem
  Home-Verzeichnis liegen (Probebilder: `build/blender-preview/`).
- **Schuhspitze im Boden.** Ein starres Bein kippt den Schuh mit; senkt man den Körper so weit, wie die Sohlenmitte
  stiege, taucht die Spitze 7 cm ein. Der Körper sinkt jetzt weniger (Test: nie mehr als 3 cm darunter).
- **Ruhelage wanderte.** Nach dem Setzen der Keyframes steht das Objekt in der Pose von Bild 0; ein zweiter Lauf
  hielt die für die Ruhelage. `modelkit.animate` merkt sich die Ruhelage jetzt am Objekt (`ruhe_*`).
- **Grundfarbe ist linear.** glTF speichert die Materialfarbe linear, das Spiel rechnet mit sRGB-Bytes — ohne
  Umrechnung wären alle Farben zu dunkel.
- **Räder und Symmetrie.** Eine Achse mit sechs Kanten sähe nach einer Vierteldrehung anders aus; Achse und Nabe
  haben darum acht, die Felge zwölf Kanten.

## Nicht geprüft / offen

- **Windows/MSVC** ist nicht gebaut — der neue Code muss dort erst durch `/WX`.
- **Interaktives Blender-MCP** (Blender offen, Add-on verbunden) ist nicht benutzt; nur der Hintergrund-Weg.
- Die Bewegung habe ich an zwei Bildern kurz nacheinander gesehen (Beine und Speichen stehen anders), nicht als Film.
- Einwohner tragen keine Parteifarbe; die Varianten sind bei allen Parteien dieselben.
- Karren fahren weiter durcheinander hindurch (zwei auf derselben Kachel überlappen) — war vorher so, fällt mit
  den größeren Modellen mehr auf.
- Texturen aus Blender gibt es nicht; ein Material kann über `colors` eine der erzeugten Texturen des Spiels bekommen.
- Schiffe, Gebäude und Bäume sind weiter aus `parts` gebaut.
