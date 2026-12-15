# Neuland

Aufbauspiel-Proof-of-Concept mit eigener Engine. C++20, SDL3 + SDL_GPU (Vulkan/D3D12), die Welt als
3D-Szene mit frei dreh- und zoombarer Kamera (Modelle aus `assets/defs/models.json`), das HUD aus SVG-Sprites,
Windows + Linux, Single Binary.

Inspiriert von Anno 1602. Wo PLAN, Devlogs und Defs vom **Vorbild** sprechen, ist dieses Spiel gemeint
(etwa beim Nahrungsverbrauch, Devlog 042). Neuland übernimmt davon nur Spielideen und Verhältniszahlen, keine
Namen, Grafiken oder Daten.

## Build

Alle Dependencies kommen per CMake FetchContent (SDL3, Dear ImGui, plutosvg, nlohmann/json, doctest, stb).
Erster Build zieht ~150 MB und dauert ein paar Minuten.

```
# Windows (MSVC 2022, CMake/Ninja aus CLion)
tools\build-win.cmd            # debug
tools\build-win.cmd release
tools\build-win.cmd setup      # release + Setup-EXE (Inno Setup), siehe "Weitergabe"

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
Runtime als `neuland` → `LNK2038`). Neben `neuland.exe` liegt keine einzige DLL, und der Zielrechner
braucht kein VC++-Redistributable.

Eigenständig ist die Exe damit trotzdem nicht: `paths::init` (`src/platform/paths.cpp`) sucht
`assets/` neben der Exe, dann unter `<exe>/../share/neuland` (installiert unter Linux, s. u.) und fällt sonst auf
den einkompilierten `NEULAND_SOURCE_DIR` zurück — auf einem fremden Rechner findet sie dort nichts. Das
`dist`-Target packt beides zusammen:

```
cmake --build --preset windows-msvc-dist   # -> build/windows-msvc-release/dist/neuland-0.1.0-win64.zip
cmake --build --preset linux-gcc-dist      # -> .../neuland-0.1.0-linux64.zip
```

Im ZIP: `neuland.exe`, `assets/`, `shaders/compiled/` und ein `LIESMICH.txt` für den Tester (Vorlage
`cmake/LIESMICH.txt.in` — Steuerung, `%APPDATA%\neuland\`, und der Hinweis auf **Smart App Control**,
das unsignierte EXEs unter Windows 11 hart blockiert). Das PDB bleibt bewusst draußen (61 MB gegen
8 MB Exe).

Die Assets werden **nicht** nach `bin/` kopiert: sobald dort ein `assets/` liegt, gewinnt es gegen den
Source-Tree und Änderungen an SVGs oder Defs wirken erst nach dem nächsten Build. `dist` staged
deshalb in `build/<preset>/dist/` und hängt nicht an ALL.

#### Setup-EXE (Windows, Inno Setup 6)

```
tools\build-win.cmd setup                   # release bauen + testen, dann:
cmake --build --preset windows-msvc-setup   # -> build/windows-msvc-release/dist/neuland-0.1.0-win64-setup.exe
```

Das Target `setup` (`cmake/Dist.cmake`) nutzt denselben Stage-Ordner wie das ZIP (`dist-stage`) und
übergibt ihn mit Version und Ausgabeort per `/D` an `installer/neuland.iss`. CMake sucht `ISCC.exe` in
`%NEULAND_INNO_DIR%`, unter `%LOCALAPPDATA%\Programs\Inno Setup 6` (Inno als Benutzer installiert) und in
`Program Files (x86)/Inno Setup 6`. Findet es nichts, gibt es kein Target `setup`. Das Configure-Log sagt,
welcher Fall eingetreten ist.

Die Setup-EXE installiert ohne Admin für den aktuellen Benutzer, „für alle Benutzer“ lässt sich im Dialog
wählen. Sprache ist Deutsch oder Englisch. Sie legt einen Startmenü-Eintrag an, auf Wunsch auch eine
Desktop-Verknüpfung. Auf der Abschlussseite ist **„neuland starten“** angehakt, „Fertig stellen“ startet
das Spiel also gleich. Die Deinstallation entfernt den Programmordner und den Grafik-Cache
`%APPDATA%\neuland\atlas`. Spielstände und `settings.json` bleiben liegen. Ein eigenes Icon gibt es noch
nicht (kein `.ico` im Repo).

#### Linux-Pakete (.deb, Flatpak)

`neuland --version` gibt die Version aus `project(neuland VERSION …)` aus, ohne SDL zu starten (Rauchtest der
Paket-Jobs). Unter Linux installiert CMake die Komponente `neuland` im üblichen Layout: `bin/neuland`,
`share/neuland/{assets,shaders/compiled}` (nur SPIR-V), dazu `.desktop`, AppStream-Metainfo und Icon aus
`packaging/linux/` (App-ID `io.github.theinvisible.Neuland`). Andere Komponenten kommen nicht ins Paket:
plutovg/plutosvg bringen eigene `install()`-Regeln mit. libstdc++ ist statisch gelinkt, die Exe hängt fest nur an
glibc; X11, Wayland, Vulkan und Ton lädt SDL zur Laufzeit.

```
bash packaging/build-deb.sh . build/deb      # Paket für die laufende Distribution (Abhängigkeiten: packaging/build-depends.txt)
flatpak-builder --user --install-deps-from=flathub --force-clean --install \
    build/flatpak packaging/flatpak/io.github.theinvisible.Neuland.yml
