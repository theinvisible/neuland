# 080 — Eisenvorkommen

2026-12-17 · Schritt 1.1 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Auf jeder Insel soll es am Berg mindestens 1–2 kleine Eisenvorkommen mit je 100 Eisenerz geben.

## Ergebnis

Jede Insel hat am Fuß ihres Gebirges ein Vorkommen, größere haben zwei. Man erkennt sie am rostigen, kahlen Fels mit Erzbrocken,
auch aus Spielhöhe. Im Info-Reiter steht „Vorkommen: Eisenerz 100/100“. Abbauen kann man noch nichts, die Mine ist Schritt 1.3.

## Regeln

- **Anzahl und Menge** stehen in `islands*.json` unter `"deposits"`: kleine Inseln 1, ab 1850 Land-Tiles 2, je 100 Erz. Auf der
  kleinen Karte hat Nordland zwei, auf der großen jede Insel.
- **Ort:** eine Bergkachel am Rand, vor der ein freier, ebener 2×2-Platz im Hauptgebiet der Insel liegt, möglichst mit viel
  offenem Land davor. Zwei Vorkommen liegen mindestens 10 Tiles auseinander.
- **Das Gelände bleibt gleich:** gesetzt wird nach der fertigen Karte, ohne Zufallszahlen der Welt. `terrainHash` ist unverändert.
- **Leer heißt leer.** Das Vorkommen bleibt in der Liste (Menge 0) und als blasser, kahler Fleck sichtbar.
- **Alte Spielstände (v12):** beim Laden setzt dieselbe Funktion die Vorkommen dorthin, wo nichts gebaut ist und kein Dorf das
  Gebiet hält. Eine unberührte alte Welt bekommt genau die Vorkommen einer neuen.

## Darstellung

Um das Vorkommen sinkt die Felslinie, dort ist der Berg kahl, mit rostigen Adern. Darauf stehen bis zu fünf Brocken
(`mountain:iron`, drei Formen aus `build_nature.py` mit `KIND = ore`). Je mehr abgebaut ist, desto weniger Brocken. Der
Chunk entsteht deshalb nur fünfmal neu, nicht bei jedem Erz. Tannen wachsen nicht auf dem Fleck, sie hätten das Erz verdeckt.

## Messwerte

| | |
|---|---|
| 400 Karten (200 Seeds, beide Größen) | 3204 Vorkommen, jede Insel mindestens eins, an jedem passt nach dem Spielaufbau eine Mine |
| KI gegen die Messbasis (648 Läufe) | 552 Läufe in allen Zahlen gleich, die übrigen im Mittel ohne Unterschied außerhalb des Rauschens |
| Tick 160² / 512² | 14,1 / 22,0 µs (Basis 13,9 / 21,6) |
| Alle 256 Chunks der großen Karte bauen | 87 → 90 ms |
| Vorkommen setzen, große Karte | 1,4 ms |

Die gepinnten Hashes der Tests sind neu, weil die Vorkommen mitgehasht werden. Gegenprobe: ohne sie im Hash stimmten alle alten
Werte wieder. Messung: `docs/messungen/1.1-eisenvorkommen.json`.

## Stolpersteine

- **Dörfer auf dem Erz.** In 17 % der Karten der kleinen Größe lag das einzige Vorkommen von Suedgold im Gebiet des
  Eingeborenendorfs, wo niemand bauen darf. Dörfer weichen jetzt aus, Kontore stellen sich nicht mehr davor (`hubSpot`).
  Daher die 96 Läufe mit anderen Zahlen.
- **Dorfstraßen** reichen ein Tile über das Dorfgebiet hinaus und versperrten in drei Karten noch den letzten Platz.
- **Grenze für „groß“:** 2000 Land-Tiles war zu hoch, Nordland lag in 2 von 200 Karten darunter.
