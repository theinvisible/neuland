# 102 — KI: planen mit dem, was wirklich da ist

2026-12-22 · Fehlerbehebung, zweiter Teil nach der Durchsicht der KI (Devlog 101)

**Anlass:** Seit Devlog 101 bleibt auf 160² mit zwei Gegnern etwa jede achte Partei ohne Kolonie. Sie sparte trotzdem weiter
Werkzeug und hielt Bauland für eine Drachenkette frei, die sie nie bauen kann. Dazu kamen vier kleinere Lücken aus der Durchsicht.

## Änderung (alles in `src/sim/ai.cpp`)

- **Verladung mitgebucht:** Belädt die KI ihr Schiff, bucht `phaseSea` die Ware jetzt auch im Sandkasten um (`transferAtDock`, derselbe
  Code wie im Command). Vorher plante sie das Holz in derselben Runde ein zweites Mal ein. Das Haus wurde abgelehnt, die Straße
  dazu trotzdem gebaut.
- **Sparen nur mit Ziel:**
  - `Idle` sucht erst Zielinsel und Kontorplatz und spart dann auf die Ladung.
  - `fertilityOverseas` zählt gesperrte Inseln nicht mit. Ohne erreichbare Färberdistel entfallen also auch Bau und Platzreserve der
    Drachenkette, bis die Sperre abläuft.
  - `keptForLater` hält die Ladung nur zurück, wenn es noch eine lohnende Insel gibt, und zieht ab, was schon an Bord ist.
- **Brauchbare Reservierungen:** `keepChainSites` reserviert keinen Platz mehr auf dem Wald eigener Holzfäller, denn dort baut die KI
  wegen `keepForest` nicht. Sie pflanzt auf reserviertem Boden auch keine Bäume mehr.
- **Abriss-Sperre:** Ein Feld ohne Hof überschreibt die Sperre des zuvor abgerissenen Betriebs nicht mehr.
- **Spielstände:** Format unverändert (v17).

**Nur für Tests:** `aiKeptGround` (`ai.h`) gibt die reservierten Flächen heraus.

## Verworfen

- **Markthaus-Suche in allen Gebieten:** Ist der Weg im ersten Gebiet zu lang, bricht die Suche für die Runde ab. Der Versuch, dann
  im nächsten Gebiet weiterzusuchen, brachte nirgends etwas. Bei leicht auf der kalten 160er-Karte kostete er 17,6 ±8,1 Einwohner
  (96 Seeds). Im Code steht ein Kommentar dazu.
- **Abriss-Sperre je Gebäudetyp und Insel:** Das bräuchte ein neues Spielstandformat. In 18 Partien gab es 76 Abrisse, und keiner setzte
  die Sperre: Alle waren erschöpfte Minenketten, die sie bewusst auslassen.

## Messung

`docs/messungen/3.10-ki-logik.json` gegen `3.9-seefahrt.json`, Unterschied ± Standardfehler nach 90 Minuten:

| Karte | KI | Einwohner | Gold | Abstiege | Läufe ohne Siedler | Läufe mit Bürgern |
|---|---|---|---|---|---|---|
| 160 | normal | 476 +3 ±9 | +1 163 ±1 357 | 2,1 → 1,9 | 1 → 1 von 96 | 88 → 86 |
| 160 | schwer | 487 +9 ±10 | +1 282 ±1 309 | 2,6 → 2,4 | 0 → 0 von 96 | 86 → 85 |
| 160 warm | normal | 564 +32 ±21 | +3 094 ±2 454 | 5,2 → 4,5 | 4 → 3 von 96 | 65 → 72 |
| 160 warm | schwer | 629 −4 ±17 | +369 ±2 202 | 4,0 → 4,9 | 4 → 4 von 96 | 81 → 81 |
| 512 | normal | 870 −21 ±32 | −207 ±2 951 | 2,2 → 2,3 | 0 → 0 von 24 | 22 → 24 |
| 512 | schwer | 855 −14 ±20 | −2 614 ±2 088 | 2,6 → 2,2 | 0 → 0 von 24 | 22 → 23 |
| 160 x2 | normal | 376 +4 ±12 | +1 600 ±1 617 | 4,8 → 3,2 | 5 → 6 von 96 | 40 → 34 |
| 160 x2 | schwer | 388 +20 ±9 | +1 273 ±1 488 | 4,9 → 3,8 | 7 → 5 von 96 | 40 → 40 |
| 512 x5 | normal | 680 −0 ±23 | −265 ±2 371 | 10,0 → 10,2 | 3 → 3 von 60 | 31 → 28 |
| 512 x5 | schwer | 747 −19 ±14 | −2 619 ±1 600 | 11,5 → 9,8 | 0 → 3 von 60 | 31 → 26 |

