# 045 — Animationen, erste Stufe: Marktkarren, Läufer, Mühle

**Auftrag (2026-09-13):** „ich möchte jetzt eine erste vorstufe von animationen hinzufügen. als erste stufe
sollen mal marktkarren, bürger und die mühle animiert werden. es soll natürlich so modular geplant sein das es
später auf alle nötigen element des spiels leicht erweitert werden kann".

**Abgestimmt vorab:** „Bürger" sind die vorhandenen Wohnhaus-Läufer (`sim::Cart` eines Gebäudes mit
`residence`) — keine dekorativen Passanten ohne Sim-Bezug. Karren und Läufer bekommen **vier echte
Blickrichtungen** statt einer Spiegelung. Das System soll auf Rauch, Drehteile an Gebäuden, Flaggen sowie
Schiffe und Felder vorbereitet sein.

## Der Befund

Bewegtes Bild gab es bisher nur punktuell und hart verdrahtet: der Wasser-Shader, der Schaum-Puls, der Bau-Blitz
und die schwebenden Status-Icons — je eine `sin()`-Zeile in `game.cpp` (M9, Devlog 014). Ein Animationssystem
gab es nicht; ein Grep über `animat|frame|sprite sheet` traf nichts.

Dabei bewegt sich längst etwas: Karren und Läufer gleiten seit M4 sub-tick-glatt über die Straßen
(`CartRenderer::position` interpoliert mit `tickAlpha_` entlang der Wegpolylinie). Nur ist jedes Sprite ein
einziges, starres Bild — ein Karren, der nach links fährt, zeigt trotzdem nach rechts, und die Mühlenflügel
stehen still, auch wenn die Mühle mahlt.

## Die Entscheidung, die alles andere klein gemacht hat

Der erste Entwurf sah einen Phasenspeicher im Main-Thread vor: ein `std::vector<f32>` je Gebäude-Handle, jeden
Frame um `dt * Tempo * Effizienz` weitergedreht. Das hätte Handle-Wiederverwendung, ein `clear()` beim Laden,
einen `--skip`-Sonderfall und eine eigene `.cpp` in zwei CMake-Listen bedeutet.

Er ist überflüssig. **Die Sim zählt bereits.** `sim/production.cpp` rechnet je Tick `b.progress += b.efficiency`
gegen `cycleTicks * kProgressScale` und macht in jedem Fehlerfall `continue` **vor** der Addition. Damit steht
`Building::progress` still, sobald nicht gearbeitet wird, skaliert mit der Effizienz, friert bei Pause ein,
läuft bei Tempo 4 vierfach — und liegt im Snapshot. Das ist exakt die Phase, die die Flügel brauchen:

```cpp
// game/anim.h — zustandslos, deshalb kann hier nichts in die Sim lecken
inline f32 workPhase(const sim::Building& b, i32 cycleTicks, f32 cycles, f32 alpha) {
    const f32 goal = f32(cycleTicks) * f32(sim::kProgressScale);
    if (!(goal > 0.f)) return 0.f;
    const bool working = b.status == sim::WorkStatus::Working;
    return gfx::animPhase((f32(b.progress) + (working ? alpha * f32(b.efficiency) : 0.f)) * cycles, goal);
}
```

`cycles` ist die Zahl der Animationsumläufe je **Produktionszyklus**. Ganzzahlig gewählt ist der Sprung am
Zyklusende (`progress` fällt auf 0) per Konstruktion nahtlos, und die Drehzahl folgt automatisch der
`cycleTicks` aus `buildings.json`. Für die Mühle: 150 Ticks (15 s) × 20 Umläufe = Vierteldrehung alle 0,75 s,
volle Umdrehung in 3 s.

Dasselbe Muster zweimal weiter: die Läufer-Phase kommt aus der **zurückgelegten Strecke** (fällt in
`CartRenderer::position` ohnehin an), die Deko-Phase aus `realTime_` mit Versatz je Objekt. Drei Antriebe, kein
Zustand, nichts zu speichern.

## Die Namenskonvention ist die Registrierung

`gfx::SpriteLibrary::init` scannt `assets/svg` rekursiv — jede neue `.svg` ist automatisch ein `SpriteId`. Daraus
folgt die einzige „Architektur", die es braucht:

```
<name>[_<dir>][_a<frame>][_r<rot>].svg
```

