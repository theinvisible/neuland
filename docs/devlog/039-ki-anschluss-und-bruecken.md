# 039 — Die KI vergisst die Brücke: warum zwei Gegner mitten im Spiel stehenblieben

**Auftrag (Nutzer, 2026-09-06):** „sieh dir bitte den spielstand »rene22« an. Der KI Spieler »normal« scheint
keine Markthäuser mehr zu bauen und kann deswegen nicht erweitern. Der KI Spieler »leicht« hat vergessen eine
Brücke über den Fluss zu bauen und deshalb sind die Gebäude über den Fluss nicht aktiv."

Zwei Beobachtungen, zwei verschiedene Ursachen — und eine dritte, die beide erst dauerhaft gemacht hat.

## Der Befund im Spielstand

`sim_headless --load rene22.sav --ticks 12000 --no-scenario` (20 weitere Spielminuten ab Tick 23 578):

```
Partei 2 (normal): Runden 150, Commands  14, Bauplaetze 182286, Kandidaten 0, Wald geschont 4699
Partei 3 (leicht): Runden 100, Commands   0, Bauplaetze  46400, Kandidaten 0
```

182 286 geprüfte Tiles und **null** brauchbare Bauplätze. Beide Parteien standen exakt auf 16 Wohnhäusern,
beide hatten seit einer halben Stunde Spielzeit nichts mehr gebaut.

**Insel 5 (leicht).** Das Straßennetz der Partei zerfiel in zehn Komponenten. Die westliche (30 Tiles, mit
zwei Markthäusern, Mühle, Bäckerei, Weberei) hing nicht am Kontor: dazwischen lagen Fluss-Tiles ohne Brücke.
Beide Markthäuser standen auf `NoRoad` — inaktiv, also kein Bauradius und keine Lagerkapazität. Von neun
Verarbeitern erreichte **einer** seinen Produzenten über die Straße.

**Insel 3 (normal).** Hier war nichts abgehängt, sondern zugebaut. Im eigenen Baugebiet gab es noch neun
gültige 2×2-Plätze — der beste hätte 168 Tiles Bauland erschlossen. Alle neun lagen auf Wald im Radius eines
eigenen Holzfällers, und `keepForest` verwarf sie ausnahmslos: 4699 Ablehnungen in 20 Spielminuten.

## Ursache 1: „irgendeine eigene Straße" ist kein Anschluss

