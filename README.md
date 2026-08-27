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
| `src/game` | Spiel-Logik über der Sim (Build-Mode, Picking, Save) |
| `src/ui` | Debug-Panels (ImGui), später HUD |
| `assets/svg` | Sprites (SVG) |
| `assets/defs` | Gebäude, Waren, Bevölkerung (JSON) |
| `shaders` | HLSL + kompilierte SPIR-V/DXIL-Blobs |
| `tests` | doctest Sim-Tests |

## Tasten

`F1` Debug-Overlay, `Esc` beenden.

## Meilensteine

Siehe Plan — M0 Gerüst · M1 Iso-Renderer · M2 Inseln · M3 Bauen · M4 Produktion · M5 Bevölkerung ·
M6 Schiff · M7 Seehandel · M8 HUD+Save · M9 Polish.