`_<dir>` die View-Richtung (`ViewRot::heading4` neu, `heading8` seit M6), `_a<frame>` das Animationsbild
(Bild 0 ist die Datei **ohne** Suffix), `_r<rot>` die Kartendrehungs-Variante aus Devlog 034. Die drei Achsen
sind orthogonal und komponieren: `units/cart_2_a3.svg`. Fehlt eine, greift ihr Rückfall — ein Sprite ohne `_a1`
ist eine Bildfolge der Länge 1 und verhält sich exakt wie bisher. Die vorhandenen `units/ship_0..7` erfüllen die
Konvention schon; Segel-Frames wären `ship_3_a1.svg` **ohne eine Zeile C++**.

Was nicht in den Dateinamen passt — Tempo und Ankerpunkt — steht in der neuen `assets/defs/animations.json`
(Eiserne Regel 4). Zusammen heißt das: eine neue Animation ist ein JSON-Eintrag plus ein paar SVGs.

## Zwei Platzierungen, ein Kern

**Frame-Swap** ersetzt das Basis-Sprite (Karren, Läufer; vorbereitet für Felder und Gebäude).
**Overlay** zeichnet ein zusätzliches, *mittenverankertes* Sprite darüber (Mühlenflügel; später Rauch,
Sägeblatt, Flagge). Beide benutzen dieselbe `gfx::AnimClip` und dieselben Antriebe.