Phase 1 der KI („Anbindung") läuft über jedes eigene Gebäude mit `WorkStatus::NoRoad` und lässt
`findRoadRoute` einen Weg suchen. Der Ziel-Test lautete:

```cpp
auto isGoal = [&](IVec2 p) { return isRoadOfAt(w, p.x, p.y, player) || nextToHub(w, defs, p, island, player); };
```

Ein Markthaus, das an seinem *eigenen*, abgehängten Straßenstummel klebt, erreicht dieses Ziel im ersten
BFS-Schritt. Die Route ist **leer**, die Schleife darunter setzt kein einziges Tile, `st.goal` wird auf
`Connect` gestellt — und in der nächsten Runde beginnt dasselbe von vorn. Der Zustand war stabil: die KI hielt
sich für fertig, während ihr halber Ort ohne Anschluss dastand.

Dieselbe Blindheit steckte in `nextToHub`: ein inaktives Markthaus zählte als Anschlusspunkt für den nächsten
Bau — ein abgehängter Siedlungsteil konnte sich also in sich selbst weiter „anschließen".

Der Fix ist eine Zeile Bedeutung statt einer Zeile Syntax. Ziel ist jetzt **Anschluss**:

```cpp
auto isGoal = [&](IVec2 p) {
    return isConnectedRoadAt(w, s.roads.reach, island, player, p) || nextToActiveHub(w, defs, p, island, player, s.roads.hubActive);
};
```

`isConnectedRoadAt` (neu in `sim/roads.h`) prüft genau die Bedingung, die `hasRoadAccess` ohnehin je
Nachbartile prüft — die Straßen-Wahrheit bleibt an einer Stelle. Beides kostet nichts: `s.roads` ist an beiden
Einstiegen (`findRoadRoute`, `findBuildSpot`) schon durch `roadReach` gefüllt.

Nachgerechnet am Spielstand: mit dem alten Ziel-Test liefert die Wegsuche für beide toten Markthäuser 0 neue
Straßen. Mit dem neuen findet sie eine 2-Tile-Brücke, und damit hängt die ganze Westkomponente wieder am Netz.

## Ursache 2: die halb bezahlte Straße

Wie entsteht so ein Stummel überhaupt? Die Bauphasen buchten die Straßen ihrer Route **ungeprüft** in den
Sandkasten. `payCost` klemmt den Lagerbestand bei 0, der Sandkasten merkt einen Fehlbetrag also nicht — in der
echten Welt lehnt `canPlace → hasMaterials` das Brücken-Tile dann ab (Brücke: 40 Gold **und 3 Holz**). Übrig
bleibt eine Straße, die am Ufer endet. Phase 1 rechnete zwar je Tile, brach aber mitten im Weg ab, sobald das
Material ausging — mit demselben Ergebnis.

Neu rechnet `packageAffordable` Gebäude **und** ganzen Weg vorher zusammen, gegen den Sandkasten (damit
früher Gebautes derselben Runde zählt): entweder alles oder gar nichts. Das gilt für `place()`, die
Erweiterungsphase, die Anbindung und den Dorfanschluss — vier Stellen, eine Regel.

## Ursache 3: Waldschonung als Sackgasse

`keepForest` (normal und schwer) soll verhindern, dass die KI den Wald zurodet, der ihre eigenen Holzfäller
speist. Als absolutes Veto ohne Ausweg friert es aber eine zugebaute Insel ein — genau das auf Insel 3.

Die Schonung gilt jetzt nicht für **Hubs**: ein Markthaus, dessen ganzer Zweck die Grenzverschiebung ist, darf
roden. Alle anderen Gebäude schonen den Wald weiter wie bisher — und müssen es auch nicht mehr teuer bezahlen,
weil das neue Markthaus prompt waldfreies Bauland öffnet. Die Kaskade in `findBuildSpot` probiert ohnehin
zuerst jeden waldfreien Platz; gerodet wird nur, wenn es keinen anderen gibt.

## Und die zwei Zähler, die alles gedeckelt haben

Zwei kleinere Funde am Rand, beide mit großer Wirkung:

- Die Erweiterungsphase zählte **jedes** Markthaus als erfüllt, auch ein inaktives. Partei 3 hielt sich mit
  zwei toten Hubs für fertig (4 von 4). Gezählt wird jetzt nur, was auch aktiv ist — `Building::status` trägt
  das ohnehin (`production.cpp`: `hub && !hubActive → NoRoad`), das kostet keinen zusätzlichen `roadReach`.
- `assets/defs/ai.json` deckelte Wohnhäuser bei `atMost: 16`, und darüber (`markthaus.perHouses: 4`) die
  Markthäuser bei 4. Beide KI-Parteien standen exakt auf diesem Deckel. Der Nutzer dazu: die Schwierigkeit
  soll nicht über feste Obergrenzen laufen. `atMost` ist bei der Wachstums-Regel `house` ersatzlos entfallen —
  gedeckelt wird von der Insel, über `minGain` und das Bauland, das die Markthäuser erschließen. `atMost`
  bleibt nur, wo es eine echte Startbedingung ist (die zwei Starthäuser).

## Messung

Derselbe Spielstand, dieselben 20 Spielminuten, vorher/nachher:

| | Partei 2 „normal" | Partei 3 „leicht" |
|---|---|---|
| Commands | 14 → **189** | 0 → **61** |
| Kandidaten (`findBuildSpot`-Treffer) | 0 → **118** | 0 → **29** |
| Wohnhäuser | 16 → **53** | 16 → **32** |
| Einwohner | 222 → **319** | 147 → **308** |
| Steuern je Minute | 924 → **1122** | 509 → **1073** |
| Verarbeiter mit direktem Weg | 8/8 → 9/10 | 1/9 → **4/9** |
| Wald geschont (Ablehnungen) | 4699 → 1089 | 0 → 0 |

Brücken: Insel 5 von 1 auf 2, Insel 3 von 0 auf 1. Markthäuser der Partei 2 auf Insel 3: von 2 auf 8.
Gebäude im Status „Keine Straße": von 6 auf **0** — kein einziges mehr auf der ganzen Karte.

Der vorhandene Spielstand heilt beim Weiterspielen von selbst; es braucht keine Migration.

## Determinismus

Die Referenz-Hashes der 160er-Karte brechen absichtlich (KI-Verhalten ändert sich): `d82f95beabe8bfb6` →
`358835ef457d4f3c` (15 min) und `d46d4363444f21c5` → `0b15989fcec9f0df` (30 min). Der `--no-ai`-Lauf
(`5323d1e69719bc58`) und beide `firstCitizenTick` bleiben **unverändert** — Mensch, Szenario und Logistik sind
nicht berührt. Am Spielstand geprüft: zwei Läufe derselben Ticks liefern denselben Hash, und `--ai-timing`
(der aufgetrennte Pfad `aiSlots`/`aiPlanFor`/`aiApply`) ebenfalls.

## Geprüft

- `sim_tests`, fünf neue Fälle: „eine abgehängte Straße ist kein Anschluss" (Straßenstummel *und* inaktives
  Markthaus, beide müssen die Wegsuche über den Fluss zwingen), „die KI baut die fehlende Brücke nach"
  (inklusive Determinismus-Gegenprobe), „unbezahlbare Brücke — lieber gar nichts als eine Straße, die am Ufer
  endet", „ein abgehängtes Markthaus zählt nicht als erfüllt" (mit Gegenprobe: ein angeschlossenes zählt sehr
  wohl) und „keepForest darf die Erweiterung nicht sperren — der Hub rodet, das Wohnhaus nicht".
- Volle Suite grün in Debug und Release (250 Fälle).
- Am Spielstand: `sim_headless --load rene22.sav --ticks 12000 --list` — Tabelle oben.

## Geändert

`sim/roads.{h,cpp}` (`isConnectedRoadAt`), `sim/layout.cpp` (Ziel-Test, `nextToActiveHub`),
`sim/ai.cpp` (`packageAffordable`; Phase 1 und 1b als Paket; Erweiterungsphase zählt nur aktive Hubs und prüft
das Paket; `keepForest` nicht für Hubs), `assets/defs/ai.json` (`house.atMost` entfallen, Kommentar),
`tests/sim_tests.cpp` (fünf neue Fälle, zwei Referenz-Hashes neu gepinnt).
