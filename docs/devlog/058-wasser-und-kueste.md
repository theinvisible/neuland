# 058 — Wasser und Küste

**Auftrag (2026-11-22):** „… und Wasser und Küste besser machen." Der zweite Schritt nach den Grafik-Einstellungen
(Devlog 057).

![Dieselbe Ansicht wie in Devlog 056: die Küste läuft rund, davor ein weicher Übergang ins Tiefe](img/058-kueste.png)

Vorher, gleiche Kamera: [056-siedlung.png](img/056-siedlung.png) — die Küste in Treppenstufen, im Wasser ein Zickzack.

![Nah: Schaumsaum, Brandung im Flachen, nasser Sand](img/058-nah.png)

![Totale bei flacher Kamera: runde Inseln, ruhiges Meer ohne Streifen](img/058-totale.png)

## Was störte

1. **Treppenküste.** Jede Kachel war ein Fächer aus vier Dreiecken, die Uferlinie knickte an jeder Kachelecke.
2. **Zickzack im Wasser.** Die Grenze flach/tief zeichnete dieselben Stufen als helles Band.
3. **Streifen im Meer** bei flacher Kamera und in der Totalen.

## Küste: eine Uferlinie, die nicht den Kacheln folgt

„Land oder Wasser" wird als **Feld** gelesen: 1 bzw. 0 in jeder Kachelmitte, dazwischen bilinear interpoliert. Die
Uferlinie ist die Linie, auf der dieses Feld 0,5 ist.

- **Gerade Küste:** genau auf der Kachelkante, wie bisher.
- **Außenecke:** rund abgeschnitten. **Innenecke:** aufgefüllt. **Treppe:** eine geschwungene Schräge.
- Die Mitte einer Landkachel ist immer trocken, die einer Wasserkachel immer nass. Ein Fluss bleibt eine Kachel breit,
  seine Biegungen sind rund.

**Höhe = Profil(Landanteil) + Relief.** Ab 0,8 Landanteil ist das Land eben (plus Vorberge und Berge wie bisher),
darunter fällt der Strand bis zur Wasserlinie bei 0,5, dann der Meeresboden bis zur Tiefe der Wasserkacheln. Diese
Tiefe ist genauso interpoliert — flach und tief gehen weich ineinander über.

**Netz.** Kacheln, deren 3×3-Umgebung gemischt ist (Land / flach / tief / Fluss), bekommen 4×4 Felder statt eines
Fächers. Alle anderen bleiben, wie sie waren.

**Bitgleiche Nähte.** Jeder Punkt beider Netzsorten ist ein Knoten eines weltweiten Rasters (vier je Kachel) und
hängt nur an diesem Knoten (`nodeHeight`, `nodeLook`). Zwei Kacheln, die denselben Punkt fragen, bekommen dieselben
Bits. Grenzt ein Fächer an eine feine Kachel, bekommt seine Kante deren Zwischenknoten — sonst stieße eine lange
Kante auf vier kurze, und beim Rastern blitzten Lücken auf.

**Eine Quelle für drei Dinge** (wie die Instanzen in Devlog 055): `terrain3d::tileSurface` liefert die Fläche einer
Kachel. `buildChunk` baut daraus das Netz, `groundHeight` die Fahrhöhe, `rayHit` den Treffer der Maus.

### Folgen

- **Die Sim weiß nichts davon.** Baubarkeit, Wege und die Kachel unter der Maus sind exakt wie vorher; `worldHash`
  unverändert.
- An einer Außenecke liegt die Spitze einer bebaubaren Kachel **optisch im Wasser**. Ein Gebäude dort steht mit
  seinem Sockel wie auf einer Kaimauer.
- **Bäume** rücken zur Kachelmitte, wenn sie sonst im Wasser stünden.
- **Straßen** sinken nie unter Null: zum Ufer hin fällt der Strand ab, die Straße läuft eben weiter bis an die Brücke.
- **Karren und Läufer** fahren jetzt auf dem Brückendeck (`terrain3d::walkHeight`). Bisher rechneten sie die Höhe des
  Flussbetts darunter — ein alter Fehler, der bei dieser Gelegenheit auffiel.
- `chunkHash` nimmt **zwei** Kacheln Rand mit statt einer.
- Die **Minimap** zeigt weiter das Kachelraster.

## Wasser

Alles in den Shadern:

- **Keine Streifen mehr** (`water3d.frag`). Drei Ursachen, drei Mittel: Die Wellenkämme sind gebogen statt gerade;
  jeder Wellenzug blendet aus, sobald seine Wellenlänge im Bild unter etwa ein Dutzend Pixel fällt; und ab rund
  hundert Tiles Abstand gibt es keine Einzelwellen mehr, nur noch eine lange Dünung.
- **Brandung** (`mesh.frag`, am Meeresboden, wo die Tiefe bekannt ist): Schaumbänder, die im Flachen auf das Ufer
  zulaufen, entlang der Küste versetzt.
