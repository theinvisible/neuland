# 038 — Auswahl trifft den Sprite, nicht die Bodenraute

**Auftrag (Nutzer):** „wenn man derzeit ein gebäude anklickt wird nur deren grundriss tiles ausgewählt, es
soll aber der gesamte umriss des sprites ausgewählt werden. außerdem wird das gebäude nicht ausgewählt wenn
das gebäude höher ist und stattdessen der tile hinter dem gebäude ausgewählt der aber eigentlich vom sprite
verdeckt ist."

Abgestimmt vorab: **Kontur plus Grundrissrauten** (nicht statt), und die Pixelgenauigkeit gilt außerdem für
den **Abrissmodus** und die **Schiffsauswahl**. Keine Hover-Vorschau. Die Bauplatzierung bleibt bewusst
tile-basiert — man baut auf den Boden, nicht auf Sprites.

![Kontor ausgewählt: die Kontur folgt der Silhouette bis zur Dachspitze, die blassen Rauten darunter zeigen
die 3×3 belegten Tiles](img/038-kontur.png)

## Ausgangslage

`Game::hoveredTile()` rechnet den Mauspunkt geometrisch auf die Bodenraute zurück, `selectTile()` liest
daraus `Tile::building`. Die Auswahl kannte den Sprite also überhaupt nicht — und die Sprite-Konvention
(`iso.h`, viewBox `(w+h)*32 × H`, Bodenraute bündig unten) legt es darauf an, dass ein Gebäude nach *oben*
über seinen Footprint hinausragt. Beide gemeldeten Fehler sind dieselbe Ursache aus zwei Richtungen: das
Dach ist nicht anklickbar, und genau die davon verdeckten Tiles sind es stattdessen.

Der Marker hatte dasselbe Problem: `ui/tile_cursor`-Rauten auf den Footprint-Tiles liegen bei einem hohen
Sprite größtenteils *unter* dem Gebäude.

## Der Treffertest: umkehren, was gezeichnet wird

Die Alphadaten lagen längst da — `SpriteAtlas::Page::pixels` bleibt als CPU-Kopie erhalten (Debug-Dump,
Re-Upload). Es fehlte nur ein Zugriff: `SpriteAtlas::alphaAt(region, px, py)` plus Durchreichung an
`SpriteLibrary::alphaAt(id, scale, px, py)`. Kein GPU-Readback, keine zweite Rasterisierung.

Der schwierige Teil ist die Geometrie. `drawFootprint` zerlegt einen Mehr-Tile-Sprite in `w+h` Streifen mit
je eigener Sortiertiefe und spiegelt sie bei 90°/270°-Kartendrehung. Der Treffertest muss das **exakt**
umkehren, sonst driften Bild und Auswahl auseinander. Deshalb steht die Umkehrfunktion direkt neben der
Hinabbildung, und `drawFootprint` benutzt dieselben Helfer:

```cpp
constexpr StripHit footprintStripAt(u32 w, int n, u32 dx, bool mirror) {
    if (n <= 0 || dx >= w) return {0, 0};
    const u32 stripPx = w / static_cast<u32>(n);
    if (stripPx == 0) return {0, 0}; // Sprite schmaler als seine Streifenzahl: kann nur eine leere Region sein
    const u32 px = mirror ? w - 1 - dx : dx;   // in beiden Faellen dieselbe einfache Abbildung
    const auto src = static_cast<int>(std::min<u32>(px / stripPx, static_cast<u32>(n - 1)));
    return {mirror ? n - 1 - src : src, px};
}
```

Dass die Ziel→Quell-Abbildung *streifenunabhängig* ist, ist der Trick: gespiegelt liest Zielstreifen `k` den
Quellstreifen `n-1-k` und liegt bei `w - px1`; eingesetzt bleibt für jedes `k` genau `px = w - 1 - dx`. Der
`min()` fängt dabei die Restbreite ab (`w % n != 0`, möglich bei nicht-viertelzahliger DPI-Skalierung), die
am letzten *Quell*-Streifen hängt — gespiegelt also am **ersten Ziel**-Streifen.

