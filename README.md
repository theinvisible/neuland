# anno-poc

Anno-1602-artiger Proof-of-Concept mit eigener Engine. C++20, SDL3 + SDL_GPU (Vulkan/D3D12),
alle Sprites als SVG (Laufzeit-Rasterisierung in Atlanten), Windows + Linux, Single Binary.

## Build

Alle Dependencies kommen per CMake FetchContent (SDL3, Dear ImGui, plutosvg, nlohmann/json, doctest, stb).
Erster Build zieht ~150 MB und dauert ein paar Minuten.

```
# Windows (MSVC 2022, CMake/Ninja aus CLion)
tools\build-win.cmd            # debug
tools\build-win.cmd release

# Linux
sudo apt install build-essential ninja-build libx11-dev libxext-dev libwayland-dev libxkbcommon-dev \
     libegl-dev libdrm-dev libgbm-dev libasound2-dev libpulse-dev libvulkan-dev
cmake --preset linux-gcc-debug && cmake --build --preset linux-gcc-debug && ctest --preset linux-gcc-debug
```

Binaries landen in `build/<preset>/bin/`.

Sanitizer (Linux, Devlog 047): `linux-gcc-asan` (ASan+UBSan, ganzes Spiel), `linux-clang-asan` (dasselbe mit clang),
`linux-gcc-tsan` (ThreadSanitizer, `sim_tests` + `sim_headless`) und `linux-gcc-tsan-game` (das Spiel unter TSan —
**nur** auf dem Mesa-Treiber lauffähig, `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/intel_icd.json`; der NVIDIA-Treiber
lässt die TSan-Laufzeit abstürzen). Suppressions für fremden Code liegen in `tools/sanitizers/`:
`LSAN_OPTIONS=suppressions=tools/sanitizers/lsan.supp`, `TSAN_OPTIONS=suppressions=tools/sanitizers/tsan.supp`.
Zeitbudgets in `sim_tests` sind unter einem Sanitizer um Faktor 10 gelockert (`kTimeBudgetScale`).

### Weitergabe (Testpaket)

Alles ist statisch gelinkt — SDL3, Dear ImGui, plutosvg **und** die Visual-C++-Laufzeit
(`CMAKE_MSVC_RUNTIME_LIBRARY` = `/MT` bzw. `/MTd`, gesetzt im `if(MSVC)`-Block der `CMakeLists.txt`,
zwingend **vor** `include(cmake/Deps.cmake)`, sonst bekommen die FetchContent-Targets eine andere
Runtime als `anno` → `LNK2038`). Neben `anno.exe` liegt keine einzige DLL, und der Zielrechner
braucht kein VC++-Redistributable.

Eigenständig ist die Exe damit trotzdem nicht: `paths::init` (`src/platform/paths.cpp`) sucht
`assets/` neben der Exe und fällt sonst auf den einkompilierten `ANNO_SOURCE_DIR` zurück — auf einem
fremden Rechner findet sie dort nichts. Das `dist`-Target packt beides zusammen:

```
cmake --build --preset windows-msvc-dist   # -> build/windows-msvc-release/dist/anno-0.1.0-win64.zip
cmake --build --preset linux-gcc-dist      # -> .../anno-0.1.0-linux64.zip
```

