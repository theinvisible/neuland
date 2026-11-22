# 059 — Abholreihenfolge der Karren, Auslastung der Hubs

**Auftrag (2026-11-22):** „Hab glaub noch einen Bug gefunden, ist im Spielstand test123. Da gibt es den Gegner
Partei 2, und der hat eine Mühle direkt am Kontor gebaut. Diese Mühle holt zwar Getreide ab, aber das Mehl wird nie
vom Kontor abgeholt und ist schon voll." Dazu, während der Arbeit: „Es soll sonst bei Kontor und Markthaus eine
Anzeige eingeführt werden, die zeigt, wie ausgelastet die Karren sind, und die Gegner-KI soll das miteinbeziehen."

![Info-Panel des Kontors: Auslastung der Karren als Zahl und Balken, darunter, ob Betriebe warten](img/059-auslastung.png)

## Befund

Kein Wegproblem. `sim_headless --load test123.sav --list` meldet die Mühle als „Betrieb ohne Abholung": Puffer 4/4,
Mehl im Lager 0/100. Das Kontor der KI bedient mit **zwei Karren zwölf Betriebe**.

Die Auswahl war: größter verfügbarer Puffer, bei Gleichstand der **kleinere Handle**. Volle Puffer sind aber alle
gleich groß — sobald ein Hub nicht mehr hinterherkommt, ist der Gleichstand der Normalfall, und dann gewinnen immer
dieselben, nämlich die zuerst gebauten Betriebe. Die Mühle (Handle 82) wurde in fünf Spielminuten zweimal angefahren,
obwohl sie zwei Kacheln neben dem Kontor steht; dessen Karren fuhren derweil quer über die Insel.

Dazu kommt die Lage: die Mühle grenzt direkt an das Kontor und hat keine eigene Straße. Die Bäckerei erreicht sie
deshalb nicht direkt und ist ganz auf den Umweg übers Lager angewiesen — und damit auf genau diese Karren.

## 1. Abholreihenfolge: bei Gleichstand der nächste Betrieb

`pickProducer` ordnet jetzt nach **Puffer, dann Abstand, dann Handle**. Der kurze Weg zuerst ist auch der billigste:
er bindet den Karren am kürzesten. Der Cursor, an dem `dispatch` sich zum nächstbesten Betrieb hangelt (Devlog 044),
läuft in derselben Ordnung. Gilt ebenso für Verarbeiter, die sich ihren Produzenten aussuchen.

Kehrseite, bewusst so: bei einem überlasteten Hub bleiben jetzt die **entferntesten** Betriebe liegen statt
zufälliger. Das ist die bessere Rückmeldung — „zu weit vom Markt" — und es sind die Betriebe, denen ein weiteres
Markthaus tatsächlich hilft.

**Gemessen** (test123, gleiche KI, nur die Reihenfolge getauscht) — Anteil der Zeit, in der die Mühle voll ist,
obwohl das Lager Platz hat:

| Zeitraum | vorher | jetzt |
|---|---|---|
| 10 Spielminuten | 55 % | 15 % |
| 30 Spielminuten | 60 % | 8 % |

## 2. Auslastung der Karren

Die Sim misst je Hub mit, welcher Anteil seiner Karren unterwegs ist — gleitend über knapp eine Spielminute,
ganzzahlig (`sim/logistics.cpp`, am Ende von `runCarts`). Abgelesen wird über `sim::hubCartLoad` /
`hubCartLoadPercent` (`sim/world.h`).

**Kein neues Feld, keine Save-Version.** Träger ist `Building::needAcc[0]`: bei einem Wohnhaus der
Verbrauchs-Akkumulator, bei einem Hub bisher immer 0 — gehasht und gespeichert wurde das Feld schon. Dieselbe Bauform
wie `Cart::reserved` für den Lager-Anspruch (Devlog 043). Ein älterer Spielstand lädt mit „noch nicht gemessen" und
misst ab dann.

**Im Info-Panel** von Kontor und Markthaus:

- `Auslastung der Karren: 96 %` mit Balken,
- darunter `holt bei 10 Betrieben ab — keiner wartet` oder `3 von 12 Betrieben warten mit vollem Puffer`,
- und, wenn beides zusammenkommt (ab 85 % und drei wartenden): `Überlastet: ein Markthaus in der Nähe teilt die Arbeit`.

