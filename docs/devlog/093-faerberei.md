# 093 — Färberei

2026-12-19 · Schritt 3.3 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Tuch + Färberdistel → gefärbtes Tuch, die zweite Zutat des Drachenmachers (3.4).
- Die Färberdistel wächst nur auf den warmen Inseln, Tuch aus Wolle nur auf den kalten.
- Eins von beiden muss also per Schiff reisen.
- Tuch ist zugleich Bedürfnis der Häuser und Zutat.

**Entschieden (2026-12-19):**
- **Kein Vorrang für die Häuser,** wie bei der Räucherei ([Devlog 087](087-raeucherei.md)). Wer färben will, webt mehr.
- **Spiel-Clip:** eine Katze im Farbtopf.

## Gebäude und Ware

- **Ware:** `dyed_cloth` „Dyed cloth“, Preis 55. Im Spiel heißt sie auf Deutsch **„Gefärbter Stoff“**, weil Tuch dort
  „Stoff“ heißt. Kein Dorf verkauft sie.
- **`dye_works` „Färberei“:**
  - 2×2, frei ab 100 Siedlern, ohne Fruchtbarkeit, also auf jeder Insel
  - 140 Gold, 6 Holz, 2 Werkzeug, 8 Ziegel; Unterhalt 8
  - 1 Stoff + 1 Färberdistel → 1 gefärbter Stoff in 200 Ticks (3 je Minute)
- **Ton:** wie die Brennerei, also blubbernde Bottiche.
- **Sim-Code:** Keiner war nötig. Zwei Zutaten, Karren und der Rückfall aufs Insellager gibt es seit der Räucherei.
- **KI:** Sie baut die Färberei erst ab 3.6. Gefärbter Stoff hat bis 3.4 keinen Abnehmer, er wird gelagert.

## Stoff für Häuser und Färberei

So teilen sich Häuser und Färberei den Stoff:
- Die Färberei holt ihren Stoff direkt bei der Weberei.
- Die Kontorkarren holen dort erst, wenn der Puffer der Weberei voll ist.
- Eine Weberei schafft 6,5 je Minute, die Färberei braucht 3.

Im Test laufen vier Pionierhäuser (8 Stoff je Minute), zwei Webereien und eine Färberei 15 Minuten:
- Die Häuser verbrauchen 120 Stoff und sind keinen Tick ohne.
- Die Färberei schafft 44 von 45 möglichen Zyklen.

Ein Blick in die Demo zeigt, was „kein Vorrang“ bedeutet. Dort steht nur eine Weberei für die ganze Stadt. Mit Färberei hat
Nordland nach 60 Minuten:
- 114 statt 120 Bürger
- keinen Stoff mehr im Lager statt 13
- insgesamt fast gleich viele Einwohner, 137 statt 136

Die Färberei arbeitet dort nur etwa ein Drittel der Zeit. Wer färben will, baut eine zweite Weberei.

**Beide Wege gehen** (Test):
- Auf einer kalten Insel steht die Weberei vor Ort, und die Färberdistel liegt im Lager, ist also per Schiff gekommen.
- Auf einer warmen Insel steht ein Färberdistelhof mit Feldern vor Ort, und der Stoff liegt im Lager.
- In beiden Fällen holt der Karren die fehlende Zutat vom Kontor.

## Modell

![Färberei: Haspel über dem roten Bottich, Färber am orangen; die Katze fällt rot hinein und kommt rot heraus](img/093-modell.png)

`build_dye_works.py` (1318 Dreiecke):
- **Haus:** eine Bretterwerkstatt mit breiter Tür. Unter dem Vordach hängen vier Tuchbahnen in Rot, Gelb, Orange und Rosa.
- **Hof:** drei Bottiche voll Farbe auf Steinsockeln, rot, orange und gelb. Über dem roten steht eine Haspel auf zwei Böcken.
- **Färber:** Er trägt eine Schürze mit Farbflecken und rührt im orangen Bottich.
- **Clip `faerben`** (Arbeit, 2 je Zyklus): Die Haspel dreht sich, die Tuchbahn taucht in Rot und kommt wieder hoch, der
  Färber rührt.
- **Clip `spiel`** (12 s):
  - Eine weiße Katze balanciert auf dem Rand des roten Bottichs und fällt hinein, rote Tropfen spritzen.
  - Eine rote Katze springt heraus, schüttelt sich und läuft in die Werkstatt.
  - Später kommt die weiße wieder aus der Tür und setzt sich an ihren Platz.
- **Zwei Katzen:** Die Farbe eines Teils lässt sich nicht animieren. Die gerade fehlende Katze ist im Bottich oder im Haus auf
  Maßstab 0,01 geschrumpft, wie der Rauch der Räucherei.
- **Abweichung vom Plan:** Der Färber rührt am orangen Bottich statt am roten. Am roten stehen schon Haspel und Katze. Er schaut
  der Katze nicht nach, sonst würde er sich in beiden Clips bewegen.

![Die Färberei auf Nordland, Färberdistel kommt per Route von Suedgold](img/093-im-spiel.png)

## Tests

- **Neu `tests/test_dye_works.cpp`:**
  - Defs, Kosten, Sperre, Reihenfolge, kein Dorf verkauft die Ware
  - Produktion: je 1 Stoff und 1 Färberdistel ergeben nach 200 Ticks 1 gefärbten Stoff. Fehlt eins von beiden, meldet sie
    `MissingInput`, ohne etwas zu verbrauchen.
  - Stoff für Häuser und Färberei, wie oben
  - beide Wege, wie oben
- **Angepasst:** Die Prüfung „danach nur noch Dörfer“ ist aus dem Papiermühlen-Test in den neuen gewandert.
- **Neu gepinnt mit Vermerk:** die Hashes der 160er-Karte, nur wegen der verschobenen Def-Nummern der Dörfer.

## Stolpersteine

- **Farbe unter dem Deckel.** Die Farbe lag zuerst knapp unter dem Rand im geschlossenen Bottichkörper und war unsichtbar.
  Jetzt liegt sie als Scheibe auf dem Körper, mit einem Holzrand außen herum.
- **Der Kolonie fehlten Werkzeug und Ziegel.** Der Färberdistelhof kostet seit 3.2 Werkzeug und Ziegel. Die Demo-Kopie für
  die Bilder musste beides mit dem Schiff mitschicken. Für die KI wird das in 3.6 wichtig.

## Messung

`tools/measure-ai.py`, gespeichert in `docs/messungen/3.3-faerberei.json`, gegen `3.2-papiermuehle.json`:
- Einwohner, Bürger, Gold und Abstiege sind auf allen Karten und Stufen **gleich** (±0 je Seed).
- Die Hashes unterscheiden sich nur wegen der Def-Nummern der Dörfer.
- Tick-Zeiten 25,0 → 25,1 µs (160) und 38,6 → 38,5 µs (512): Rauschen.