- **Nasser Sand:** ein dunklerer Saum knapp über der Wasserlinie.
- **Ruhiger Strand:** der Strand ist fein vernetzt, seine Facetten sollen aber nicht einzeln aufleuchten — die
  Normale kippt dort wie unter Wasser weitgehend nach oben.
- **Ein Meeresboden, eine Farbe.** Tiefsee und Flachwasser haben jetzt denselben hellen Sandboden; dunkel macht ihn
  allein das Wasser darüber. Die eigene dunkle Bodenfarbe der Tiefsee zog eine zweite Kante durch den Übergang.

## Dateien

| Geändert | Inhalt |
|---|---|
| `game/terrain3d.{h,cpp}` | neu geschrieben: Feld, Profil, Knoten, `TileSurface`, feines Netz, `walkHeight`, `rayHit` über das Raster |
| `game/game_render3d.cpp` | Karren/Läufer über `walkHeight` |
| `shaders/water3d.frag.hlsl` | Wellen biegen und ausblenden, Dünung |
| `shaders/mesh.frag.hlsl` | Brandung, nasser Sand, Strand-Normale |
| `tests/test_render3d.cpp` | sieben Fälle statt zwei, s. u. |

`kShoreY` und `kDryY` gibt es nicht mehr; neu sind `kFine`, `kPlateau`, `kRoadLift`, `kBridgeY`.

## Tests

299 Fälle (vorher 294). Neu bzw. ersetzt in `tests/test_render3d.cpp`:

- **Form:** gerade Küste auf der Kachelkante, Landmitte trocken und eben, Außenecke unter, Innenecke über der
  Wasserlinie, flach → tief als Verlauf.
- **Fluss, Straße, Brücke:** Ufer auf den Kachelkanten, Straße bleibt über Null, Fahrhöhe auf dem Deck.
- **Lückenlos:** entlang jeder Kachelkante gleiche Höhe von beiden Seiten — an den Knoten bitgleich.
- **Dicht:** im fertigen Netz gehört jede Kante zu genau zwei Dreiecken, auch zwischen feinen und einfachen Kacheln.
- **Eine Fläche:** `groundHeight` liegt an über 500 Stichproben auf den Dreiecken des Netzes, der senkrechte und ein
  schräger Mausstrahl treffen dieselbe Stelle.
- **Prüfsumme:** eine Änderung zwei Kacheln jenseits der Chunk-Grenze ändert sie (und das Netz), drei Kacheln nicht.
- **Bäume** stehen auch auf einer einzelnen Waldkachel im Wasser im Trockenen.

Die 3D-Fälle laufen auch unter ASan + UBSan ohne Befund.

## Messwerte

Standardansicht der Demo (Abstand 42, viel Küste im Bild), F1-Panel, Debug-Build:

| | Devlog 056 | jetzt |
|---|---|---|
| Geländenetze der fünf sichtbaren Chunks | 1,3 MB | 1,9 MB |
| `Prepare` | 1,34 ms | 1,45 ms |
| davon `Tiles` | 0,29 ms | 0,41 ms |

Je Wert eine Ablesung des geglätteten Mittels, keine Messreihe. Eine feine Kachel hat 25 Ecken und 32 Dreiecke statt
5 und 4; fein sind nur Küsten und der Übergang flach/tief.

## Stolpersteine

- **Die Abfrage war an den Knoten nicht bitgenau.** `a + (b − a) · 1` ist in Gleitkomma nicht immer `b`. Die
  Interpolation rechnet jetzt mit Gewichten, die an einem Knoten genau 1 und 0 sind. Aufgefallen im neuen Test, bevor
  es im Bild auffallen konnte.
- **Weicher ist nicht runder.** Ich habe das Feld probeweise mit weicher Überblendung statt linear interpoliert, um
  Knicke loszuwerden. Die Küste wurde davon wieder eckiger: je steiler der Übergang, desto näher rückt die Uferlinie
  an die Kachelecken. Zurückgenommen.
- **Die Streifen hatten drei Ursachen**, und die letzte habe ich selbst eingebaut: eine „Dünung" aus zwei geraden
  Sinuszügen ergibt ein Schachbrett, das aus der Ferne wieder als Streifen erscheint. Gefunden erst mit hochgezogenem
  Kontrast.
- **Offene Bäume im Dichtheits-Test:** die Kegel der Bäume haben keinen Boden und meldeten sich als Löcher. Der Test
  prüft nur den Boden.

## Nicht geprüft

- **Brücke im Bild.** Deck, Straßenanschluss und Karren auf der Brücke sind per Test abgesichert, aber nicht aus der
  Nähe angesehen.
- **Maus an der Küste.** `rayHit` ist getestet; mit dem Zeiger über die neue Uferlinie gefahren bin ich nicht.
- **Bewegung.** Brandung und Wellen habe ich nur in Standbildern gesehen.
- **Flächen auf Kacheln** (Bau-Radius, Ghost-Grundriss, Auswahl) sind weiter quadratisch und flach; an einer
  abgerundeten Ecke liegen sie über dem Wasser.
- **Nah am nassen Sand** zeichnen sich die Kanten der Dreiecke als feine Linien ab.
- **D3D12 und MSVC** wie bisher.