```

Das .deb läuft nur auf der glibc, gegen die es gebaut wurde, oder einer neueren; das Release baut es deshalb in
`ubuntu:26.04`. Das Flatpak baut aus dem Arbeitsstand (das Repo ist privat, ein Tag-Archiv gäbe es nur mit Token)
und darf dafür beim Bauen ins Netz (FetchContent). Spielstände liegen unter `~/.local/share/neuland/`, im Flatpak
unter `~/.var/app/io.github.theinvisible.Neuland/data/neuland/`.

#### GitHub-Release

Ein Tag `vX.Y.Z` baut über `.github/workflows/release.yml` Setup-EXE, .deb (Ubuntu 26.04) und Flatpak und
veröffentlicht sie als Release. Der Tag muss zu `project(neuland VERSION …)` passen, `CHANGELOG.md` braucht einen
Abschnitt `[X.Y.Z]` und die Metainfo einen `<release>`. Ablauf und Checkliste: [RELEASE.md](RELEASE.md).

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
| `src/gfx` | SDL_GPU-Device mit Szene-Pass (Tiefe + MSAA); 3D: `math3d.h`, `camera3d.h`, `mesh_builder.h`, `model_mesh.*`, `mesh_renderer.*` (Netze, Instancing), `icon_atlas.*` (Vorschaubilder der Modelle); HUD: Sprite-Batcher (mit Clip-Stack), Atlas, SVG-Rasterizer (`raster_worker.*`: eigener Thread, SDL-frei, getestet), TTF-Font (stb_truetype) |
| `src/audio` | Ton — SDL-Audio-Stimmen, OGG-Dekoder (stb_vorbis), Musik-Playlist, `soundscape.*` (SDL-frei, getestet) |
| `src/game` | Spiel-Logik über der Sim (BuildMode, Picking, Karren-/Schiff-Renderer, HUD-Aufbau `game_hud.cpp`, Quick-Save/-Load); `sim_host.*` besitzt als **einziger** die lebende Welt und beantwortet, *was* ein Tick ist, `sim_runner.*` *wann* und *auf welchem Thread* (Sim-Thread, Puffer-Ring, KI-Planer-Threads, Command-Journal). Alle anderen lesen einen `sim::Snapshot` |
| `src/ui` | Sprite-HUD (`hud.*` Immediate-Mode-Widgets, `ui_layout.h` Layout-Mathe, `info_model.*` Textmodell), ein ImGui-Debug-Panel hinter F1 |
| `src/data` | JSON-Defs → Structs, `save.*` Spielstand (binärer Container + CBOR) |
| `src/tools` | `sim_headless` (Balancing-CLI) |
| `assets/scenarios` | Siedlungs-Szenarien (JSON) für `--demo` / `sim_headless` |
| `assets/svg` | HUD-Sprites und Waren-Icons (SVG) — die Welt kommt aus `assets/defs/models.json` |
| `assets/defs` | Gebäude, Waren, Bevölkerung, Ton, Animationen, **3D-Modelle** (`models.json`) (JSON) |
| `assets/models` | Netze aus Blender als `.glb` — seit Devlog 066 alle Modelle außer der Straße (Gebäude, Wohnstufen, Felder, Bäume, Karren, Einwohner, Schoner), von `models.json` per `"mesh"` benannt (Ausbaustufen unter `<id>@<stufe>`) |
| `art/models`, `tools/blender` | Blender-Quellen der Netze; Bausteine und Export-Skript |
| `assets/audio` | Musik, Ambiente-Schleifen, One-Shots (OGG) |
| `src/platform/settings.*` | Spielereinstellungen (`settings.json` im Pref-Pfad), Einstellungen-Fenster |
| `tools/gen-audio` | Erzeugt `assets/audio` mit ACE-Step und Stable Audio 3 (Pinokio) |
| `shaders` | HLSL + kompilierte SPIR-V/DXIL-Blobs: `mesh`/`model`/`water3d` für die 3D-Szene (gemeinsam: `scene.hlsli`, `shadow.hlsli`), `depth` für die Schattenkarte, `fullscreen`/`mask`/`outline` für die Auswahl-Kontur, `sprite` fürs HUD |
| `tests` | doctest Sim-Tests |

### Shader

HLSL in `shaders/` wird per **dxc** nach SPIR-V (Vulkan) und DXIL (D3D12) kompiliert; die Blobs in
`shaders/compiled/` sind eingecheckt, der Build funktioniert also auch ohne dxc. Wird dxc gefunden
(`tools/dxc/bin/x64`, unter Linux `tools/dxc/bin`, `H:\DEV\tools\dxc\bin\x64`, `$VULKAN_SDK/bin` oder `NEULAND_DXC_DIR`), kompiliert CMake
bei Änderungen automatisch neu — ins Build-Verzeichnis (`<build>/shaders`). Nach `shaders/compiled/` kommt ein Blob nur,
wenn sich sein Code geändert hat (`cmake/ShaderSync.cmake`: SPIR-V Byte für Byte, DXIL per `dxc -dumpbin` ohne die
Compiler-Kennung und den Hash). Eine andere dxc-Version auf einem anderen Rechner ändert die eingecheckten Dateien also
nicht mehr. **Achtung:** der dxc aus dem Windows SDK kann kein SPIR-V — den Release von
[DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler/releases) nehmen.
CMake filtert `Windows Kits`-Pfade aus und macht einen Probe-Compile (`-spirv`); ein untauglicher dxc wird
ignoriert und die eingecheckten Blobs werden benutzt. **Neuer PC:** Release-Zip nach `tools/dxc/` entpacken
(gitignored), sodass `tools/dxc/bin/x64/dxc.exe` existiert.

**Windows 11 Smart App Control** blockiert frisch gebaute, unsignierte EXEs (`neuland.exe`, `sim_tests.exe`:
"Eine Anwendungssteuerungsrichtlinie hat diese Datei blockiert", CodeIntegrity-Event 3077). Fuer die
Entwicklung muss SAC aus sein (Windows-Sicherheit → App- & Browsersteuerung → Smart App Control).

### 3D-Modelle

Gebäude, Wohnstufen, Schiffe, Karren, Läufer und Bäume stehen in **`assets/defs/models.json`**
([Devlog 053](docs/devlog/053-modelle-und-instancing.md)). Der Kopf der Datei erklärt das Format; kurz:

- **Bausteine:** `box`, `gable`, `hip`, `cone`, `quad`, `decal` (Tür/Fenster an einer Wand), `blade`, `disc`.
  Einheiten: 1 = 1 Tile, y nach oben, Gebäude im ungedrehten Footprint.
- **Farben:** `#rrggbb`, ein Name aus `palette`, oder `party` / `party_dark` (Parteifarbe).
- **Rotoren** drehen ein Teilnetz um eine Achse: `work` folgt dem Produktionsfortschritt (Mühle), `distance` der
  gefahrenen Strecke (Karrenräder), `time` läuft frei. Kein Zustand — Pause und Tempo stimmen von selbst.
