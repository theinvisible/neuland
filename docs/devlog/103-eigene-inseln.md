# 103 — KI-Kolonien: jede Partei möglichst auf eine eigene Insel

2026-12-22 · KI, Rückmeldung aus dem Spiel

**Anlass:** Mehrere KI-Gegner besiedelten dieselbe Insel, obwohl jede eine eigene hätte haben können. Nachgemessen auf der
512²-Karte (alle Kombinationen von zwei und drei Gegnern, je 3 Seeds, normal, 45 Minuten): in **49 von 60 Partien**.

## Ursache

Die Zielwahl in `phaseSea` zählte neue Fruchtbarkeiten, gab +100 für ein Dorf und nahm dann die nächste Insel. Wer dort schon
siedelt, fragte sie nicht. Suedriff (6) hat kein Dorf, verlor deshalb immer und blieb in allen 60 Partien leer.

## Änderung (`src/sim/ai.cpp`)

- **Zielwahl:** `pickColony` vergleicht die Inseln der Reihe nach:
  1. wie viele fehlende Waren sie bringt,
  2. wie wenige andere Parteien dort ein Kontor haben,
  3. die alte Wertung (Fruchtbarkeiten, Dorf),
  4. die Entfernung.
- **Teilen:** Ist keine passende Insel frei, geht die KI auf die mit den wenigsten Parteien. Spieler und KI zählen gleich, Dörfer
  zählen nicht. So hat es der User entschieden.
- **Umlenken:** War jemand schneller, fährt das Schiff mit der Ladung auf eine gleich gute Insel mit weniger Parteien weiter. Das
  prüft die KI vor dem Ablegen, unterwegs und beim Gründen. Es müssen echt weniger sein, sonst jagten sich zwei Schiffe im Kreis.
- **Kein Schummeln:** Die KI sieht nur Kontore, keine fremden Pläne (`World::ai[]`). Zwei, die gleichzeitig zur selben Insel
  aufbrechen, trennen sich, sobald eine gegründet hat.
- **Spielstände:** Format unverändert (v17).

## Messung

**Vermeidbares Teilen** in den 60 Partien von oben: 49 → **0**. Parteien ohne Kolonie: 6 → 6.

`tools/measure-ai.py` kennt jetzt den Aufbau **512 x3** (Gegner auf 2, 3 und 5, zwei Inseln bleiben frei) und zählt Kolonien auf
geteilten Inseln („shared“). `3.11-eigene-inseln.json` gegen `3.10-ki-logik.json`, bei 512 x3 gegen `3.10-drei-gegner.json`,
Unterschied ± Standardfehler nach 90 Minuten:

| Karte | KI | Einwohner | Gold | Abstiege | ohne Siedler | mit Bürgern | geteilt |
|---|---|---|---|---|---|---|---|
| 512 x3 | normal | 795 +7 ±18 | −2 649 ±1 333 | 5,7 → 4,1 | 0 → 0 | 32 → 30 von 36 | 36 → 12 |
| 512 x3 | schwer | 796 +8 ±18 | −2 180 ±2 102 | 6,8 → 6,5 | 0 → 0 | 25 → 28 von 36 | 36 → 12 |
| 512 x5 | normal | 680 +80 ±14 | +6 462 ±1 847 | 10,2 → 10,3 | 3 → 0 | 28 → 33 von 60 | alle |
| 512 x5 | schwer | 728 +83 ±22 | +8 817 ±2 603 | 9,8 → 13,6 | 3 → 0 | 26 → 34 von 60 | alle |

- **Fünf Gegner:** Freie Inseln gibt es dort nicht. Trotzdem gewinnen die KIs gut 10 % Einwohner, weil sie sich verteilen. Vorher
  drängten sich fast alle auf Insel 5 und 2.
- **Drei Gegner:** gleich stark. Die 12 geteilten Kolonien je Stufe sind die von Insel 2: Sie braucht eine kalte Insel, und alle drei
  sind bewohnt.
- **Gold bei drei Gegnern, normal:** −3 %, knapp zwei Standardfehler. Die Ursache habe ich nicht untersucht.
- **Mehr Abstiege bei 512 x5, schwer** (+3,8 ±1,2 je Partei): Sie treffen vor allem die warmen Heimatinseln, die Brot und Stoff per
  Schiff bekommen. Dort wie überall wohnen mehr Siedler und Bürger (im Schnitt 674 statt 572 je Partei), also können mehr Häuser
  absteigen. Das erklärt vermutlich einen Teil, nachgewiesen ist es nicht.
- **Insel des Spielers:** Bei fünf Gegnern liegen jetzt 24 von 120 Kolonien auf Insel 1.
- **Unverändert:** eine KI allein, 160 x2 und alle leichten Läufe sind hashgleich. Die Demo hat weiter `fd4d54df1f2c2900`.
- **Tickzeit:** 160² 36,5 µs (vorher 36,7), 512² 47,5 µs (vorher 50,5).

## Tests

- **Neu in `tests/test_ai_sea.cpp`**, drei Tests:
  - Zielwahl auf vier Inseln: frei vor nah, wenigste Parteien, Dorf zählt nicht, mehr fehlende Waren gehen vor, gesperrte Insel.
  - Umlenken beim Ablegen, auf der Fahrt und beim Gründen. Ohne bessere Insel bleibt es beim Ziel.
  - 512²-Karte mit Gegnern auf 3 und 5: zwei verschiedene Inseln (6 und 2).
- **Gegenprobe:** Mit dem alten Code schlagen alle drei fehl, beide KIs landen auf Insel 2.
- **Ergebnis:** 457 von 457 Tests grün in Release, Debug und Werror.
