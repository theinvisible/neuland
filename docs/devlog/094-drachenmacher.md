# 094 — Drachenmacher

2026-12-19 · Schritt 3.4 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Papier + gefärbter Stoff → Flugdrachen. Damit ist die Kette aus Etappe 3 vollständig:
- Holz wird in der Papiermühle am Fluss zu Papier ([Devlog 092](092-papiermuehle.md)).
- Wolle wird beim Weber zu Stoff, Färberdistel und Stoff werden in der Färberei zu gefärbtem Stoff ([Devlog 093](093-faerberei.md)).
- Papier und gefärbter Stoff werden beim Drachenmacher zum Flugdrachen.

Erst 3.5 macht den Drachen zum Bedürfnis und zur Aufstiegsware. Bis dahin wird er gelagert.

**Entschieden (2026-12-19):**
- **Arbeits-Clip:** Der Drachenmacher bespannt am Werktisch ein Gestell mit Papier und bemalt es.
- **Spiel-Clip:** Ein Rauten-Drache in Rot und Orange mit einem Schwanz aus gelben Schleifen fliegt an einer Schnur vom First,
  wiegt sich und dreht einmal je Umlauf einen Looping.

## Gebäude und Ware

- **Ware:** `kite` „Kite“, im Spiel „Flugdrachen“, Preis 100. Die Zutaten kosten zusammen 77. Kein Dorf handelt Drachen.
- **`kite_maker` „Drachenmacher“:**
  - 2×2, frei ab 100 Siedlern, ohne Fruchtbarkeit und ohne Fluss, also auf jeder Insel
  - 160 Gold, 6 Holz, 2 Werkzeug, 8 Ziegel; Unterhalt 8
  - 1 Papier + 1 gefärbter Stoff → 1 Flugdrachen in 240 Ticks (2,5 je Minute, reicht nach dem Plan für 208 Einwohner)
- **Ton:** wie Weberei und Hutmacher, also Handwerk am Tisch.
- **Sim-Code:** Keiner war nötig. Neu ist nur das Feld `"marker"` in `models.json`, siehe unten.
- **KI:** Sie baut ihn erst ab 3.6.

## Die ganze Kette

Der neue Test baut alles auf eine flache Insel mit echten Defs:
- Weberei, Färberei, Papiermühle an einem Fluss und Drachenmacher an einer Straße
- Wolle, Färberdistel und Holz liegen im Lager, als kämen sie per Schiff.
- Papier und gefärbten Stoff gibt es dort nicht. Beides muss also aus den Betrieben kommen.

In 15 Minuten schafft der Drachenmacher **35 von 37** möglichen Zyklen. Die zwei fehlenden kosten das Anlaufen der Kette. Kein
Drachen geht verloren: Lager, Puffer und Karren zusammen wachsen nur, und am Ende stehen 34 der 35 im Kontor.

Ein zweiter Test stellt den Drachenmacher allein hin, Papier und gefärbter Stoff liegen im Lager. Der Karren holt beides vom
Kontor, und er arbeitet. So läuft es, wenn eine Zutat per Schiff kommt.

## Modell

![Drachenmacher: der Drache an der Schnur vom First, in fünf Bildern des Spiel-Clips mit dem Looping](img/094-modell.png)

`build_kite_maker.py` (1360 Dreiecke):
- **Werkstatt:** ein Fachwerkhaus mit Schindeldach, an der Wand zwei fertige Drachen
- **Hof:** ein Werktisch mit einem Gestell aus zwei Leisten und Papier darauf, Farbtöpfe in Rot, Orange und Gelb, Papierrollen
- **Daneben:** eine Kiste mit fertigen Drachen, ein Bündel Leisten und eine Schnurrolle an der Hauswand
- **Clip `bespannen`** (Arbeit, 2 je Zyklus):
  - Der Drachenmacher beugt sich über den Tisch und streicht mit beiden Händen das Papier glatt.
  - Dann malt er mit dem Pinsel.
  - Bei Phase 0 ist alles in Ruhe.
- **Clip `spiel`** (12 s):
  - Der Drache steht über dem Dach, wiegt sich, und der Schwanz schwingt nach.
  - Einmal je Umlauf dreht er einen Looping: Seine Nase folgt dem Kreis, der Schwanz hängt hinterher.
- **Der Drache:** Ein leerer Knoten trägt ihn, nach hinten geneigt, damit die Kamera auf seine Fläche schaut. Daran hängen das
  Segel, das sich in seiner Ebene dreht, und zwei Stücke Schwanz.