Dass die Flügel ein Overlay wurden und kein Vollbild-Frame-Satz, war eine **Speicherentscheidung**: 8 Bilder ×
4 Drehvarianten des ganzen 128×112-Gebäudes wären bei Zoom 3× rund 4,1 Mio. zusätzliche Atlas-Pixel je
Zoomstufe gewesen — und Atlas-Speicher ist mit 64 MB CPU *und* 64 MB GPU je 4096²-Seite je Stufe der teuerste
Posten des Projekts (PLAN „Offene Punkte", M18.7). Als eigenes 80×80-Sprite kosten dieselben 8 Bilder ~0,46
Mio. Pixel, und weil das Flügelkreuz ein **Billboard** ist (Devlog 034: „es steht in jeder Ansicht frontal"),
braucht es gar keine `_r`-Varianten. Ein Vierzehntel der Kosten — und nebenbei die Mechanik, die Rauch und
Sägeblätter später sowieso brauchen.

![Dieselbe Mühle in zwei aufeinanderfolgenden Aufnahmen: links steht das Flügelkreuz fast aufrecht, rechts
steht es als X — die Flügel haben sich zwischen den Bildern um gut eine halbe Vierteldrehung weitergedreht,
Turm, Kappe und Felder bleiben unverändert](img/045-muehle-fluegel.png)

Der Anker steht in **Footprint-Koordinaten plus Höhe in Welt-Pixeln** — dieselbe Beschreibung, die
`gen_rot.py` für sein `billboard()` benutzt (`[1.125, 1.125, 40]`). Dadurch wandert er bei Karten- **und**
Gebäudedrehung von selbst mit, statt vier vorberechnete Pixel-Offsets zu brauchen:

```cpp
// gfx/anim.h — die Umkehrung von gen_rot.py::rot_local, an vier Zeichenstellen dieselbe
constexpr Vec2 footprintPointToView(IVec2 vOrigin, IVec2 defFp, int k, bool drawn, bool mirror, Vec2 p) {
    Vec2 l = rotFootprintPoint(p, drawn ? k : 0, defFp);
    if (mirror) l = {l.y, l.x};   // Spiegel-Rueckfall dreht (vx - vy) um und laesst (vx + vy) stehen
    return toVec2(vOrigin) + l;
}
```

Die Sortiertiefe ist `tileDepth(vOrigin + vFp - {1,1}) + 0.75` — der vorderste Footprint-Tile plus ein
Viertel. Das ist das einzige freie Fenster: über allen eigenen Streifen (`+0.5`) und über Einheiten im eigenen
Band (`entityDepth < +0.75`), aber unter hohem Terrain (`+1`), Gebäudestreifen (`+1.5`) und allem im Band
davor. Ein Gleichstand bleibt — die Radius-Rauten des nächsten Bandes liegen ebenfalls bei `+0.75`; den
entscheidet der `stable_sort` des Batches nach Einfügereihenfolge, und weil die Rauten aus der Tile-Schleife
vor `prepareBuildings` kommen, landen sie unter den Flügeln. Genau richtig für eine flache Bodenraute unter
einem Objekt, das Meter über dem Boden hängt.

## Vier Richtungen, ohne Zustand

Karren laufen auf 4-verbundenen Straßen — die Richtung des aktiven Wegsegments ist also immer achsenparallel
und fällt in der Positionsrechnung mit ab. `position()` liefert jetzt eine `Pose` mit Position, Richtung und
zurückgelegter Strecke, alles in einem Polyline-Durchlauf wie vorher:

```cpp
const gfx::AnimClip& clip = clips.dir[view.heading4(dir4Of(pose.dir)) & 3];
const u32 frame = gfx::animFrameAt(clip.count(), distancePhase(pose.travelled, clips.tilesPerCycle));
```

`ViewRot::heading4(d) = (d + 4 - r) & 3` ist die Ableitung von `heading8` — eine Vierteldrehung der Tile-Achsen
ist hier *ein* Indexschritt statt zweier. Weil die Bildfolge an der Strecke hängt und nicht an der Uhr, ist sie
geschwindigkeits- und bildratenunabhängig, und bei Pause steht `progress` still — die Animation damit auch, ganz
ohne Sonderfall.

Die Sprites erzeugt das neue `tools/gen-sprites/gen_units.py`: 4 Richtungen × 4 Bilder je Einheit, aus zwei
Zeichnungen („auf den Betrachter zu" und „von ihm weg"), jeweils gespiegelt. Nötig war der Generator, weil die
handgeschriebenen Vorgänger nicht animierbar waren — das Karrenrad hatte **keine Speichen** (eine Drehung wäre
unsichtbar geblieben), die Läuferbeine waren zwei statische Rechtecke.

## Stolpersteine

**Der Spiegel-Rückfall von `findRotated`.** Er setzt `mirror[1] = mirror[3] = true`, damit ein Gebäude ohne
gezeichnete 90°-Variante wenigstens plausibel aussieht. Für ein **richtungsabhängiges** Sprite wäre das falsch:
der Karren würde bei Kartendrehung 1 und 3 zusätzlich umgedreht, obwohl der Richtungsindex die Drehung schon
abbildet. Für ein **Billboard** ebenso. `gfx::findClip` bekam deshalb ein explizites `bool rotated` —
Gebäude-Basisbilder `true`, Einheiten und Overlays `false`.

**Die Reihenfolge im Def-Loader.** `loadAnimations` indiziert nach Gebäude-Def-Index, aber `loadTrade` baut
`buildings_` vorher noch um (`erase_if` der Dorf-Platzhalter, Anhängen der Dorf-Profile). Früher gerufen zeigten
die Overlays nach dem ersten `--map` auf die falschen Defs. Es ist jetzt der **letzte** Aufruf in `Defs::load`.

**Fünf Stellen fassen das Gebäude-Sprite an, nicht eine.** Sobald die Flügel aus `mill.svg` verschwanden, fielen
vier davon auf: der **Treffertest** (das auffälligste Teil des Bildes war nicht mehr anklickbar, der Klick fiel
auf den Boden durch), die **Auswahl-Kontur** (die markierte Mühle sah halb markiert aus), der **Bau-Ghost**
(flügellose Vorschau) und die **Bau-Menü-Kachel**. Die ersten drei bekommen das Overlay mitgezeichnet bzw.
mitgeprüft; für die Kachel erzeugt `gen_rot.py` ein statisches `mill_icon.svg`, das `Game::init` über die
Konvention `<sprite>_icon` findet — ohne neues Def-Feld.

Damit das nicht wieder auseinanderläuft, geht das Bild eines Gebäudes jetzt durch **einen** Helfer
(`Game::buildingFrame`), den `prepareBuildings`, `pickBuilding` und die Auswahl-Kontur gemeinsam benutzen. Heute
definiert keine Def eine Bildfolge, er liefert also überall das Basis-Sprite — er ist die Naht, die das später
gefahrlos macht. Devlog 038 hat vorgeführt, was es kostet, wenn Bild und Treffertest driften.

**Flackern bei noch nicht gerasterten Bildern.** `SpriteLibrary::get()` gibt für fehlende Sprites eine ungültige
Region zurück, die der Batch stillschweigend verwirft — bei einer Bildfolge hieße das „Bild 4 fehlt, der Karren
blinkt". `gfx::clipRegion` fällt deshalb auf Bild 0 zurück: die Silhouette steht kurz still, statt zu
verschwinden.

**Die Scherung der Einheiten-Sprites.** Der erste Wurf schor den Aufbau mit einer Neigung und setzte Räder und
Füße auf eine andere — der Karren stand neben seinem Schatten. Jetzt bekommt *alles* dieselbe Scherung,
einschließlich der Standlinie, und damit steht der Aufbau per Konstruktion auf seinen Rädern. Die Neigung ist
mit 0,18 bewusst flacher als die echte Iso-Neigung (0,5): der Karren ist gezeichnet größer, als er in Welt-Tiles
misst, mit 0,5 hinge der Ochse zwei Kacheln tief.

**`NoRoad` ist nicht `NotConnected`.** Der Integrationstest kappt die Straße zur Mühle und erwartete
`NotConnected` — der richtige Wert ist `NoRoad`: ein Hub ist in Reichweite, nur führt kein Straßenweg dorthin.

## Zahlen

| | vorher | nachher |
|---|---|---|
| SVG-Sprites | 106 | **145** (+30 Einheiten, +8 Flügel, +1 Menü-Icon) |
| Atlas-Seiten je Scale-Stufe (Zoom 7) | 1 | **1** |
| doctest-Fälle | 264 | **273** |
| `worldHash` 15 min (`demo`) | `88a0da3e33ea6b87` | **`88a0da3e33ea6b87`** |
| Save-Version | 9 | **9** |
| Zeilen in `CMakeLists.txt` geändert | — | **0** |

Die Atlas-Zeile ist die wichtigste: trotz 39 zusätzlicher Sprites kommt jede Scale-Stufe weiterhin mit einer
einzigen 4096²-Seite aus, auch bei Zoom 7 (Scale 3,75 bei DPI 1,25). Hätte die Mühle volle Frame-Sätze bekommen,
wäre genau hier die zweite Seite gefallen — 64 MB CPU und 64 MB GPU, je Stufe.

Dass `CMakeLists.txt` unberührt bleibt, liegt am Zuschnitt: `gfx/anim.h` und `game/anim.h` sind header-only
(Präzedenzfall `game/build_mode.h`), und der Def-Loader liegt in `data/defs.cpp`, das ohnehin in `neuland_core`
steckt. `sim_tests` bekommt nur zwei `#include` dazu.

## Determinismus und Format

**Alles hiervon ist Ansichtscode.** Keine Zeile schreibt in `sim::World`; `workPhase` nimmt eine
`const sim::Building&`, der Rest liest den Snapshot oder die Uhr. Entsprechend: `worldHash` unverändert
(15 min `demo` = `88a0da3e33ea6b87`, der Referenzwert aus dem README, zweimal reproduziert), Save-Format
unverändert (v9, Round-Trip `f8da3649f2b9d108` → `f8da3649f2b9d108`), keine Fixture bricht.

Der eigentliche Beleg steht aber im Entwurf, nicht in der Messung: eine Phase, die eine **Funktion** des
Snapshots ist und keine Variable, die jemand fortschreibt, kann den Determinismus gar nicht erreichen.

## Tests

Neun neue Fälle, Präfix `anim:` (plus je einer unter `drehung:` und `defs:`, wo sie zu ihren Geschwistern
gehören). Testbar ist, was sich verrechnen kann:

- `animFrameAt` wickelt auch negative Phasen und genau `1.0` auf `0..n-1`; Bildfolgen der Länge 0 und 1
  verhalten sich wie ein statischer Sprite.
- `animPhase` ist periodisch und fängt `period <= 0` ab (kein Nulldivisions-NaN).
- `animFrameName` — fängt den Off-by-one der Lückensuche.
- `heading4` gegen `kDir8` geprüft, wie der `heading8`-Test aus Devlog 034.
- Die Overlay-Tiefe liegt für fünf Footprints und vier Ursprünge über **jedem** eigenen Streifen und unter
  allem im Band davor.
- Der Overlay-Anker trifft für alle 16 Kombinationen aus Gebäude- und Kartendrehung die Mitte des
  View-Rechtecks, und die vier Footprint-Ecken landen bijektiv auf dessen Ecken — geprüft mit einem
  **nicht-quadratischen** Footprint (3×2), weil quadratische Fälle jeden Fehler verdecken.
- `workPhase` ist monoton im Zyklus, wrappt am Ende, ignoriert `alpha` außerhalb von `Working`, und
  `cycleTicks == 0` liefert 0.
- Integrationsfall: eine echte Mühle mahlt 20 Ticks (Phase 0,5), die Straße wird gekappt — `progress` bleibt
  bei 2000 stehen und die Phase bei 0,5, sie springt **nicht** auf Bild 0 zurück; nach dem Wiederanschluss
  läuft es bei 0,75 weiter. Das ist der Beweis, dass die Animation keinen eigenen Zustand braucht.
- `animations.json` lädt Einheiten-Clips und Overlays; die Overlay-Liste ist immer so lang wie `buildings()`
  (was zugleich die Reihenfolge gegen `loadTrade` festnagelt), unbekannte Gebäude-IDs werden übersprungen,
  eine fehlende Datei ist kein Fehler.

Sichtprüfung im laufenden Spiel (Client-Rect, `--demo --skip 9000`): Flügel drehen sich, Karren fahren
richtungsrichtig mit drehenden Speichenrädern, alle vier Kartendrehungen setzen die Flügel korrekt auf den
Turm, der Klick auf eine Flügelspitze wählt die Mühle aus und die Kontur umfasst Turm **und** Kreuz, das
Bau-Menü zeigt die Mühle mit Flügeln, der Ghost ebenso.

## Geändert

- **neu** `src/gfx/anim.h` — `animPhase`, `animFrameAt`, `animFrameName`, `AnimClip`, `findClip`, `clipRegion`,
  `AnimAnchor`, `footprintPointToView`, `overlayAnchorDepth`
- **neu** `src/game/anim.h` — `AnimDrive`, `workPhase`, `distancePhase`, `timePhase`, `AnimBinding`,
  `BuildingOverlay`
- **neu** `src/data/anim_defs.h`, `assets/defs/animations.json`, `Defs::loadAnimations`
- **neu** `tools/gen-sprites/gen_units.py`; `gen_rot.py` um Overlay- und Icon-Ausgabe erweitert
- **neu** 30 Einheiten-Sprites (`units/cart_0..3[_a1..a3]`, `walker_0..3[_a1..a3]`; `cart.svg`/`walker.svg`
  entfallen), `buildings/mill_sails[_a1..a7].svg`, `buildings/mill_icon.svg`; `mill.svg`/`_r1..r3` ohne Flügel
- `src/gfx/iso.h` — `ViewRot::heading4`
- `src/gfx/footprint_draw.h` — `anchoredScreenRect`, `drawAnchored`, `anchoredHitTest`
- `src/gfx/sprite_library.h` — `RotatedSprite::drawnView(k)`
- `src/game/carts.{h,cpp}` — `Pose`, `Sprites`/`Clips`, Richtung über `heading4`, Bild über die Strecke
- `src/game/game.{h,cpp}` — Auflösung in `init`, `buildingFrame`-Helfer, Overlay in `prepareBuildings`,
  `pickBuilding` und der Auswahl-Kontur, Cull-Aufweitung
- `src/game/build_mode.{h,cpp}`, `src/game/game_hud.cpp` — Overlay im Ghost, `buildingIcon_` in der Kachel
- `tests/sim_tests.cpp` — 9 Fälle

## Offen

- **Keine Rotation im Shader.** `gfx::SpriteInstance` ist 56 Byte mit `static_assert`; ein Rotationsattribut
  hieße neue Vertex-Attribute, drei angepasste Pipelines und eine Neubewertung von `footprintHitTest`/`alphaAt`,
  die achsenparallele Rechtecke voraussetzen. Acht vorgerenderte Bilder auf eine Vierteldrehung sind bei
  11,25° je Schritt glatt genug — aber für eine Animation *ohne* 4-zählige Symmetrie wäre das die Alternative.
- Bei Tempo 4 ist ein **Wagenradeffekt** zu erwarten (4-zählige Flügel, rund 43 Bildwechsel/s). Nicht
  künstlich gedeckelt: die Kopplung an die Sim-Zeit ist gerade der Charme. Wem es auffällt, senkt `cycles`.
- Der `"time"`-Antrieb ist gebaut und getestet, aber noch von keiner Def benutzt — er wartet auf den ersten
  Schornstein.
- Die Perioden (`0.5` Tiles für den Karren, `0.8` für den Läufer, `cycles: 20` für die Mühle) sind
  Augenmaß nach dem Sichttest, kein gemessener Wert.
- Schiffe, Felder und Wohnhäuser sind vorbereitet (Frame-Swap für Gebäude liegt im `buildingFrame`-Helfer,
  `ship_0..7` erfüllen die Namenskonvention bereits), aber noch nicht bebildert.