- **Schlüssel:** Def-ID des Gebäudes, `tier:<stufe>`, `ship:<id>`, `unit:cart`, `unit:walker`, `tree`; Varianten als
  `<id>#2`, `<id>#3`, … Die Straße ist Gelände; ihr Modell `road` ist nur das Bild im Bau-Menü.
- **Materialien** ([Devlog 056](docs/devlog/056-licht-schatten-texturen.md)): `materials` beschreibt Texturen als
  Zahlen — `pattern` (`noise`, `bricks`, `shingles`, `planks`, `cobble`, `rows`), `size` (Tiles je Wiederholung),
  `count` (Zellen), `strength`. Daraus entsteht beim Laden eine nahtlose Graustufenkachel, die die Farbe der Fläche
  nur moduliert; Bilddateien gibt es nicht. Ein Teil nennt sein Material mit `"tex"` (als `["a", "b"]` auch das der
  Zweitfarbe), oder die Palettenfarbe bringt es mit. Texturkoordinaten braucht es keine: Mauerwerk liegt waagerecht,
  Schindeln laufen das Dach hinauf.
- **Netze aus Blender** ([Devlog 060](docs/devlog/060-modelle-aus-blender.md)): statt (oder neben) `parts` nennt ein
  Modell `"mesh": "cart.glb"` — eine glTF-Binärdatei aus `assets/models`. `scale` sind Tiles je Meter (0.2: 1 Tile =
  5 m), `clip { name, drive, period }` wählt die Animation der Datei und ihren Antrieb (wie bei den Rotoren; ein
  Umlauf je `period`), `colors { Materialname: Farbe }` färbt um; ein Material namens `party` trägt die Parteifarbe.
  `clip` darf auch eine Liste sein (Devlog 066): jeder bewegte Knoten gehört dem Clip, der ihn bewegt — so läuft die
  Arbeit (`drive: work`) getrennt vom Verspielten (`spiel`, `drive: time`), das jedes Gebäude hat.
  **Arbeiter** (Devlog 067): `worker:<id>` geht, solange der Betrieb arbeitet, zu einem seiner Ressourcen-Tiles und
  zurück — bis `trip[0]` des Zyklus hin, ab `trip[1]` zurück, bei Phase 1 wieder am Haus, genau wenn der Puffer
  hochzählt; `reach` = so viele Tiles bleibt er vor dem Ziel stehen. `workspot:<id>` steht am Ziel (der Baum, der fällt).
  Geh-/Ruder-Clip mit `drive: distance` (ganze Schritte je Weg), Arbeit mit `drive: work, cycles: 1`.
  Seit Devlog 066 sind alle Modelle außer der Straße solche Netze; Gebäude, Felder und Bäume entstehen aus
  Bauskripten (`tools/blender/build_<id>.py`, Varianten über `LEVEL`/`TIER`/`KIND`/`VARIANT`). Bäume werden mit
  ihren stillen Teilen ins Gelände gebacken. Animiert werden starre Teile (je Blender-Objekt eines), keine Knochen.
  Die Quellen liegen in `art/models/*.blend` (Meter, z oben, +x vorn, Sammlung `modell`); exportiert wird mit
  `blender -b art/models/cart.blend --python tools/blender/export_glb.py -- assets/models/cart.glb`.
- **Licht:** `light` setzt Sonnenrichtung, Sonnen-, Himmels- und Bodenlicht und die Stärke der Schatten.
- **Bau-Menü:** die Kacheln zeigen das Modell selbst — Vorschaubilder werden beim Start und nach „Modelle neu laden"
  aus den Modellen gezeichnet (`gfx/icon_atlas.h`).

Ein neues Gebäude braucht dort einen Eintrag — sonst erscheint ein lila Ersatzquader, und `sim_tests` schlägt an.
Zum Abstimmen: `neuland --model-sheet` zeigt alle Modelle, **F1 → „Modelle neu laden"** übernimmt Änderungen ohne Neustart —
auch an Materialien und Licht.

### Gelände

Die Sim kennt sieben Terrain-Typen und keine Höhen. Das Gelände der Szene ist daraus abgeleitet (`game/terrain3d.*`):
Land liegt auf 0, Wasserkacheln bilden den Meeresboden unter einer halbtransparenten Wasserebene; Flüsse sind Rinnen,
Brücken ein Deck darüber, Berge ein Gipfel je Kachel. Gebaut wird in 32×32-Chunks, sobald sie ins Bild kommen; ein
Chunk entsteht neu, wenn sich sein Terrain oder seine Straßen ändern.