- **Die Schnur:** Sie ist ein eigener Knoten am Mast auf dem First. In jedem Bild wird sie zum Drachen gedreht und auf seine
  Entfernung gestreckt (Maßstab in z). Der Leser kann Maßstab je Achse, das war schon so.
- **Grenzen:** Der Drache bleibt über alle Bilder im Footprint und höchstens 12,1 m hoch. Erlaubt sind 15 m, darüber schneidet
  das Chunk-Culling (Test `hi.y < 3.0`).

![Der Arbeits-Clip: streichen und malen](img/094-arbeit.png)

![Der Drachenmacher auf Nordland mit Panel; das Ausrufezeichen davor gehört zum Haus darunter](img/094-im-spiel.png)

## Das Statussymbol bleibt über dem Dach

Das Symbol über einem Betrieb (etwa „!“ für eine fehlende Zutat) stand bisher auf der Höhe der Hüllbox des Modells. Die Hüllbox
zählt bewegte Teile mit ihrem ganzen Weg. Beim Drachenmacher ist das der Drache bis 12 m hoch. Das „!“ schwebte deshalb neben
dem Drachen und schien zum Haus dahinter zu gehören.

- **Neu in `models.json`:** `"marker"`, die Höhe des Symbols in Tiles. Fehlt es, bleibt alles wie bisher.
- Der Drachenmacher setzt `"marker": 1.0`, das ist der First mit dem Mast.
- Dieselbe Höhe nimmt das Schild am Geist, das die Effizienz zeigt (`hudGhostEfficiency`).
- Das Wegschneiden außerhalb der Kamera (Culling) und das Anklicken nutzen weiter die ganze Hüllbox. Wer auf den Drachen
  klickt, wählt also den Drachenmacher.

## Tests

- **Neu `tests/test_kite_maker.cpp`:**
  - Defs, Kosten, Sperre, Reihenfolge, kein Dorf handelt Drachen
  - Produktion: je 1 Papier und 1 gefärbter Stoff ergeben nach 240 Ticks 1 Flugdrachen. Fehlt eins von beiden, meldet er
    `MissingInput`, ohne etwas zu verbrauchen.
  - die ganze Kette und die Zutaten aus dem Lager, wie oben
  - `marker`: Der Drache steht über 2 Tiles hoch, das Symbol bei 1 Tile. Ohne Feld bleibt es 0, ein falscher Wert wird gemeldet
    und übergangen.
- **Angepasst:** Die Prüfung „danach nur noch Dörfer“ ist aus dem Färberei-Test in den neuen gewandert.
- **Neu gepinnt mit Vermerk:** die Hashes der 160er-Karte, nur wegen der verschobenen Def-Nummern der Dörfer.

## Stolpersteine

- **Die Zutaten kommen nach ihrer ID sortiert.** `"input"` ist in `buildings.json` ein JSON-Objekt, und der Leser sortiert
  dessen Schlüssel. Beim Drachenmacher steht deshalb der gefärbte Stoff in Platz 0, das Papier in Platz 1, anders als in der
  Datei. Bei der Färberei passte die Reihenfolge zufällig. Der Test prüft jetzt unabhängig von der Reihenfolge.
- **Teile eines Kindes liegen in Modellkoordinaten.** Segel und Schnur waren zuerst um den Ursprung gebaut. `place()` zieht den
  Drehpunkt des Elternteils ab, also lag das Segel weit neben dem Haus. Jetzt wird alles an seiner echten Stelle gebaut.
- **Die Demo hat kein Werkzeug übrig.** Papiermühle, Färberei und Drachenmacher kosten je 2 Werkzeug, die Kolonie braucht 10.
  Die Demo-Kopie für die Bilder baut deshalb nach der Gründung die Werkzeugkette auf Nordland.

## Messung

`tools/measure-ai.py`, gespeichert in `docs/messungen/3.4-drachenmacher.json`, gegen `3.3-faerberei.json`:
- Einwohner, Bürger, Gold und Abstiege sind auf allen Karten und Stufen **gleich** (±0 je Seed). Die KI baut den Drachenmacher
  noch nicht.
- Die Hashes unterscheiden sich nur wegen der Def-Nummern der Dörfer.
- Tick-Zeiten 25,1 → 25,2 µs (160) und 38,5 → 38,9 µs (512): Rauschen.
