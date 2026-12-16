# 071 — Straßen: organische Form, Anschluss ans Gebäude, Feldweg und Steinweg

**Auftrag (2026-12-16):** „zuerst mal sollen die straßen organischer erscheinen, heißt wenn die straße zu einem gebäude
führt schließt sie direkt bis ans gebäude an, derzeit bleibt ein spalt. weiters soll es mal 2 tiers von straßen geben,
quasi ein feldweg und ein steinweg der ziegel kostet. bewohner und karren bewegen sich auf steinwegen schneller als auf
feldwegen“. Danach entschieden: entlang eines Gebäudes liegt die Straße bündig an, +50 % Tempo, die KI rüstet auf.

## Ergebnis

- Straßen laufen in Kurven, gehen weich in den Boden über und reichen bis an ihre Gebäude.
- Neben dem Feldweg (5 Gold) gibt es den Steinweg (10 Gold + 1 Ziegel, Brücke 60 Gold + 4 Ziegel). Man baut ihn auch über
  einen eigenen Feldweg. Karren und Bewohner sind darauf 50 % schneller und nehmen den **schnellsten** Weg.
- Bestehende Straßen werden Feldwege mit dem bisherigen Tempo. Spielstand-Version 10, ältere Stände werden migriert.

## Umsetzung

- **Straßenart:** `Tile::roadType` liegt im Reservebyte neben `roadOwner`, das Tile bleibt 8 Byte groß. Tempo und Kosten
  stehen in den Defs (`roadLevel`, `speed`). In den `worldHash` geht die Art nur ein, wenn sie nicht Feldweg ist.
- **Tempo:** `sim::cartStep` nimmt das Tile unter dem Karren. Sim und Ansicht (`cartPose`) rufen dieselbe Funktion.
- **Wegsuche:** Ein Tile kostet gleich viel, egal woher man kommt. Deshalb genügt eine FIFO-Queue je Straßenart, aus denen
  immer der billigere Kopf kommt: das ist Dijkstra ohne Heap und bei nur einer Art genau die alte Breitensuche.
- **Form:** `RoadShape` in `terrain3d.cpp` ist ein Abstandsfeld je Kachel (Mittellinie, Viertelkreis, Fläche vor dem Haus,
  weich verschmolzen, leicht verrauscht). Ein 8×8-Raster wird an den Linien 0 und 1 des Felds zerschnitten: innen
  Fahrbahn, dazwischen ein Saum, der in Farbe und Textur des Bodens ausläuft.
- **Anschluss:** nur zu Gebäuden desselben Besitzers, nicht zu Feldern und Anlegern. Das ist dieselbe Nachbarschaft, die
  `hasRoadAccess` prüft.
- **KI:** Die Phase `phasePave` zählt, auf welchen Tiles die eigenen Karren gerade unterwegs sind, und pflastert die
  meistbefahrenen. Sie lässt 800 Gold und 30 Ziegel übrig.
- **Bauen:** Beim Ziehen zählt der Ghost das Material mit. Ohne das wäre eine lange Linie ganz grün, obwohl die Ziegel nur
  für den Anfang reichen.

## Messwerte

Linux, GCC Release:

| | vorher | jetzt |
|---|---|---|
| `worldHash` mit den alten Defs (5 Läufe, bis 90 min) | – | **bitgleich** |
| `roadPath`-Aufrufe und Tiles in diesen Läufen | – | gleich |
| Dreiecke aller Chunks, 355 Straßen-Tiles | 124.840 | 187.139 |
| Chunk bauen, Mittel / teuerster | 0,30 / 0,76 ms | 0,57 / 3,5 ms |
| Fahrt über 11 Tiles, Feldweg / Steinweg | 55 Ticks | 55 / 37 Ticks |

**KI mit und ohne Pflastern**, je 96 Karten-Seeds, Einwohner im Mittel über Minute 45 bis 90: normal +4,3 ± 1,7, schwer
−5,0 ± 4,8 bei rund 400. Der KI schadet es nicht, es bringt ihr aber auch kaum etwas: ihr Engpass ist die Produktion, nicht der Weg.

## Stolpersteine

- **Dunkle Linie am Rand:** Der Saum lag wie die Fahrbahn 0,03 über dem Boden und warf einen Schatten. Jetzt endet er
  knapp unter dem Boden.
- **Nahtstellen:** An einer Kachelkante müssen beide Kacheln denselben Wert liefern. Breiten treffen sich deshalb in der
  Mitte, und die Fläche vor einem Haus endet 0,22 Tiles vor der Kante, außer sie geht nebenan weiter. Ein Test tastet
  eine zufällige Stadt an allen Kanten ab.
- **Referenz-Hashes** haben sich geändert, obwohl sich ohne Steinweg nichts anders verhält: Die neue Def schiebt alle
  Indizes dahinter um eins, und die stehen im Hash. Auch das KI-Gedächtnis im Spielstand enthält Indizes, die Migration
  zieht sie nach.
- **Test „kette: abnahme“** verglich eine einzige Partie mit drei bis sechs Betrieben und landete auf Gleichstand. Er
  summiert jetzt über sechs Karten. Über 96 Seeds gilt die Aussage unverändert (4,3 gegen 5,7 Tiles).

## Offen

- Die Zifferntasten im Baumenü sind ab dem Markthaus um eins gerückt.
- Deutsche Kommentare sind in `roads.*`, `units.*`, `terrain3d.*` und `build_mode.cpp` übersetzt, in den übrigen
  geänderten Dateien noch nicht.

## Nebenbei behoben

`Hud::gridCell` schrieb die Zifferntaste mit `snprintf` in vier Byte. GCC kennt den Wertebereich nicht und warnte
(`format-truncation`), mit `NEULAND_WERROR=ON` brach der Build ab. Im Spiel ist nie etwas abgeschnitten worden, es kommen
nur 1 bis 9 an. Jetzt `std::to_string`.
