# 101 — KI-Seefahrt: Kolonien mit eigenem Land, Schiffe kommen heim

2026-12-22 · Fehlerbehebung nach einer Durchsicht der KI

**Anlass:** Eine Durchsicht von `src/sim/ai.cpp` fand drei Lücken im See-Automaten (`phaseSea`). Sie betreffen nur normal und
schwer, denn leicht fährt nicht zur See.

## Ursachen

- **Kolonie ohne eigenes Land:** `kontorSpot` nimmt den freien Küstenplatz, der der Inselmitte am nächsten liegt. Wem das Land
  ringsum gehört, fragte niemand.
  - Bei überlappenden Gebieten gilt der ältere Hub. Ein Kontor mitten im Gebiet einer anderen Partei hat also kein Bauland.
  - Dort entstand nie ein Gebäude. Wegen `maxColonies: 1` gab es auch keinen zweiten Versuch.
- **Schiff bleibt liegen:** Nach einer gescheiterten Gründung ging der Automat über `Failed` nach `Idle`. `Idle` plant nur mit dem
  Schiff im Heimathafen, aber niemand schickte es dorthin. Es lag samt Ladung bis zum Ende vor der fremden Küste.
- **Sperre ohne Ende:** `failedMask` wurde nur in `Failed` geleert. Wer beim Laden oder auf der Fahrt aufgab, landete direkt in
  `Idle`, und die Insel blieb für immer gesperrt.

## Änderung

- **Eigenes Land:** `kontorSpot`/`hubSpot` haben einen Parameter `minLand`. Mit ihm zählt nur ein Küstenplatz mit Platz für einen
  Anleger und mindestens so vielen freien eigenen Kacheln (`hubGain`).
  - Der Wert steht als `minColonyLand: 120` in `ai.json`, gleich für normal und schwer.
  - Ohne den Parameter ändert sich nichts: Startkontore, Dörfer und die Demo stehen, wo sie standen.
- **Prüfung vor dem Laden:** `Idle` fragt schon vor dem Beladen, ob es auf der Zielinsel einen Platz gibt. Wenn nicht, wird die
  Insel gesperrt, und die nächste ist dran.
- **Heimfahrt:** In `Idle` und `Failed` fährt ein Schiff, das nicht unterwegs und nicht daheim ist, zum eigenen Anleger. Die
  Ladung bleibt an Bord und zählt beim nächsten Versuch.
- **Befristete Sperre:** Jede Sperre setzt `since` neu und verfällt nach `phaseTimeoutTicks`, auch in `Idle`.
- **Spielstände:** kein neues Feld, das Format bleibt v17.

## Schwellwert

Vorversuch auf 160² mit zwei und 512² mit fünf Gegnern, normal und schwer, 216 Parteien je Wert:

| `minColonyLand` | leere Kolonien | Kolonien mit weniger als 4 Gebäuden |
|---|---|---|
| alter Stand | 10 | 24 |
| 40 | 1 | 12 |
| 80 | 0 | 4 |
| 120 | 0 | 3 |

## Messung

`tools/measure-ai.py` ließ bisher immer nur eine KI spielen, deshalb fiel die erste Lücke nie auf. Neu sind die Aufbauten
**160 x2** (Gegner auf 2 und 3, 48 Seeds) und **512 x5** (Gegner auf 2 bis 6, 12 Seeds). Jede Partei zählt dort als ein Lauf. Dazu
kommen die Spalte „colonies“ und der Schalter `--setups`.

**Eine KI allein** (`3.9-seefahrt.json` gegen `3.8b-leicht-steinmetz.json`): alle 648 Läufe hashgleich, auf allen drei Stufen.

**Mehrere KIs** (`3.9-seefahrt.json` gegen `3.8b-mehrere-gegner.json`), Unterschied ± Standardfehler nach 90 Minuten:

| Karte | KI | Einwohner | Gold | Kolonien | davon leer | Läufe ohne Siedler | Läufe mit Bürgern | Abstiege |
|---|---|---|---|---|---|---|---|---|
| 160 x2 | leicht | ±0 | ±0 | 0 | 0 | 49 → 49 | 0 | 0,6 → 0,6 |
| 160 x2 | normal | 368 +8 ±4 | +2 178 ±795 | 92 → 83 von 96 | 5 → 0 | 9 → 5 | 35 → 40 | 3,9 → 4,8 |
| 160 x2 | schwer | 379 +9 ±4 | +1 574 ±813 | 93 → 84 von 96 | 2 → 0 | 11 → 7 | 45 → 40 | 4,4 → 4,9 |
| 512 x5 | leicht | ±0 | ±0 | 0 | 0 | 36 → 36 | 0 | 0,8 → 0,8 |
| 512 x5 | normal | 668 +12 ±11 | +3 131 ±1 607 | 60 → 60 von 60 | 2 → 0 | 6 → 3 | 29 → 31 | 10,3 → 10,0 |
| 512 x5 | schwer | 748 −1 ±9 | +1 819 ±1 199 | 60 → 60 von 60 | 2 → 0 | 2 → 0 | 31 → 31 | 11,8 → 11,5 |

- **Leere Kolonien:** 11 → 0.
- **Einwohner:** auf 160² knapp im Plus (etwa zwei Standardfehler), auf 512² im Rahmen der Streuung.
- **Weniger Kolonien auf 160²:** Bei zwei Gegnern ist die einzige warme Insel manchmal zu voll, dann bleibt die zweite KI daheim.
  Bei schwer erreichen dadurch eher weniger Läufe Bürger (45 → 40), bei normal mehr (35 → 40).
- **Abstiege auf 160²:** etwas mehr (normal 3,9 → 4,8, schwer 4,4 → 4,9). Die Ursache habe ich nicht untersucht.
- **Tickzeit:** unverändert (160²: 38,5 µs, 512²: 42,5 µs).
  Auch wo die KI keinen Platz findet, wird kein Tick teurer (Seeds 1004 und 1023 mit zwei Gegnern: langsamster Tick 5,4 → 5,2 ms
  und 14,2 → 10,7 ms).

Der zweite und dritte Fehler kamen in 376 natürlichen Partien der Durchsicht fast nie vor: Kein Schiff blieb liegen, zweimal blieb
eine Insel gesperrt. Dafür stehen die Tests.

## Tests

- **Neu in `tests/test_ai_sea.cpp`**, vier Tests:
  - Platzsuche mit Mindestland neben einem älteren Hub.
  - Heimfahrt und Ablauf der Sperre, aus `Failed` und aus `Idle`.
  - Ganze Partie: Die Küste wird besetzt, während das Schiff fährt. Es kommt heim und gründet später doch.
  - Seed 1015 mit zwei Gegnern: Die zweite Kolonie hat Land und mindestens drei Betriebe.
- **Gegenprobe:** Mit der alten `ai.cpp` schlagen die drei Tests des Automaten fehl. Der erste prüft nur die Platzsuche.
- **Angepasst:** „gesperrte inseln werden nicht angefahren“ hielt eine Sperre für ewig. Der Test erneuert sie jetzt jeden Tick.
- **Ergebnis:** 450 von 450 Tests grün in Release, Debug und Werror. Demo-Hash nach 60 Minuten weiter `4738ac260b6c3315`.

## Stolperstein

Die Distelfarm taugt nicht als Beleg für eine lebende Kolonie: Sie wird erst mit 100 Siedlern frei, auf Seed 1015 also lange nach
der Gründung. Der Test zählt deshalb Betriebe.

## Offen

Eine KI ohne erreichbares Ziel hält weiter Werkzeug für eine Kolonie zurück (`savingForColony` wird vor der Zielsuche gesetzt).
Das trifft jetzt etwas mehr Parteien, nämlich die ohne Platz auf der warmen Insel.
