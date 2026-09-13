# 041 — Der Feldkranz: warum die KI ihre Höfe verhungern ließ

**Auftrag (Nutzer, 2026-09-13):** „wenn die KI Gegner Produktionsgebäude bauen die Resourcenfelder
benötigen wie zb die Farm die Getreidefelder sollen diese resourcenfelder von der KI bevorzugt gebaut
werden. derzeit ist es so das getreidefelder nur vereinzelt gebaut werden was keinen Sinn ergibt, soll aber
mit der schwierigkeitsgrad skalieren. gilt für alle produktionsgebäude mit resourcenfeldern"

## Der Befund

Ein Hof braucht zwölf Feldtiles für 100 % (`resource.tiles`, `assets/defs/buildings.json`), und die
Effizienz geht linear in den Ausstoß (`b.progress += b.efficiency`, `sim/production.cpp:182`). Die
Effizienz-Phase der KI setzte aber genau **ein** Feld je Hof und Denkrunde (`sim/ai.cpp`, Phase 2):

```cpp
if (const i32 fd = fieldDefFor(defs, b.def); fd >= 0 && place(fd, b.island, area, false, eco.maxPlaceTries))
    st.goal = AiGoal::Efficiency;
```

Zwölf Tiles hießen also zwölf Runden — bei `thinkTicks` 80 sind das 96 Sekunden im besten Fall, und das
Budget teilte sich die Phase mit allen anderen. Gemessen auf der 160er-Demokarte (`sim_headless
--minutes N --list`), Profil normal:

| Zeitpunkt | Hof 117/31 | Hof 132/43 |
|---|---|---|
| Minute 8 | 25 % | 83 % |
| Minute 12 | 100 % | 83 % |
| Minute 30 | 100 % | **83 %** |

Also: **3–4 Spielminuten** von 8 % auf Vollausstoß, und ein Hof, der es nie schafft, weil in seinem Radius
kein Platz mehr frei ist. Profil leicht stand nach 12 Minuten bei 50–66 %.

Dazu eine unangenehme Wechselwirkung: ein Hof ohne Feld steht auf `WorkStatus::NoResource`, und genau das
ist das Abriss-Kriterium der Phase 0 (`demolishAfterTicks` 3000 bzw. 1800). Die KI war also dabei, ihre
eigenen frischen Höfe wieder einzureißen, bevor sie sie fertig bestückt hatte.

Die Schwierigkeit wirkte auf all das kaum: `fieldTarget` (60/100/100) war der einzige feldbezogene Knopf.
`spotSamples`, `chainRadii` und `resourceCheck` hängen alle an `withRoads == true` und greifen für Felder
nicht.

## Der Umbau

**Ein eigenes Rundenbudget.** `fieldsPerRound` (leicht 2, normal 6, schwer 12) zählt getrennt von
`maxCommands`. Die Begründung steht im Knopf: der Feldkranz eines frischen Hofs soll nicht gegen Häuser und
Markthäuser antreten müssen — und umgekehrt soll die Wachstumsphase nicht stillstehen, nur weil gerade
Felder fällig sind. Schwer legt einen Hof damit in einer Runde an, normal in zweien.

**Eigene Platzwahl statt `findSpot`.** Der alte Pfad ging über `findBuildSpot`, und das ruft **je Feld**
einen kartenweiten `roadReach`-BFS und sucht ab einem zufälligen Offset — die Felder streuten über den
Radius. Felder brauchen aber weder Straße noch Abstand. Jetzt wird die Kandidatenliste einmal je Hof
aufgebaut, ringweise von innen nach außen, und ein Cursor läuft einmal hindurch. Der BFS läuft **einmal je
Runde** statt einmal je Feld. Die Rodungskaskade aus Devlog 027 gilt weiter: erst ein Durchgang ohne Wald,
dann nur wenn nötig einer mit, und `keepForest` schont den Wald eines eigenen Holzfällers.

**Der Straßenkragen bleibt frei.** Das war die Überraschung der Messung. Ring 1 um einen 2×2-Hof sind genau
zwölf Tiles — verlockend, weil das exakt `resource.tiles` ist. Aber ein *geschlossener* Ring mauert den Hof
ein: die Mühle findet keinen Karrenweg mehr zu ihm. Der Abnahmetest aus Devlog 037 zeigte es sofort — von
neun Verarbeitern der schweren KI erreichten nur noch **fünf** ihren Produzenten direkt (vorher sechs). Die
acht Tiles, die den Footprint 4-adjazent berühren, kommen deshalb in der Kandidatenliste **zuletzt**. Damit
sind es jetzt **neun von neun**, also besser als vor dem Umbau.

**Nachgerechnet statt hochgezählt.** Nach jedem Feld fragt die Schleife `resourceEfficiencyOf` im
Sandkasten. Der Grund ist `resolveResourceClaims` (`sim/buildings.cpp`): der Arbeitsradius ist unteilbar,
ein **älterer** Hof derselben Def kann das frische Feld für sich beanspruchen. Steigt die eigene Effizienz
nicht, hört die KI bei diesem Hof auf — sonst kauft sie Felder für den Nachbarn.