- **Abgelehnte Bau-Commands:** 67 → 0 in 48 Partien (160², zwei Gegner, normal und schwer).
- **Stärke insgesamt:** kaum verändert. Über alle Karten gewinnt normal 11 ±9 Einwohner und schwer 3 ±7.
- **Parteien ohne Kolonie:** Die 25 Parteien, die auf `160 x2` vorher keine Kolonie hatten, liegen im Schnitt 38 ±12 Einwohner höher. Ein
  Teil davon ist Auswahl: Wer vorher schlecht lief, läuft beim nächsten Mal im Mittel besser.
- **Abstiege auf 160 x2:** Der Anstieg aus Devlog 101 (3,9 → 4,8 und 4,4 → 4,9) ist wieder weg.
- **Weniger Läufe mit Bürgern bei mehreren Gegnern:** 142 → 128 von 312. Als Ursache kam die Reservierung in Frage. Ein Vergleich mit
  und ohne sie (96 Seeds `160 x2`, 24 Seeds `512 x5`) ergab 275 gegen 279 von 624 und +0,1 ±4,0 Einwohner. An ihr liegt es also nicht
  messbar. Ob der Rest mehr als Streuung ist, bleibt offen.
- **Leicht:** im Rahmen der Streuung (−0,1 ±1,7 Einwohner über alle Karten). Bei ihr ändert sich nur, dass sie
  reservierte Plätze nicht mehr bepflanzt.
- **Tickzeit:** Die Demo auf 512² braucht 50,5 statt 42,5 µs, weil die Siedlung dort anders wächst. Über 16 andere 512²-Karten ist sie
  gleich (31,3 µs vorher und nachher). Auf 160² sind es 36,7 statt 38,5 µs.

## Tests

- **Neu, vier Tests:** Verladung ohne doppelte Buchung, Sparen nur mit Ziel (offen, ohne Nutzen, gesperrt, besetzt), Reservierung
  abseits des eigenen Waldes, Abriss-Sperre bei verwaisten Feldern.
- **Erweitert:** „the last tools stay for the trading post…“ prüft jetzt auch Ladung an Bord und Fahrten ohne Ziel.
- **Gegenprobe:** Mit dem alten Code schlagen alle fünf fehl.
- **Angepasst:** Der Abnahmetest der Werkzeugkette verlangte am Ende 10 Werkzeuge im Lager. Die Kette ist jetzt 10 Minuten früher
  durch, und das Werkzeug steckt schon in einer zweiten Drachenkette. Der Test zählt deshalb Lager und Gebäude zusammen.
- **Ergebnis:** 454 von 454 Tests grün in Release, Debug und Werror.
- **Demo:** Hash nach 60 Minuten jetzt `fd4d54df1f2c2900` (vorher `4738ac260b6c3315`), denn dort spielt eine normale KI mit.

## Stolperstein

Die Platzsuche für das Kontor lief zuerst in jeder Runde, solange Ladung fehlte. Auf 512² verdoppelte das die Denkzeit (316 →
681 ms in 60 Minuten). Jetzt sucht die KI nur jede achte Runde oder wenn die Ladung bereitliegt.
