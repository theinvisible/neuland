# 053 — Modelle aus `models.json`, gezeichnet per Instancing

**Auftrag (2026-11-21):** Nach dem Spike (Devlog 052) die Entscheidung: **3D wird der Hauptpfad, der Sprite-Pfad fliegt
raus.** Dieser Schritt ist der erste auf dem Weg dorthin — „Schritt 2" der Aufwandsschätzung: Gebäude und Einheiten
bekommen eigene, erkennbare Modelle aus einer Datei in `assets/`, einmal gebaut und instanziert gezeichnet. Der
Sprite-Pfad wurde dafür nicht mehr angefasst.

![Die Demo-Siedlung mit den Modellen aus models.json](img/053-modelle-siedlung.png)

![Musterbogen: alle Modelle auf einen Blick (--model-sheet)](img/053-modelle-bogen.png)

## Vorher

Im Spike standen Form und Farbe jedes Gebäudes als C++ in `game_render3d.cpp` (`buildingModel`, `houseModel`,
`fieldModel`, `shipModel`, dazu die Karren-Quader in `prepareWorld3d`): fünf Sonderfälle, der Rest ein Haus mit
ausgewürfelter Dachfarbe. Jeder Frame baute alle sichtbaren Körper neu in einen dynamischen Puffer — auf der 512er-Karte
17 162 Vertices je Frame.

## Was entstand

| Teil | Datei | Inhalt |
|---|---|---|
| Format | `assets/defs/models.json` | 31 Modelle aus 288 Teilen: 18 Gebäude, 3 Wohnstufen, Dorf, Schiff, Karren, 4 Läufer, 3 Bäume |
| Parser | `data/model_defs.*` | Structs + `parseModels`, in `neuland_core`, ohne SDL und ohne gfx |
| Netzbau | `gfx/model_mesh.*` | `ModelSet`: alle Modelle in **einem** Netz, Teilbereiche, Hüllboxen; `Affine` (3×4) |
| GPU | `gfx/mesh_renderer.*`, `shaders/model.vert.hlsl` | Instanzpuffer (56 B je Instanz), zwei Pipelines (opak, halbtransparent) |
| Spiel | `game/game_render3d.cpp` | sammelt nur noch Instanzen; keine Form, keine Modellfarbe mehr im Code |

### Das Format

Acht Bausteine, mehr nicht: `box` (mit `taper` und eigener Deckelfarbe), `gable`, `hip`, `cone`, `quad`, `decal`
(Tür/Fenster knapp vor einer Wand), `blade` (Flügelkreuz), `disc` (Rad). Kein Skript, keine Vererbung, keine Ausdrücke —
der Kopf der Datei erklärt alles in sechs Zeilen. Koordinaten wie überall im 3D-Pfad: 1 = 1 Tile, y nach oben, Gebäude
im ungedrehten Footprint.

- **Farben** sind `#rrggbb`, ein Palettenname oder **`party`** / `party_dark`: die Parteifarbe der Instanz. Im Vertex
  steht dafür Alpha 0 statt 255, `model.vert` mischt die Instanzfarbe hinein. Kontordach, Fahnen und Schiffswimpel
  zeigen so, wem etwas gehört, ohne dass es das Modell je Partei gibt.
- **Rotoren** sind Teilnetze, die sich um eine Achse durch einen Drehpunkt drehen. Antrieb und Zahlen heißen wie in
  `animations.json` und laufen durch **dieselben Funktionen** (`workPhase`, `distancePhase`, `timePhase` in
  `game/anim.h`): die Mühle dreht mit `Building::progress`, die Karrenräder mit der zurückgelegten Strecke. Kein neuer
  Zustand — Pause, Tempo 4 und „Rohstoff fehlt" stimmen von selbst, wie bei den Sprite-Animationen.
- **Zuordnung über den Schlüssel:** Def-ID, `tier:<stufe>`, `ship:<id>`, `unit:cart`, `unit:walker`, `tree`; Varianten
  als `<id>#2`, `<id>#3` … (vier Läufer, drei Bäume). Fehlt ein Modell, erscheint ein lila Quader und eine Zeile im
  Log — das Spiel startet trotzdem.

Die Formen sind aus den bisherigen Bildern übernommen: Kontor, Fischer, Mühle, Werft und Anleger aus den 3D-Szenen in
`tools/gen-sprites/gen_rot.py` (dort in Pixeln, 39 px ≈ 1 Tile), der Rest nach Farben und Aufbau der SVGs. Die
Gebäude bleiben damit wiedererkennbar.

### Instancing

Alle Modelle liegen einmal im Speicher (1975 Dreiecke). Je Frame entsteht nur eine Liste
`{Teilnetz, 3×4-Matrix, Tönung, Parteifarbe}`, nach Teilnetz sortiert — **ein Draw-Call je Teilnetz**, egal wie viele
Häuser stehen. Auswahl (aufgehellt), Rohstoff-Treffer (grün) und Ghost (grün/rot, halbtransparent) sind Tönungen der
Instanz: dasselbe Modell, kein Sonderpfad. Ein Rotor ist eine zweite Instanz mit der Matrix
Gebäude × Drehung um den Drehpunkt.

Bäume werden **nicht** instanziert, sondern in die Gelände-Chunks gebacken: je Waldkachel zwei bis drei, Variante,
Drehung, Größe und Grünton aus dem Koordinaten-Hash. Das kostet Speicher (s. u.), aber keinen Draw-Call und keine
Arbeit je Frame.

### Werkzeuge

