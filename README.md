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

## Struktur

| Verzeichnis | Inhalt |
|---|---|
| `src/core` | Typen, Math, Log |
| `src/sim` | Simulation — headless, kein SDL, deterministisch |
| `src/data` | JSON-Defs → Structs |
| `src/platform` | App-Loop, Fenster, Input, ImGui-Integration |
| `src/gfx` | SDL_GPU-Device, Sprite-Batcher, Atlas, SVG-Rasterizer |
| `src/game` | Spiel-Logik über der Sim (BuildMode, Picking, ab M8 Save) |
| `src/ui` | Debug-Panels (ImGui), später HUD |
| `assets/svg` | Sprites (SVG) |
| `assets/defs` | Gebäude, Waren, Bevölkerung (JSON) |
| `shaders` | HLSL + kompilierte SPIR-V/DXIL-Blobs |
| `tests` | doctest Sim-Tests |

### Shader

HLSL in `shaders/` wird per **dxc** nach SPIR-V (Vulkan) und DXIL (D3D12) kompiliert; die Blobs in
`shaders/compiled/` sind eingecheckt, der Build funktioniert also auch ohne dxc. Wird dxc gefunden
(`tools/dxc/bin/x64`, `H:\DEV\tools\dxc\bin\x64`, `$VULKAN_SDK/bin` oder `ANNO_DXC_DIR`), kompiliert CMake
bei Änderungen automatisch neu. **Achtung:** der dxc aus dem Windows SDK kann kein SPIR-V — den Release von
[DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler/releases) nehmen.
CMake filtert `Windows Kits`-Pfade aus und macht einen Probe-Compile (`-spirv`); ein untauglicher dxc wird
ignoriert und die eingecheckten Blobs werden benutzt. **Neuer PC:** Release-Zip nach `tools/dxc/` entpacken
(gitignored), sodass `tools/dxc/bin/x64/dxc.exe` existiert.

**Windows 11 Smart App Control** blockiert frisch gebaute, unsignierte EXEs (`anno.exe`, `sim_tests.exe`:
"Eine Anwendungssteuerungsrichtlinie hat diese Datei blockiert", CodeIntegrity-Event 3077). Fuer die
Entwicklung muss SAC aus sein (Windows-Sicherheit → App- & Browsersteuerung → Smart App Control).

### SVG-Sprites

Alle Sprites liegen als SVG unter `assets/svg/<kategorie>/<name>.svg` und werden zur Laufzeit mit plutosvg
in der exakt benötigten Pixelgröße (Zoomstufe × Display-Skalierung) gerastert und in 4096²-Atlanten gepackt.
Rasterisierte Sprites landen im Disk-Cache (`%APPDATA%\iteas\anno-poc\atlas\`, Key = Hash(SVG) + Scale).

Konvention: Basis-Tile `viewBox="0 0 64 32"`, höhere Sprites erweitern nach oben (Anker = Rauten-Unterkante).
Keine Filter, keine Masken, kein Text — Pfade, Formen, Gradienten, Clip-Paths, Opacity.

Gebäude mit w×h-Footprint (`assets/svg/buildings/`): `viewBox="0 0 (w+h)*32 H"`, **H Vielfaches von 16**
(Zoom×DPI ist ein Vielfaches von 1/16, sonst Rundungsnähte), Boden-Raute bündig unten mit der unteren Ecke bei
`x = w*32`, Anti-Seam 0,75 über den Rand. Der Renderer verankert an der unteren Rauten-Ecke und zeichnet den
Sprite in (w+h) Streifen à 32 Welt-Pixel mit eigener Tiefe (`gfx/iso.h: footprintStripDepth`), damit hohe
Nachbar-Tiles an den Flanken korrekt sortieren. Straßen: `road_base` + Halbarme `road_px/nx/py/ny`
(Nachbarschaft zur Render-Zeit). Gebäude-Definitionen liegen in `assets/defs/buildings.json`
(`sprite` = Sprite-Name; Anzeigenamen ASCII wegen ImGui-Default-Font).

## Tasten & Argumente

| Eingabe | Aktion |
|---|---|
| `WASD` / Pfeile (+`Shift`) | Kamera schwenken |
| Mausrad / `+` `-` | Zoom (8 Stufen 0,5×–3×, Rad zoomt auf den Cursor) |
| Mittlere/rechte Maustaste + Ziehen | Kamera schwenken |
| Baumenü (Fenster „Bauen") / `1`–`9` | Gebäude wählen, Ghost folgt der Maus (grün = baubar, rot = nicht) |
| Linke Maustaste | Gebäude setzen; bei Straßen Ziehen für einen Straßenzug (L-Linie) |
| `X` | Abriss-Modus (Klick auf Gebäude; Kontor/Anleger sind unzerstörbar) |
| Rechtsklick (ohne Ziehen) / `Esc` | Baumodus abbrechen |
| `F1` | Debug-Overlay an/aus |
| `F2` | Atlas-Seite 0 als PNG in den Cache-Ordner dumpen |
| `Esc` | Beenden (wenn kein Baumodus aktiv) |

`anno.exe --zoom 0..7 --size 1920x1080 --overview --demo --novsync` — `--demo` setzt per Commands eine kleine
Siedlung um das Kontor (Sichtprüfung der Sortierung).

## Meilensteine

Detaillierter Plan mit Status: **[PLAN.md](PLAN.md)** — M0 Gerüst ✅ · M1 Iso-Renderer ✅ ·
M2 Inseln ✅ · M3 Bauen ✅ · M4 Produktion · M5 Bevölkerung · M6 Schiff · M7 Seehandel ·
M8 HUD+Save · M9 Polish.

Entwicklungstagebuch: **[docs/devlog/](docs/devlog/)** — ein Eintrag pro Schritt
(Entscheidungen, Messwerte, Stolpersteine).