`pickBuilding` läuft über alle lebenden Gebäude, nicht über eine im letzten `prepare()` gefüllte Liste:
`event` kommt **vor** `prepare`, eine solche Liste wäre beim Randscrollen einen Frame alt und müsste bei
jedem Weltwechsel geleert werden. Stattdessen ein rein arithmetischer Grobfilter, der exakt aus der
Sprite-Konvention folgt — der Sprite hängt nur nach oben über seine Raute, nie darunter, und ist genau
`(fp.x + fp.y) * 32` Weltpixel breit. Erst was den Filter passiert, kostet einen Bibliotheksgriff. Gewinner
ist der Kandidat mit der größten Streifentiefe, also derselben, mit der der Renderer sortiert.

## Stolperstein 1: eine latente Naht in `drawFootprint`

`SpriteBatch::drawRect` rundet `x`/`y` — je Streifen einzeln. `std::round` ist „half away from zero", also
gilt `round(rc.x + dst) != round(rc.x) + dst` für `rc.x == -0.5f`, und das ist erreichbar, weil `anchor.x`
ein Vielfaches von `scale` ist und `scale` halbzahlig sein kann. Zwischen Streifen 0 und 1 klaffte dort ein
Pixel. Der Treffertest hätte den Fehler geerbt; jetzt rundet `drawFootprint` **einmal** und addiert danach
ganzzahlige Streifen-Offsets, die Rundung in `drawRect` ist damit ein No-Op. Der Bereichstest darf aus
demselben Grund *nicht* `rc.contains(p)` benutzen — `rc.x` ist ungerundet.

## Stolperstein 2: der Atlas lud seinen Rand nie hoch

`SpriteAtlas::blit` markierte als Dirty-Bereich das **Sprite**-Rechteck, nicht die gepackte Zelle. Die
`padding`-Spalten links und Zeilen oben blieben auf der GPU also uninitialisiert. Das fiel nie auf, weil der
Sprite-Shader immer streng innerhalb der Region und auf Texelmitten abtastet — die Kontur tut das gerade
nicht. Ohne den Fix hätte jedes Sprite, das in seiner Atlasseite ganz links oder oben liegt, einen zufällig
gefärbten Ring bekommen. `add()` markiert jetzt die ganze Zelle; kostenlos, weil `dirty` ohnehin eine
Bounding-Box ist.

## Die Kontur: dritte Pipeline, ein Quad

`outline.frag.hlsl` nimmt das Maximum über die volle Chebyshev-Nachbarschaft und gibt
`color * saturate(nachbarAlpha - eigenesAlpha)` aus — ein Ring außerhalb der Silhouette, das Sprite selbst
bleibt frei. Nur acht Richtungen abzutasten reichte nicht: an konvexen Ecken reicht dann kein Tastpunkt in
die Silhouette zurück und der Ring bekommt diagonale Löcher.

Nach dem ersten Blick nachjustiert: `kOutlineRadius` 2 → **3**, die Kontur in vollem Weiß, dafür die
Grundrissrauten auf Tint-Alpha 90 heruntergedimmt. Die Kontur beantwortet „was habe ich angeklickt", die
Rauten nur noch „welche Tiles belegt das" — gleich laut wären es zwei Marker, die um dieselbe Aufmerksamkeit
streiten. Weiß trägt dabei über alle Untergründe: Sand, Wasser, Wald und die hellen Hauswände selbst. Der
Radius bleibt unter dem Atlas-Padding (4), die Invariante hält.

Gezeichnet wird **ein** Quad je Auswahl (nicht gestreift — die Kontur liegt ohnehin über der Welt), mit der
um `kOutlineRadius` aufgeblasenen Region (`gfx::inflate`, neu neben `sliceX`). Ohne das Aufblasen wäre der
Ring an der bündigen Unterkante und den Seitenecken abgeschnitten. Die UVs bleiben auf Texelkanten, alle
Taps sitzen auf Texelmitten, der Ring ist scharf.

