# Devlog 001 — M0: Gerüst & Fenster

**Datum:** 2026-08-27 · **Stand:** Fenster, GPU-Device, ImGui-Overlay, leere Sim, Tests grün

## Was entstanden ist

- **CMake-Gerüst** mit FetchContent für alle Deps (SDL3 3.4.14, ImGui 1.92.9, plutosvg 0.0.8,
  nlohmann/json 3.12, doctest 2.5.3, stb), alles statisch. Presets für Windows-MSVC und
  Linux-GCC/Clang-ASan. `tools\build-win.cmd` baut ohne CLion (vcvars + CLion-CMake/Ninja).
- **Target-Schnitt:** `neuland_core` (core+sim+data, kein SDL) / `neuland` (Spiel) / `sim_tests`.
- **`platform/App`:** Main-Loop mit fixem 10-Hz-Sim-Tick (Accumulator, dt-Clamp 250 ms gegen
  Breakpoint-Aufholjagd) und frei laufendem Rendering; Events, DPI-Tracking
  (`SDL_GetWindowDisplayScale`), ImGui-Integration (SDL3 + SDLGPU3-Backends).
- **`gfx/GpuDevice`:** `SDL_CreateGPUDevice(SPIRV|DXIL)`, Swapchain-Claim, VSync/Mailbox-Fallback,
  Frame-Struktur (Command-Buffer, Swapchain-Textur, Render-Pass), sauberes Minimiert-Handling
  (`SDL_CancelGPUCommandBuffer`).
- Debug-Overlay: FPS, Frametime-Graph, GPU-Backend, Framebuffer-Größe, Display-Scale, Sim-Ticks.

## Ergebnis

Läuft auf D3D12, 1600×900, Display-Scale 1,25 wird korrekt erkannt, ImGui skaliert mit.
`sim_tests` grün.

## Stolpersteine

- **MSVC-Warnungs-Zirkus:** globales `/W4` kollidiert mit SDLs eigenem `/W3` (D9025-Spam).
  Lösung: strenge Warnungen nur auf eigene Targets (`neuland_set_warnings()`), Deps unangetastet.
- **Git-Bash + cmd.exe:** `cmd.exe /c "tools\build.cmd"` frisst das `/c` (MSYS-Pfadkonvertierung
  macht `C:\` daraus). Lösung: `MSYS_NO_PATHCONV=1` und absolute Windows-Pfade.