**Die Küste folgt nicht den Kachelkanten** ([Devlog 058](docs/devlog/058-wasser-und-kueste.md)). „Land oder Wasser"
wird als Feld gelesen — 1 bzw. 0 in jeder Kachelmitte, dazwischen interpoliert —, die Uferlinie ist dessen
0,5-Linie: gerade Küsten liegen auf der Kante, Ecken werden rund, Treppen zu Schrägen. Das ist reine Darstellung; für
die Sim bleibt eine Kachel ganz Land oder ganz Wasser. Küstenkacheln sind dafür feiner vernetzt, und
`terrain3d::tileSurface` ist die eine Quelle für Netz, Fahrhöhe und Mausstrahl.

Tiefenverlauf, Schaumsaum und Brandung rechnet `shaders/mesh.frag.hlsl` am Meeresboden, die Wellen
`shaders/water3d.frag.hlsl` — gebogen und in der Ferne ausgeblendet, damit sie nicht als Streifen erscheinen.

Der Boden trägt vier Texturen — `terrain:grass`, `terrain:sand`, `terrain:rock`, `terrain:forest` aus `models.json` —,
je Ecke gewichtet aus den vier Kacheln, die sie teilen: sie gehen ineinander über wie die Farben. Straßen nehmen
`terrain:road`, Brücken `terrain:bridge`.

### Licht und Schatten

Die Sonne wirft Schatten über eine Tiefenkarte, die jedes Bild neu aus ihrer Sicht gezeichnet wird
([Devlog 056](docs/devlog/056-licht-schatten-texturen.md)). Sie deckt genau den sichtbaren Ausschnitt
(`gfx/shadow_fit.h`) und blendet in der Ferne aus. Schatten, Kantenglättung und Texturen stellt man im Spiel unter
**Einstellungen → Grafik** ([Devlog 057](docs/devlog/057-grafik-einstellungen.md)); `--shadows N` und `--msaa N`
überschreiben das für einen Start.

### HUD-Grafik & Font

