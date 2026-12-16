# 076 — Gebirgsketten

**Auftrag (2026-12-16):** „derzeit sind es einfach mehrere kleine berge, diese sollen aber organischer werden bzw schon etwas
größer und eher sowas wie eine bergkette darstellen wo man dann später auch minen platzieren kann“.

## Ergebnis

- Jede Insel hat **eine zusammenhängende Kette** mit Gipfeln, Sätteln und Ausläufern. Vorher waren es verstreute Flecken mit
  einer Spitze je Kachel.
- Wiese, Fels und Schnee treffen in harten, ausgefransten Linien aufeinander. Nadelbäume stehen an den unteren Hängen,
  Geröll liegt am Fuß.
- Das Land vor dem Berg bleibt eben. Häuser und Straßen können direkt am Fuß stehen.
- **Minen** gibt es noch nicht. Ein Test stellt sicher, dass jede Insel mindestens zwölf Stellen hat, an denen 2×2
  Bergkacheln an ebenes Land grenzen (beide Karten, je 24 Seeds).

## Umsetzung

- **`sim/mapgen.cpp`, `MountainRange`:** Ein Grat aus Stützpunkten, gebogen durch Rauschen, mit wechselnder Breite und
  Ausläufern nach beiden Seiten. Nur Grundrechenarten und `sqrt`, denn `sin`/`cos` können je Plattform abweichen. Regler
  `"mountains"` in `islands*.json` (`length`, `width`, `aside`), `mountainThreshold` ist entfallen.
- **Flüsse** entspringen dort, wo ihr Lauf die Berge endgültig verlässt. Vorher konnten sie eine Kette zerschneiden.
- **`terrain3d.cpp`, `mountainRelief`:** Die Höhe wächst mit dem Abstand zum Rand der Kette, bis vier Kacheln tief. Rauschen
  in Weltkoordinaten formt daraus Grate und Rinnen. Bergkacheln haben das feine Raster.
- **`addMountain`** schneidet die Dreiecke an Fels- und Schneelinie. Der Schnitt hängt nur an den beiden Endpunkten einer
  Kante, deshalb schließen Nachbarkacheln bitgenau an.

## Stolpersteine

- **Die Kette in der Inselmitte kostete die KI rund ein Viertel ihrer Einwohner.** Sie teilte die Insel in zwei Hälften,
  die beide zu klein für eine Stadt sind. Abhilfe: Der Grat liegt um 0,42 Radien neben der Mitte, und die Inseln sind um
  zwei bis drei Kacheln gewachsen. Nordland auf der kleinen Karte behält seine Größe, sonst geht der Demo-Siedlung das Holz aus.
- Die erste Höhenfunktion war zu steil und zu hoch. Sie verdeckte das Land dahinter und zeigte senkrechte Streifen.
- Schnee bekommt keine Textur: Der Boden-Shader legt auf steile Flächen Fels.

## Messwerte

Einwohner der KI, Mittel über 96 Seeds (± Standardfehler der paarweisen Differenz):

| Stufe | 45 min vorher → jetzt | 90 min vorher → jetzt |
|---|---|---|
| leicht | 211 → 212 (± 12) | 260 → 260 (± 17) |
| normal | 402 → 373 (± 23) | 444 → 425 (± 24) |
| schwer | 353 → 348 (± 26) | 386 → 370 (± 25) |

Die Unterschiede liegen im Bereich der Streuung. Ein kleiner Nachteil auf „normal“ ist damit nicht ausgeschlossen.

| Standardkarte, nur Boden ohne Modelle | vorher | jetzt |
|---|---|---|
| Dreiecke aller Chunks, 160² / 512² | 126.570 / 412.842 | 162.870 / 548.610 |
| Chunk bauen, Mittel 160² / 512² | 0,72 / 0,34 ms | 0,77 / 0,34 ms |
| teuerster Chunk 160² / 512² | 2,4 / 4,1 ms | 3,7 / 7,7 ms |

**Spielstände:** Das Gelände steckt im Spielstand. Ein Stand von vorher behält seine Karte und zeigt sie in der neuen Optik.
Die Referenz-Hashes sind neu, weil die Karten andere sind.
