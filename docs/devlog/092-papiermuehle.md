# 092 — Papiermühle

2026-12-19 · Schritt 3.2 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Holz → Papier, nur am Fluss. Papier braucht später der Drachenmacher (3.4) und die Tabakfarm (3.5).

**Entschieden (2026-12-19):**
- **Platz:** Die Mühle muss an einen Fluss grenzen, so wie die Fischerei an die Küste.
- **Drehung:** Sie dreht sich selbst zum Fluss, wie die Mine zum Berg.
- **Spiel-Clip:** ein Papierflieger.
- **Baukosten:** Die Kosten aus 1.6 werden nachgezogen. Ab Etappe 3 kostet jedes Gebäude 2 Werkzeug, dazu 4 Ziegel (Höfe)
  oder 8 (Verarbeiter). Der Färberdistelhof aus 3.1 hatte das noch nicht.

## Gebäude und Ware

- **Ware:** `paper` in `goods.json`, Preis 22. Kein Dorf verkauft Papier.
- **`paper_mill`:**
  - 2×2, frei ab 100 Siedlern
  - 150 Gold, 6 Holz, 2 Werkzeug, 8 Ziegel; Unterhalt 8
  - 1 Holz → 1 Papier in 200 Ticks
  - `"river": true` und die Ressource Fluss mit Radius 2 und 4 Kacheln
- **Färberdistelhof:** Er kostet jetzt zusätzlich 2 Werkzeug und 4 Ziegel.
- Die KI baut beides noch nicht, ihre Regeln kommen mit 3.6.

**Rohstoffquelle und Zutat zugleich** hatte bisher kein Betrieb. Die Sim kann es schon:
- `produce()` prüft zuerst die Effizienz. Ohne freie Flusskachel meldet die Mühle `NoResource`.
- Danach prüft sie den Eingangspuffer. Ohne Holz meldet sie `MissingInput`.
- Der Karren holt Holz wie bei jedem Verarbeiter.
- Bei 50 % Effizienz dauert ein Zyklus doppelt so lang.

Neu ist nur, was drumherum liegt:
- **Platzregel:** `BuildingDef::river` wird in `canPlaceDef` wie `coast` geprüft. Ohne Fluss neben dem Fußabdruck gibt es
  `PlaceError::NoRiver` („braucht einen Fluss“).
- **Drehung:** `mineRot` heißt jetzt `siteRot`.
  - Eine `river`-Def dreht ihre Front zu der Seite mit den meisten angrenzenden Flusskacheln. Bei Gleichstand gilt die
    Reihenfolge Süd, Ost, Nord, West.
  - Im Baumenü ist das Drehen für sie gesperrt, wie bei der Mine.
- **Anzeige:** Der neue Helfer `resourceWhat()` nennt Wald-, Berg-, Fluss- oder Wasser-Tiles. Er ersetzt zwei kopierte
  Ketten.
  - Datenblatt: „braucht einen Fluss“ und „Effizienz: 4 Fluss-Tiles im Radius 2 = 100 %“
  - Geist: „Effizienz 100 % · 4/4 Fluss-Tiles im Radius“

![Geist am Fluss: 100 %, die vier beanspruchten Flusskacheln sind markiert](img/092-geist.png)

## Platz auf jeder Insel

Laut Bauplan sollte vorher geprüft werden, ob jede Insel einen Platz findet, denn Flüsse sind kurz. Das Ergebnis:
- Auf beiden Karten hat über je 20 Seeds **jede Insel** einen Platz mit 100 %.
- Ein Platz heißt hier: auf baubarem Land, außerhalb der Dorfgebiete, am Fluss.
- Am knappsten sind Ostwacht mit mindestens 4 möglichen Ursprüngen und Suedgold mit 5. Sonst sind es 18 bis 99.

Der Test steht in `test_paper_mill.cpp`.

## Modell

![Mühlhaus mit Wasserrad und Stampfwerk; der Papierflieger fliegt seine Runde](img/092-modell.png)