Die Reichweite hängt am Atlas-Padding: ein Fragment `t` Texel außerhalb tastet bis `t + radius` hinaus,
zwischen zwei Sprites liegen `2*padding` Texel — also `padding >= kOutlineRadius`. `SpriteLibrary::level()`
gibt jetzt Padding 4 vor (Font und Minimap übergeben ihres explizit und bleiben unberührt).

Maskieren ist hier **kein** brauchbarer Rückfall, anders als bei Wasser: ohne Pipeline würde der
aufgeblasene, getönte Sprite als normale Kopie gezeichnet, also ein deckender Klecks. Der Aufrufer prüft
`hasOutline()`; das F1-Panel zeigt beide optionalen Pipelines an, damit ein fehlender Blob auffällt.

## Schiffe und Abriss

`ShipRenderer::hit` testete ein reines Rechteck, und Schiffe schlugen Gebäude **immer**. Beides war sichtbar
falsch: eine transparente Ecke des Schiffssprites über einem Gebäude fing den Klick. Jetzt derselbe
Alphatest, und entschieden wird über die Tiefe — `entityDepth` und Streifentiefe liegen im selben
Tiefenraum, der Vergleich ist genau das, was man sieht.

**Nachtrag, einen Tag später: für den Gleichstand stimmte genau dieser Satz nicht.** Gemeldet wurde, ein
Schiff am Anleger sei „nur sehr schwer auswählbar". Ursache war der strikte Vergleich
`shipDepth > buildingDepth`. Ein angedocktes Schiff steht **exakt** auf dem Anleger-Tile — der Anleger ist
1×1 auf Wasser, `isNavigable` prüft nur das Terrain und nicht `Tile::building`, also blockiert er nichts,
und jeder Zielpfad (Rechtsklick, Handelsroute, KI, Szenario, sogar das Startschiff) zeigt auf
`pier->origin`. Das Schiff hält auf der Tile-Mitte, `tileCenterQ` liefert immer fx = fy = 0,5, und damit
ist der Gleichstand nicht Zufall, sondern der Normalfall:

| | Tiefe |
|---|---|
| Anleger 1×1, beide Streifen | `footprintStripDepth` = s + 0,5 |
| Schiff auf Tile-Mitte | `entityDepth` = s + 0,25 + 0,25·(0,5+0,5) = s + 0,5 |

Der Renderer löst den Gleichstand zugunsten des Schiffs auf (`stable_sort`, und `ships_.draw` füllt den
Batch nach `prepareBuildings`), der Klick löste ihn zugunsten des Gebäudes auf — Bild und Auswahl
widersprachen sich. Klickbar blieb nur, wo der Anleger transparent ist; sein Plankendeck deckt aber fast
die volle Rautenbreite, übrig war ein Fenster von grob 9 × 18 px bei Zoom 1,0.

Die Korrektur ist `shipDepth >= buildingDepth` — dieselbe Regel wie im Bild: bei gleicher Tiefe gewinnt,
wer später in den Batch geht. Die Ränder bleiben scharf getrennt, weil ein Tile Abstand 1,0 in der Tiefe
bedeutet: Schiff dahinter (s−0,5) verliert, Schiff davor (s+1,5) gewinnt, beides wie bisher. Wer neben den
Rumpf auf das Deck klickt, wählt weiterhin den Anleger — der Alphatest bleibt unberührt.

