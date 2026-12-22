# 104 — Südlicher Flair für die warmen Inseln

2026-12-22 · Grafik

**Auftrag:** „die südlichen inseln sollen einen etwas südlicheren flair bekommen, also eher verdorrter boden und palmen usw“.

![Suedgold aus Spielhöhe](img/104-suedgold.png)

## Ergebnis

| | Warme Insel | Nordinsel (unverändert) |
|---|---|---|
| Boden | Stroh und Oliv, Flecken rötlicher Erde, am Fluss grüner | satte Wiese |
| Wald | Palmen zum Meer hin, innen Schirmpinien, Olivenbäume und Zypressen, dazwischen einzelne Palmen | Nadel- und Laubbäume |
| Strand | einzelne Kokospalmen, zum Wasser geneigt | keine Bäume |
| Berge | Sandstein ohne Schnee, Büsche und ein paar Bäume am Hang | grauer Fels, Schnee, Tannen |
| Kleinteile | trockene Büschel, dürre Büsche, Agaven, Feigenkakteen, weniger Blumen | Blumen, Farn, Pilze |
| Höfe der Gebäude | trockenes Gras | grüner Rasen |
| Holzfäller | fällt eine Palme | fällt eine Tanne |
| Minimap | trockene Farben | wie bisher |

![Strand und Holzfäller auf Suedgold](img/104-strand.png)

## Was „warm“ heißt

Tabak, Zuckerrohr und Färberdistel tragen in `goods.json` jetzt `"warm": true`. Eine Insel mit einer dieser Fruchtbarkeiten sieht
südlich aus. Das sind auf der großen Karte Suedgold, Westkap und Suedriff, auf der kleinen Suedgold.

Die Fruchtbarkeit steht schon im Spielstand. **Alte Spielstände** zeigen ihre Inseln deshalb sofort in der neuen Optik, das Format
bleibt v17. Sim, KI und Kartengenerator sind nicht angefasst.

## Umsetzung

- **Aus Blender:** sieben Bäume (`build_tree.py`: `palm`, `palm_date`, `palm_young`, `palm_lean`, `stone_pine`, `olive`, `cypress`),
  vier Büsche (`build_nature.py`: `agave`, `cactus`, `scrub`) und die Palme des Holzfällers (`build_workspot_woodcutter.py` mit
  `KIND=palm`, gleicher Clip und gleiche Zeitpunkte wie die Tanne). Der neue Baustein `frond()` in `treekit.py` baut einen Wedel
  aus acht Dreiecken.
- **`models.json`:** `tree:palm`, `tree:beachpalm`, `tree:dry`, `tree:dryrare`, `dry:tuft`, `dry:bush`, `dry:crag`,
  `workspot:woodcutter:warm`.
- **`Climate` in `terrain3d.cpp`:** rechnet je Chunk einmal aus, welche Kacheln warm sind, wie weit Meer und Fluss weg sind und wie
  trocken der Boden ist. Ein Chunk ohne warme Insel überspringt das.
- **`ChunkLook::warm`:** ein zweiter Satz Pflanzen. `buildChunk` wählt ihn je Kachel, der übrige Code ist derselbe.
- **Strandpalmen sind Dekoration** wie die Bäume am Hang. Sie zählen nicht als Wald und verschwinden, sobald dort oder direkt
  daneben gebaut wird.
- **Höfe** (Nachtrag, „färbe die höfe im süden auch trocken ein“): Rasen in Gebäudemodellen trägt immer das Material `terrain:grass`,
  Schicht 1. `ModelInstance::tint` war bei Stärke 0 ungenutzt und trägt jetzt die Rasenfarbe (`terrain3d::kDryLawn`), `model.vert`
  färbt damit nur diese Schicht um. Hellere und dunklere Rasen behalten ihren Unterschied. Keine doppelten Modelle, kein neues Feld.

## Stolpersteine

- Nackte Erde bekam zuerst die Textur des Sandes und sah mit ihren Windrippeln wie eine rote Düne aus. Sie trägt jetzt die des
  Waldbodens.
- Die Strände sind mehrere Kacheln breit. Mit dem ersten Verlauf standen deshalb in den Küstenwäldern kaum Palmen.
- Zwei Testsuiten verschiedener Builds dürfen nicht gleichzeitig laufen: Beide schreiben dieselben Spielstände nach `build/`
  (z. B. `test_m16.sav`), und `test_threads` und `test_ai` werden dann zufällig rot.

## Messwerte

Linux, GCC Release, frisch erzeugte Karte ohne Bebauung, derselbe Code mit und ohne warmen Satz:

| | ohne | mit |
|---|---|---|
| Dreiecke aller Chunks, 160² / 512² | 856.234 / 3.220.992 | 854.947 / 3.216.280 |
| Chunk bauen, Mittel 160² / 512² | 1,40 / 0,54 ms | 1,43 / 0,54 ms |
| teuerster Chunk 160² / 512² | 6,9 / 9,6 ms | 6,9 / 9,6 ms |

**Gegenprobe:** Alle 245 Chunks beider Karten ohne warme Insel sind bitgleich mit dem Netz des alten Codes. Die Bildrate ist nicht
gemessen.

## Tests

Fünf neue in `tests/test_models3d.cpp`: Bestand der warmen und der kalten Insel, Strandpalmen und Schnee, warme Inseln beider Karten samt
Minimap, Takt der Palme, Erkennung des Rasens, dazu die Grenzen für Dreiecke und Größe der neuen Modelle. Release und Werror sind grün, die gepinnten
Hashes unverändert.