Das HUD ist eine Sprite-Schicht über der Szene. Seine Grafiken liegen als SVG unter `assets/svg/<kategorie>/<name>.svg`,
werden zur Laufzeit mit plutosvg in der benötigten Pixelgröße (HUD-Skalierung) auf einem eigenen Thread gerastert und in
einen 4096²-Atlas gepackt; das Ergebnis liegt im Disk-Cache (`%APPDATA%\neuland\atlas\`, Key = Hash(SVG) + Scale).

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
zusätzlich `radius` (Abstandsabfall in Kacheln) und werden quer zur Blickrichtung geschwenkt (in Vierteln: das
Panorama folgt der nächsten Vierteldrehung der Kamera).
`requireWorking: false` schaltet die Bedingung „das Gebäude produziert gerade" ab (nötig fürs Kontor, das keine
Produktion hat).

Ein Gebäude klingt nur, wenn es tatsächlich arbeitet (`sim::WorkStatus::Working`) — ein Holzfäller ohne Wald oder
ohne Straßenanschluss verstummt, das ist gratis akustisches Feedback. Unterhalb `buildingMinZoom` schweigen alle
Gebäude-Layer, die Terrain-Betten bleiben. Alle Pegel gleiten mit `slewPerSecond` auf ihr Ziel zu, damit Scrollen
überblendet statt zu knacken.

**Der Zoom bestimmt den Gesamtpegel des Ambientes** (`zoomVolume`): ganz herausgezoomt ist die Welt leise, beim
Hineinzoomen wird sie voll. `minVolume` gilt bei `minZoom` und darunter, ab `maxZoom` ist voller Pegel; dazwischen
läuft es über dieselbe Kurvenform wie die Layer (`exp`). „Zoom" ist dabei Vorgabe-Abstand der Kamera geteilt durch
den aktuellen (1 = Startansicht, größer = näher). Mit den Vorgaben (20 % bei 0,5×, voll ab 2×) ergibt das bei
0,5 / 0,75 / 1 / 1,25 / 1,5 / 2× 20 / 33 / 47 / 60 / 73 / 100 %. **Nur das Ambiente** ist betroffen — Musik und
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
| `footprint [w,h]`, `category`, `name` | Grundfläche, Baumenü-Kategorie, Anzeigename (das Aussehen steht unter der Def-ID in `models.json`) |
| `terrain [...]` | bebaubares Terrain (Default `grass`, `beach`; Namen `deep_water`, `water`, `beach`, `grass`, `forest`, `mountain`, `river`) · `coast: true` = braucht Wasser-Nachbar (Fluss zählt nicht). Wald zählt als Gras und wird beim Setzen gerodet (Devlog 027) |
| `bridge { money, <ware>: n }` | nur an der Straße (`road`): die Straße darf auf `river` und kostet dort diese Brückenkosten statt `cost` (Devlog 029); Ufer-Regel `hasBank` |
| `fertility "grain"` | Insel muss diese Fruchtbarkeit haben |
| `hub: true`, `radius`, `storage` | Kontor/Markthaus: `radius` ist **Bau- und Anbindungsradius** (Chebyshev, Footprint zu Footprint) — gebaut werden darf nur im Radius eines Hubs derselben Insel, auch Straßen und Markthäuser (der Bauradius wächst also nur über weitere Markthäuser); `storage` addiert Lagerkapazität je Ware |
| `resource { terrain [...], buildings [...], radius, tiles }` | Effizienz: Anzahl passender Tiles im Radius ÷ `tiles` (geclampt 1–100 %; 0 Tiles = „Kein Rohstoff"); zählen Terrain (Holzfäller: 20 Wald-Tiles in r3, Fischer: 12 Wasser-Tiles in r3) **oder** lebende Gebäude der genannten Defs (Getreidefarm: 12 `field_grain` in r3, Schaffarm: 12 `pasture`). Wird pro Tick neu berechnet |
| `field: true`, `for: "<hof>"` | Feld/Weide: flaches 1×1-Nutztile ohne Produktion, nur im `resource`-Radius eines lebenden Hofs der Def `for` baubar („kein passender Betrieb im Radius"); im Szenario ohne Abstand/Straße |
| `production { input {ware: n}, output "ware", outputAmount, cycleTicks }` | ein Zyklus = `cycleTicks` Ticks (0,1 s); Inputs kommen am Zyklusstart aus dem eigenen Eingangspuffer (max. 2 Inputs), Output geht am Ende in den eigenen Ausgangspuffer (voll ⇒ „Lager voll") |
| `upgrades` | Ausbaustufen eines Hubs (Devlog 065): Liste `{ name, cost, requires { tier, residents }, storage, carts, upkeep }` — Stufe II, III, …; jede ersetzt Lager/Karren/Unterhalt der Stufe davor (fehlende Werte erbt sie). `requires`: so viele Einwohner der Partei in Häusern dieser oder einer höheren Stufe. Ausgebaut wird im Info-Panel („Ausbauen zu …", Command `UpgradeBuilding`); Bauradius bleibt gleich |
| `carts`, `buffer`, `inputBuffer`, `fetchRadius` | Logistik pro Def: Karren (Kontor 2, Markthaus 2, Verarbeiter Default 1), Ausgangspuffer, Eingangspuffer je Input, Abhol-Radius des Verarbeiters. Globale Defaults im Top-level-Block `logistics { cartSpeed (Tiles/s), cartCapacity, outputBuffer, inputBuffer, fetchRadius, retryTicks }` |
| `cost { money, <ware>: n }` | Baukosten: Geld wird beim Setzen abgezogen (darf negativ werden), Waren müssen im Insel-Lager liegen („Material fehlt") |
| `residence: true`, `upkeep` | Wohnhaus (Stufen aus `population.json`, Einwohner-Karren) · Unterhalt in Gold/min |
| `kontor`, `pier`, `indestructible`, `buildable`, `road` | Flags (`pier`: Anleger — Schiffe docken im Abstand ≤ 1 an; `road`: Straße — seit M19 keine Gebäude-Instanz, sondern `Tile::roadOwner`; die Def trägt nur Kosten, Terrain, Sprite, Kategorie, alles andere — Footprint ≠ 1×1, Produktion, Karren, Unterhalt, Hub … — wird beim Laden mit Warnung verworfen) |

### Schiffe (`assets/defs/ships.json`)

| Feld | Bedeutung |
|---|---|
| `nav { coastPenalty }` | Kostenfaktor für Wasser-Tiles neben Land/Kartenrand in der Pfadsuche (3 = Schiff hält sich in offenem Wasser, enge Kanäle bleiben befahrbar) |
| `nav { maxNodes, waterSearchRadius }` | M18: Knotengrenze je A\*-Suche (danach „kein Seeweg" statt Vollsuche über den Ozean; 160² braucht max. ~1 500, 512² ~7 300) und Ringe der Suche nach dem nächsten Wasser-Tile um ein Landziel |
| `ships[] { id, name, speed, turnTicks, holdSlots, slotCapacity }` | Schiffstyp (Modell `ship:<id>` in `models.json`): Tempo in Tiles/s, Ticks je 45°-Drehschritt, Laderaum (ab M7) |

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

**Ausbau & Ziegel (Devlog 065):** Kontor (I–IV) und Markthaus (I–III) lassen sich im Info-Panel ausbauen
(„Ausbauen zu Kontor II", Command `UpgradeBuilding`). Jede Stufe bringt Karren, das Kontor zusätzlich Lager je Ware
für die ganze Insel (100/170/250/330); freigeschaltet über die Bevölkerung (30 Siedler, 100 bzw. 250 Bürger, alle
Inseln, höhere Stufen zählen mit), bezahlt mit Gold, Holz und ab Kontor III/Markthaus II mit **Ziegeln**. Das Kontor kostet auf jeder Stufe 15 Gold
Unterhalt pro Minute; jede Partei startet mit 20 Holz, 20 Werkzeug und 30 Nahrung (`population.json`, alle Karten). Die
macht der **Steinmetz** (`stonemason`, 2,9/min) aus den Berg-Tiles in seinem Radius — Ziegel gibt es also nur auf
Inseln mit Bergen. Die Produktionsraten folgen den Gebäudeverhältnissen des Vorbilds (4 Höfe : 2 Mühlen : 1
Bäckerei, 2 Schaffarmen : 1 Weberei, gut 2 Zuckerfarmen : 1 Brennerei), Umwandlung jeweils 1:1.

**Szenario-Zeitleiste** (`assets/scenarios/*.json`, optional `timeline`): Schritte zu festen Sim-Ticks für Schiff 1 —
`{ "tick": N, "sail": { "island": 2 } | { "tile": [x, y] } }`, `"found": { "island": 2 }`, `"load"`/`"unload": { "wood": 40 }`,
`"build": { "island": 2, "roads": true, "buildings": [ ... ] }`. Insel-Ziele werden erst beim Ausführen aufgelöst
(Anleger der Insel; unbesiedelt: prospektiver Anleger neben dem besten Kontor-Platz). `--demo`, `sim_headless` und der
Abnahmetest spielen dieselbe Zeitleiste ab; `demo.json` erreicht den ersten Bürger nach ~23 Spielminuten. Seit Devlog 065
startet jede Partei mit 20 Holz: die Demo baut ihre Siedlung deshalb in `build`-Etappen auf Insel 1 (jede so groß, wie das
bis dahin geschlagene Holz reicht) und gründet die Kolonie erst bei Minute 17.

**Bauplatz-Fenster** (M18): `"window": { "x": -10, "y": -8, "w": 21, "h": 19 }` (Default = das alte feste Fenster) legt
fest, wo `buildSettlement` relativ zum Kontor Plätze sucht — auf großen Inseln mit Küsten-Kontor braucht es mehr,
und ein `build`-Schritt darf ein eigenes `window` haben (Kontor B liegt oft an einer anderen Küste). Fällt ein Posten
nicht vollständig, warnt die Sim (`szenario: 'markthaus' nur 0/1 gesetzt …`) statt zu schweigen. `demo_512.json` ist die
Demo für `islands_512.json` (Zeitleiste auf die längere Überfahrt gestreckt).

### Bevölkerung & Geld (`assets/defs/population.json`)

| Feld | Bedeutung |
|---|---|
| `economy { startMoney, moveInTicks, moveOutTicks, advanceTicks, declineTicks, houseBuffer, houseReorder, houseShareStep, walkerSpeed, walkerCapacity, growthMaxTax, stayMaxTax }` | Startgeld; Zuzug/Abwanderung-Intervalle; Ticks bis Auf-/Abstieg; Hausvorrat je Bedarf; Nachbestellschwelle (0 = houseBuffer) und Stufenplan je Insel (0 = aus, siehe Logistik); Tempo/Kapazität der Einwohner; Steuer-Schwellen in % (Zuzug bis `growthMaxTax`, Abwanderung ab `stayMaxTax`+1) |
| `tiers[] { id, name, maxResidents, taxPerResidentPerMinute, needs[] }` | Stufen (Pioniere → Siedler → Bürger; Modell `tier:<id>` in `models.json`), Steuer je Einwohner |
| `needs[] { goods [...], perResidentPerMinute, forAdvance }` | Bedarf: Alternativliste (Bürger: Alkohol **oder** Tabak), Verbrauch je Einwohner und Minute, in **Tausendstel-Schritten** geladen (0,008 ist darstellbar, 0,0004 wird zu 0); `forAdvance` zählt nur für den Aufstieg, nicht für die Grundzufriedenheit |

Häuser (`residence: true` in `buildings.json`) haben einen **Einwohner-Karren**, der beim aktiven Kontor/Markthaus
im Radius (Straße nötig) Waren aus dem Insel-Lager holt (`walkerSpeed`, `walkerCapacity`) und im Hausvorrat
(`inStock`, max `houseBuffer`) ablegt — er lädt nur, was dort noch hineinpasst, `houseBuffer` ist also Schwelle
und Obergrenze zugleich (dasselbe gilt für `inputBuffer` der Verarbeiter). Verbrauch läuft pro Tick aus dem Vorrat. Grundbedürfnisse erfüllt und
Steuer ≤ `growthMaxTax` ⇒ Zuzug; ein Grundbedürfnis fehlt oder Steuer > `stayMaxTax` ⇒ Abwanderung; volles Haus mit
**allen** Bedürfnissen für `advanceTicks` ⇒ nächste Stufe (Modell wechselt, Einwohner bleiben); Grundbedarf
`declineTicks` lang unerfüllt ⇒ eine Stufe zurück. Steuern: `residents × taxPerResidentPerMinute ×
Island::taxRate[tier]` — der Satz gilt **je Stadt/Insel** (Command `SetTax{island, tier, percent}`, HUD-Slider je
Stufe); Unterhalt: `upkeep` (Gold/min) je Gebäude in `buildings.json`; Baukosten beim Setzen (`cost.money` — Geld
darf negativ werden; `cost.<ware>` muss im Insel-Lager liegen, sonst „Material fehlt").

### Logistik (Pull-Modell)

Nichts wird geliefert, alles wird **abgeholt** (`sim/logistics.h`, Karren sind Sim-Zustand und im `worldHash`):

- **Hub-Karren** (Kontor/Markthaus) holen bei Betrieben im Hub-Radius mit Straßenzugang ab — bevorzugt den mit dem
  größten Puffer, bei Gleichstand den **nächstgelegenen** ([Devlog 059](docs/devlog/059-abholreihenfolge-und-auslastung.md);
  volle Puffer sind alle gleich groß, vorher gewann dann immer der älteste Betrieb) — und bringen die Ware ins
  Insel-Lager, solange dort Platz ist. Die Sim misst je Hub mit, welcher Anteil seiner Karren unterwegs ist; das
  Info-Panel von Kontor und Markthaus zeigt diese **Auslastung** und wie viele Betriebe mit vollem Puffer warten. **Verarbeiter haben Vorrang:**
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
| Mausrad / `+` `-` | stufenlos zoomen; das Rad hält den Bodenpunkt unter dem Cursor fest |
| `Q` / `E` | Ansicht weich um 90° links/rechts drehen, um den Punkt unter der Viewport-Mitte (nur Darstellung — Sim, `worldHash` und Spielstand-Format bleiben gleich) |
| Rechte Maustaste + Ziehen | Kamera schieben — der gegriffene Bodenpunkt bleibt unter der Maus |
| Mittlere Maustaste + Ziehen (oder `Strg` + rechte) | Kamera **frei drehen und neigen** (Neigung 22°–85°) |
| Baumenü (Tab „Bauen", Raster) / `1`–`9` | Gebäude wählen, Ghost folgt der Maus (grün = baubar, rot = nicht); Tooltip = Datenblatt; Buttons „Wald pflanzen" (Gras → Wald im Radius eines Holzfällers), „Roden" (Wald → Gras im eigenen Baugebiet, kostenlos; Bauen auf Wald rodet von selbst), „Abreißen", „Abbrechen" |
| Linke Maustaste | im Baumodus: Gebäude setzen (Straßen: Ziehen = L-Linie; Felder/Weiden/Wald pflanzen/Roden: Ziehen = alle überfahrenen Tiles); sonst: Schiff oder Gebäude auswählen → Tab „Info" + Radius-Anzeige (Klick auf Straße/frei hebt die Auswahl auf). Getroffen wird das Modell selbst, nicht sein Quader; die Auswahl trägt einen weißen Ring um die Silhouette (Devlog 055) |
| `,` / `.` | Im Baumodus: **Gebäude** links/rechts drehen (Devlog 035) — vier Stufen, der Ghost zeigt sie sofort; nicht quadratische Gebäude (Werft 3×2) belegen gedreht eine andere Fläche. Straße und Feld sind richtungslos und drehen nicht. |
| `X` | Abriss-Modus (Klick auf Gebäude; Kontor/Anleger sind unzerstörbar) |
| Rechtsklick (ohne Ziehen) | Baumodus aktiv: abbrechen · Schiff gewählt: dorthin fahren (Land → nächste Küste, eigenes Tile = Stopp) · sonst Auswahl aufheben · auf dem HUD: nichts |
| `Tab` / `N` | nächstes **eigenes** Schiff auswählen und Kamera darauf zentrieren / Kamera auf das Kontor der nächsten besiedelten Insel. Fremde Schiffe (Wimpel in Parteifarbe) lassen sich anklicken und ansehen, aber nicht befehlen (M20) |
| `Space` / `Bild ↓` `Bild ↑` | Pause an/aus / Tempo langsamer/schneller (1×, 2×, 4× — auch als Buttons in der oberen Leiste). Das Tempo lag bis Devlog 035 auf `,`/`.`; eine ältere `settings.json` wird beim Laden einmalig mit umgezogen |
| `F5` / `F9` / `F3` | Quick-Save / Quick-Load (`%APPDATA%\neuland\saves\quick.sav`) / Spielstand-Panel (auch die Speichern-/Laden-Buttons oben rechts). Dort stehen die zwei festen Stände (Quick, Autosave) und darunter **frei benannte** — Name eintippen, `Eingabe` oder „Speichern"; Laden und Löschen je Zeile (M22) |
| `O` | Einstellungen (Schraubenschlüssel oben rechts) — Gruppen „Allgemein", „Anzeige" (Fenstergröße, Vollbild, VSync, Grafikkarte, unter Linux auch Videotreiber), „Grafik" (Schatten, Kantenglättung, Texturen — wirkt sofort), „Tasten" (Belegung ändern) und „Sound" |
| `H` / `?` | Tastenübersicht ein/aus (wird aus der Belegung erzeugt, zeigt also immer die eigenen Tasten) |
| `Tab` / `Shift+Tab` (im Fenster) | Fokus zum nächsten/vorigen Widget; `Space`/`Eingabe` löst aus, Pfeile ← → bewegen einen Regler, `Pos1`/`Ende` an die Enden (M22) |
| Rechtsklick auf Kontor/Anleger | Schiff gewählt: fährt zum Anleger dieser Insel und legt an |
| Minimap (Seitenleiste unten) | Klick oder Ziehen springt mit der Kamera dorthin |
| Kompass-Leiste (über der Minimap) | Pfeil-Knöpfe drehen die Ansicht links/rechts, die Rose zeigt die nächste Vierteldrehung der freien Kamera (Tooltip nennt sie); Klick auf die Rose dreht zurück auf Norden |
| Mausrand des Spielfelds | Kamera scrollt (Edge-Scroll), nicht während eines Drags; abschaltbar in den Einstellungen |
| `Esc` | Offenes Fenster schließen → sonst Baumodus abbrechen → sonst Auswahl aufheben → sonst **Hauptmenü** (Pause; beenden nur dort, M20) |
| `F1` | Debug-Panel (ImGui) an/aus — standardmäßig aus |
| `F2` | Atlas-Seite 0 und Glyph-Atlas als PNG in den Cache-Ordner dumpen |

`neuland.exe --size 1920x1080 --overview --demo --skip N --load <datei.sav> --map <islands.json> --scenario <szenario.json> --human-island N --opponent N[:easy|normal|hard] --uiscale X --speed X --pause --no-ai --sync-sim --sync-ai --sync-raster --raster-threads N --nosound --novsync --lowpower --debug --msaa N --shadows N --cam3d yaw,pitch,abstand[,x,z] --model-sheet --select x,y --demolish-at x,y --place-at id,x,y --settings <gruppe> --gfx-cycle` —
`--map` startet auf einer anderen Karte (statt über das Hauptmenü), `--human-island`/`--opponent` (mehrfach) setzen die Partie ohne Menü (M20), `--village N[:profil]`/`--no-villages` die Eingeborenendörfer (M21), `--no-rivers` lässt die Flüsse weg (Devlog 029), `--scenario` wählt die Szenario-Datei für `--demo` (z. B. `demo_512.json`);
**`--msaa 1|2|4|8`** stellt die Kantenglättung der Szene, **`--shadows 0|2048|4096|…`** die Kantenlänge
der Schattenkarte (0 = keine Schatten) — beide für diesen Start, statt der Werte aus Einstellungen → Grafik;
**`--settings grafik`** öffnet das Einstellungen-Fenster beim Start in einer Gruppe, **`--gfx-cycle`** schaltet alle
zwei Sekunden die nächste Grafik-Kombination durch (beides für Sichtprüfungen ohne Maus, Devlog 057); **`--cam3d 125,27,60`** setzt die Startansicht
(Yaw und Neigung in Grad, Abstand in Tiles) für Sichtprüfungen ohne Maus; mit `,x,z` dahinter schaut sie auf dieses
Tile (wo gerade Karren fahren, sagt `sim_headless --list`). `--render3d` wird noch angenommen und tut
nichts mehr — die 3D-Szene ist seit [Devlog 054](docs/devlog/054-sprite-pfad-entfernt.md) der einzige Renderer.
**`--model-sheet`** zeigt statt der Welt alle Modelle aus `assets/defs/models.json` in einem Raster (Devlog 053).
**`--select x,y`** wählt beim Start das Gebäude auf diesem Tile aus, **`--demolish-at x,y`** schaltet den Abriss-Modus
ein und hält die Maus über dem Tile — beide für Sichtprüfungen ohne Maus (Kontur, Treffertest; Devlog 055).
**`--place-at id,x,y`** wählt die Def `id` im Baumodus und hält die Maus über dem Tile (Effizienz-Schild, Devlog 067).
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
Platzierungs-Feedback zum Tile unter der Maus; bei Holzfäller, Fischer und Steinmetz steht die Effizienz zusätzlich auf
einem Schild über dem Geisterbild, Devlog 067), **Lager** (Inselwahl sobald zwei Inseln besiedelt sind, Kapazität,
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
`sim_headless --minutes N` überein (zuletzt geprüft: `demo` + 15 Minuten ⇒ `e5546846861baa8b` in beiden, Devlog 065 (Start mit 20 Holz), mit und ohne `--sync-sim --sync-ai`; davor `f5ad57089d6dd738` (Ausbaustufen), Devlog 059: `2388e97031de06fc`, `88a0da3e33ea6b87` (KI-Markthäuser aus Logistikgründen, Devlog 044; Warenverteilung, Devlog 043: `e687813120e35127`; Nahrungsverbrauch nach dem Vorbild, Devlog 042: `9c9e40eada07ed22`; KI-Felder, Devlog 041: `2bb7d3587191a7cc`; Puffer-Deckel, Devlog 040: `c727504e883af865`; KI-Anschluss/Brücken, Devlog 039: `358835ef457d4f3c`; KI-Produktionsketten, Devlog 037: `d82f95beabe8bfb6`; Arbeitsradius, Devlog 031: `25c0d277dc175a44`; KI-Bautakt: `ad9589c38247ee11`; Flüsse: `04064303312fd940`; M21: `b78bf50b72a28f2b`, Rodung: `bf14b2d2dfaded3c`, M20: `b0c665dfc0682000`), mit
und ohne Sim-Thread; `neuland --demo --skip N` loggt den Wert beim Start ebenfalls). Über Gebäuden mit Problem erscheint ein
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
**Sound**: die vier Lautstärkeregler. Alles landet in `%APPDATA%\neuland\settings.json` (gehört zum
Rechner, nicht zum Spielstand) und wird erst beim Loslassen des Reglers geschrieben. `--uiscale` auf der
Kommandozeile überschreibt die eingestellte HUD-Größe — dafür gibt es einen Hinweis im Fenster.

**Ton** (M10): Die Lautstärken stehen in den Einstellungen unter „Sound" — Gesamt, Musik, Ambiente, Effekte
(0–100 %, wirken sofort). `--nosound` startet ohne Ausgabegerät; fehlt eines, läuft das Spiel stumm weiter
und sagt das in der Gruppe. Das Debug-Panel (`F1`) zeigt unter „Ton" die Pegel aller Ambiente-Layer samt Panorama —
damit lassen sich die Kurven in `audio.json` abstimmen. Musik läuft als Playlist mit Überblendung und Pausen
dazwischen, das Ambiente folgt der Kamera (Meer, Küste, Wald, Wiese, Stadt, Hafen) und arbeitende Betriebe sind
als Punktquellen zu hören.

**Spielstand** (`data/save.*`): Datei = Header `NEULANDS` + Version + Größe + FNV-1a-Prüfsumme, dahinter der komplette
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

**Rückmeldung** (M9): Bauen/Abreißen quittiert ein kurzer Blitz auf dem Footprint, Fehlklicks einen Toast mit Grund;
Status-Icons schweben leicht über den Gebäuden.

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
KI-Produktionsketten ✅ (Zwischenschritt, Devlog 037) · 3D-Szene ✅ (Devlog 052) · 3D-Modelle ✅ (Devlog 053) ·
Sprite-Renderer entfernt, 3D ist der Renderer ✅ (Devlog 054) · Interaktion: Kontur, Treffer auf die Form,
Bodentreffer ✅ (Devlog 055) · Modelle aus Blender mit Animation: Karren, Einwohner ✅ (Devlog 060), Schoner ✅ (Devlog 061), Kontor und Markthaus ✅ (Devlog 062), alle übrigen Modelle mit verspielten Animationen ✅ (Devlog 066).

Entwicklungstagebuch: **[docs/devlog/](docs/devlog/)** — ein Eintrag pro Schritt
(Entscheidungen, Messwerte, Stolpersteine).
