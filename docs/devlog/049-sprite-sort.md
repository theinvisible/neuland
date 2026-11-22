# 049 — Der SpriteBatch sortiert Schlüssel, nicht Nutzlast

**Auftrag (2026-09-20):** „ok bitte punkt 1 und punkt 3 planen" — M23 Punkt 1 aus PLAN.md: `SpriteBatch::upload`
entschlacken. Punkt 3 (Kachelschleife) ist [Devlog 050](050-kachelschleife.md).

## Ausgangslage

`SpriteBatch::upload` sortierte jeden Frame den ganzen `std::vector<SpriteInstance>` per `std::stable_sort` nach
`depth` — 56 Bytes je Sprite, davon las der Shader (`sprite.vert.hlsl`) nur die ersten 36 (`rect`, `uv`, `color`);
`depth`, `texture`, `clip`, `flags` fuhren als Ballast mit. `stable_sort` holt sich dafür einen Temp-Puffer von ~N/2
Elementen (bei 16 000 Sprites ~450 KB) **je Frame**, und danach kopierte ein `memcpy` die volle Nutzlast (~900 KB) in
den gemappten Transfer-Buffer. Der Messstand in PLAN.md nannte `Sort` mit 0,17–0,19 ms den größten Einzelposten in
`prepare()`.

Drei Dinge waren dabei nicht verhandelbar, und alle drei stehen im Code als Vereinbarung:

1. **Gleiche Tiefe ⇒ Einfügereihenfolge.** Das HUD legt seine Ebenen bewusst auf exakt gleiche Tiefen
   (`ui::kHudDepth + Layer`) und verlässt sich für Hintergrund → Rahmen → Icon → Text innerhalb einer Ebene auf die
   Reihenfolge der Aufrufe. `anim.h` erklärt, warum die Radius-Raute *unter* dem Gebäude-Overlay landet (gleiche Tiefe,
   Raute kommt aus der Kachelschleife, also früher). Und `game_hud.cpp` pickt Schiff-vor-Gebäude mit `>=`, weil
   `ships_.draw` nach `prepareBuildings` läuft — dazu gibt es einen Test. Ein instabiler Sort hätte alle drei still
   gebrochen.
2. **Negative Tiefen.** Boden, Wasser, Schaum und Straße liegen bei −1e5 ± 0,5, das HUD bei 2e6. Ein Schlüssel muss
   die Float-Ordnung über das Vorzeichen hinweg tragen.
3. **Kein Bucket-Sort auf Viertelschritte.** `gfx::entityDepth` ist für Karren und Schiffe stetig — die Tiefe wandert
   mit der Position im Tile. PLAN.md hatte das vorab ausgeschlossen, und es stimmt: Buckets hätten Karren ruckeln
   lassen.

## Der Bau

**`gfx/sprite_sort.h`**, SDL-frei, zwei Bausteine:

- `depthKey(f32)`: `std::bit_cast<u32>`, dann Komplement für negative Werte und gesetztes Vorzeichenbit für positive —
  die klassische Abbildung, mit der unsigned-Ordnung gleich Float-Ordnung ist. Eine Zeile Sonderfall: `-0.f` wird zu
  `+0.f`, weil `stable_sort` beide als gleich behandelte und der Schlüssel das auch tun muss (sonst läge eine −0-Tiefe
  knapp *unter* 0 statt in der Einfügereihenfolge). Niemand erzeugt −0, aber das Default-Argument von `draw()` ist
  `0.f`, und die Vereinbarung soll nicht an einem Vorzeichenbit hängen.
- `radixSortStable(SortItem* a, SortItem* b, n)`: stabiles LSD-Radix über `{key, idx}`-Paare, 4 Passes × 8 Bit. Ein
  einziger Lesedurchgang füllt alle vier 256er-Histogramme (1 KB je Pass, bleibt in L1); ein Pass, in dem alle Schlüssel
  dasselbe Byte haben, wird übersprungen. Zurück kommt der Zeiger auf den Puffer, in dem das Ergebnis liegt.

Warum **Paare statt Permutation**: der Plan sprach von „sortiert wird eine Permutation". Eine Permutation über einem
getrennten Schlüsselarray heißt in jedem Pass `keys[perm[i]]` — eine Indirektion mit Cache-Miss je Element. Die Paare
(8 Bytes) liest jeder Pass sequenziell, und Stabilität ist inhärent, kein Index-Tiebreak nötig.

