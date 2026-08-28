# Devlog 002 — M1: SVG → Atlas → Sprite-Batcher, Iso-Kamera

**Datum:** 2026-08-27/28 · **Stand:** Iso-Testinsel aus SVG-Tiles, 8 Zoomstufen, 1 Draw-Call

## Was entstanden ist

- **Shader** (`sprite.vert/frag.hlsl`): instanced Quads — 6 Vertices pro Instanz aus `SV_VertexID`,
  kein Vertex-Buffer für Geometrie; Instanz = Screen-Rect (px), UV-Rect, Tint (UBYTE4_NORM).
  Premultiplied-Alpha-Blend (`ONE, ONE_MINUS_SRC_ALPHA`). Resource-Layout nach SDL_GPU-Konvention
  (Vertex-Uniforms `b0,space1`; Fragment-Sampler `t0/s0,space2`).
- **`gfx/SvgRasterizer`:** Interface + plutosvg-Implementierung. plutosvg rendert direkt in
  Zielgröße (`plutosvg_document_render_to_surface`), Ausgabe ist premultiplied ARGB (nativ) →
  Umwandlung nach RGBA, premultiplied beibehalten (bessere Filterung an Alphakanten).
- **`gfx/Atlas`:** mehrseitig, 4096², Shelf-Packer mit 2 px Padding, CPU-Kopie bleibt für
  Debug-Dump; Upload nur des Dirty-Rects per Copy-Pass.
- **`gfx/SpriteLibrary`:** scannt `assets/svg/**`, Name = relativer Pfad ohne Endung. Pro
  Scale-Stufe (Zoom × DPI) ein eigener Atlas, lazy gerastert. **Disk-Cache**: Key =
  FNV-1a(SVG-Bytes) + Scale → zweiter Start rastert nichts mehr.
- **`gfx/SpriteBatch`:** bis 65k Instanzen, stabile Sortierung nach Tiefe, Draw-Runs pro
  Atlas-Textur, Positionen pixel-gerundet. Upload vor dem Render-Pass (Copy-Pass), dafür neuer
  `IGame::prepare()`-Hook zwischen `beginFrame` und Render-Pass.
- **`gfx/iso.h`:** Tile↔Welt↔Screen (Basis-Raute 64×32), Kamera mit Zoomstufen-Tabelle,
  ganzzahligem Welt-Ursprung (Pixel-Snapping) und `zoomAt(cursor)` (Punkt unterm Cursor bleibt).
- Platzhalter-SVGs: 6 Terrain-Tiles + Cursor. Kniff gegen AA-Nähte: Rauten-Polygon 0,75 Einheiten
  über die viewBox hinaus gezogen (wird geclippt, deckt aber die Kanten-Antialiasing-Lücken ab).

## Die Zoom-Regel (wichtigste Erkenntnis)

Tile-Größe **und** alle Tile-Positionen müssen bei jeder OS-DPI-Skalierung (1,0/1,25/1,5/1,75/2,0)
auf ganzen Pixeln landen, sonst Halbpixel-Nähte. Positionen sind Vielfache von 16 Welt-Pixeln ⇒
**Zoom muss Vielfaches von 0,25 sein**. Stufen: 0,5 · 0,75 · 1 · 1,25 · 1,5 · 2 · 2,5 · 3.
Ein doctest prüft alle 8×5 Kombinationen — Regel kann nicht mehr unbemerkt brechen.

## Ergebnis (gemessen, RTX 4090, 125 % Scaling)

~3300–10000 sichtbare Tiles · **1 Draw-Call** · Prepare 0,3–1,9 ms · 240 fps (VSync-Cap) ·
Zoomwechsel rastert einmal (~10 ms für 7 Sprites), danach Disk-Cache-Hits.

## Stolpersteine

- **Windows-SDK-dxc kann kein SPIR-V** („SPIR-V CodeGen not available") — die `-spirv`-Option
  steht trotzdem in der Hilfe. Lösung: offizieller DirectXShaderCompiler-Release von GitHub
  (bringt auch `dxil.dll` fürs Signieren mit), liegt unter `H:\DEV\tools\dxc`.
- `[[vk::location(n)]]` erzeugt beim DXIL-Compile eine ignored-attribute-Warnung →
  `-Wno-ignored-attributes` nur für den DXIL-Aufruf.