**Der Hof bringt seine Felder mit.** Ein Hof, der in Phase 3 entsteht, steht nur im Sandkasten; Phase 2
sähe ihn erst eine Runde später. Deshalb ruft die Wachstumsphase dieselbe Auffüll-Routine direkt nach dem
Bau auf. Die Reihenfolge in der Command-Liste stimmt (erst der Hof, dann seine Felder), `applyCommands`
arbeitet sie in dieser Reihenfolge ab, `canPlace` sieht den Hof also.

**Platz für die Felder bei der Hofsuche.** `resourceCheck` schließt Höfe bewusst aus — ohne Felder haben sie
immer 0. Mit `fieldRoom` (leicht aus, normal/schwer an) schlägt stattdessen die freie Feldfläche jedes
andere Kriterium der Bauplatzbewertung. Gezählt wird gegen die echte Bauprobe: `None` heißt „geht schon
jetzt", `NoResourceOwner` heißt „geht, sobald der Hof steht" — beides ist Platz. Kein hartes Verbot: hat
kein Kandidat genug, gewinnt der beste unter ihnen, sonst friert eine zugebaute Insel die Partei ein
(dieselbe Lehre wie bei `keepForest`, Spielstand rene22).

Ein Zwischenschritt, der wieder herausflog: die Kandidaten**zahl** für Höfe anzuheben (`fieldSamples` als
eigene Achse neben `spotSamples`). Das hat gemessen die Ketten-Platzwahl verschoben — die schwere KI bekam
mehr Verarbeiter, stellte sie aber weiter weg. Die Zahl der Kandidaten bleibt `spotSamples`; damit wirkt
`fieldRoom` von allein erst ab „normal", denn bei einem einzigen Kandidaten gibt es nichts zu vergleichen.

## Messwerte (160er-Demokarte, 30 Minuten)

| Profil | Höfe | mittlere Effizienz | Höfe unter 100 % | Ketten: direkt | mittl. Abstand |
|---|---|---|---|---|---|
| leicht | 10 | 75 % | 7 | 5/6 | 3,3 |
| normal | 10 | **100 %** | **0** | 6/9 | 4,9 |
| schwer | 10 | **100 %** | **0** | **8/9** | 3,7 |

Vorher: normal hatte nach 8 Minuten Höfe bei 25 % und dauerhaft einen bei 83 %. Leicht bleibt absichtlich
zurück — das ist `fieldTarget 60`, nicht Trägheit. Kein Gebäude steht auf „Keine Straße". Die Wirtschaft ist
größer geworden (5 Getreidefarmen statt 4, 4 Mühlen statt 3, 10 Fischer statt 9).

## Hashes

Die KI-Läufe brechen zwangsläufig: der alte Pfad zog je Feld eine Zufallszahl (`findSpot`), der neue keine.

- 15 min mit KI: `c727504e883af865` → `2bb7d3587191a7cc`
- 30 min mit KI: `393f62b2ef1ae9f2` → `ace191ebcb6b1efd`
- 30 min `--no-ai`: `ffc1147572d42e9c` → **unverändert**

Der unveränderte `--no-ai`-Hash ist der Beweis, dass nur KI-Verhalten sich bewegt hat — `findBuildSpot` und
das Szenario sind nicht angefasst. `firstCitizenTick` (5751 / 5753) bleibt ebenfalls stehen.

Nebenbei fällt der Zufallsverbrauch der Feldphase ganz weg. Das ist mehr als Kosmetik: vorher hing die
Bauplatzwahl **aller** Phasen daran, wie viele Höfe gerade Felder brauchten. Ein eigener Testfall hält das
jetzt fest.

## Geprüft

- Sieben neue Fälle `felder: …` in `sim_tests.cpp`: Rundenbudget (2/6/12 Felder in **einer** Runde),
  Abbruch bei `fieldTarget` (50 % → sechs Felder, 100 % → zwölf), Budget-Trennung (`maxCommands 1` und
  trotzdem zwölf Felder; `fieldsPerRound 0` und gar keins), „der Hof bringt seine Felder mit" inklusive
  Command-Reihenfolge, freier Straßenkragen, kein Zufallsverbrauch, `fieldRoom` meidet den Kessel.
- Der Abnahmetest aus Devlog 037 (`kette: abnahme …`) hält die Regression fest, die den Kragen erzwungen
  hat: ohne ihn 5/9 direkt, mit ihm 9/9.
- Volle Suite grün (260 Fälle). Die Thread-Gleichheit (`m16: die ki-threads aendern den lauf nicht`) läuft
  unverändert durch — es ist keine Nebenläufigkeit dazugekommen.

## Geändert

`sim/ai.cpp` (Phase 2 neu, `fieldCandidates`/`freeFieldTiles`/`placeField`/`topUpFields`, Feldflächen-Term
in `findSpot`, Haken in Phase 3), `sim/ai.h` (zwei Knöpfe, korrigierte `maxCommands`-Zusage),
`data/defs.cpp` (Parser), `assets/defs/ai.json` (Werte je Stufe, `_comment`), `THREADING.md`
(Arbeitsgrenzen), `README.md`, `PLAN.md`, `tests/sim_tests.cpp` (sieben neue Fälle, drei Referenz-Hashes).