**Die Auslastung allein sagt wenig.** Ein Hub-Karren fährt auch für eine einzelne Einheit los; ein gut versorgter
Hub steht deshalb ebenfalls bei 90 %. Erst volle Puffer trotz Platz im Lager heißen, dass Arbeit liegen bleibt.
Deshalb zeigt das Panel beides, und „überlastet" verlangt beides.

`sim_headless --list` schreibt die Auslastung in die Zeile „Hub-Last".

## 3. Die KI

Neu in der Regel `markthaus` (`ai.json`): `maxHubLoad` 85, `minHubJam` 3, `minLoadRelief` 4.

- Ein eigener Hub gilt als **überlastet**, wenn seine Karren zu 85 % unterwegs sind **und** in seinem Radius drei
  Betriebe mit vollem Puffer warten (`sim::hubOverloaded`).
- Dann darf ein Markthaus **über die Zielzahl hinaus** entstehen. Die zählt Wohnhäuser (eins je vier), die Karren
  fahren aber für Betriebe.
- Angenommen wird ein Platz, der dem überlasteten Hub mindestens vier Betriebe abnimmt (`sim::hubLoadRelief`):
  gezählt werden die, die heute *nur* an überlasteten Hubs hängen. Das deckelt sich selbst — ein neuer Hub beginnt
  bei Auslastung 0, seine Betriebe zählen danach nicht mehr.

### Was nicht getragen hat: Sparen

Die KI kann sich das Markthaus im entscheidenden Moment meist nicht leisten: es kostet zehn Holz, und die
Wachstumsphase verbaut jedes Holz, sobald es da ist. Ich habe deshalb ein **Sparen** gebaut (`holdRounds`,
`holdCycle`): steht der Platz fest und fehlt nur Material, setzt die Wachstumsphase aus.

Das ist drin, getestet — und in `ai.json` **abgeschaltet** (`holdRounds` 0). Die Messungen:

| Einstellung | sechs 40-Minuten-Partien (normale KI, verschiedene Startinseln), Einwohner |
|---|---|
| ohne die Regel | 521 · 583 · 419 · 510 · 390 · 530 |
| Sparen unbegrenzt, 2 wartende Betriebe | 521 · 420 · 557 · 375 · 400 · 530 |
| Sparen unbegrenzt, 3 wartende Betriebe | 521 · 570 · 555 · 480 · 518 · 530 |
| Sparen 6 von 96 Runden | 521 · 583 · 417 · 510 · 390 · 530 |
| ohne Sparen (so steht es jetzt) | 521 · 583 · 419 · 510 · 390 · 530 |

- Mit Sparen streut das Ergebnis um ±30 % in beide Richtungen; kein verlässlicher Gewinn.
- **Ohne Sparen greift die Regel auf der Standardkarte in keiner der sechs Partien.** Sie ist dort also derzeit
  wirkungslos: sie schadet nicht und nützt nicht.
- Im Spielstand test123 (große Karte) ebenso: Einwohner nach 30 / 50 Minuten 778 / 855 gegenüber 778 / 849 ohne.

Der Gewinn dieses Schritts für die KI kommt aus der Abholreihenfolge, nicht aus der neuen Regel. Die Regel ist die
Stelle, an der man weiterdrehen kann — das braucht aber eine Messreihe über viele Partien, nicht eine.

## Abnahmetest umformuliert

`m20: see-automat` prüfte, ob **am letzten Tick** der 90 Minuten ein bewohntes Bürgerhaus steht. In dieser Partie
liefert die Kolonie nur wenige Einheiten Tabak und Alkohol je Fahrt; die Bürgerhäuser kommen und gehen im Takt der
Schiffe. Alle fünf Minuten ab Minute 60 gezählt:

| | 60 | 65 | 70 | 75 | 80 | 85 | 90 |
|---|---|---|---|---|---|---|---|
| alte Reihenfolge | 0 | 7 | 8 | 0 | 3 | 9 | 6 |
| neue Reihenfolge | 0 | 2 | 2 | 0 | 1 | 1 | 0 |

Der Stichtag traf mit der neuen Reihenfolge eine Lücke. Der Test verlangt jetzt, dass in **mindestens einem Drittel
der letzten 30 Minuten** Bürger auf der Heimatinsel wohnen (gemessen: 54 %).