Im ZIP: `anno.exe`, `assets/`, `shaders/compiled/` und ein `LIESMICH.txt` für den Tester (Vorlage
`cmake/LIESMICH.txt.in` — Steuerung, `%APPDATA%\anno-poc\`, und der Hinweis auf **Smart App Control**,
das unsignierte EXEs unter Windows 11 hart blockiert). Das PDB bleibt bewusst draußen (61 MB gegen
8 MB Exe).

Die Assets werden **nicht** nach `bin/` kopiert: sobald dort ein `assets/` liegt, gewinnt es gegen den
Source-Tree und Änderungen an SVGs oder Defs wirken erst nach dem nächsten Build. `dist` staged
deshalb in `build/<preset>/dist/` und hängt nicht an ALL.

### sim_headless (Balancing-CLI, ohne SDL)

```
bin\sim_headless [--minutes 10 | --ticks N] [--scenario assets/scenarios/demo.json | --no-scenario]
                 [--map assets/defs/islands_512.json] [--map-size WxH]
                 [--csv out.csv] [--every 100] [--defs <dir>] [--list] [--report] [--fill-roads] [--sail X,Y] [--save f.sav] [--load f.sav] [--quiet]
                 [--human-island N] [--opponent N[:easy|normal|hard]]... [--ai-profile <id>] [--report-all] [--csv-all out.csv] [--ai-timing]
                 [--village N[:profil]]... [--no-villages] [--no-rivers]
```

Seit M21 setzt `--village N[:profil]` Eingeborenendörfer statt der Dörfer der Karte (`islands*.json` `village`), `--no-villages`
lässt sie weg (Kontrollkarte ohne Handel). Die Endtabelle zeigt je Dorf Vorrat und angeschlossene Parteien, „Handel gesamt"
und je Schiff die Route mit allen Stops.
`--no-rivers` (Devlog 029) lässt die Flüsse der Karte weg — die Kontrollkarte, die alle Referenzhashes bis M21 reproduziert;
der Report zählt je Insel Fluss-Tiles und Brücken.

Seit M20 setzt `--human-island`/`--opponent` die Partie (Startinsel, Gegner je Insel mit Preset; ersetzt `ai.json`
`opponents`), `--ai-profile` gibt allen Gegnern ohne eigenes Preset eines. `--report-all` druckt je Spielminute eine Zeile je
wirtschaftender Partei (Spalte `P`), `--csv-all` je (Insel, Partei mit Kontor) eine Zeile mit Spalte `player` (das alte
`--csv` bleibt für Vergleiche unverändert), `--ai-timing` lässt die Parteien getrennt planen wie im Spiel und misst die
Denkzeit je Partei (bitgleich zum normalen Lauf). Die Endtabelle zeigt je KI Profil, See-Phase und Zähler.

Seit M18 endet jeder Lauf mit einem Zählerblock (`sim/stats.h`: `roadReach`/`roadPath`-Aufrufe, Wasser-A*-Knoten,
Kandidaten-Scans der Logistik), dem teuersten einzelnen Tick, dem Peak Working Set und seit M19 den belegten
`Building`-Slots, Straßen-Tiles, `sizeof(Tile)`/`sizeof(Building)` sowie bei `--save` der Dateigröße. `--fill-roads` macht
nach Tick 1 jedes freie Land-Tile der Startinsel zur eigenen Straße (Stresskarte für die Straßen-Läufe; das Verhalten
ändert sich bewusst, verglichen wird vorher/nachher mit demselben Schalter). `--map` lädt eine andere
Inseldefinition (gleiche übrigen Defs), `--map-size` überschreibt nur die Kartengröße (Inselzentren sind relativ).
Die 512²-Karte misst man mit `--map assets/defs/islands_512.json --scenario assets/scenarios/demo_512.json`.

Lädt Defs + Karte, setzt Startkontor + Startschiff und das Szenario (Command-Liste), simuliert N Ticks
(600 Ticks = 1 Spielminute) und druckt pro Insel die Lagertabelle, ein Status-Histogramm der Betriebe,
Ticks/s und den `worldHash` (zwei Läufe müssen denselben Hash liefern). `--csv` schreibt alle `--every`
Ticks eine Zeile `tick,island,capacity,money,residents,houses,working,idle,<waren...>` — zum Tunen von
`buildings.json`/`population.json`; `--report` druckt je Spielminute Gold, Bilanz, Einwohner je Stufe, Häuser und aktive
Betriebe. Szenarien: `demo.json` (kompletter Loop mit Handelsroute ab Tick 4500), `start.json` (Startlayout ohne
Zeitleiste), `bis_buerger.json` (Demo ohne Seehandel — bleibt bei Siedlern).
`--sail X,Y` schickt das Startschiff bei Tick 1 dorthin (Land → nächstes Wasser); die Endausgabe zeigt je Schiff
Zustand, Position, Heading, offene Wegpunkte und Laderaum, dazu „erster Buerger bei Tick N" und die Lager aller
besiedelten Inseln. Die Zeitleiste des Szenarios (s. u.) wird pro Tick abgespielt. `--list` listet alle Gebäude mit Handle, Ursprung, Effizienz, Puffer (`in`/`out`; Häuser
`T<Stufe> <Einwohner>E <Vorrat>`) und Status sowie die Karren nach Zustand; die Kopfzeile zeigt Gold, Steuern/Unterhalt
je Minute und die Bevölkerung je Stufe.

## Struktur

| Verzeichnis | Inhalt |
|---|---|
| `src/core` | Typen, Math, Log |
| `src/sim` | Simulation — headless, kein SDL, deterministisch; `snapshot.*` = was die Leser sehen (M13), `ai.*` = Gegner-KI, `layout.*` = Bauplatz-/Strassensuche (M14) |
| `src/data` | JSON-Defs → Structs |
| `src/platform` | App-Loop (reines Rendering, seit M15 ohne Sim-Akkumulator), Fenster, Input, ImGui-Integration |
| `src/gfx` | SDL_GPU-Device, Sprite-Batcher (mit Clip-Stack), Atlas, SVG-Rasterizer (`raster_worker.*`: eigener Thread, SDL-frei, getestet), TTF-Font (stb_truetype) |
| `src/audio` | Ton — SDL-Audio-Stimmen, OGG-Dekoder (stb_vorbis), Musik-Playlist, `soundscape.*` (SDL-frei, getestet) |
| `src/game` | Spiel-Logik über der Sim (BuildMode, Picking, Karren-/Schiff-Renderer, HUD-Aufbau `game_hud.cpp`, Quick-Save/-Load); `sim_host.*` besitzt als **einziger** die lebende Welt und beantwortet, *was* ein Tick ist, `sim_runner.*` *wann* und *auf welchem Thread* (Sim-Thread, Puffer-Ring, KI-Planer-Threads, Command-Journal). Alle anderen lesen einen `sim::Snapshot` |
| `src/ui` | Sprite-HUD (`hud.*` Immediate-Mode-Widgets, `ui_layout.h` Layout-Mathe, `info_model.*` Textmodell), ein ImGui-Debug-Panel hinter F1 |
| `src/data` | JSON-Defs → Structs, `save.*` Spielstand (binärer Container + CBOR) |
| `src/tools` | `sim_headless` (Balancing-CLI) |
| `assets/scenarios` | Siedlungs-Szenarien (JSON) für `--demo` / `sim_headless` |
| `assets/svg` | Sprites (SVG) |
| `assets/defs` | Gebäude, Waren, Bevölkerung, Ton, Animationen, **3D-Modelle** (`models.json`) (JSON) |
| `assets/audio` | Musik, Ambiente-Schleifen, One-Shots (OGG) |
| `src/platform/settings.*` | Spielereinstellungen (`settings.json` im Pref-Pfad), Einstellungen-Fenster |
| `tools/gen-audio` | Erzeugt `assets/audio` mit ACE-Step und Stable Audio 3 (Pinokio) |
| `shaders` | HLSL + kompilierte SPIR-V/DXIL-Blobs (`sprite`/`water`/`outline` für den Sprite-Pfad, `mesh`/`water3d` für `--render3d`) |
| `tests` | doctest Sim-Tests |

### Shader

HLSL in `shaders/` wird per **dxc** nach SPIR-V (Vulkan) und DXIL (D3D12) kompiliert; die Blobs in
`shaders/compiled/` sind eingecheckt, der Build funktioniert also auch ohne dxc. Wird dxc gefunden
(`tools/dxc/bin/x64`, unter Linux `tools/dxc/bin`, `H:\DEV\tools\dxc\bin\x64`, `$VULKAN_SDK/bin` oder `ANNO_DXC_DIR`), kompiliert CMake
bei Änderungen automatisch neu. **Achtung:** der dxc aus dem Windows SDK kann kein SPIR-V — den Release von
[DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler/releases) nehmen.
CMake filtert `Windows Kits`-Pfade aus und macht einen Probe-Compile (`-spirv`); ein untauglicher dxc wird
ignoriert und die eingecheckten Blobs werden benutzt. **Neuer PC:** Release-Zip nach `tools/dxc/` entpacken
(gitignored), sodass `tools/dxc/bin/x64/dxc.exe` existiert.

**Windows 11 Smart App Control** blockiert frisch gebaute, unsignierte EXEs (`anno.exe`, `sim_tests.exe`:
"Eine Anwendungssteuerungsrichtlinie hat diese Datei blockiert", CodeIntegrity-Event 3077). Fuer die
Entwicklung muss SAC aus sein (Windows-Sicherheit → App- & Browsersteuerung → Smart App Control).

### 3D-Modelle (`--render3d`)

Gebäude, Wohnstufen, Schiffe, Karren, Läufer und Bäume des 3D-Renderpfads stehen in **`assets/defs/models.json`**
([Devlog 053](docs/devlog/053-modelle-und-instancing.md)). Der Kopf der Datei erklärt das Format; kurz:

- **Bausteine:** `box`, `gable`, `hip`, `cone`, `quad`, `decal` (Tür/Fenster an einer Wand), `blade`, `disc`.
  Einheiten: 1 = 1 Tile, y nach oben, Gebäude im ungedrehten Footprint.
- **Farben:** `#rrggbb`, ein Name aus `palette`, oder `party` / `party_dark` (Parteifarbe).
- **Rotoren** drehen ein Teilnetz um eine Achse, angetrieben wie die Sprite-Animationen (`work`, `distance`, `time`).
- **Schlüssel:** Def-ID des Gebäudes, `tier:<stufe>`, `ship:<id>`, `unit:cart`, `unit:walker`, `tree`; Varianten als
  `<id>#2`, `<id>#3`, …

Ein neues Gebäude braucht dort einen Eintrag — sonst erscheint ein lila Ersatzquader, und `sim_tests` schlägt an.
Zum Abstimmen: `anno --model-sheet` zeigt alle Modelle, **F1 → „Modelle neu laden"** übernimmt Änderungen ohne Neustart.

### SVG-Sprites

Alle Sprites liegen als SVG unter `assets/svg/<kategorie>/<name>.svg` und werden zur Laufzeit mit plutosvg
in der exakt benötigten Pixelgröße (Zoomstufe × Display-Skalierung) gerastert und in 4096²-Atlanten gepackt.
Rasterisierte Sprites landen im Disk-Cache (`%APPDATA%\anno-poc\atlas\`, Key = Hash(SVG) + Scale).

**Vorwärmen (Devlog 046):** Beim Start werden **alle acht Zoomstufen** vollständig gerastert — die aktive Stufe
und die HUD-Skala blockierend vor dem ersten Frame, der Rest im Hintergrund auf einem Thread-Pool, von der
Startstufe nach außen. Danach ist jeder Zoomwechsel frei, auch der Sprung über mehrere Stufen. Poolgröße:
`--raster-threads N` (0 = automatisch, `min(Kerne − 1, 4)`); `--sync-raster` rastert wie gehabt inline im
Main-Thread als A/B-Referenz. Gemessen auf 16 Kernen: kalter Cache ~0,53 s, warmer ~0,15 s.

**Preis:** Jede Scale-Stufe hält einen eigenen 4096²-Atlas, und der kostet **64 MB CPU-Schattenkopie plus
64 MB GPU-Textur**, unabhängig davon, wie voll er ist. Acht Stufen sind also ~512 + 512 MB; gemessen 631 MB
Working Set / 1234 MB Private Bytes (Release, `--demo`, 160²). Stufen werden nie freigegeben — dieses Dach
wurde vorher ebenso erreicht, nur erst nach einmaligem Durchzoomen. `F1` zeigt Seiten gesamt und MB.

Konvention: Basis-Tile `viewBox="0 0 64 32"`, höhere Sprites erweitern nach oben (Anker = Rauten-Unterkante).
Keine Filter, keine Masken, kein Text — Pfade, Formen, Gradienten, Clip-Paths, Opacity.

Gebäude mit w×h-Footprint (`assets/svg/buildings/`): `viewBox="0 0 (w+h)*32 H"`, **H Vielfaches von 16**
(Zoom×DPI ist ein Vielfaches von 1/16, sonst Rundungsnähte), Boden-Raute bündig unten mit der unteren Ecke bei
`x = w*32`, Anti-Seam 0,75 über den Rand. Der Renderer verankert an der unteren Rauten-Ecke und zeichnet den
Sprite in (w+h) Streifen à 32 Welt-Pixel mit eigener Tiefe (`gfx/iso.h: footprintStripDepth`), damit hohe
Nachbar-Tiles an den Flanken korrekt sortieren. Straßen: `road_base` + Halbarme `road_px/nx/py/ny`
(Nachbarschaft zur Render-Zeit aus `Tile::roadOwner` — Straßen sind seit M19 Boden in der Kachelschleife, keine
Gebäude). Gebäude-Definitionen liegen in `assets/defs/buildings.json`
(`sprite` = Sprite-Name; Anzeigenamen dürfen seit M8 Umlaute enthalten — das HUD rendert Inter, das ImGui-Debug-Panel
faltet sie per `asciiFold`).

**Kartendrehung (Devlog 034):** Die Ansicht dreht in 90°-Schritten (`Q`/`E`). Bei `r = 0` zeigt der Sprite die Welt-Flächen
**+x** (rechte Wand, Bildschirm rechts-unten) und **+y** (linke Wand, links-unten); `r = 1` zeigt +y rechts und −x links,
`r = 2` zeigt −x/−y, `r = 3` zeigt −y rechts und +x links. Ein Gebäude-Sprite darf dafür Varianten
`<name>_r1.svg`, `_r2.svg`, `_r3.svg` neben sich haben (gleiche viewBox; bei ungerader Drehung ist der Footprint transponiert,
die untere Rauten-Ecke liegt dann bei `x = h*32`). Fehlt eine Variante, springt der Rückfall ein: 180° zeichnet den Basis-Sprite,
90°/270° zeichnen ihn **horizontal gespiegelt** — die gespiegelte Basis hat ihre untere Ecke genau bei `h*32`, passt also ohne
Anker-Sonderfall (`gfx/footprint_draw.h`, `mirror`). Für Kontor, Fischer, Mühle, Werft und Anleger liegen alle vier Ansichten vor;
sie kommen aus `tools/gen-sprites/gen_rot.py` (3D-Beschreibung in Footprint-Koordinaten, `py tools/gen-sprites/gen_rot.py`
schreibt alle 20 Dateien). Richtungs-Sets ohne eigene Dateien werden nur umindiziert: Straßenarme und Küstenschaum
(`px/nx/py/ny`), Schiffe (`_0.._7`), Karren und Läufer (`_0.._3`, s. u.); flache Kacheln, Wald und Berg sind
drehungsinvariant.

### Animationen (Devlog 045)

Eine Bildfolge braucht keinen Code, nur Dateien — `gfx::SpriteLibrary` scannt `assets/svg` rekursiv, die
Namenskonvention **ist** die Registrierung:

```
<name>[_<dir>][_a<frame>][_r<rot>].svg
```

| Achse | Bedeutung | Rückfall, wenn sie fehlt |
|---|---|---|
| `_<dir>` | Blickrichtung, Index = **View**-Richtung nach `gfx::ViewRot::heading4` (0..3, `0 = +x`, dann im Uhrzeigersinn) bzw. `heading8` (Schiffe) | richtungsloses Sprite |
| `_a<frame>` | Animationsbild 1..N; **Bild 0 ist die Datei ohne Suffix**, gesucht wird bis zur ersten Lücke | Bildfolge der Länge 1 = statischer Sprite wie bisher |
| `_r<rot>` | Kartendrehungs-Variante (s. o.) | 180° = Basis, 90°/270° = gespiegelt |

Die drei Achsen sind orthogonal und komponieren: `units/cart_2_a3.svg`, `buildings/mill_a3_r1.svg`. **Achtung:**
richtungsabhängige Sprites und Billboards bekommen den Spiegel-Rückfall der Kartendrehung *nicht* — sonst würden
sie bei `r = 1/3` zusätzlich umgedreht, obwohl der Richtungsindex die Drehung schon abbildet (`gfx::findClip`,
Parameter `rotated`).

Zwei Platzierungen teilen sich diesen Kern:

- **Frame-Swap** ersetzt das Basis-Sprite. Alle Bilder einer Folge müssen dieselbe viewBox haben, sonst driften
  Streifenbreite, Culling, Icon-Position und Treffertest. Heute: Karren und Läufer
  (`units/cart_0..3[_a1..a3]`, `walker_0..3[_a1..a3]`, aus `tools/gen-sprites/gen_units.py`).
- **Overlay** zeichnet ein zusätzliches, **mittenverankertes** Sprite über einem Gebäude — anders als alle
  anderen Sprites hängt es nicht an der Rauten-Unterkante. Kantenlänge Vielfaches von 16, keine Boden-Raute,
  keine `_r`-Varianten (es steht in jeder Ansicht frontal). Heute: die Mühlenflügel
  (`buildings/mill_sails[_a1..a7].svg`, 80×80, acht Bilder auf eine **Vierteldrehung**, weil das Kreuz
  4-zählig symmetrisch ist).

Ein Gebäude, dessen Bild ohne sein Overlay unvollständig aussähe, legt ein statisches `<sprite>_icon.svg` daneben
— das zeigt die Bau-Menü-Kachel (`buildings/mill_icon.svg`).

Tempo und Ankerpunkte stehen in `assets/defs/animations.json`, nicht im Code:

```json
{ "units":     { "cart": { "dirs": 4, "drive": "distance", "period": 0.5 } },
  "buildings": [ { "id": "mill",
                   "overlay": { "sprite": "buildings/mill_sails", "drive": "work",
                                "cycles": 20, "anchor": [1.125, 1.125, 40] } } ] }
```

Drei Antriebe, alle **zustandslos** (die Phase ist eine Funktion des Snapshots, keine Variable — deshalb kann
eine Animation den `worldHash` nicht erreichen):

| `drive` | Phase aus | Tempo | Verhalten |
|---|---|---|---|
| `work` | `Building::progress` | `cycles` = Umläufe je Produktionszyklus (ganzzahlig ⇒ nahtloser Wrap) | steht still, wenn nicht gearbeitet wird; folgt Effizienz und Spieltempo |
| `distance` | zurückgelegte Strecke der Einheit | `period` = Tiles je Umlauf | friert bei Pause ein, unabhängig von Bildrate und Geschwindigkeit |
| `time` | `Game::realTime_` + Versatz je Objekt | `period` = Sekunden je Umlauf | läuft immer (für Deko wie Rauch und Flaggen) |

`anchor` ist `[fx, fy, z]`: Footprint-Koordinaten plus Höhe in Welt-Pixeln — dieselbe Beschreibung, die
`gen_rot.py` für sein `billboard()` benutzt. Dadurch wandert der Anker bei Karten- und Gebäudedrehung von
selbst mit.

Sprites erzeugen: `py tools/gen-sprites/gen_units.py` (Karren und Läufer, `--only cart`) bzw.
`py tools/gen-sprites/gen_rot.py` (Gebäude, Overlays und Icons, `--only mill mill_sails mill_icon`).

### HUD-Grafik & Font

`assets/svg/ui/`: 9-Slice-Rahmen `panel` (48×48, Rand 12), `panel_inset` (24×24, Rand 6), `button` (32×32, Rand 8),
`pixel` (4×4 weiß, Füllungen per Tint), `slider_knob`, Icons 24×24 (`icon_coin`, `icon_people`, `icon_clock`,
`icon_pause`, `icon_play`, `icon_save`, `icon_load`, `icon_close`, `icon_tab_*`). `assets/svg/goods/<id>.svg` (32×32)
ist das Waren-Icon (fehlt es, steht nur der Name). UI-SVGs sind in logischen Pixeln gezeichnet und werden mit der
HUD-Skalierung gerastert. Schrift: `assets/fonts/Inter-Regular.ttf` (SIL Open Font License, `OFL-Inter.txt`), per
stb_truetype in einen eigenen 1024²-Glyph-Atlas gerastert (12/14/18 logische px × Skalierung).

### Ton (`assets/audio`, `assets/defs/audio.json`)

Alle Klänge sind **OGG Vorbis**, dekodiert mit `stb_vorbis` (kommt mit dem `stb`-Target, keine neue Dependency).
Gemischt wird nicht selbst: jede Stimme ist ein eigener `SDL_AudioStream` an einem Logical Device — SDL mischt,
rechnet die Samplerate um und regelt den Pegel je Stimme. Nachgefüllt wird einmal pro Frame aus dem Main-Thread,
kein Callback, kein Thread.

| Ordner | Inhalt | Format |
|---|---|---|
| `music/` | Titel der Playlist, **gestreamt** (voll dekodiert wären es ~50 MB je Titel) | 48 kHz stereo |
| `amb/` | Ambiente-Schleifen (Terrain-Betten und Gebäude-Punktquellen) | 44,1 kHz, Betten stereo, Punktquellen mono |
| `sfx/` | One-Shots (Bauen, Abriss, Fehler, Aufstieg), komplett im Speicher | 44,1 kHz mono, Fanfare 48 kHz stereo |

**Schleifen müssen nahtlos sein.** `tools/gen-audio/post.py` erledigt das per *Loop-Fold*: aus einem Clip der Länge
`T` mit Crossfade `X` wird `concat(acrossfade(tail[T-X..T], head[0..X]), body[X..T-X])` — das Ergebnis ist `T-X` lang
und blendet sein Ende in seinen eigenen Anfang. Punktquellen bleiben **mono**, weil sie zur Laufzeit geschwenkt
werden (Stereo-Dateien lassen sich nicht mehr panoramieren).

`assets/defs/audio.json` hält alles Einstellbare: Playlist mit Überblendzeit und Pausenlänge, Vorgabe-Lautstärken
und die Ambiente-Layer. Jeder Layer wird zu genau einer Schleifen-Stimme und zieht seinen Pegel aus einer von vier
Quellen:

| `source` | Rohwert | Beispiel |
|---|---|---|
| `terrain` | Anteil der sichtbaren Kacheln mit den genannten Terrains | `sea`, `coast`, `forest`, `grass` |
| `residents` | Summe der Einwohner sichtbarer Wohnhäuser | `town` |
| `buildings` | sichtbare Gebäude der genannten Typen, nach Abstand gewichtet | `woodcutter`, `mill`, `weaver` … |
| `ships` | sichtbare **fahrende** Schiffe | `ship` |

Der Rohwert läuft durch `curve` (`min` = ab hier hörbar, `max` = ab hier voll, `exp` < 1 lässt den Layer früher
aufgehen) und wird mit `gain` skaliert — `gain` ist damit auch der Höchstpegel des Layers. Die Flächenbetten
(`sea`, `coast`, `forest`, `grass`, `town`, `harbor`) liegen bewusst unter den Arbeitsgeräuschen und deutlich
unter der Musik: sie sollen tragen, nicht auffallen. Punktquellen bekommen
zusätzlich `radius` (Abstandsabfall in Kacheln) und werden entlang der Iso-Achse `(tx − ty)` geschwenkt.
`requireWorking: false` schaltet die Bedingung „das Gebäude produziert gerade" ab (nötig fürs Kontor, das keine
Produktion hat).

Ein Gebäude klingt nur, wenn es tatsächlich arbeitet (`sim::WorkStatus::Working`) — ein Holzfäller ohne Wald oder
ohne Straßenanschluss verstummt, das ist gratis akustisches Feedback. Unterhalb `buildingMinZoom` schweigen alle
Gebäude-Layer, die Terrain-Betten bleiben. Alle Pegel gleiten mit `slewPerSecond` auf ihr Ziel zu, damit Scrollen
überblendet statt zu knacken.

**Der Zoom bestimmt den Gesamtpegel des Ambientes** (`zoomVolume`): ganz herausgezoomt ist die Welt leise, beim
Hineinzoomen wird sie voll. `minVolume` gilt bei `minZoom` und darunter, ab `maxZoom` ist voller Pegel; dazwischen
läuft es über dieselbe Kurvenform wie die Layer (`exp`). Mit den Vorgaben (20 % bei 0,5×, voll ab 2×) ergibt das
über die acht Zoomstufen 20 / 33 / 47 / 60 / 73 / 100 / 100 / 100 %. **Nur das Ambiente** ist betroffen — Musik und
die Rückmeldungs-Klänge unter `sfx` (Bauen, Abriss, Fehler, Aufstieg) bleiben immer gleich laut, sonst wäre die
Rückmeldung ausgerechnet in der Übersicht nicht mehr zu hören. Da die Pegel ohnehin durch `slew()` laufen, blendet
ein Zoomwechsel über, statt zu springen. Das Debug-Panel (`F1`) zeigt den aktuellen Faktor als „Zoom-Pegel".

`src/audio/soundscape.*` (Blick → Ziel-Pegel) enthält **kein SDL** und wird wie `src/ui/info_model.cpp` zusätzlich in
`sim_tests` mitkompiliert und headless geprüft. Die Sim wird dabei nur gelesen — der `worldHash` ändert sich nicht.

#### Assets erzeugen (`tools/gen-audio`)

Die Klänge entstehen lokal unter Pinokio aus **zwei** Apps — je Clip wählt das Feld `backend` in `clips.json`:

| `backend` | App | Modell | wofür |
|---|---|---|---|
| `acestep` | ACE-Step UI | ACE-Step 1.5 turbo | die 4 Titel und die Aufstiegs-Fanfare |
| `sa3` | Stable Audio 3 | `small-sfx` | die 15 Ambiente-Schleifen und die 3 Rückmeldungs-Klänge |

Die beiden Skripte brauchen nur die Python-Standardbibliothek plus `ffmpeg` mit `libvorbis`; unter Windows liegt
beides bei Pinokio (`H:\pinokio\bin\miniforge\python.exe`, `H:\pinokio\bin\miniforge\Library\bin\ffmpeg.exe`).

```
# In Pinokio starten: ACE-Step UI  bzw.  Stable Audio 3 -> "Start Small SFX"
python tools\gen-audio\gen.py --backend acestep  # -> tools/gen-audio/raw/*.wav
python tools\gen-audio\gen.py --backend sa3
python tools\gen-audio\post.py --force           # -> assets/audio/**/*.ogg

python tools\gen-audio\gen.py --only wrk_mill --seed 4711 --force   # einen Clip neu würfeln
python tools\gen-audio\post.py --only wrk_mill --force
```

Stable Audio hängt fest auf `127.0.0.1:7860`; ACE-Steps API-Port vergibt Pinokio dynamisch, `gen.py` sucht ihn
über `/v1/models` ab (`--acestep-url` überschreibt das). Die Argumentliste für Stable Audio wird nicht hart
verdrahtet, sondern aus `/gradio_api/info` aufgebaut und über Parameternamen überschrieben — plus der versteckten
`gr.State`-Eingänge, die nur `/config` kennt.

`tools/gen-audio/clips.json` beschreibt jeden Clip (Prompt, Dauer, fester Seed, Backend, Samplerate, Kanäle,
Crossfade, OGG-Qualität) — damit ist die ganze Tonspur reproduzierbar. `raw/` ist gitignoriert, nur die fertigen
OGGs liegen im Repo.

Nach dem Kodieren misst `post.py` den Spitzenwert der fertigen Datei und zieht sie nötigenfalls einmal unter
−1 dBFS. Das ist keine Kosmetik: libvorbis schießt bei transientem Mono-Material bis zu 3,4 dB über den
Eingangspegel hinaus, und die Schleifen und One-Shots gehen im Spiel durch `stb_vorbis_decode_filename()`, also
durch int16 — alles über Vollaussteuerung würde dort hart abgeschnitten.

**Lizenzen.** ACE-Step 1.5 steht unter der MIT-Lizenz, ohne Auflagen. Stable Audio 3 Small SFX steht unter der
[Stability AI Community License](https://stability.ai/community-license-agreement): die Ausgaben gehören dem
Erzeuger, kommerziell frei bis 1 Mio. USD Jahresumsatz, beim Vertrieb ist ein Hinweis gefordert —
**Powered by Stability AI**. Einzelheiten in [`assets/audio/LICENSE-audio.md`](assets/audio/LICENSE-audio.md).

### Gebäude-Definitionen (`assets/defs/buildings.json`)

| Feld | Bedeutung |
|---|---|
| `footprint [w,h]`, `sprite`, `category`, `name` | Grundfläche, Sprite-Name, Baumenü-Kategorie, Anzeigename |
| `terrain [...]` | bebaubares Terrain (Default `grass`, `beach`; Namen `deep_water`, `water`, `beach`, `grass`, `forest`, `mountain`, `river`) · `coast: true` = braucht Wasser-Nachbar (Fluss zählt nicht). Wald zählt als Gras und wird beim Setzen gerodet (Devlog 027) |
| `bridge { money, <ware>: n }` | nur an der Straße (`road`): die Straße darf auf `river` und kostet dort diese Brückenkosten statt `cost` (Devlog 029); Ufer-Regel `hasBank` |
| `fertility "grain"` | Insel muss diese Fruchtbarkeit haben |
| `hub: true`, `radius`, `storage` | Kontor/Markthaus: `radius` ist **Bau- und Anbindungsradius** (Chebyshev, Footprint zu Footprint) — gebaut werden darf nur im Radius eines Hubs derselben Insel, auch Straßen und Markthäuser (der Bauradius wächst also nur über weitere Markthäuser); `storage` addiert Lagerkapazität je Ware |
| `resource { terrain [...], buildings [...], radius, tiles }` | Effizienz: Anzahl passender Tiles im Radius ÷ `tiles` (geclampt 1–100 %; 0 Tiles = „Kein Rohstoff"); zählen Terrain (Holzfäller: 20 Wald-Tiles in r3, Fischer: 12 Wasser-Tiles in r3) **oder** lebende Gebäude der genannten Defs (Getreidefarm: 12 `field_grain` in r3, Schaffarm: 12 `pasture`). Wird pro Tick neu berechnet |
| `field: true`, `for: "<hof>"` | Feld/Weide: flaches 1×1-Nutztile ohne Produktion, nur im `resource`-Radius eines lebenden Hofs der Def `for` baubar („kein passender Betrieb im Radius"); im Szenario ohne Abstand/Straße |
| `production { input {ware: n}, output "ware", outputAmount, cycleTicks }` | ein Zyklus = `cycleTicks` Ticks (0,1 s); Inputs kommen am Zyklusstart aus dem eigenen Eingangspuffer (max. 2 Inputs), Output geht am Ende in den eigenen Ausgangspuffer (voll ⇒ „Lager voll") |
| `carts`, `buffer`, `inputBuffer`, `fetchRadius` | Logistik pro Def: Karren (Kontor 2, Markthaus 2, Verarbeiter Default 1), Ausgangspuffer, Eingangspuffer je Input, Abhol-Radius des Verarbeiters. Globale Defaults im Top-level-Block `logistics { cartSpeed (Tiles/s), cartCapacity, outputBuffer, inputBuffer, fetchRadius, retryTicks }` |
| `cost { money, <ware>: n }` | Baukosten: Geld wird beim Setzen abgezogen (darf negativ werden), Waren müssen im Insel-Lager liegen („Material fehlt") |
| `residence: true`, `upkeep` | Wohnhaus (Stufen aus `population.json`, Einwohner-Karren) · Unterhalt in Gold/min |
| `kontor`, `pier`, `indestructible`, `buildable`, `road` | Flags (`pier`: Anleger — Schiffe docken im Abstand ≤ 1 an; `road`: Straße — seit M19 keine Gebäude-Instanz, sondern `Tile::roadOwner`; die Def trägt nur Kosten, Terrain, Sprite, Kategorie, alles andere — Footprint ≠ 1×1, Produktion, Karren, Unterhalt, Hub … — wird beim Laden mit Warnung verworfen) |

### Schiffe (`assets/defs/ships.json`)

| Feld | Bedeutung |
|---|---|
| `nav { coastPenalty }` | Kostenfaktor für Wasser-Tiles neben Land/Kartenrand in der Pfadsuche (3 = Schiff hält sich in offenem Wasser, enge Kanäle bleiben befahrbar) |
| `nav { maxNodes, waterSearchRadius }` | M18: Knotengrenze je A\*-Suche (danach „kein Seeweg" statt Vollsuche über den Ozean; 160² braucht max. ~1 500, 512² ~7 300) und Ringe der Suche nach dem nächsten Wasser-Tile um ein Landziel |
| `ships[] { id, name, sprite, speed, turnTicks, holdSlots, slotCapacity }` | Schiffstyp: Sprite-Präfix (`units/ship` → `ship_0..7` je Heading), Tempo in Tiles/s, Ticks je 45°-Drehschritt, Laderaum (ab M7) |

Das Startschiff (erster Typ) liegt am Anleger des Kontors (`Docked`). `MoveShip` plant per A\* (8 Richtungen, kein
Eckenschneiden) einen Wegpunktpfad; Ziel auf Land ⇒ nächstes Wasser-Tile, eigenes Tile ⇒ Stopp. Position ist
Festkomma (1/1000 Tile), das Rendering interpoliert zwischen den Ticks; am Ziel neben einem Anleger ⇒ `Docked`.

**Seehandel (M7):** Am Anleger einer Insel mit Kontor lädt `Transfer{ship, good, ±amount}` zwischen Insel-Lager und
Laderaum um (`holdSlots` Slots × `slotCapacity`; eine Ware darf mehrere Slots belegen; begrenzt durch Bestand, Platz
und Lagerkapazität, der Rest verfällt). **Kontor gründen** (`FoundKontor{ship, origin}`): Schiff liegt im
`nav.foundRadius` vor einer unbesiedelten Insel, das Kontor-`cost` (`buildings.json`: 500 Gold, 20 Holz, 5 Werkzeug)
ist an Bord ⇒ Kontor + Anleger entstehen, die Insel bekommt ein eigenes Lager (leer — Baumaterial kommt per Schiff).
Insel B (Suedgold) hat die Fruchtbarkeiten Tabak/Zuckerrohr: `farm_tobacco`/`field_tobacco`, `farm_sugar`/`field_sugar`,
`distillery` (Zuckerrohr → Alkohol) — Siedler brauchen Alkohol **oder** Tabak für den Aufstieg zum Bürger.
Insel C (Ostwacht) hat wie Nordland Getreide/Wolle und ist seit M14 die Heimat des KI-Gegners der Default-Partie
(`assets/defs/ai.json`, Feld `opponents`). Seit M20 hat die KI ein Startschiff und einen See-Automaten: fehlt der
höchsten bewohnten Stufe eine Aufstiegsware, die auf keiner eigenen Insel herstellbar ist, lädt sie Holz und Werkzeug,
gründet ein Kontor auf einer Insel mit neuen Fruchtbarkeiten (Südgold), baut dort über die `where: colony`-Regeln und
setzt eine Handelsroute — und erreicht Bürger. Ihr **Profil** (Wirtschaft/Expansion/Kampf, Stufen 1..3) kommt aus dem
Hauptmenü oder `--opponent N:preset`; die Zahlen je Stufe stehen in `ai.json` (`economy[]`, `expansion[]`, `presets`);
`build`-Regeln kennen `belowStock`, `minEconomy`, `where` (home/colony) und `needsInputOnIsland`. Bei überlappenden
Baugebieten gehört das Gebiet seit M20 dem, der zuerst da war (ältester Hub). Wald ist seit Devlog 027 **rodbar**: Werkzeug
„Roden" oder einfach darauf bauen (das Tile wird Gras) — nur im eigenen Baugebiet, kostenlos. Die Bauplatzsuche von
Szenario und KI nimmt Wald erst, wenn es ohne ihn keinen Platz gibt; normal/schwer schonen dabei den Wald ihrer
Holzfäller (`ai.json economy[].keepForest`), leicht rodet ihn zu und pflanzt später nach. **Produktionsketten
(Devlog 037):** normal und schwer setzen Kettengebäude (Hof ↔ Mühle, Mühle ↔ Bäckerei, Schaffarm ↔ Weberei, Zuckerfarm ↔
Brennerei) zuerst in Fenstern um den Kettenpartner (`economy[].chainRadii`, normal `[10]` = Karrenradius, schwer `[5, 10]`)
und bewerten den Platz nach dem **Transportweg** (neue Straße plus Straßenweg zum Partner, wie ihn der Karren fährt) statt
nach Kontornähe; leicht (`chainRadii` leer) wählt wie bisher. `sim_headless --list` zeigt je KI-Partei unter „Ketten:",
wie viele Verarbeiter ihren Produzenten direkt erreichen. **Ressourcenfelder (Devlog 041):** Höfe bekommen ihre Felder
gebündelt statt eins je Denkrunde — `economy[].fieldsPerRound` (leicht 2, normal 6, schwer 12) ist ein **eigenes**
Rundenbudget neben `maxCommands`, `fieldTarget` sagt weiter, *bis wohin* gefüllt wird (leicht 60 %). Ein Hof, der neu
entsteht, bringt seine Felder in derselben Runde mit; gelegt werden sie ringweise um den Hof, aber nie auf die acht
Tiles, die ihn direkt berühren — dieser Straßenkragen bleibt für Straße und Karrenweg frei. Mit
`economy[].fieldRoom` (ab normal) schlägt bei der **Hof**-Platzsuche die freie Feldfläche jedes andere Kriterium.

**Flüsse und Brücken (Devlog 029):** Jede Insel hat Flüsse (`islands*.json`: `twoRiversRadius` 25 — große Inseln zwei,
kleine einen; je Insel `rivers` überschreibbar). Sie entspringen einem Berg, laufen 1–2 Tiles breit zur Küste und münden ins
Meer; schiffbar sind sie nicht, als Küste zählen sie nicht, bebaubar nur als **Brücke**: eine Straße über den Fluss ziehen
setzt auf den Flusstiles Brücken (`buildings.json` Straße `bridge {money 40, wood 3}`, Statuszeile „Brücke möglich · …").
Brücken brauchen ein Ufer in Reichweite, lassen sich wie Straßen abreißen, und die Wegsuche von Szenario und KI brückt
erst, wenn es ohne Fluss keinen Weg gibt. Kontore meiden Mündungen im Umkreis von 5 Tiles.

**Handel & Preise (M21):** Auf Suedgold steht ein **Eingeborenendorf** (`assets/defs/trade.json`, Profil `village_south`;
auf der 512er-Karte dazu das Hügeldorf auf Westkap). Es gehört einer neutralen Partei, verkauft und kauft feste Waren
(Limit, Nachwuchs/Verbrauch je Minute) zu **statischen Preisen** (`goods.json` `price`, Ankauf `sellPercent` 50 %). Handel
läuft **nur über Land**: eigenes Kontor auf der Dorfinsel (Koexistenz erlaubt, das Dorfgebiet blockiert nur sein eigenes
Baugebiet) und eine eigene Straße bis an einen der vier Dorfstraßen-Arme. Im Dorfpanel setzt man je Ware einen Auftrag
(„Kaufen bis Lagerstand", „Verkaufen, N behalten", Command `SetTrade`); die eigenen Hub-Karren holen die Ware am Dorf ab
und zahlen beim Aufladen (kein Kredit), die Dorf-Karren holen Verkäufe am Kontor. Die KI (normal/schwer, `ai.json
expansion[].trade`) baut die Anschlussstraße und kauft, was keine eigene Insel herstellt — über dieselben Commands. Die
**Kleine Werft** (`shipyard`, Küste) baut aus 12 Holz + 8 Stoff in 300 s einen Schoner (200 Gold je Auftrag, Command
`BuildShip`); das Material holen ihre Karren, das Schiff läuft am Wasser-Nachbarn vom Stapel.

**Szenario-Zeitleiste** (`assets/scenarios/*.json`, optional `timeline`): Schritte zu festen Sim-Ticks für Schiff 1 —
`{ "tick": N, "sail": { "island": 2 } | { "tile": [x, y] } }`, `"found": { "island": 2 }`, `"load"`/`"unload": { "wood": 40 }`,
`"build": { "island": 2, "roads": true, "buildings": [ ... ] }`. Insel-Ziele werden erst beim Ausführen aufgelöst
(Anleger der Insel; unbesiedelt: prospektiver Anleger neben dem besten Kontor-Platz). `--demo`, `sim_headless` und der
Abnahmetest spielen dieselbe Zeitleiste ab; `demo.json` erreicht den ersten Bürger nach ~10 Spielminuten.

**Bauplatz-Fenster** (M18): `"window": { "x": -10, "y": -8, "w": 21, "h": 19 }` (Default = das alte feste Fenster) legt
fest, wo `buildSettlement` relativ zum Kontor Plätze sucht — auf großen Inseln mit Küsten-Kontor braucht es mehr,
und ein `build`-Schritt darf ein eigenes `window` haben (Kontor B liegt oft an einer anderen Küste). Fällt ein Posten
nicht vollständig, warnt die Sim (`szenario: 'markthaus' nur 0/1 gesetzt …`) statt zu schweigen. `demo_512.json` ist die
Demo für `islands_512.json` (Zeitleiste auf die längere Überfahrt gestreckt).

### Bevölkerung & Geld (`assets/defs/population.json`)

| Feld | Bedeutung |
|---|---|
| `economy { startMoney, moveInTicks, moveOutTicks, advanceTicks, declineTicks, houseBuffer, houseReorder, houseShareStep, walkerSpeed, walkerCapacity, growthMaxTax, stayMaxTax }` | Startgeld; Zuzug/Abwanderung-Intervalle; Ticks bis Auf-/Abstieg; Hausvorrat je Bedarf; Nachbestellschwelle (0 = houseBuffer) und Stufenplan je Insel (0 = aus, siehe Logistik); Tempo/Kapazität der Einwohner; Steuer-Schwellen in % (Zuzug bis `growthMaxTax`, Abwanderung ab `stayMaxTax`+1) |
| `tiers[] { id, name, sprite, maxResidents, taxPerResidentPerMinute, needs[] }` | Stufen (Pioniere → Siedler → Bürger), Sprite je Stufe, Steuer je Einwohner |
| `needs[] { goods [...], perResidentPerMinute, forAdvance }` | Bedarf: Alternativliste (Bürger: Alkohol **oder** Tabak), Verbrauch je Einwohner und Minute, in **Tausendstel-Schritten** geladen (0,008 ist darstellbar, 0,0004 wird zu 0); `forAdvance` zählt nur für den Aufstieg, nicht für die Grundzufriedenheit |

Häuser (`residence: true` in `buildings.json`) haben einen **Einwohner-Karren**, der beim aktiven Kontor/Markthaus
im Radius (Straße nötig) Waren aus dem Insel-Lager holt (`walkerSpeed`, `walkerCapacity`) und im Hausvorrat
(`inStock`, max `houseBuffer`) ablegt — er lädt nur, was dort noch hineinpasst, `houseBuffer` ist also Schwelle
und Obergrenze zugleich (dasselbe gilt für `inputBuffer` der Verarbeiter). Verbrauch läuft pro Tick aus dem Vorrat. Grundbedürfnisse erfüllt und
Steuer ≤ `growthMaxTax` ⇒ Zuzug; ein Grundbedürfnis fehlt oder Steuer > `stayMaxTax` ⇒ Abwanderung; volles Haus mit
**allen** Bedürfnissen für `advanceTicks` ⇒ nächste Stufe (Sprite wechselt, Einwohner bleiben); Grundbedarf
`declineTicks` lang unerfüllt ⇒ eine Stufe zurück. Steuern: `residents × taxPerResidentPerMinute ×
Island::taxRate[tier]` — der Satz gilt **je Stadt/Insel** (Command `SetTax{island, tier, percent}`, HUD-Slider je
Stufe); Unterhalt: `upkeep` (Gold/min) je Gebäude in `buildings.json`; Baukosten beim Setzen (`cost.money` — Geld
darf negativ werden; `cost.<ware>` muss im Insel-Lager liegen, sonst „Material fehlt").

### Logistik (Pull-Modell)

Nichts wird geliefert, alles wird **abgeholt** (`sim/logistics.h`, Karren sind Sim-Zustand und im `worldHash`):

- **Hub-Karren** (Kontor/Markthaus) holen bei Betrieben im Hub-Radius mit Straßenzugang ab — bevorzugt den mit dem
  größten Puffer — und bringen die Ware ins Insel-Lager, solange dort Platz ist. **Verarbeiter haben Vorrang:**
  kann ein Verarbeiter dieser Ware den Betrieb direkt per Straße erreichen, holt der Hub dort erst ab, wenn der
  Puffer des Betriebs voll ist. Die Menge wird beim Losfahren reserviert (kein Doppel-Abholen). Was beim Abladen
  nicht mehr passt, verfällt.
  Führt zum gewählten Betrieb **kein Straßenweg**, geht der Karren zum nächstbesten weiter (Devlog 044) — vorher
  gab er auf und traf, weil die Wahl deterministisch ist, im nächsten Versuch dieselbe: ein einziger
  unerreichbarer Betrieb legte die ganze Abholung eines Hubs still. „Angebunden" schützt davor nicht, denn
  `roadReach` kettet über Hub-Footprints und `roadPath` nicht.
- **Verarbeiter-Karren** (Mühle, Bäckerei, Weberei) holen ihre Inputs direkt beim Produzenten im `fetchRadius`,
  ersatzweise beim Insel-Lager eines aktiven Hubs, in dessen Radius sie stehen — auch dann, wenn ein Produzent
  zwar im Radius liegt, aber **kein Straßenweg** zu ihm führt (Devlog 033).
- Karren fahren mit `cartSpeed` über den Straßenpfad; Entfernung kostet Zeit. Es zählt nur eine **direkte**
  Straßenverbindung — trennt ein Kontor/Markthaus zwei Straßenäste, holt der Hub ab und der Verarbeiter bedient
  sich aus dem Lager. Freie Karren suchen alle `retryTicks` Ticks ein Ziel.
- Ein Betrieb ohne Abholung füllt seinen Puffer (`buffer`) und stoppt („Lager voll"). Abriss löscht Puffer und
  eigene Karren; Karren, die zu einem abgerissenen Ziel unterwegs sind, kehren leer zurück.

**Das Insel-Lager ist geteilt und knapp** — daran hängen alle eigenen Hubs einer Stadt gleichermaßen. Drei Regeln
verteilen es fair auf die Wohnhäuser, statt es zum Wettrennen zu machen (vorher stand ein Haus auf 6/6, während
eines daneben bei 0 abstieg):

- **Anspruch:** Wer losfährt, bucht die Menge, die er nehmen wird; die Auswahl prüft den *freien* Bestand statt
  „ist überhaupt etwas da". Ohne das fahren mehrere Karren auf dieselbe Einheit los und alle bis auf einen kommen
  leer zurück — gemessen 218 Leerfahrten in 30 Spielminuten, danach 0.
- **Rationierung:** Reicht der Bestand nicht für alle Ansprüche, wird beim Beladen aufgeteilt (mindestens 1 je
  Karren) statt „wer zuerst kommt, nimmt alles".
- **Stufenplan je Insel** (`houseShareStep` in `population.json`): Kein Haus läuft dem ärmsten *bedienbaren* Haus
  derselben Stadt um mehr als eine Stufe voraus. Der Wert begrenzt zugleich die Lademenge je Fahrt und ist damit
  ein Durchsatz-Limit — 1 hieße wörtlich „niemand die zweite, bevor nicht jeder die erste hat", würgt aber ferne
  Häuser ab. Ausgenommen sind Aufstiegswaren (`forAdvance`): die gleichmäßig zu streuen hieße, dass gar **kein**
  Haus lange genug welche hält, um aufzusteigen. `houseReorder` ist die Hysterese dazu — erst unter diesem Stand
  wird nachbestellt, sonst fährt der Karren ständig für einzelne Einheiten.

Ein Haus kann im Radius eines Hubs liegen und trotzdem keinen Karrenweg dorthin haben (`roadReach` kettet über
Markthaus-Footprints, `roadPath` nicht). Der Karren geht deshalb zum nächsten Hub weiter und zuletzt zu jedem per
Straße erreichbaren eigenen Hub — der Radius entscheidet, wo gebaut werden darf, der Weg, woher die Ware kommt.
`sim_headless --list` meldet Häuser, die gar keinen Hub erreichen, als „ohne Karrenweg zum Hub".

Bauregel: jede baubare Def braucht einen lebenden **aktiven** Hub derselben Insel, in dessen `radius` der Footprint
liegt (`PlaceError::OutOfReach`, „ausserhalb des Bauradius"); Kontor und Anleger (`buildable: false`) sind
ausgenommen. Aktiv ist das Kontor immer; ein **Markthaus nur, wenn eine Straße es mit dem Kontor verbindet**
(auch über andere angebundene Markthäuser, `sim/roads.h: roadReach -> hubActive`). Ein Markthaus ohne
Straßenanschluss ist inaktiv: kein Bauradius, keine Anbindung, keine Lagerkapazität, Status „Keine Strasse"
(rotes Icon, Panel-Zeile „Strasse zum Kontor: nein").
Ein Produktionsgebäude arbeitet nur, wenn ein aktiver Hub im Radius liegt **und** eine Straße (4er-Nachbar des
Footprints) über das Straßennetz zum Kontor führt — sonst Status „Keine Strasse". Die
Effizienz skaliert den Fortschritt pro Tick (`progress += efficiency`, Zyklus fertig bei
`cycleTicks × 100`). Das Insel-Lager ist ganzzahlig pro Ware (`Island::stock`), Kapazität = Summe
`storage` aller aktiven Hubs der Insel; befüllt wird es ausschließlich von Karren (siehe Logistik).
Das Startpaket je Partei (Holz, Werkzeug, Nahrung) steht seit M20 in `assets/defs/population.json`
(`economy.startStock`) und kommt beim Startkontor ins Lager der Startinsel — jede Insel ist als Start gleichwertig; eine
Kartendatei darf es kartenweit überschreiben (`islands_512.json`: 130 Holz), `startStock` je Insel gibt es nicht mehr.
`assets/scenarios/*.json` beschreibt Siedlungen für `--demo` und `sim_headless`. Eine Kartendatei trägt seit M18 einen
`"name"`; jede `assets/defs/islands*.json` erscheint im **Hauptmenü** unter „Neues Spiel" (M20): links die Karte, rechts je
Insel die Rolle — „Spieler" (genau eine), „frei" oder „KI Leicht/Normal/Schwer" (Klick wechselt), darunter die drei Achsen
der fokussierten KI. Das Menü ist beim Start offen (die Welt der Standardkarte steht pausiert dahinter), Esc im Spiel
öffnet es wieder (Weiter/Neues Spiel/Laden/Optionen/Beenden); `--demo`, `--load`, `--map`, `--skip`, `--human-island` und
`--opponent` überspringen es. Die letzte Belegung merkt sich `settings.json` (`newGame`). Heute: `islands.json` („Kleine
See", 160², Standard) und `islands_512.json` („Neuland", 512², 6 Inseln).

## Tasten & Argumente

Die Tabelle ist die **Standardbelegung**; alles außer `Esc`, `F1` und `F2` lässt sich unter `O` → „Tasten" ändern (gespeichert in `settings.json`).

| Eingabe | Aktion |
|---|---|
| `WASD` / Pfeile (+`Shift`) | Kamera schwenken |
| Mausrad / `+` `-` | Zoom (8 Stufen 0,5×–3×, Rad zoomt auf den Cursor) |
| `Q` / `E` | Ansicht in 90°-Schritten links/rechts drehen (nur Darstellung — Sim, `worldHash` und Spielstand-Format bleiben gleich; der Punkt unter der Viewport-Mitte bleibt stehen, Devlog 034) |
| Mittlere/rechte Maustaste + Ziehen | Kamera schwenken |
| *nur `--render3d`* | Mausrad zoomt stufenlos, rechte Maustaste schiebt, **mittlere Maustaste (oder `Strg` + rechte) dreht und neigt frei**, `Q`/`E` drehen weich um 90°, Klick auf die Kompass-Rose dreht zurück auf Norden (Spike, Devlog 052) |
| Baumenü (Tab „Bauen", Raster) / `1`–`9` | Gebäude wählen, Ghost folgt der Maus (grün = baubar, rot = nicht); Tooltip = Datenblatt; Buttons „Wald pflanzen" (Gras → Wald im Radius eines Holzfällers), „Roden" (Wald → Gras im eigenen Baugebiet, kostenlos; Bauen auf Wald rodet von selbst), „Abreißen", „Abbrechen" |
| Linke Maustaste | im Baumodus: Gebäude setzen (Straßen: Ziehen = L-Linie; Felder/Weiden/Wald pflanzen/Roden: Ziehen = alle überfahrenen Tiles); sonst: Schiff oder Gebäude auswählen → Tab „Info" + Radius-Anzeige (Klick auf Straße/frei hebt die Auswahl auf) |
| `,` / `.` | Im Baumodus: **Gebäude** links/rechts drehen (Devlog 035). Gebäude mit gezeichneten Ansichten (Kontor, Fischer, Mühle, Werft, Anleger) haben vier Stufen, alle anderen zwei (Basis / gespiegelt); Straße und Feld sind richtungslos und drehen nicht. Bei der Werft (3×2) dreht der **Footprint** mit — die Ausrichtung steht in der Bauleiste, dort auch zwei Knöpfe |
| `X` | Abriss-Modus (Klick auf Gebäude; Kontor/Anleger sind unzerstörbar) |
| Rechtsklick (ohne Ziehen) | Baumodus aktiv: abbrechen · Schiff gewählt: dorthin fahren (Land → nächste Küste, eigenes Tile = Stopp) · sonst Auswahl aufheben · auf dem HUD: nichts |
| `Tab` / `N` | nächstes **eigenes** Schiff auswählen und Kamera darauf zentrieren / Kamera auf das Kontor der nächsten besiedelten Insel. Fremde Schiffe (Wimpel in Parteifarbe) lassen sich anklicken und ansehen, aber nicht befehlen (M20) |
| `Space` / `Bild ↓` `Bild ↑` | Pause an/aus / Tempo langsamer/schneller (1×, 2×, 4× — auch als Buttons in der oberen Leiste). Das Tempo lag bis Devlog 035 auf `,`/`.`; eine ältere `settings.json` wird beim Laden einmalig mit umgezogen |
| `F5` / `F9` / `F3` | Quick-Save / Quick-Load (`%APPDATA%\anno-poc\saves\quick.sav`) / Spielstand-Panel (auch die Speichern-/Laden-Buttons oben rechts). Dort stehen die zwei festen Stände (Quick, Autosave) und darunter **frei benannte** — Name eintippen, `Eingabe` oder „Speichern"; Laden und Löschen je Zeile (M22) |
| `O` | Einstellungen (Schraubenschlüssel oben rechts) — Gruppen „Allgemein", „Anzeige" (Fenstergröße, Vollbild, VSync, Grafikkarte, unter Linux auch Videotreiber), „Tasten" (Belegung ändern) und „Sound" |
| `H` / `?` | Tastenübersicht ein/aus (wird aus der Belegung erzeugt, zeigt also immer die eigenen Tasten) |
| `Tab` / `Shift+Tab` (im Fenster) | Fokus zum nächsten/vorigen Widget; `Space`/`Eingabe` löst aus, Pfeile ← → bewegen einen Regler, `Pos1`/`Ende` an die Enden (M22) |
| Rechtsklick auf Kontor/Anleger | Schiff gewählt: fährt zum Anleger dieser Insel und legt an |
| Minimap (Seitenleiste unten) | Klick oder Ziehen springt mit der Kamera dorthin |
| Kompass-Leiste (über der Minimap) | Pfeil-Knöpfe drehen die Ansicht links/rechts, die Rose zeigt, wohin Welt-Nord im Bild zeigt (Tooltip nennt die Drehung); Klick auf die Rose springt zurück auf Norden |
| Mausrand des Spielfelds | Kamera scrollt (Edge-Scroll), nicht während eines Drags; abschaltbar in den Einstellungen |
| `Esc` | Offenes Fenster schließen → sonst Baumodus abbrechen → sonst Auswahl aufheben → sonst **Hauptmenü** (Pause; beenden nur dort, M20) |
| `F1` | Debug-Panel (ImGui) an/aus — standardmäßig aus |
| `F2` | Atlas-Seite 0 und Glyph-Atlas als PNG in den Cache-Ordner dumpen |

`anno.exe --zoom 0..7 --size 1920x1080 --overview --demo --skip N --load <datei.sav> --map <islands.json> --scenario <szenario.json> --human-island N --opponent N[:easy|normal|hard] --uiscale X --speed X --pause --no-ai --sync-sim --sync-ai --sync-raster --raster-threads N --nosound --novsync --lowpower --debug --render3d --msaa N --cam3d yaw,pitch,abstand --model-sheet` —
`--map` startet auf einer anderen Karte (statt über das Hauptmenü), `--human-island`/`--opponent` (mehrfach) setzen die Partie ohne Menü (M20), `--village N[:profil]`/`--no-villages` die Eingeborenendörfer (M21), `--no-rivers` lässt die Flüsse weg (Devlog 029), `--scenario` wählt die Szenario-Datei für `--demo` (z. B. `demo_512.json`);
**`--render3d`** zeichnet die Welt als 3D-Szene mit freiem Zoom und freier Drehung statt mit Iso-Sprites (Spike,
[Devlog 052](docs/devlog/052-render3d-spike.md)) — derselbe Snapshot, dieselbe Sim, das HUD liegt unverändert darüber;
`--msaa 1|2|4|8` stellt die Kantenglättung der Szene (Vorgabe 4), `--cam3d 125,27,60` setzt die Startansicht (Yaw und
Neigung in Grad, Abstand in Tiles) für Sichtprüfungen ohne Maus.
**`--model-sheet`** zeigt statt der Welt alle Modelle aus `assets/defs/models.json` in einem Raster (Devlog 053).
`--demo` setzt per Commands die Siedlung aus `assets/scenarios/demo.json` um das Kontor und spielt deren Zeitleiste
(Schiff, Kontor B, Handel) ab; `--skip N` spult N Sim-Ticks beim Start vor (z. B. `--demo --skip 2600` zeigt Kontor B
im Aufbau); `--load` startet aus einem Spielstand; `--uiscale 2` erzwingt die HUD-Skalierung (4K-Sichtprüfung auf
einem 1080p-Monitor) und geht damit der Einstellung „HUD-Größe" vor, sonst gilt diese bzw. die
Display-Skalierung des Fensters. **`--lowpower`** rendert auf der integrierten GPU (siehe „Grafikkarte" unten) und
geht der Einstellung vor. **`--sync-sim`** (M15) lässt die Sim inline im Main-Thread laufen
statt auf ihrem eigenen — die A/B-Referenz, wenn ein Determinismusverdacht im Raum steht: liefert
`--sync-sim` denselben `worldHash` und der normale Lauf nicht, liegt es an der Nebenläufigkeit.
**`--sync-ai`** (M16) macht dasselbe eine Ebene tiefer: die Gegner planen dann inline auf dem
Sim-Thread statt auf je einem eigenen. Zusammen grenzen die beiden Schalter jeden
Determinismusverdacht in zwei Läufen ein. **`--sync-raster`** (M23.2) betrifft nicht die Sim, sondern das
Bild: SVGs werden dann inline im Main-Thread gerastert statt auf dem Rasterizer-Thread — der Vergleich, wenn
ein Sprite fehlt oder zu spät erscheint.

**HUD** (M8, eigenes Sprite-UI, kein ImGui): oben eine Leiste mit Gold (±Gold/min), Einwohnern gesamt und je Stufe,
Spieluhr, Pause/Tempo-Buttons, Speichern/Laden und einer Meldungszeile (Toast, 3 s). Rechts die Seitenleiste mit vier
Tabs: **Bauen** (Raster je Kategorie mit Hotkey-Badges 1–9, Tooltip-Datenblatt, Aktionen, Modus-Zeile und
Platzierungs-Feedback zum Tile unter der Maus), **Lager** (Inselwahl sobald zwei Inseln besiedelt sind, Kapazität,
Betriebe aktiv/wartend, je Ware Icon/Bestand/Füllbalken), **Stadt** (Inselwahl wie im Lager-Tab, vorausgewählt ist die
Insel unter der Kamera; Gold und eine Gesamtzeile über alle Inseln, darunter für die gewählte Stadt Einwohner, Steuern
je Minute, je Stufe Häuser/versorgt/Einwohner und Steuer-Slider 0–200 % in Zehnerschritten — wirkt beim Loslassen),
**Info** (Auswahl: Gebäude mit Footprint, Bauradius/Lager bei Hubs, Produktion, Status, Effizienz,
Fortschrittsbalken, Puffer, Eingänge, bei Häusern Stufe/Bedürfnisse/Aufstiegsbalken, Karren-Liste und Buttons
„Wald pflanzen"/„<Feld> anlegen"/„Abreißen"/„Schließen"; Dorf mit Angebot/Nachfrage/Preisen, Anschluss-Status und Kauf-/
Verkaufsreglern; Werft mit Aufträgen und „Schoner bauen"; Schiff mit Zustand, Laderaum-Slots, Tabelle „Umladen" am
Kontor-Anleger mit +10/+50 (Lager → Schiff) und −10/alle (Schiff → Lager), Block „Unbesiedelte Insel" mit
Materialliste und „Kontor gründen" → Ghost an der Küste, Buttons Stopp / Zum Anleger / Schließen; ohne Auswahl die
Insel unter der Maus). Eine Auswahl wechselt auf „Info", Abwahl zurück; Hotkeys 1–9/X wechseln auf „Bauen". Der
Inhalt jedes Tabs scrollt per Mausrad. Die Kamera zentriert (Tab/N/Start) auf die Mitte des freien Viewports links
neben der Leiste. Hinter `F1` ein einzelnes ImGui-Debug-Panel (FPS/Frametime, Render-/Atlas-/Font-Statistik,
Tick/Tempo, `worldHash`, Kamera, Tile/Insel/Gebäude unter der Maus, Platzierungstext). Seit M15 steht
dort auch der Zustand des Sim-Threads (eigener Thread oder `--sync-sim`, Rückstand der Sim-Uhr,
übersprungene Veröffentlichungen, Umfang des Command-Journals), seit M16 die KI-Planer (Zahl der
Threads, Denkzeit, Wartezeit an der Barriere), seit M23.2 der Rasterizer-Thread (eigener Thread oder
`--sync-raster`, Warteschlange, davon dringend, Fehlschläge, Dauer des letzten Jobs) und der Knopf **„Replay pruefen"**: er
fährt die laufende Sitzung aus ihrem Ursprung nach und vergleicht die Hashes — damit ist auch eine von
Hand gespielte Partie reproduzierbar, nicht nur ein Skript-Lauf.

**Szenario laden (F1).** Unter „Szenario laden" liegt je ein Knopf für jede Datei in `assets/scenarios`, dazu ein
Feld „Spielminuten vorspulen". Ein Klick verwirft die laufende Welt, baut sie aus dem Szenario neu auf und spult
vor — dieselbe Kette wie `--demo --skip`, nur zur Laufzeit. Gedacht fürs manuelle Testen, damit eine ausgebaute
Siedlung nicht jedes Mal von Hand entstehen muss. Der Weg ist deterministisch: der `worldHash` im Panel stimmt mit
`sim_headless --minutes N` überein (geprüft: `demo` + 15 Minuten ⇒ `88a0da3e33ea6b87` in beiden (KI-Markthäuser aus Logistikgründen, Devlog 044; Warenverteilung, Devlog 043: `e687813120e35127`; Nahrungsverbrauch nach Anno 1602, Devlog 042: `9c9e40eada07ed22`; KI-Felder, Devlog 041: `2bb7d3587191a7cc`; Puffer-Deckel, Devlog 040: `c727504e883af865`; KI-Anschluss/Brücken, Devlog 039: `358835ef457d4f3c`; KI-Produktionsketten, Devlog 037: `d82f95beabe8bfb6`; Arbeitsradius, Devlog 031: `25c0d277dc175a44`; KI-Bautakt: `ad9589c38247ee11`; Flüsse: `04064303312fd940`; M21: `b78bf50b72a28f2b`, Rodung: `bf14b2d2dfaded3c`, M20: `b0c665dfc0682000`), mit
und ohne Sim-Thread; `anno --demo --skip N` loggt den Wert beim Start ebenfalls). Über Gebäuden mit Problem erscheint ein
Icon: rot = nicht verbunden / keine Straße / kein Rohstoff, gelb = Eingangsware fehlt / Puffer voll. Die gezeichneten
Karren sind die Sim-Karren (Position aus Pfad und Fortschritt).

**Einstellungen** (`O` oder der Schraubenschlüssel oben rechts): zentriertes Fenster mit zwei Spalten — links die
Gruppen, rechts deren Werte. **Allgemein**: Autosave-Intervall (feste Stufen aus / 1 / 2 / 5 / 10 / 15 / 30
Spielminuten; die Beschriftung des Autosave-Slots im Spielstand-Panel folgt), Rand-Scrollen an/aus, Scrolltempo
(400–1600 px/s, Shift verdoppelt weiterhin), HUD-Größe (Automatik = Display-Skalierung, sonst 100–200 %, wirkt
sofort). **Anzeige**: Fenstergröße (Dropdown; im Vollbild gesperrt, eine freie Größe steht als Platzhalter darin),
Vollbild und VSync sowie **Grafikkarte** — „Integrierte GPU bevorzugen" plus die Zeile, auf welcher GPU es gerade
läuft. Nur unter Linux zusätzlich **Videotreiber** (Automatik / Wayland / X11) mit der Zeile, welcher gerade läuft:
unter KWin/Wayland bricht das Vollbild auf Notebooks mit Hybrid-Grafik ein, XWayland nicht. Fenstergröße und Vollbild
wirken sofort, VSync ebenfalls (unter Vulkan, also Linux — unter Direct3D 12 erst nach dem Neustart) und die
Grafikkarte erst nach dem Neustart (das Fenster sagt es jeweils); der Videotreiber steht mit
`SDL_Init` fest, dort bietet das Fenster darum einen Knopf „Jetzt neu starten" an (zweiter Klick führt aus —
ungesicherter Spielstand geht verloren). `SDL_VIDEO_DRIVER=x11` in der Umgebung geht der Einstellung vor.
**Sound**: die vier Lautstärkeregler. Alles landet in `%APPDATA%\anno-poc\settings.json` (gehört zum
Rechner, nicht zum Spielstand) und wird erst beim Loslassen des Reglers geschrieben. `--uiscale` auf der
Kommandozeile überschreibt die eingestellte HUD-Größe — dafür gibt es einen Hinweis im Fenster.

**Ton** (M10): Die Lautstärken stehen in den Einstellungen unter „Sound" — Gesamt, Musik, Ambiente, Effekte
(0–100 %, wirken sofort). `--nosound` startet ohne Ausgabegerät; fehlt eines, läuft das Spiel stumm weiter
und sagt das in der Gruppe. Das Debug-Panel (`F1`) zeigt unter „Ton" die Pegel aller Ambiente-Layer samt Panorama —
damit lassen sich die Kurven in `audio.json` abstimmen. Musik läuft als Playlist mit Überblendung und Pausen
dazwischen, das Ambiente folgt der Kamera (Meer, Küste, Wald, Wiese, Stadt, Hafen) und arbeitende Betriebe sind
als Punktquellen zu hören.

**Spielstand** (`data/save.*`): Datei = Header `ANNOSAVE` + Version + Größe + FNV-1a-Prüfsumme, dahinter der komplette
`sim::World`-Zustand als CBOR (kein Klartext). Def-Verweise als String-IDs (Gebäude/Waren/Schiffe/Stufen), Terrain als
RLE über Namen (seit Devlog 029 auch `river`, ohne Versionssprung), Gebäude-Handles inklusive Free-List, Karren und Schiffe (auch mitten auf dem Pfad) 1:1. Beim Laden wird der
`worldHash` gegen den gespeicherten geprüft — jede Änderung an der Datei fällt als „Prüfsumme"/„Zustands-Hash passt
nicht" auf. Gespeichert werden außerdem Kamera, gezeigte Lager-Insel, Tempo und ob die Demo-Zeitleiste läuft.
Speichern passiert an der Tick-Grenze (noch nicht angewendete Commands des laufenden Frames sind nicht enthalten).
`sim_headless --save a.sav` / `--load a.sav` prüfen den Round-Trip headless (gleicher `worldHash`). Save-Version ist
**9** (M21: Handelsaufträge je Stadt, Routen mit 2..8 Stops und Wartebedingung); Version 5 (M14–M17), 6 (M18), 7 (M19:
Straßen als RLE-Feld `world.roads`) und 8 (M20: `builtTick`, KI-Profil/See-Automat) werden über die Migrationskette gelesen
(`kMinReadableVersion`, `migrate5to6` → … → `migrate8to9`: Straßen-Gebäude werden tote Slots vor der Free-List, `builtTick` 0,
Profil normal, leere Aufträge, keine Wartebedingung), der
gespeicherte `worldHash` gilt dort als nicht vergleichbar und wird nur protokolliert; ältere Dateien werden mit
„Spielstand-Version passt nicht" abgelehnt. Seit v6 stehen Kartenname und -größe im Stand (Slot-Liste zeigt sie, ein
v5-Stand heißt „unbekannt"), die Slot-Liste wird nur beim Öffnen und nach dem Speichern neu gelesen.

**Handelsroute** (M9, `sim/route.*`; M21: 2..8 Stops): Im Info-Tab eines Schiffs Abschnitt „Handelsroute" — Stop-Liste
(Zeile wählt den Stop, `>` schaltet die Insel weiter, `×` entfernt, „+ Stop" bis acht; aufeinanderfolgende Stops auf
verschiedenen Inseln), je Ware des gewählten Stops „–/Laden/Entladen" mit Mengen-Regler (Fünferschritte: bis dahin auffüllen
bzw. entladen) und „Warten bis an Bord" (Ware + Menge: das Schiff bleibt liegen und lädt nach), „Route starten/stoppen",
„Löschen". Das Schiff pendelt selbstständig (Liegezeit 2 s je Stop, Retry nach
5 s ohne Seeweg); ein manueller Fahrbefehl oder „Kontor gründen" stoppt die Route, die Konfiguration bleibt. Aktive
Routen erscheinen als gepunkteter Rundkurs in der Minimap. Szenarien können eine Route per Zeitleisten-Schritt
`{ "tick": 4500, "route": { "stops": [ { "island": 2, "load": {...}, "wait": { "tobacco": 20 } }, { "island": 1, "unload": {...} } ] } }` setzen —
`demo.json` nutzt das ab Tick 4500 statt einzelner Fahrten.

**Wasser & Polish** (M9): Wasser-Tiles laufen über eine zweite Pipeline (`shaders/water.frag.hlsl`: weltfeste Wellen +
Glanz aus `SV_Position`, Zeit/Kamera als Fragment-Uniform; fehlt der Shader, bleibt Wasser statisch), Küstenschaum als
Richtungs-Sprites `tiles/foam_{px,nx,py,ny}` an Land-Kanten. Bauen/Abreißen quittiert ein kurzer Blitz auf dem
Footprint, Fehlklicks einen Toast mit Grund; Status-Icons schweben leicht. Die Nachbar-Zoomstufen werden im Hintergrund
vorgerastert (ein Sprite je Frame), Zoomwechsel ruckeln nicht.

Radius-Anzeige (Boden-Overlay): ausgewählter Hub → Bauradius blau; ausgewählter Betrieb mit `resource` →
Rohstoff-Radius gelb, gezählte Tiles (Wald/Wasser/Felder/Weiden) grün getönt. Im Baumodus wird der Bauradius aller
Hubs blau angezeigt, dazu der Radius des Ghosts (Markthaus: künftiger Bauradius, Holzfäller: Wald-Radius); beim
Setzen von Feldern die Radien aller passenden Höfe, beim Wald pflanzen und Roden die aller Holzfäller.

## Meilensteine

Detaillierter Plan mit Status: **[PLAN.md](PLAN.md)** — M0 Gerüst ✅ · M1 Iso-Renderer ✅ ·
M2 Inseln ✅ · M3 Bauen ✅ · M4 Produktion ✅ · M5 Bevölkerung ✅ · M6 Schiff ✅ · M7 Seehandel ✅ ·
M8 HUD+Save ✅ · M9 Polish ✅ · M10 Ton ✅ · M11 Einstellungen ✅ · M12 Spieler-/Besitzmodell ✅ ·
M13 Snapshot-Layer ✅ · M14 Gegner-KI ✅ · M15 Sim-Thread ✅ · M16 KI-Threads ✅ · M18 Große Karte ✅ ·
M19 Straßen im Tile ✅ · M20 KI mit Tiefe ✅ · Rodung ✅ (Zwischenschritt, Devlog 027) · M21 Handel & Preise ✅ ·
Flüsse und Brücken ✅ (Zwischenschritt, Devlog 029) · KI-Tempo ✅ (Devlog 030) · Arbeitsradius ✅ (Devlog 031) ·
M22 Bedienung ✅ · KI-Markthäuser ✅ (Devlog 033) · Kartendrehung ✅ (Zwischenschritt, Devlog 034) ·
Gebäude-Drehung ✅ (M23.5, Devlog 035) · Rasterizer-Thread ✅ (M23.2, Devlog 036) ·
KI-Produktionsketten ✅ (Zwischenschritt, Devlog 037).

Entwicklungstagebuch: **[docs/devlog/](docs/devlog/)** — ein Eintrag pro Schritt
(Entscheidungen, Messwerte, Stolpersteine).
