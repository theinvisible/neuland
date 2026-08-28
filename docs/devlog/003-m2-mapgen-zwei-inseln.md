# Devlog 003 — M2: Kartengenerator, zwei Inseln, Picking

**Datum:** 2026-08-28 · **Stand:** Welt 160×160 mit Nordland + Suedgold, Insel-Panel, Tests grün

## Was entstanden ist

- **`sim/world.h` ausgebaut:** `Tile {terrain, island, building}`, `Island {id, name, bbox,
  fertilityMask, kontor, landTiles}`, `World` mit `at()/inBounds()/islandAt()`.
  `terrainHash()` (FNV-1a über Terrain+Insel-IDs) als Determinismus-Anker.
- **`sim/mapgen`:** deterministischer Generator ohne `rand()` —
  - Value-Noise (Lattice-Hash + Smootherstep, fBm mit 2–3 Oktaven)
  - pro Insel: Radial-Falloff, Küste durch grobes Rauschen verbeult (`d = dist/r + (fbm-0.5)*0.55`),
    Beach-Ring ab `d > 0.86`, Berge nur im Kern (`d < 0.45`), Waldcluster über eigenes Rauschen
  - „frühere Insel gewinnt“ bei Überlappung ⇒ Tile→Insel-Zuordnung bleibt eindeutig
  - danach **Flachwasser-Saum**: Multi-Source-BFS von allen Land-Tiles, Tiefe ≤ 3 ⇒ `Water`,
    Rest `DeepWater` — das ist die spätere Fahrrinne-Optik und Docking-Zone für M6/M7
- **`core/rng.h`:** SplitMix64 (plattformstabil, winzig).
- **Daten statt Code:** `assets/defs/goods.json` (11 Waren, `fertility`-Flag) und
  `assets/defs/islands.json` (Seed, Kartengröße, Wald-/Berg-Schwellen, Inseln mit Name, Position
  relativ 0–1, Radius, Fruchtbarkeiten). `data/Defs` lädt beides mit Validierung
  (unbekannte Fruchtbarkeit ⇒ Warnung, > 32 Waren ⇒ Fehler wegen u32-Maske).
- **Spiel:** Insel-Panel unter der Maus (Name, Terrain, Land-Tiles, Fruchtbarkeit als Klartext,
  Siedlungsstatus), Kamera startet über Nordland, `--overview` zentriert die Karte.

## Karten-Setup

| Insel | Fruchtbarkeit | Größe (Seed 20260827) |
|---|---|---|
| Nordland | Getreide, Wolle | 2472 Land-Tiles, BBox 58×59 |
| Suedgold | Tabak, Zuckerrohr | 1459 Land-Tiles, BBox 47×45 |

Bürger brauchen ab M5 Alkohol/Tabak — gibt es nur auf Suedgold ⇒ der Handelszwang ist
bereits in den Daten angelegt.

## Tests

Defs-Parsing (inkl. disjunkter Fruchtbarkeits-Masken) · Mapgen-Determinismus (gleicher Seed ⇒
gleicher Hash, anderer Seed ⇒ anderer) · jedes Land-Tile gehört genau einer Insel, Wasser keiner ·
keine Insel berührt den Kartenrand (Schiffe müssen außenrum kommen).

## Stolpersteine

- ImGuis Default-Font ist ASCII-only — ein „—“ im Panel wurde als `?` gerendert. Bis zum eigenen
  HUD-Font (M8): keine Nicht-ASCII-Zeichen in ImGui-Strings.
- 9414 sichtbare Tiles bei Übersichts-Zoom: Prepare 1,9 ms, immer noch 1 Draw-Call — der
  M1-Renderer trägt die größere Karte ohne Anpassung.