- **F1 → „Modelle neu laden"** liest `models.json` im laufenden Spiel neu und baut Netze und Chunks neu.
- **`--model-sheet`** stellt alle Modelle in ein Raster statt der Welt; Rotoren laufen frei. Mit `--cam3d` von jeder
  Seite ansehbar — so habe ich jedes Modell geprüft, auch die, die in keiner Demo stehen.
- Das F1-Panel zeigt Modelle, Instanzen und Draw-Calls des Szene-Passes.

## Messwerte

Linux/GCC **Debug**, RTX 5070 Laptop, Vulkan, 2560×1600, MSAA ×4, dieselben Ansichten wie in Devlog 052:

| Szene | | `Prepare` | `Tiles` | dynamisch | Instanzen | Draw-Calls | Gelände |
|---|---|---|---|---|---|---|---|
| Standardkarte, Abstand 70 | vorher | 2,19 ms | 1,47 ms | nicht erfasst | — | — | — |
| | **jetzt** | **1,51 ms** | **0,50 ms** | 12 Vertices | 182 | 34 | 11 Chunks, 2,0 MB |
| 512², `--overview`, Abstand 330 | vorher | 2,29 ms | 1,59 ms | 17 162 Vertices | — | — | 120 Chunks, 2,9 MB |
| | **jetzt** | **1,60 ms** | **0,61 ms** | 8 Vertices | 191 | 57 | 120 Chunks, **7,7 MB** |

Der Aufbau der Welt (`Tiles`) kostet ein Drittel, obwohl die Modelle ein Vielfaches an Dreiecken haben. Der Preis
steht in der letzten Spalte: die Bäume mit Stamm und zwei bis drei Kronen machen das Gelände 2,7-mal so groß.

`worldHash` nach `--demo --skip 6000` unverändert `c48f74944c382ee2`; `neuland_core` kennt jetzt `data/model_defs`,
die Sim liest davon nichts.

## Tests

`tests/test_models3d.cpp`, acht Fälle: Farben (Hex, Palette, Partei), kaputte Teile kosten nur sich selbst (ein
falscher Typ ein Modell, nie die Datei), Decal und Rotor, Parteifarbe als Vertex-Alpha, `Affine` (Drehung um einen
Punkt, Verkettung, gleich `Xform`), Ersatzmodell, Baumvarianten im Chunk. Und der wichtigste gegen die **echte Datei
und die echten Defs**: jede Gebäude-Def, jede Wohnstufe und jedes Schiff hat ein Modell, die Datei lädt ohne eine
einzige Warnung, und jedes Gebäudemodell bleibt in seinem Footprint.

## Stolpersteine

- **Hüllbox eines Rotors.** Die bequeme Kugel um den Drehpunkt ließ das Flügelkreuz der Mühle 0,3 Tiles aus dem
  Footprint ragen und den Karren im Boden versinken — der Footprint-Test schlug an. Ein Rotor zählt jetzt als
  Zylinder: quer zur Achse mit seinem größten Abstand, längs nur mit seiner echten Dicke.
- **Ein Tippfehler darf nicht die Datei kosten.** `j.value("taper", 0.f)` wirft bei `"taper": "viel"`. Der erste
  Entwurf fing das einmal außen ab und verlor damit alle Modelle *nach* dem kaputten. Der Rahmen sitzt jetzt um jedes
  Modell einzeln.
- **Decals und die Reihenfolge der Teile.** Ein `decal` ohne `of` hängt am letzten Quader *davor*. Das Gesims des
  Bürgerhauses ist selbst ein Quader und steht deshalb hinter den Fenstern in der Liste — sonst klebten die Fenster
  am Gesims.
- **Uniform-Slots und Pipelines.** `MeshRenderer` band die opake Pipeline in `begin()` fest und zeichnete die drei
  dynamischen Schichten in einem Rutsch. Mit den Modellen dazwischen (opak vor dem Wasser, Ghosts danach) bestimmt
  jetzt der Aufrufer die Reihenfolge, jeder Draw bindet seine Pipeline selbst (`bind` merkt sich die letzte).

## Abweichungen vom Plan

- Geplant war, zuerst die Spike-Formen 1:1 nach JSON zu übertragen und das Bild vorher/nachher zu vergleichen. Ich habe
  gleich die ausgearbeiteten Modelle geschrieben; die Gegenprobe für das Instancing sind die Lage-Tests (`Affine`
  gegen `Xform::footprint` für alle vier Drehungen) und die Screenshots der Demo.
- Zusätzlich zum Plan: der Baustein `disc` (für Räder) und die umgekehrte Drehrichtung eines Rotors (`"axis": "-z"`).

## Nicht geprüft

- **Maus-Bedienung** (Ghost, Auswahl, Abriss) und der **Knopf „Modelle neu laden"**: beides nur am Code, nicht unter
  der Maus. Der Knopf nimmt denselben Weg wie der Start (`Defs::loadModels`, dann `buildModels3d`).
- **D3D12:** der neue Shader `model.vert` ist als DXIL gebaut, gelaufen ist nur Vulkan.
- Die Drehung der Mühle und der Räder ist am Standbild nicht zu sehen; geprüft sind die Phasenfunktionen (bestehende
  Tests) und die Drehmatrix.

## Wie es weitergeht

1. **Sprite-Pfad entfernen, 3D zum Standard.** Vorher braucht das Bau-Menü Vorschaubilder aus den Modellen (heute
   zeigt es die Gebäude-SVGs) und der D3D12-Weg einen Lauf unter Windows.
2. Interaktion fertig: Auswahl-Kontur, Treffer gegen die Modellform und gegen das Höhenfeld.
3. Licht: Schatten, eventuell Texturen fürs Gelände.
