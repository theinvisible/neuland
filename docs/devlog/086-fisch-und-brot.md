# 086 — Aus Nahrung werden Fisch und Brot

2026-12-19 · Schritt 2.1 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Die Ware „Nahrung“ fällt weg. Fischereien liefern Fisch, Bäckereien Brot. Spielstand v14 macht aus alter
Nahrung Fisch.

**Entschieden (2026-12-19):** Bis zur neuen Einwohnerregel (2.4) gilt die alte: Fehlt ein Grundbedürfnis, ziehen Leute aus,
und nach 2 Minuten steigt das Haus ab. Brot ist bis dahin **Grundbedürfnis ab den Siedlern**, keine Aufstiegsware der
Pioniere. Ohne Bäckerei flackern Siedlerhäuser zwischen den Stufen. Das ist bis 2.4 hingenommen.

## Was sich ändert

| | vorher | jetzt |
|---|---|---|
| Fischerei | 1 Nahrung je 24 s, Puffer 4 | 2 Fisch je 24 s, Puffer 8: reicht für 125 statt 62 Einwohner |
| Bäckerei | 1 Nahrung je 6 s | 1 Brot je 12 s: reicht für 250 Siedler und Bürger |
| Pioniere | Nahrung, Stoff zum Aufstieg | Fisch, Stoff zum Aufstieg |
| Siedler, Bürger | Nahrung, Stoff, Alkohol/Tabak | dazu Brot (0,02 je Einwohner und Minute) |
| Startlager | 30 Nahrung | 30 Fisch |
| Hügeldorf | verkauft Nahrung | verkauft Brot |

- `food` heißt jetzt `fish` und behält seinen Platz in `goods.json`. `bread` (16 Gold) steht am Ende. So verschiebt sich kein
  Warenindex.
- Brot liegt im Hausvorrat auf dem **letzten** Platz (3). Die alten Plätze bleiben, wo sie waren, und alte Häuser brauchen keinen Umzug.
- Das Fischerboot rudert so schnell wie vorher. Die Arbeitsanimation folgt dem Takt, und der bleibt bei 240.

## Spielstand v14

`migrate13to14` benennt `food` in `fish` um, und zwar nur in Feldern, die eine Ware tragen:

- Lager und Handelsaufträge der Städte
- Fruchtbarkeit
- Karren, Laderäume, Waren und Wartebedingung der Routen
- Vorkommen
- die Zeitleiste eines Szenarios

Ein Insel- oder Spielstandname „food“ bleibt also unangetastet. Ein echter v13-Stand aus dem Spiel (40 Minuten, alte Defs)
lädt: Aus 100 Nahrung werden 100 Fisch, die vorhandene Bäckerei backt Brot, die Bürger sind nach 10 Minuten versorgt.

## KI

- **Neues Regelfeld `fromTier`:** Die Regel gilt erst, wenn die Partei Einwohner dieser Stufe hat oder hatte (Höchststand,
  Devlog 081). Getreidefarm, Mühle und Bäckerei warten damit auf die ersten Siedler. Steigen die wieder ab, bleibt die Kette stehen.
- **Doppelte Brotkette:** bis 4 Bäckereien (`perHouses` 16), 4 Mühlen und 8 Getreidefarmen statt 2, 2 und 4. Mit der alten
  Zahl war bei rund 500 Siedlern und Bürgern Schluss, genau so viele, wie zwei Bäckereien versorgen.
- **Mine hinter dem Berg** (Fehler aus 1.6): `depositInReach` maß nur den Abstand zum Hub. Lag das Vorkommen am Hang auf der
  anderen Seite, war es nah genug, aber die Straße hätte aus dem eigenen Gebiet heraus gemusst. Die KI baute die Köhlerei,
  fand für die Mine nie einen Weg und hielt für immer die Ziegel für die Kette zurück. Auf der Demo-Karte baute sie deshalb
  kein Markthaus mehr aus. Jetzt prüft `mineInReach` mit einer Flutung vom Straßennetz aus (`anySiteReachable`), ob ein Minenplatz
  erreichbar ist. Damit ist auch die „Köhlerei ohne Mine“ aus 085 erledigt: Sie gilt jetzt als tote Kette und wird abgerissen.

## Ergebnis

648 Läufe zu 90 Minuten, gepaart mit 1.6 ([085](085-ki-werkzeug.md), `docs/messungen/1.6-ki-werkzeug.json`):