Warum **4×8 statt 3×11**: bei 10 000–16 000 Elementen dominiert der Scatter, nicht die Zahl der Passes; 2048
Scatter-Ziele je Pass stören das Write-Combining stärker, als ein vierter Pass kostet.

**`SpriteBatch`** hält jetzt drei Spalten in Einfügereihenfolge: `gpu_` (`SpriteGpu`, 36 B — exakt das Shader-Layout,
`static_assert`), `meta_` (`texture`, `clip`, `flags`, 16 B) und `items_` (`{key, idx}`); dazu `scratch_` als zweiter
Radix-Puffer. Alle vier sind in `init` auf `capacity` reserviert — nach dem Aufwärmen allokiert `upload` nichts mehr.
`drawRect` bildet den Schlüssel gleich beim Einfügen (drei ALU-Ops, ersetzt das Speichern des Floats).

`upload` macht drei Dinge: sortieren (→ `sortMs_`, weiter reine Sortierzeit, vergleichbar mit dem alten Wert), dann
**in einer Schleife** die 36 Bytes aus `gpu_[idx]` in Sortierreihenfolge in den gemappten Puffer schreiben und aus
`meta_[idx]` die Runs bilden — streng aufsteigend schreiben, nie aus dem gemappten Speicher lesen (der ist auf vielen
Treibern write-combined) —, dann Copy-Pass. Die Gesamtzeit ist neu als `Upload` im F1-Panel; `Sort` steht daneben.
VBO und Transfer-Buffer sind mit 36 statt 56 Bytes je Slot ein Drittel kleiner (2,4 statt 3,7 MB bei 65 536).

## Messung

Release, Linux/GCC 15, 2560×1600, DPI 1,25, `--demo --skip 600 --novsync --nosound --speed 0 --debug`: die Sim steht
(`--speed 0`), damit die Sprite-Zahl zwischen den Läufen identisch bleibt — 9458 Sprites, 13 Draw-Calls in **jedem**
Lauf vorher wie nachher, und `--debug` öffnet das F1-Panel beim Start (die Läufe waren ferngesteuert, Tasten erreichen
SDL unter XWayland nicht, siehe Devlog 048). Ablesung nach 16 s, EMA eingeschwungen.

| Zoom 0 (7857 Tiles) | vorher | nachher |
|---|---|---|
| `Sort` | 0,19 ms | **0,06 ms** |
| `Upload` (ganz) | — | 0,10 ms |
| `Prepare` | 0,49 ms | **0,34 ms** |
| fps (`--novsync`) | 1320 | 1490 |

| Zoom 4 (1239 Tiles, 2356 Sprites) | vorher | nachher |
|---|---|---|
| `Sort` | 0,05 ms | **0,02 ms** |
| `Prepare` | 0,27 ms | 0,25 ms |

Die alte MSVC-Messbasis (16 196 Sprites bei 4K) ist auf dieser Box nicht reproduzierbar (2560×1600, andere Kamera);
deshalb steht der Nachtrag in PLAN.md als eigene Tabelle mit eigener Basis.

## Tests

Zwei doctest-Fälle, headless, ohne CMake-Änderung (der Header ist SDL-frei):

- `depthKey` ist ordnungstreu über alle echten Tiefenbänder (Wasser … HUD-Tooltip, dazu ±0, ±1, ±3,4e38): für alle
  Paare `(a < b) == (key(a) < key(b))` und `(a == b) == (key(a) == key(b))`.
- `radixSortStable` gegen `std::stable_sort` als Orakel: HUD-Muster (13 Schlüssel, viele exakte Gleichstände) gemischt
  mit stetigen Entity-Tiefen und Bodenbändern, n ∈ {0, 1, 2, 255, 256, 257, 5000}; alle gleich → Identität; Schlüssel,
  die sich nur in einem Byte unterscheiden (Pass-Skip greift dreimal); 20 000 Zufallsschlüssel. Geprüft werden Schlüssel
  **und** Index — der Index ist der Gleichstandsbeweis.

## Stolpersteine

- Der erste Plan-Entwurf wollte `depthKey` erst in `upload` bilden; das wäre ein Extra-Pass über 16 000 Floats. Beim
  Einfügen ist er umsonst — und genau dort landet `drawRect` in Devlog 050 als Inline-Funktion.
- `SpriteInstance` kam außerhalb von `sprite_batch.*` nirgends vor (geprüft), `footprint_draw.h` ruft nur `draw`/
  `drawRect` mit unveränderter Signatur — der Umbau blieb in zwei Dateien plus Header.

`worldHash` und Save-Format unberührt (`neuland_core` nicht angefasst). `ctest` grün.
