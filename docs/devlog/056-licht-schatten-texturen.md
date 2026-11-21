# 056 — Licht, Schatten und ein paar Texturen

**Auftrag (2026-11-21):** „Mach weiter mit Licht und Schatten und ein paar Texturen." Der vierte der Punkte, die nach
dem Spike offen waren (Devlog 052: „keine Schatten, keine Texturen").

![Siedlung: die Sonne steht links hinten, Schatten fallen nach rechts vorn; Dächer, Mauern, Pflaster tragen Struktur](img/056-siedlung.png)

![Nah: Quadermauerwerk, Schindeln, Bohlen des Anlegers, Pflaster — und der Schatten des Fahnenmasts auf dem Dach](img/056-nah.png)

Zum Vergleich der Stand davor: [053-modelle-siedlung.png](img/053-modelle-siedlung.png).

## Was entstand

### 1. Schatten

Eine **Schattenkarte**: vor dem Szene-Pass zeichnet die Sonne dieselbe Geometrie noch einmal, parallel projiziert und
nur als Tiefe (`MeshRenderer::beginShadow`, 4096² Texel, 16 Bit). Der Fragment-Shader fragt für jeden Bildpunkt, ob
er von der Sonne aus gesehen hinter etwas liegt (`shaders/shadow.hlsli`).

- **Weich:** neun Vergleiche um den Messpunkt, jeder vom Sampler aus vier Texeln gemittelt.
- **Ausschnitt nach Maß** (`gfx/shadow_fit.h`): die Karte deckt genau das Stück Welt, das im Bild ist — die
  Sichtpyramide der Kamera, exakt beschnitten auf die Schicht zwischen Meeresboden und der Oberkante von allem, was
  steht. Bei der Standardansicht sind das etwa 60 × 60 Tiles, also **71 Texel je Kachel**; flach und weit
  herausgezoomt (Abstand 160, Neigung 22°) noch 9.
- **Ruhig beim Schieben:** der Ausschnitt rastet in Texelschritten ein, seine Größe in ganzen Tiles. Schiebt man die
  Kamera, bleibt das Texelraster an der Welt haften.
- **Was hineingeht:** Gelände samt Bäumen und Straßen, alle Modelle im Bild — und Chunks und Gebäude *neben* dem
  Bild, deren Schatten hineinfällt. Wasser, Overlays und Ghosts werfen keinen Schatten.
- **Wo er endet:** jenseits des 3,2-fachen Kameraabstands blendet er aus; unter 3 Texeln je Kachel (sehr weit
  herausgezoomt) ganz.
- **Wasser:** den Schatten trägt der Meeresboden darunter; die Wasserfläche wird dort nur dunkler und glanzlos.

Gegen Streifen auf den Flächen selbst: die Karte wird mit neigungsabhängigem Tiefenversatz gezeichnet, und der
Messpunkt rückt gut ein Texel entlang der Normale von der Fläche ab.

### 2. Licht

Sonne, Himmel und Boden stehen jetzt in `models.json` unter `light` und werden mit „Modelle neu laden" übernommen.
Die Sonne steht **links hinten** statt hinter der Kamera: in der Standardansicht liegt eine der beiden sichtbaren
Wände im Licht, die andere im Schatten, und die Schatten fallen sichtbar nach rechts vorn.

Der alte Ersatz für Kontaktschatten (Wände werden zum Boden hin dunkler) bleibt, etwas schwächer.

### 3. Texturen

**Keine Bilddateien.** Ein Material ist eine Zeile Zahlen in `models.json`; daraus entsteht beim Laden eine
256²-Graustufenkachel (`gfx/texture_gen.*`). Sechs Muster: `noise` (auch gerichtet: Stroh, Maserung), `bricks`,
`shingles`, `planks`, `cobble`, `rows`. Jede Kachel ist nahtlos, hat den Mittelwert 0,5 und nutzt den vollen Bereich.

**Die Textur moduliert nur.** Die Farbe bleibt beim Teil bzw. bei der Kachel; die Textur multipliziert sie mit
`1 + (t − 0,5) · 2 · strength`. Ein rotes und ein blaues Dach teilen sich dieselben Schindeln.

**Keine Texturkoordinaten im Vertex.** Der Shader leitet die Lage aus Punkt und Flächennormale ab: u läuft
waagerecht, v die Wand oder das Dach hinauf. Mauerwerk liegt dadurch von selbst waagerecht, Schindelreihen laufen die
Dachschräge hinauf, auf jedem Modell, in jeder Drehung. Gerechnet wird in **Modellkoordinaten** — die Textur fährt
mit dem Karren und dreht sich mit dem Mühlenflügel.

Der Vertex trägt dafür vier Byte Material (16 → 20 Byte): Art und Texturschicht. Vier Arten (`gfx/mesh_builder.h`):

| Art | wofür | Lage der Textur |
|---|---|---|
| `kMatAuto` | Modelle | in der Fläche, Modellkoordinaten |
| `kMatPlanar` | Straßen, Brücken | Bodenebene; schließt von Kachel zu Kachel an |
| `kMatSplat` | Boden | vier Schichten (Gras, Sand, Fels, Waldboden), gewichtet |
| `kMatBox` | Bäume im Geländenetz | entlang der nächsten Achse |

**Gelände:** jede Ecke trägt die Gewichte der vier Schichten, gemittelt aus denselben vier Kacheln wie ihre Farbe.
Gras geht damit in Sand über, wie die Farbe es schon tat — keine harte Naht an der Kachelgrenze. Steile Bergflanken
bekommen den Fels von der Seite statt von oben, sonst wäre er dort langgezogen.

**Zuordnung:** `tex` am Teil, oder die Palettenfarbe bringt ihr Material mit (`"wood": {"color": …, "tex": "planks"}`).
Als `["shingles", "plaster"]` trägt die Zweitfarbe (Giebeldreieck, Deckel) das zweite Material. 112 Teile haben eines.

## Datenformat (`assets/defs/models.json`)

```json
"light": { "sun_dir": [-0.62, 0.72, 0.30], "sun": [0.84, 0.77, 0.66], "sky": [0.43, 0.48, 0.58],
           "ground": [0.27, 0.26, 0.30], "shadow": 1.0 },
"materials": {
  "terrain:road": {"pattern": "cobble", "size": 1, "count": 7, "gap": 0.16, "vary": 0.35, "strength": 0.30},
  "shingles":     {"pattern": "shingles", "size": 1, "count": [6, 8], "strength": 0.34}
}
```

- `size`: Tiles je Wiederholung · `count`: Zellen je Wiederholung · `strength`: 0..1 · `gap`, `vary`, `grain`,
  `octaves`, `seed` je nach Muster. Der Kopf der Datei erklärt alle.
- Feste Namen: `terrain:grass`, `terrain:sand`, `terrain:rock`, `terrain:forest` (der Boden), `terrain:road`,
  `terrain:bridge`. Höchstens 31 Materialien. Heute sind es 16.

## Dateien

| Neu | Inhalt |
|---|---|
| `gfx/texture_gen.{h,cpp}` | Muster → Kachel, Atlas mit Verkleinerungsstufen (SDL-frei) |
| `gfx/shadow_fit.h` | Empfänger aus der Kamera, Ausschnitt der Sonne (SDL-frei) |
| `shaders/scene.hlsli`, `shadow.hlsli` | gemeinsamer Uniform-Block; Schattenabfrage |
| `shaders/depth.frag.hlsl` | leerer Shader für den Tiefen-Pass |
| `tests/test_light3d.cpp` | neun Fälle, s. u. |

| Geändert | Inhalt |
|---|---|
| `data/model_defs.*` | `materials`, `light`, `tex` am Teil und in der Palette |
| `gfx/mesh_builder.h` | `MeshVertex::mat`, die vier Arten, `setMaterial` |
| `gfx/mesh_renderer.*` | Schattenkarte + Vergleichs-Sampler, Texturschichten (R8, 2D-Array), zwei Tiefen-Pipelines, größerer Uniform-Block |
| `shaders/mesh.frag.hlsl` | Textur, Schatten, Licht aus Uniforms |
| `shaders/mesh.vert.hlsl`, `model.vert.hlsl` | reichen Material und Texturpunkt durch |
| `shaders/water3d.frag.hlsl` | Schatten auf dem Wasser |
| `game/terrain3d.*` | Gewichte am Boden, Material für Straße, Brücke, Bäume |
| `game/game_render3d.cpp` | Ausschnitt berechnen, Chunks und Gebäude neben dem Bild sammeln, Tiefen-Pass |
| `ui/debug_panel.*` | Schalter „Schatten" / „Texturen", Kennzahlen |
| `cmake/Shaders.cmake` | Abhängigkeit von eingebundenen `.hlsli` |
| `main.cpp` | `--shadows N` (Kantenlänge der Karte, 0 = aus) |

## Tests

Neun neue Fälle in `tests/test_light3d.cpp`, 293 gesamt:

- **Format:** Materialien (feste Schichten vorn, Grenzen, kaputte Einträge kosten nur sich selbst), `tex` am Teil,
  aus der Palette und für die Zweitfarbe, `light` (eine Sonne unter dem Horizont lässt die Vorgabe stehen).
- **Kacheln:** jedes Muster ist deterministisch, im Mittel neutral, nutzt den Bereich aus und ist am Rand nahtlos.
- **Atlas:** Schicht 0 neutral, Stufen bis 1×1, Wiederholung und Stärke je Schicht.
- **Schattenkarte enthält alles:** über 27 Kamerastellungen liegt jeder Bildpunkt in jeder Höhe der Schicht in der
  Karte — und ebenso alles, was von dort Richtung Sonne noch steht.
- **Schieben flimmert nicht:** derselbe Weltpunkt landet nach dem Schieben um eine ganze Zahl Texel versetzt.
- **Gelände:** Mitte einer Kachel ganz ihre Schicht, Ecke zwischen Gras und Strand halb-halb; Straße in der
  Bodenebene, Brückenbohlen quer, Bäume entlang der Achsen.
- **Echte Datei:** lädt ohne Warnung, die sechs festen Namen haben eine Textur, jedes Modell außer den Einheiten
  trägt mindestens ein Material.

Die neuen Fälle laufen auch unter ASan + UBSan (`linux-gcc-asan`) ohne Befund. `worldHash` nach `--demo --skip 6000`
unverändert `c48f74944c382ee2`; die Sim ist nicht berührt.

## Messwerte

Standardansicht der Demo, 2560 × 1600, RTX 5070 Laptop (Vulkan), Debug-Build:

| | ohne Schatten (`--shadows 0`) | mit (4096) |
|---|---|---|
| Draw-Calls der Szene | 26 | 50 |
| `Prepare` | 1,23 ms | 1,34 ms |
| Chunks gebaut | 5 | 6 (einer nur für den Schatten) |

- **Speicher:** Schattenkarte 32 MB (4096², 16 Bit). Texturschichten: 17 × 256² mit Stufen, rund 1,5 MB. Netze: +25 %
  je Vertex (16 → 20 Byte).
- **Bildrate: keine belastbare Zahl.** Ohne VSync zeigte das F1-Panel für dieselbe Einstellung in zwei Läufen 330 und
  646 fps; die Unterschiede zwischen 4096, 2048 und „aus" lagen innerhalb dieser Streuung. In keinem Lauf lag sie
  unter 250 fps. Wer es eng hat: `--shadows 2048` (weicher, ein Viertel der Fläche) oder `--shadows 0`.

## Stolpersteine

- **Der erste Schatten war unsichtbar.** Die Karte stimmte — aber die Sonne stand im selben Quadranten wie die
  Kamera, die Schatten fielen hinter die Gebäude. Aufgefallen erst, als ich die Schattenabfrage direkt als Farbe
  ausgab. Die Sonne steht jetzt links hinten.
- **Textur aus der Normale geht nur nah am Ursprung.** Die Normale kommt aus Bildschirm-Ableitungen der Position.
  In Weltkoordinaten bei x = 500 ist sie auf etwa ein halbes Grad genau; für Licht reicht das, als Achse einer Textur
  läge der Fehler bei mehreren Tiles. Deshalb rechnen Modelle in Modellkoordinaten, der Boden in der Bodenebene und
  die eingebackenen Bäume entlang fester Achsen (`kMatBox`). Das ist vor dem ersten Bild am Rechenweg aufgefallen,
  nicht im Bild.
- **Texturabfragen in Verzweigungen** brauchen ihre Ableitungen von außen (`SampleGrad`), sonst ist die
  Verkleinerungsstufe an Dreieckskanten undefiniert.
- **Der Naht-Test war zu streng.** Bei Mustern aus Zellen ist der Rand eine Fuge wie jede andere und darf zufällig
  die kräftigste sein. Er lässt jetzt einen kleinen Zuschlag zu.

## Nicht geprüft

- **D3D12.** Weiterhin nie gelaufen, und dieser Schritt bringt genau die Dinge mit, die zwischen den Backends
  auseinanderlaufen können: ein Pass ohne Farbziel, eine Tiefentextur, die auch gelesen wird, ein vergleichender
  Sampler, ein 2D-Array in R8 mit Stufen bis 1×1. `--shadows 0` umgeht nur den Pass, nicht die Textur.
- **MSVC-Build** (`/W4 /WX`).
- **Ruhe der Schatten in Bewegung.** Das Einrasten ist getestet; gesehen habe ich nur Standbilder. Beim Drehen und
  Zoomen ändert sich der Ausschnitt stetig — dort können Kanten leicht wandern.
- **Brücke aus der Nähe** (Bohlen quer) und **Bergflanken aus der Nähe**: im Bild nur aus der Ferne.
- **Schwächere Grafikkarten**, insbesondere die integrierte (`--lowpower`).
- **Maus-Bedienung** wie bisher; die Schalter im F1-Panel habe ich nicht angeklickt.