| Karte | KI | Einwohner 60 min | Einwohner 90 min | Bürger 90 min | Gold 90 min | erste Siedler |
|---|---|---|---|---|---|---|
| 160² | leicht | 507 → 426 (−80 ±9) | 590 → 637 (+47 ±13) | – | 75 073 → 67 323 | 14 → 6 min |
| 160² | normal | 629 → 553 (−76 ±12) | 619 → 621 (+2 ±15) | 170 → 169 | 101 352 → 94 713 | 14 → 5 min |
| 160² | schwer | 688 → 605 (−83 ±12) | 649 → 673 (+24 ±13) | 182 → 152 (−30 ±7) | 106 653 → 103 146 | 16 → 5 min |
| 160² warm | leicht | 458 → 553 | 380 → 616 (+236) | – | 45 956 → 62 136 | nie |
| 160² warm | normal | 434 → 525 | 383 → 517 (+134) | – | 54 276 → 58 233 | 30 → 29 min |
| 160² warm | schwer | 421 → 556 | 386 → 548 (+162) | – | 53 760 → 60 977 | 30 → 29 min |
| 512² | leicht | 520 → 462 | 588 → 825 (+237) | – | 70 556 → 71 130 | 13 → 6 min |
| 512² | normal | 661 → 622 | 679 → 817 (+137) | 142 → 126 | 91 324 → 98 709 | 14 → 5 min |
| 512² | schwer | 698 → 638 | 673 → 784 (+112) | 148 → 115 (−33) | 95 025 → 102 486 | 16 → 5 min |

- **Erste Siedler nach 5 statt 14 Minuten.** Die KI baut die Brotkette nicht mehr vorweg, das Holz geht in Schaffarm und
  Weberei. Dafür fehlt den ersten Siedlern das Brot, und die Stadt ist nach 60 Minuten kleiner.
- **Nach 90 Minuten** liegt sie überall gleichauf oder vorn. Bürger sind es auf „schwer“ etwas weniger.
- **Warme Inseln wachsen am stärksten:** Der doppelte Fisch reicht für viel mehr Pioniere. Brot gibt es dort nicht (kein
  Getreide), die Siedler steigen deshalb laufend ab und wieder auf.
- Kein Lauf bleibt bei den Pionieren.

**Abstiege** je Lauf in 90 Minuten (neu in `tools/measure-ai.py`). Zum Vergleich steht dieselbe KI mit den alten Defs daneben:

| | leicht | normal | schwer |
|---|---|---|---|
| 160² | 23 → 86 | 77 → 91 | 85 → 100 |
| 160² warm | 0 → 0 | 74 → 264 | 73 → 269 |
| 512² | 28 → 95 | 108 → 129 | 111 → 136 |

Viele Abstiege gab es schon vorher: Bürger, denen Tabak oder Alkohol aus der Kolonie ausgeht. Neu sind die Siedler ohne Brot,
vor allem auf warmen Inseln.

## Stolpersteine

- **Die Demo bekam ihr Holz nicht mehr.** Mit 3 Fischereien fing sie Fisch für 375 Einwohner. Die Kontorkarren waren mit Fisch
  beschäftigt, das Holz für die nächste Etappe kam zu spät, Schaffarm und Weberei fehlten. Jetzt steht in `demo.json`,
  `bis_buerger.json` und `demo_512.json` je Etappe eine Fischerei weniger.
- **Zwei Bäckereien waren eine Decke,** keine Bremse: 500 Siedler und Bürger und nicht einer mehr.
- **Ein Abnahmetest verlangte zwei Drittel direkt versorgter Verarbeiter** bei „schwer“. Es sind jetzt 22 von 34 (65 %) statt 20
  von 28 (71 %), bei gleichem Abstand (4,9 Kacheln). Mehr Mühlen und Bäckereien, gebaut, wenn das Land schon voller ist. Die
  Schwelle ist jetzt 60 %; geprüft bleibt, dass „schwer“ dichter baut als „leicht“.
- **Tickzeit 512²:** 23,6 → 30,6 µs. Das ist eine andere Partie (74 statt 100 Karren), keine neue Rechnung: Ohne die Minen-Prüfung
  ist die Zeit gleich.

## Messwerte

| | |
|---|---|
| Tick 160² / 512² | 15,3 / 30,6 µs (085: 17,9 / 23,6), teuerster Tick 6,9 / 7,3 ms (085: 6,7 / 8,8) |
| Tests | 372, davon 4 neu in `tests/test_fish_bread.cpp`. Release, Debug, `NEULAND_WERROR=ON`; Thread-Tests auch unter TSan |
| Spielstand | **v14** |

Alle gepinnten Hashes sind neu, auch der ohne KI: Fischerei und Demo-Zeitleiste haben sich geändert.

## Offen

- **Warme Inseln flackern dauerhaft.** Die KI verschifft nur Aufstiegswaren, kein Brot aus der Kolonie. Mit 2.4 hebt Brot nur
  noch die Grenze, dann flackert nichts mehr; Brot verschiffen lernt die KI in 3.6.
- In der Haus-Info steht Brot hinter der Aufstiegsware, weil es den letzten Platz hat. Die Anzeige wird in 2.5 neu geordnet.
- Bürger auf „schwer“ etwas weniger als in 1.6. Die Feinabstimmung kommt in 2.6.