Zwei Folgen daraus: Die Auswahl-Raute des Schiffs liegt auf `overlayDepth` und damit **unter** dem
Plankendeck — am Anleger sah man gar nicht, dass der Klick gewirkt hat. Das ausgewählte Schiff bekommt
deshalb dieselbe Kontur wie ein ausgewähltes Gebäude (`gfx::kSelectOutline` ist dafür aus `game.cpp` nach
`sprite_batch.h` gewandert). Und der Wimpel — ausgerechnet der Teil, den der Anleger garantiert nicht
verdeckt — wurde zwar gezeichnet, gehörte aber nicht zur Trefferfläche; jetzt prüft `ShipRenderer::hit`
Rumpf und Wimpel über dasselbe Lambda, und `pennantRect` hält Zeichnen und Treffen an einer Stelle.

Die Tiefen-Tests deckten nur **Nachbar**-Tiles ab — genau die Lücke, in die der Fehler fiel. Jetzt ist der
Gleichstand selbst festgenagelt, samt der Prämisse, dass `tileCenterQ` exakt die Tile-Mitte liefert.

Der Abrissmodus bekommt das getroffene Gebäude als zusätzliches Ziel gereicht (`BuildMode::hover`/`leftUp`);
ist keines getroffen, bleibt der Tile-Weg für eigene Straßen und Brücken. Die Markierung zeigt damit
dasselbe Gebäude, das der Klick abreißt. Der Demolish-Block in `drawGhost` musste dafür vor die
`hover_.x < 0`-Sperre wandern: ein Dach kann über ein Tile außerhalb der Karte ragen.

## Bewusst so gelassen

Hohes Terrain (Wald, Berg) zeichnet bei `tileDepth = tx+ty` und kann einen Gebäudestreifen einer niedrigeren
Spalte überdecken. Ein Klick auf so einen Baum wählt weiterhin das Gebäude dahinter. Alles andere hieße,
auch Terrain-Sprites in den Treffertest zu nehmen — für den gemeldeten Fehler ist das nicht nötig.

Im Abrissmodus läuft der Treffertest je Frame (für die Markierung). Der Grobfilter macht das billig; im
Messlauf blieb die Bildrate unverändert. Außerhalb des Abrissmodus läuft er nur beim Klick.

## Geprüft

- `sim_tests`: `footprintStripAt` als exakte Umkehr für jedes Zielpixel, `n = 1..8`, beide `mirror`-Werte,
  teilbare Breite **und** Restbreite (`203, 5`) — die gespiegelten Ziel-Offsets sind explizit festgenagelt,
  der bisherige Test deckte nur den teilbaren Fall ab. Dazu `footprintHitTest` gegen eine synthetische
  Region (Streifen, Tiefe, Ecken) und `inflate` inklusive Underflow-Schutz. Alle Determinismus- und
  World-Hash-Tests unverändert grün.
- Im Spiel: Klick auf die Dachspitze wählt das Kontor (vorher das Tile dahinter), Klick auf den Strand
  daneben hebt auf, die Kontur sitzt in allen vier Kartendrehungen am Sprite-Rand — auch bei den
  gespiegelten Varianten —, der Abrissmodus markiert vom Dach aus das richtige Gebäude, F1 meldet
  „Pipelines: Wasser ja, Kontur ja".

## Geändert

`gfx/atlas.{h,cpp}` (Dirty = ganze Zelle, `alphaAt`, `inflate`), `gfx/sprite_library.{h,cpp}` (`alphaAt`,
`atlasPageSize`, Padding 4), `gfx/footprint_draw.h` (`footprintStripAt`, `footprintHitTest`, einmal runden),
`gfx/sprite_batch.{h,cpp}` (`kFlagOutline`, dritte Pipeline, `OutlineParams`, `hasOutline`),
`shaders/outline.frag.hlsl` (neu) + `cmake/Shaders.cmake`, `game/game.{h,cpp}` (`pickBuilding`,
`selectBuilding`, Kontur), `game/game_hud.cpp`, `game/ships.{h,cpp}`, `game/build_mode.{h,cpp}`,
`ui/debug_panel.{h,cpp}`, `tests/sim_tests.cpp`. Sim, Hash und Save-Format unverändert — alles hiervon ist
Ansichtscode.
