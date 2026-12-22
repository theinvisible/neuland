# 109 — Die leichte KI gründet eine Kolonie

2026-12-22 · KI

**Anlass:** Wunsch des Users: Auch ein leichter Gegner soll eine zweite Insel besiedeln können. Bisher segelte Leicht nicht. Auf
warmen Inseln blieb sie in 96 von 96 Läufen bei Pionieren, weil es dort weder Stoff noch Brot gibt.

**Entschieden:** eine Kolonie, von jeder Heimat aus, später als Normal. Bürger sind möglich. Werft bei Engpass wie bei Normal.

## Was entstand

- **`expansion[0]` in `ai.json`:** `sea`, höchstens eine Kolonie, Werft erst ab 100 gestauten Waren. Im Dorf kauft Leicht weiter nicht.
- **Neuer Wert `seaHouses`:** Unter so vielen Häusern daheim spielt eine Partei, als segelte sie nicht. Leicht 32, sonst 0.

Normal und Schwer sind in allen Läufen hashgleich, der Spielstand bleibt v17.

## Stolpersteine

- **Sparen von der ersten Minute an.** Wer segelt, hält Werkzeug und Boden für Kolonie und Drachenkette zurück. Leicht ist langsam und
  verlor so nach einer Stunde ein Viertel ihrer Einwohner, auch wenn nie ein Schiff fuhr. Daher `seaHouses`.
- **Nicht zu früh und nicht zu spät.** `seaHouses` und `saveHouses` gemeinsam, Einwohner nach 90 Minuten (48, 48 und 12 Seeds):

| Wert | 160 kalt | 160 warm | 512 kalt | Bürger 160 kalt |
|---|---|---|---|---|
| ohne See | 503 | 323 | 597 | 0 |
| **32** | 462 | 574 | 477 | 33 |
| 40 | 489 | 545 | 524 | 1 |
| 48 | 503 | 513 | 559 | 0 |

  Später kostet auf kalten Inseln weniger, bringt dort aber keine Bürger mehr. Nach 150 Minuten liegt 32 vorn, siehe unten.

## Messwerte

Node-Skript wie in Devlog 108. **90 Minuten, 96 Seeds**, nur Leicht, `docs/messungen/3.14-leicht-segelt.json` gegen 3.13:

| Karte | Einwohner | Bürger | Gold | Abstiege | ohne Siedler |
|---|---|---|---|---|---|
| 160 (kalt) | 503 −42 ±5 | +24 ±6 | 59 715 −6 524 | 1,5 → 1,0 | 1 → 1 |
| 160 warm | 324 **+240** ±12 | +18 ±4 | 24 963 +15 498 | 0,0 → 9,6 | **96 → 4** von 96 |
| 512 (kalt) | 594 −94 ±18 | +14 ±6 | 60 420 −7 845 | 1,7 → 1,1 | 0 → 0 |
| 160 x2 | 413 +44 ±15 | +3 ±1 | 42 402 +4 108 | 0,6 → 5,4 | 49 → 9 von 96 |
| 512 x3 | 520 +28 ±28 | +9 ±5 | 47 151 +3 388 | 0,8 → 3,8 | 12 → 0 von 36 |
| 512 x5 | 501 +61 ±20 | +3 ±2 | 37 615 +7 075 | 0,6 → 9,6 | 36 → 0 von 60 |
| 768 x6 | 585 −39 ±15 | +1 ±1 | 51 234 −3 216 | 2,3 → 15,9 | 24 → 0 von 72 |

- **Warme Heimat:** klarer Gewinn. **Kalte Heimat:** nach 90 Minuten 8 bis 19 % weniger Einwohner. Das Ziel „nicht weniger als vorher“
  ist dort verfehlt.
- **Abstand zu Normal** auf jeder Karte: erster Bürger 20 bis 35 Minuten später, höchstens ein Zehntel der Bürger, weniger Gold.
- **Leere Kolonien:** 2 von 369.

**150 Minuten:**

| Karte (Parteien) | Einwohner vorher → nachher | Bürger | Normal: Bürger |
|---|---|---|---|
| 160 (12) | 463 → 464 | 103 | 301 |
| 160 warm (12) | 325 → 621 | 151 | 268 |
| 512 (8) | 802 → 757 | 268 | – |

Eine Werft bauten nach 150 Minuten 5 von 38 leichten Parteien, alle auf großen Karten. Eine niedrigere Schwelle ändert daran nichts.

**Laufzeit**, 768², sechs leichte Gegner, 60 Minuten: 6 066 → 6 002 Ticks/s (−1 %), teuerster Tick 20 → 40 ms (Normal: 64 ms).

**Determinismus:** 90 Minuten auf 512² mit zwei leichten Gegnern und einem normalen geben im Spiel, mit `--sync-sim`, mit
`--sync-ai` und in `sim_headless` denselben Hash (`580c6f9e1fb4f987`).

## Tests

Zwei neue in `tests/test_ai_sea.cpp`: Gründung erst mit gewachsener Stadt und acht vollen Häusern, nie eine zweite Kolonie; Abnahme auf
der Standardkarte (von Suedgold aus erster Siedler in Minute 48). Der Fall „segelt nicht“ in `tests/test_ai.cpp` läuft mit eigener Def.

## Offen

- Auf 768² fallen Häuser oft eine Stufe zurück (15,9 je Partei, Normal 14,7). Nicht näher untersucht.
