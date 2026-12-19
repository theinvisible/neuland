# 091 — Färberdistel

2026-12-19 · Schritt 3.1 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Ein Rohstoff, den es nur auf den warmen Inseln gibt. Später wird er zu gefärbtem Tuch (3.3) und zu
Flugdrachen (3.4). Wer Bürger mit Drachen will, muss eine zweite Insel besiedeln oder Ware verschiffen.

**Entschieden (2026-12-19):**
- Die Farbpflanze ist die **Färberdistel** (engl. *Safflower*, ID `safflower`), eine Distel mit orange-gelben Blüten aus
  warmen Gegenden (E6).
- Ihre Farm ist ein **Trockenhof**.
- Dörfer verkaufen die Distel nicht (E5), sonst wäre die zweite Insel überflüssig.
- Ein alter Fehler, den der neue Test fand, wird gleich mitbehoben (siehe unten).

## Ware, Hof und Feld

- **Ware:** `safflower` in `goods.json` mit `fertility`, Preis 18.
- **Inseln:** Die warmen Inseln aus `islands.json` und `islands_512.json` tragen sie, also jede mit Tabak und Zuckerrohr:
  Suedgold, Westkap und Suedriff.
- **`farm_safflower`:**
  - nach dem Muster der Tabakfarm
  - 12 Felder im Radius 3, 1 Distel je 190 Ticks
  - 80 Gold und 4 Holz, Unterhalt 5
  - frei ab 100 Siedlern, wie die ganze Drachenkette laut Plan
- **`field_safflower`:** 5 Gold.
- Hauptmenü und Inselinfo zeigen die neue Fruchtbarkeit ohne Codeänderung, beide lesen die Defs.
- Die KI baut den Hof noch nicht. Sie bekommt erst in 3.6 eine Regel dafür, wenn sie Rohstoffe verschiffen lernt.

![Neues Spiel: Suedgold mit Tabak, Zuckerrohr, Färberdistel](img/091-hauptmenue.png)

## Modelle

![Trockenhof: Rechen, Windstoß, Heimtragen; das Feld mit der Hummel](img/091-modelle.png)

- **Trockenhof** (`build_farm_safflower.py`, 884 Dreiecke):
  - hinten ein offener Schuppen auf Pfosten mit Strohdach, darin Körbe voller Blüten und zwei Säcke
  - davor zwei Tücher mit trocknenden Blüten, rechts drei Reihen Disteln
  - ein Mann im Kittel der Parteifarbe mit Strohhut und Rechen
- **Clip `spiel`** (144 Bilder, 12 s):
  - Der Mann recht dreimal das linke Tuch.
  - Dann hebt ein Windstoß einen Blütenhaufen vom rechten Tuch und wirbelt ihn in die vordere Ecke.
  - Er dreht sich um und läuft hinterher, sammelt den Haufen auf, trägt ihn zurück, legt ihn ab und geht an seinen Platz.
- **Feld** (`build_field.py`, `KIND=safflower`, 408 Dreiecke):
  - vier Reihen buschiger Stängel mit orangen und gelben Köpfen
  - Spiel: Eine Hummel besucht drei Blüten nacheinander.
- Die Pflanze baut `thistle()`, in beiden Skripten gleich.

![Färberdistelhof mit zwölf Feldern auf Suedgold](img/091-im-spiel.png)

## Spielstand v15

- `migrate14to15`: Jede Insel eines alten Stands, deren Fruchtbarkeit Tabak oder Zuckerrohr enthält, bekommt die
  Färberdistel dazu. Das gilt nur, wenn die Defs die Ware kennen.
- Die Fruchtbarkeit steht nicht im `worldHash`, deshalb bleibt der Hash eines migrierten Stands gleich (Test).

## Dabei gefunden: das Startkontor am Binnensee

Der neue Test „das Schiff des Spielers erreicht jede Färberdistel-Insel“ schlug auf der 512er-Karte bei einem von 20 Seeds
fehl:
- Das Startkontor stand am Ufer eines Sees aus 15 Wasserkacheln mitten auf der Insel. Dort lagen Anleger und Schiff.
- Das Schiff konnte nirgendwohin fahren: keine Kolonie, kein Handel.
- Die Ursache: `hubSpot` verlangte nur „Küste“ und nahm die Küste, die der Inselmitte am nächsten lag. Das war hier das
  Seeufer.

**Behoben:**
- `openSea()` füllt einmal je Suche das Wasser, das mit dem Kartenrand verbunden ist.
- Ein Platz, dessen Fußabdruck nicht ans offene Meer grenzt, kommt in eine schlechtere Klasse (Bit 3 neben Wald, Fluss und
  Erz). Ein See zählt also nur noch, wenn es gar nichts anderes gibt.
- `pierSpot` wählt das offene Meer zuerst.
- Das gilt nur für Hubs mit Küstenpflicht: Dörfer bleiben, wo sie waren.
- Die Hashes der Standardkarte sind vor und nach dieser Änderung gleich. Sie traf nur den einen Seed.

## Tests

- **Neu `tests/test_safflower.cpp`:**
  - Defs, Reihenfolge, kein Dorf verkauft die Distel
  - Sperre unter 100 Siedlern
  - Beide Karten, je 20 Seeds: Genau die warmen Inseln tragen die Distel, und das Schiff des Spielers erreicht jede davon
    (`findWaterPath`).
  - Bauen: Ohne Fruchtbarkeit gibt es `NoFertility`, mit 12 Feldern 30–32 Disteln in 10 Minuten.
  - Migration v14 → v15
  - Binnensee:
    - Ein Kontor auf einer Insel mit See in der Mitte geht an die Außenküste, sein Anleger ans offene Meer.
    - Ohne Meeresküste bleibt der See die Notlösung.
    - Auf beiden Karten startet jedes Schiff jeder Partei auf offenem Meer, je 40 Seeds.
- **Angepasst:** die Reihenfolge-Prüfung im Filzhut-Test und `kSaveVersion == 15`.
- **Neu gepinnt mit Vermerk:** die Hashes der 160er-Karte. Die neuen Gebäude verschieben die Def-Nummern der Dörfer, das
  Verhalten bleibt gleich.

## Stolpersteine

- **Rechen und Windstoß in einem Clip.** Geplant war ein eigener Arbeitsclip fürs Rechen. Weil der Rechen am Mann hängt, bewegt
  er sich aber auch im Spiel-Clip mit. Ein Teil eines Modells darf sich nur in einem Clip bewegen (`data/model_defs.cpp`
  warnt), deshalb rechnet der Mann jetzt im Spiel-Clip, bevor der Windstoß kommt.
- **Rechen außerhalb der Fläche.** Beim Bücken in der Ecke ragte der Rechen 2 cm über die Fläche. Der Sammelplatz liegt deshalb
  weiter innen.
- **Gelbe Blüten im Feld.** Mit einem Kopf je Pflanze kam die gelbe Blütenfarbe gar nicht vor, `models.json` meldete ein
  fehlendes Material. `thistle()` hat dafür jetzt `first`.

## Messung

`tools/measure-ai.py`, gespeichert in `docs/messungen/3.1-faerberdistel.json`, gegen `2.6-einwohnerregel.json`:
- Einwohner, Bürger, Gold und Abstiege sind auf allen Karten und Stufen **gleich** (±0 je Seed).
- Die Hashes unterscheiden sich nur wegen der verschobenen Def-Nummern der Dörfer.
- Die KI baut nichts Neues, und keiner der gemessenen Seeds hatte ein Kontor am See.
- Tick-Zeiten 26,1 → 25,3 µs (160) und 39,4 → 38,8 µs (512): Rauschen.