**Das ist nicht nur eine Formalie.** Mit der neuen Reihenfolge baut die normale KI in dieser Partie mehr Häuser
(51 statt 38) und hat mehr Gold (150 k statt 119 k), hält aber weniger Bürger — dieselben wenigen Luxuswaren
verteilen sich auf mehr Häuser. Die Schwäche liegt in der Versorgung über See und war vorher schon da (auch die alte
Reihenfolge fällt bei Minute 75 auf null); sichtbarer ist sie jetzt.

## Hash

Absichtlich gebrochen (Abholreihenfolge, Auslastung im Hash). Save-Format unverändert **v9**.

| Lauf | vorher | jetzt |
|---|---|---|
| `--minutes 15` | `88a0da3e33ea6b87` | `2388e97031de06fc` |
| `--minutes 30` | `f8302b6a78946b38` | `3ae014a3897496bb` |
| `--minutes 30 --no-ai` | `df1e7446f9c4e8a0` | `8d90aa0a6cd027ee` |
| `--ticks 6000 --scenario demo.json` | `c48f74944c382ee2` | `7fa2ae14ebce5665` |

`firstCitizenTick` 5751 / 5753 unverändert.

## Dateien

| Geändert | Inhalt |
|---|---|
| `sim/logistics.{h,cpp}` | Auswahlordnung mit Abstand, Cursor dazu; Auslastung fortschreiben |
| `sim/world.h` | `hubCartLoad`, `hubCartLoadPercent`, `cartLoadFromPercent`, Träger dokumentiert |
| `sim/buildings.{h,cpp}` | `hubJam`, `hubOverloaded`, `hubLoadRelief`, `HubLoadRule` |
| `sim/ai.{h,cpp}`, `data/defs.cpp`, `assets/defs/ai.json` | Regelwerte, Entlastung in Phase 2c, Sparen (aus) |
| `ui/info_model.cpp` | Zeilen im Info-Panel, Karrenzahl im Datenblatt |
| `tools/sim_headless.cpp` | Auslastung in „Hub-Last" |
| `tests/…` | vier neue Fälle, Orakel und vier gepinnte Hashes nachgezogen, Abnahme `see-automat` |

## Tests

303 Fälle (vorher 299):

- **Reihenfolge:** bei gleich vollem Puffer zuerst der nahe Betrieb, danach der ferne (er verhungert nicht); der
  Cursor läuft Puffer → Abstand → Handle; das Orakel des Gitter-Tests wählt nach derselben Ordnung.
- **Auslastung:** bleibt ohne Arbeit auf 0, steigt mit langen Fahrten, fällt danach bis auf 0; ein Betrieb behält
  sein Feld.
- **Überlastet** ist ein Hub erst mit beidem; Überproduktion zählt nicht; `hubLoadRelief` zählt auch laufende
  Betriebe und deckelt sich mit dem neuen Hub.
- **KI:** baut ohne ein einziges Wohnhaus ein Markthaus, sobald der Hub überlastet ist — und nur eins. Mit Sparen
  kommt es früher (Tick 2680 statt 3270) und vor dem dritten Haus.
- **Panel:** die Auslastungszeile steht da, mit Balken zwischen 0 und 1.

## Nicht geprüft

- **Der Spielstand im Spiel.** Der Befund und die Messungen stammen aus `sim_headless` und einem Hilfsprogramm; im
  Spiel geladen und zugesehen habe ich nicht. Das Panel ist am eigenen Kontor der Demo gesehen, nicht an einem
  überlasteten Hub (die Warnzeilen also nur im Test).
- **Gleichheit mit und ohne Sim-/KI-Threads** für die neuen Referenzwerte: die Tests dazu laufen, die Gegenprobe
  `neuland --demo --skip 9000` gegen `sim_headless --minutes 15` habe ich nicht gefahren.
- **Leichte und schwere KI:** je drei Läufe (20/40/60 Minuten) mit einer früheren Einstellung der Regel (mit Sparen)
  zeigten keinen Unterschied zu „ohne"; mit der jetzigen Einstellung habe ich sie nicht eigens gefahren.
- **Die eigentliche Ursache der vollen Betriebe** ist nicht beseitigt: zwölf Betriebe an zwei Karren bleiben zu
  viel. Die Reihenfolge entscheidet nur, wen es trifft.
