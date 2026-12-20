# 099 — Leichte KI: kein Steinmetz ohne Berg

2026-12-20 · Fehlerbehebung zwischen Etappe 3 und 4

**Anlass:** Im Spielstand `rene3` (512er-Karte, Minute 25) steht der Steinmetz der leichten KI auf Mittland bei 278/238, gleich
neben ihren Markthäusern. Er läuft mit 0 % und meldet „No resource“: Im Radius 3 liegt keine Bergkachel.

## Ursache

- **Platzsuche ohne Prüfung:** `findSpot` (`src/sim/ai.cpp`) verwarf Plätze mit zu wenig Rohstoff nur mit `resourceCheck`. Das
  ist für leicht aus, absichtlich: Es sollte die schwächere Platzwahl der leichten Stufe sein (M20). Damit griff auch
  `minEfficiency: 50` der Steinmetz-Regel aus Devlog 097 bei leicht nicht.
- **Regel prüft nur die Insel:** `needsResourceOnIsland` fragt, ob irgendwo auf der Insel Berg in Reichweite des Gebiets liegt,
  nicht am Bauplatz. Leicht nimmt mit `spotSamples 1` den ersten Platz nahe dem Hub.
- **Kein Abriss:** Leicht reißt nichts ab (`demolish: false`). Der Steinmetz bleibt stehen und kostet 5 Gold Unterhalt je Minute.
- **Holzfäller und Köhlerei:** Für sie gibt es seit Devlog 085 auch bei leicht eine Sperre (`forestPotential`: Bäume oder Platz
  zum Pflanzen). Für den Steinmetz fehlte eine solche Sperre.

**Wie oft:** 216 leichte Läufe über 90 Minuten (96 Seeds auf kalter und warmer Heimat, 24 auf 512²), am Ende gezählt.

| Betrieb | bei 0 % vorher | bei 0 % nachher |
|---|---|---|
| Steinmetz | 337 von 420, in 205 von 216 Läufen | 0 von 410 |
| Fischer | 0 von 1320 | 0 von 1322 |
| Holzfäller | 0 von 1282 | 1 von 1282 |
| Köhlerei | 0 von 57 | 0 von 62 |

Fast jede leichte KI hatte also einen leeren Steinmetz, oft zwei.

## Änderung

- **Jede Stufe verwirft leere Plätze:** Ohne `resourceCheck` verwirft `findSpot` jetzt einen Platz, an dem ein Betrieb mit
  Gelände-Rohstoff 0 % hätte.
  - Leicht nimmt weiter schlechte Plätze, aber keine leeren.
  - `minEfficiency` gilt weiter nur mit `resourceCheck`, also für normal und schwer.
- **Ausnahme Wald:** Ein Holzfäller darf bei leicht auf einer Wiese stehen, die er bepflanzt. Das entscheidet weiter
  `forestPotential`.
  - Der erste Entwurf prüfte auch ihn. Fünf Tests schlugen fehl, darunter „a woodcutter needs trees or room to plant them“.
  - Eine solche Prüfung wäre eine zweite, strengere Regel neben der von Devlog 085 gewesen.
- **Kommentare:** `resourceCheck` in `ai.h`, `_tools` in `ai.json`.

## Messung

`docs/messungen/3.8b-leicht-steinmetz.json` gegen `3.7-ki-rohstoffe.json`. Unterschied ± Standardfehler, gepaart nach Seed, nach
90 Minuten:

| Karte | KI | Einwohner | Gold | Abstiege | gleicher Hash |
|---|---|---|---|---|---|
| 160 | leicht | 505 −6 ±8 | 60 919 −1 475 ±631 | 1,5 → 1,5 | 7/96 |
| 160 warm | leicht | 319 +7 ±6 | 24 101 +1 018 ±399 | 0,0 → 0,0 | 3/96 |
| 512 | leicht | 593 +7 ±28 | 60 356 +703 ±1 650 | 1,5 → 1,6 | 0/24 |
| alle | normal, schwer | ±0 | ±0 | gleich | alle 216 |

- **Leicht:** Die Einwohner bleiben im Rahmen.
  - Auf der kalten 160er-Karte fehlen 2,4 % Gold.
  - Vermutlich baut leicht mit den Ziegeln Kontor und Markthäuser früher aus, und das kostet Gold. Nachgeprüft habe ich das
    nicht.
  - Auf der warmen Insel liegt sie beim Gold vorn.
- **Normal und schwer:** Sie sind hashgleich, wie erwartet: Bei ihnen ist die Prüfung schon an.
- **Tickzeit:** unverändert (160²: 38,4 µs, 512²: 42,2 µs).

## Tests

- **Neu in `tests/test_ai_growth.cpp`:** „the easy AI puts no stonemason where no mountain is in reach“. Eine KI wie leicht
  (`makeTestAi`) sucht einen Steinmetz-Platz. Ohne Berg in Reichweite baut sie keinen. Mit einem Bergblock im Gebiet baut sie
  einen, und der hat mehr als 0 %.
- **Gegenprobe:** Mit der alten Bedingung schlägt der Test fehl (drei Prüfungen).
- **Ergebnis:** 446 von 446 Tests grün in Release, Debug und Werror.

## Was gleich bleibt

- **Spielstand `rene3`:** Der vorhandene Steinmetz bleibt stehen, weil leicht nicht abreißt. In 30 weiteren Minuten baut sie
  einen zweiten auf 270/247 mit 16 %: ein schlechter Platz, wie leicht ihn nehmen darf, aber kein leerer.
- **Demo:** Hash nach 60 Minuten weiter `4738ac260b6c3315`; in der Demo spielt keine leichte KI.

## Nebenbei

Der Debug-Build warnte in `game_hud.cpp` (aus Devlog 098), dass `snprintf` die Kennung „build-group#…“ in 32 Byte abschneiden
könnte. Der Puffer hat jetzt 40 Byte. Release und Werror hatten die Warnung nicht gezeigt.
