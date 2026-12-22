# 108 — Die KI baut Werften, weitere Schiffe und eine zweite Kolonie

2026-12-22 · KI

**Anlass:** Wunsch des Users: Die Gegner sollen eine Werft bauen, wenn sie eine brauchen, etwa weil Waren zwischen ihren Inseln
fahren müssen. Bisher hatte jede Partei nur ihr Startschiff und genau eine Kolonie (offen seit M21).

**Entschieden:** Werft nur bei Bedarf, keine feste Obergrenze für Schiffe, höchstens zwei Kolonien. Leicht segelt weiter nicht.

## Was entstand

- **Schiff nötig** (`shipNeed`), jede Runde neu aus der Welt gerechnet:
  - Die Partei hat keines, aber eine Kolonie.
  - Eine weitere Kolonie lohnt sich, und kein Schiff ist frei.
  - **Engpass:** In der Kolonie liegt `shipBacklog` (50) mehr, als alle Schiffe dorthin mitnehmen, und daheim ist weniger als
    `shipShort` (10).
- **Bremse:** ein Auftrag gleichzeitig, und keiner, solange ein eigenes Schiff ohne Arbeit ist.
- **Werft** (`phaseShipyard`) auf der Heimatinsel. `freeSeaSites` nimmt nur Plätze, deren Stapellauf am offenen Meer liegt.
- **Zweite Kolonie:** Eine Importware ist daheim knapp, in der ersten Kolonie staut sich nichts, und dort wächst nichts mehr.
- **Flotte:** Welches Schiff welche Kolonie bedient, steht nur in `Ship::route`. `AiState::sea` ist die Gründungsfahrt. Das erste
  Schiff einer Kolonie bringt auch Baumaterial hin, jedes weitere holt nur Importe.

Spielstand (v17), Commands und Threads sind unverändert.

## Stolpersteine

- **Kein Holz für die Werft.** Daheim lagen dauernd 0–8 Holz, die Häuser nahmen alles. Fehlt es der Werft oder dem Schiff auf dem
  Helling, warten daheim die Bauten, und das Schiff bringt Holz aus der Kolonie mit.
- **Kein Stoff für das Schiff.** 50 Ballen kamen an, und die Häuser verbrauchten sie sofort; der Werft fehlten 25 Minuten lang acht.
  Solange sie wartet, nimmt das Schiff einen freien Laderaum mehr davon mit.
- **Der freigehaltene Werftplatz blockierte Städte.** Zwei von 20 Parteien blieben stehen (1 227 → 357 Einwohner). Eine baute etwas
  weniger Häuser und hatte noch keine Mine, als ihr Werkzeug ausging. Der Platz kommt deshalb nach allen anderen, mit Abstand zum
  Kontor, und erst, wenn die Partei die Baustoffe der Werft selbst herstellt.
- **Zwei gleiche Kolonien** hätten beide nichts geschickt: Die Rechnung zählte die Fruchtbarkeit der jeweils anderen zur Heimat.

## Messwerte

Hier gibt es kein Python. Gemessen hat ein Node-Skript mit denselben Aufrufen und demselben Dateiformat wie `tools/measure-ai.py`;
das Python-Skript kennt die neuen Felder (Kolonien, Schiffe, Werften), lief aber noch nicht damit. Die Tickzeiten fehlen in der Datei.

**90 Minuten, 96 Seeds**, `docs/messungen/3.13-werft.json`, gegen den Stand davor auf demselben Rechner:

| Karte | KI | Einwohner | Bürger | Gold | Abstiege | 2. Kolonie | mit Werft |
|---|---|---|---|---|---|---|---|
| 160 warm | normal | 596 −11 ±4 | 210 +3 ±8 | −500 ±551 | 4,5 → 4,9 | 20 von 96 | 25 |
| 160 warm | schwer | 625 +1 ±5 | 261 −2 ±10 | −3 074 ±679 | 4,9 → 4,7 | 29 von 96 | 34 |
| 160 x2 | normal | 380 +10 ±4 | 57 +10 ±6 | −665 ±464 | 3,2 → 3,0 | 12 von 96 | 20 |
| 160 x2 | schwer | 408 +17 ±5 | 58 +25 ±8 | −887 ±416 | 3,8 → 4,0 | 17 von 96 | 24 |
| 512 x5 | normal | 760 +19 ±14 | 123 +14 ±14 | +351 ±959 | 10,3 → 8,9 | 1 von 60 | 26 |
| 512 x5 | schwer | 811 +20 ±13 | 144 +10 ±12 | +1 616 ±780 | 13,6 → 12,2 | 1 von 60 | 27 |
| 768 x6 | normal | 819 +20 ±12 | 139 −8 ±11 | −522 ±1 105 | 13,9 → 14,7 | 0 von 72 | 20 |
| 768 x6 | schwer | 850 +18 ±12 | 178 −4 ±9 | +157 ±904 | 17,4 → 19,0 | 0 von 72 | 21 |

- **Leicht:** in allen Läufen hashgleich.
- `160`, `512` und `512 x3`: kein klarer Unterschied. Läufe ohne Siedler: überall gleich viele. Keine zweite Kolonie blieb leer.
- **Preis:** `160 warm` normal verliert 11 Einwohner, schwer 3 000 Gold. Dort gleicht die zweite Kolonie das in 90 Minuten nicht aus.

**150 Minuten**, 40 Parteien (Seeds 7, 11, 21, 35), denn die meisten Engpässe entstehen erst nach einer Stunde:

| | Einwohner | Bürger |
|---|---|---|
| alle | +33 ±26 | +29 ±21 |
| 19 mit Werft | +116 ±31 | +44 ±31 |
| 21 ohne | −42 ±34 | +16 ±29 |

13 Parteien hatten am Ende zwei bis vier Schiffe. Der Vergleich nach Werft ist kein sauberer: Eine Werft baut, wer ohnehin wächst.

**Laufzeit**, 768², sechs normale Gegner, 60 Minuten: 2 539 → 2 469 Ticks/s (−3 %), teuerster Tick 60 → 64 ms.

**Determinismus:** 130 Minuten auf 512² mit drei Gegnern geben im Spiel, mit `--sync-sim`, mit `--sync-ai` und in `sim_headless`
denselben Hash (`cb095872062e8155`), auch nach Speichern und Laden bei Minute 100.

## Tests

Sieben neue in `tests/test_ai_sea.cpp`: Engpass und jede fehlende Bedingung, Stapellauf und Route des zweiten Schiffs, See im
Inselinneren, Gründe für und gegen die zweite Kolonie, Gründung samt Speichern unterwegs, zwei gleiche Kolonien, gescheiterte Fahrt.

## Offen

- Ein Schiff bleibt am Anleger liegen, wenn sein Engpass vorbei ist. Es fährt wieder, sobald einer entsteht.
- Holzmangel verzögert die erste Werft auf 768² bis zu 20 Minuten.
- `/WX` im Release-Build scheitert an einer älteren Warnung (C4723, `gfx/math3d.h`). Die CI baut Debug.