**`build_paper_mill.py`** (1420 Dreiecke):
- ein Fachwerk-Mühlhaus mit Schindeldach
- vorn, also zum Fluss hin, ein Mühlgraben mit Wasserrad
- rechts ein Hof mit Trockenleine und Papierstapel
- dahinter ein Schuppen mit dem Stampfwerk: Nockenwelle aus dem Haus, drei Stampfer über einem Trog mit Brei
- links Holzscheite

Die Clips:
- **`stampfen`** (Arbeit, 4 je Zyklus): Rad und Welle drehen sich einmal. Jeder Stampfer wird von seiner Nocke gehoben und
  fällt.
- **`spiel`** (12 s):
  - Der Papiermacher faltet einen Flieger und wirft ihn.
  - Der Flieger fliegt eine Schleife über den Hof und legt sich dabei in die Kurve.
  - Der Mann dreht sich mit, fängt ihn wieder und dreht ihn in der Hand zurück.

![Die Papiermühle im Spiel, Front mit Rad zum Fluss](img/092-im-spiel.png)

## Dabei gefunden: „an älteren Betrieben“

Die Effizienzzeile im Panel zog vom Vorrat im Radius ab, was der Betrieb beansprucht. Den Rest nannte sie „an älteren
Betrieben“.
- **Der Fehler:** Ein Betrieb beansprucht nur so viele Kacheln, wie er für 100 % braucht. Der Überschuss gehört niemandem.
- **Wo man es sah:** Die erste Papiermühle zeigte „· 2 an älteren Betrieben“, obwohl keine andere da war. Ein Holzfäller
  im großen Wald zeigte dasselbe.
- **Behoben:** `takenResourceTiles()` zählt nur, was ältere Betriebe wirklich halten.
- **Test:** Zwei Mühlen am selben Fluss. Die erste zeigt nichts, die zweite „· 2 an älteren Betrieben“.

## Tests

- **Neu `tests/test_paper_mill.cpp`:**
  - Defs, Kosten (auch des Färberdistelhofs), Reihenfolge, kein Dorf verkauft Papier
  - Platz: `NoRiver` abseits des Flusses, `Locked` unter 100 Siedlern. Auf allen vier Seiten dreht sich die Front zum Fluss,
    und die längere Seite gewinnt.
  - Produktion: 18–20 Papier in 4000 Ticks bei 100 %, 9–10 bei 50 %, ohne Holz `MissingInput`
  - Datenblatt, Geist und Panel
  - beide Karten, je 20 Seeds: Jede Insel hat einen Platz mit 100 %.
- **Angepasst:** die Reihenfolge-Prüfung im Färberdistel-Test.
- **Neu gepinnt mit Vermerk:** die Hashes der 160er-Karte. Die Mühle verschiebt die Def-Nummern der Dörfer, das Verhalten
  bleibt gleich.

## Stolpersteine

- **Wasser unter dem Gelände.** Der Mühlgraben lag zuerst unter Bodenhöhe. Das Gelände verdeckt alles darunter, der Graben
  war leer. Das Wasser steht jetzt knapp über dem Boden, und die Steinkanten sind etwas höher.
- **Szenario ohne `--demo`.** `--scenario` allein startet die Zeitleiste nicht. Für die Bilder lief eine Kopie der Demo mit
  Steinmetz und Papiermühle als `ensure`-Schritt.

## Messung

`tools/measure-ai.py`, gespeichert in `docs/messungen/3.2-papiermuehle.json`, gegen `3.1-faerberdistel.json`:
- Einwohner, Bürger, Gold und Abstiege sind auf allen Karten und Stufen **gleich** (±0 je Seed).
- Die Hashes unterscheiden sich nur wegen der verschobenen Def-Nummern der Dörfer.
- Die KI baut weder Hof noch Mühle, deshalb ändern die neuen Kosten nichts.
- Tick-Zeiten 25,3 → 25,0 µs (160) und 38,8 → 38,6 µs (512): Rauschen. Ein erster Lauf neben laufenden Builds zeigte 50 µs; gemessen
  wurde deshalb noch einmal auf ruhiger Maschine.
