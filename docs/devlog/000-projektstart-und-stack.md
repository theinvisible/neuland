# Devlog 000 — Projektstart & Stack-Entscheidung

**Datum:** 2026-08-27

## Worum geht's

Ein Aufbau-POC nach klassischem Vorbild mit komplett eigener Engine. Kernschleife: Insel besiedeln →
Produktionsketten → Bevölkerungsaufstieg → zweite Insel mit Handelszwang → manueller Seehandel
per Schiff → Kontor auf Insel B gründen. Geschätzter Umfang inkl. Seehandel: **~300–440 h**.

Ursprünglich war eine Web-Variante (TypeScript + WebGL2) angedacht, verworfen zugunsten
**nativ Desktop, Windows + Linux, Single Binary** — passt besser zu den eigenen Anforderungen
(leichtgewichtig, kein Browser-Ballast).

## Stack

| Thema | Entscheidung | Warum |
|---|---|---|
| Plattform-Layer | **SDL3** | Fenster/Input/Audio/Dateisystem aus einer Hand, statisch linkbar, von Valve mitfinanziert |
| Renderer | **SDL_GPU** (Vulkan/D3D12/Metal) | moderne API ohne Vulkan-Boilerplate; eigener instanced Sprite-Batcher ist ~300 Zeilen |
| Sprache | C++20, CMake + Ninja, FetchContent | kein vcpkg nötig, ein `cmake --build` auf beiden Plattformen |
| Assets | **alle Sprites als SVG** | ein Asset für jede Auflösung; Laufzeit-Rasterisierung in Atlanten statt GPU-Vektor-Rendering |
| SVG-Rasterizer | **plutosvg** (pure C) hinter Interface | resvg wäre qualitativ besser, braucht aber aktuelle Rust-Toolchain (lokale ist von 2020); austauschbar gehalten |
| Shader | HLSL → dxc → SPIR-V + DXIL, Blobs eingecheckt | kein SDL_shadercross als Dependency (zieht DXC-Build mit) |
| UI (vorerst) | Dear ImGui | Debug + provisorisches Baumenü; eigenes Sprite-HUD ab M8 |
| Sim | headless, deterministisch, 10-Hz-Tick, Command-Queue | testbar ohne GPU, Replay-fähig, Balancing per CLI |

Verworfen: raylib (nur OpenGL, wenig Kontrolle), sokol (kein Input/Audio-Komfort), bgfx (schwerer),
wgpu-native (Rust-Toolchain), Qt/QML (20–30 MB Runtime widerspricht „leichtgewichtig"),
Roh-Vulkan (1000 Zeilen bis zum Dreieck).

## Plan

10 Meilensteine M0–M9, jeder liefert etwas Sichtbares — Details in [PLAN.md](../../PLAN.md).
Wichtigste Architektur-Regel von Tag 1: **Lager pro Insel** (teuerster nachträglicher Refactor)
und **Sim ohne SDL-Abhängigkeit**.
