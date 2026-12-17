# 085 — Die KI macht ihr Werkzeug selbst und bleibt nicht mehr stecken

2026-12-17 · Schritt 1.6 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Die KI soll die Werkzeugkette bauen, eine erschöpfte Mine samt Kette abreißen und Werkzeug für ein Kontor
zurückhalten. Dazu war zu klären, warum sie in 6 bis 10 % der Läufe bei den Pionieren stehen bleibt. Danach die
Werkzeugkosten ab Etappe 3 festlegen.

## Ergebnis

648 Läufe zu 90 Minuten, gepaart mit der Messbasis ([078](078-messbasis-warenketten.md)):

| Karte | KI | Einwohner 90 min | Bürger 90 min | Gold 90 min | erste Siedler | bleibt bei Pionieren |
|---|---|---|---|---|---|---|
| 160² | leicht | 271 → 590 (+319 ±15) | – | 46 767 → 75 073 | 18 → 14 min | 6 → 0 von 96 |
| 160² | normal | 456 → 619 (+163 ±19) | 211 → 170 (−41 ±12) | 87 448 → 101 352 | 20 → 14 min | 6 → 0 von 96 |
| 160² | schwer | 384 → 649 (+265 ±18) | 183 → 182 | 75 929 → 106 653 | 22 → 16 min | 10 → 1 von 96 |
| 160² warm | leicht | 220 → 380 | – | 33 204 → 45 956 | nie | – |
| 160² warm | normal | 320 → 383 | – | 51 407 → 54 276 | 37 → 30 min | 0 → 0 |
| 160² warm | schwer | 312 → 386 | – | 50 962 → 53 760 | 36 → 30 min | 0 → 0 |
| 512² | leicht | 274 → 588 | – | 48 714 → 70 556 | 18 → 13 min | 3 → 0 von 24 |
| 512² | normal | 527 → 679 | 111 → 142 | 84 151 → 91 324 | 20 → 14 min | 2 → 0 von 24 |
| 512² | schwer | 387 → 673 | 120 → 148 | 69 542 → 95 025 | 20 → 16 min | 7 → 0 von 24 |

- **Bürger:** alle Läufe von „normal“ auf kalter Insel erreichen sie jetzt (vorher 93 und 66 %), im Median nach 44 statt 52 Minuten.
  Auf 160² sind es am Ende trotzdem 41 weniger: Die Stadt ist größer, aber es gibt weiter nur eine Kolonie für Tabak und Alkohol.
- **„Schwer“ ist nicht mehr schwächer als „normal“.** Das war der zweite Befund aus 078.
- **Werkzeugkette:** nach 75 Minuten steht sie auf 160² bei „normal“ in 74, bei „schwer“ in 84 von 96 Läufen vollständig. Kein Lauf fällt auf 0
  Werkzeuge. Nach 180 Minuten sind alle Ketten wieder abgerissen.

## Warum sie stecken blieb

Die Vermutung war der Startplatz. Sie war falsch: In Seed 1042 gab es 70 freie Bauplätze. Es waren fünf Fehler in der Planung.

1. **Eigene Felder mauerten das Straßennetz ein.** Zu keinem der 70 Plätze führte ein Weg. Jetzt darf die Straße als letzter Ausweg
   durch ein eigenes Feld, der Hof bekommt ein neues an anderer Stelle.
2. **Zwei unerfüllbare Regeln blockierten alle dahinter.** Die KI merkte sich nur ein Ziel. Scheiterten Weberei und Steinmetz abwechselnd, fing
   das Zählen jedes Mal von vorn an, und das Haus dahinter kam nie dran. Jetzt zählt sie Runden ohne Bau und gibt der Reihe nach auf.
3. **Holzfäller ohne Wald.** Manche standen am Strand. War das Startholz verbaut, stand alles. Ein Holzfäller (und die Köhlerei) braucht
   jetzt mindestens die Hälfte seiner Kacheln als Wald oder bepflanzbares Gras. Damit ist auch der Wald für die Köhlerei eingeplant.
4. **Straße länger als das Budget.** „Leicht“ darf 8 Befehle je Runde geben. Waren es zum nächsten Platz 14 Kacheln, baute sie nie.
5. **Häuser nahmen das Holz weg.** Ein Haus kostet 3 Holz, ein Markthaus 10. Bis 10 beisammen waren, war das Land ums Kontor voll.
   Ist ein Markthaus fällig, warten die Häuser jetzt. Ab 18 Häusern gilt dasselbe für die Ladung der ersten Kolonie.

Der fünfte Punkt brachte am meisten: je nach Stufe 130 bis 330 Einwohner mehr. Zusammen bleiben statt 34 noch 1 von 648 Läufen stehen.

Nebenbei behoben: **Betriebe, zu denen kein Karren kam.** Straßen können an einem Markthaus enden, das zu weit weg ist, und Karren fahren nicht
durch Markthäuser hindurch. 0,6 Betriebe je Lauf standen deshalb für immer voll da. Jetzt keiner mehr.

## Wie sie ihr Werkzeug macht

- Sie baut die Kette erst, wenn weniger als 10 Werkzeuge da sind und 12 Ziegel für den Rest bereitliegen.
- **Reihenfolge:** Köhlerei, Mine, Schmelzerei, Schmiede. Guter Wald ist schwerer zu finden als das Erz.
- **Neben jedem Vorkommen bleibt ein Platz frei**, von Anfang an. Ohne das war er bei der Freischaltung in 55 von 96 Läufen verbaut.
- Solange die Kette nicht steht, lassen Ausbauten von Kontor und Markthaus die Ziegel liegen.
- Ist das Vorkommen leer, fällt erst die Mine, dann jeder Betrieb, der keine Zutaten oder keinen Abnehmer mehr hat.
- **Für die Kolonie** bleiben 8 Werkzeuge liegen, solange niemand neue macht. Nur der erste Betrieb seiner Art darf daran.

„Leicht“ baut die Kette nicht: sie verbraucht so wenig, dass ihr 12 übrig bleiben.

## Werkzeugkosten ab Etappe 3

Jedes Gebäude kostet **2 Werkzeuge**, Höfe und Sammler dazu 4 Ziegel, Verarbeiter 8. Die Flugdrachen-Kette braucht damit 8, alle neuen Gebäude
bis Etappe 4 zusammen 18. Vom Startvorrat bleiben der KI nach Bäckereien, Webereien und Kolonie nur 4. Für Flugdrachen braucht man also die eigene
Werkzeugkette. Ein Vorkommen (100) deckt alles mehrfach.

## Stolpersteine

- **„Kein Platz“ heißt nur „nicht gefunden“.** Die KI prüft eine Stichprobe. Der erste Versuch ließ Regeln ohne Platz sofort durch, und es blieben
  mehr Läufe hängen als vorher: Häuser nahmen der Weberei das Land. Deshalb wartet sie auf den ersten Betrieb seiner Art länger (12 Runden).
- **Lange Straßen von Anfang an** zersiedelten die Insel. Erlaubt sind sie nur, wenn sonst nichts geht.
- **37 ms in einem Tick** auf 512²: jeder Platz ohne Verbindung durchsuchte einzeln das ganze Land. Jetzt sucht die KI einmal vom Straßennetz aus.
- `keepForest` verbot die Mine, wenn ihr einziger Platz im Wald des Holzfällers lag.

## Messwerte

| | |
|---|---|
| Tick 160² / 512² | 17,9 / 23,6 µs (084: 14,1 / 21,9), die Siedlungen sind größer |
| Teuerster Tick | 6,7 / 8,8 ms (Messbasis: 3,1 / 10,3) |
| Tests | 368, davon 10 neu in `tests/test_ai_growth.cpp` |

Drei gepinnte Hashes mit KI sind neu. Der ohne KI ist unverändert, am Spiel selbst hat sich nichts geändert. Spielstand bleibt v13.

## Offen

- Ein Lauf von 648 bleibt weiter stehen (Seed 1060, schwer): Fischerei und Berg sperren die einzige Engstelle.
- In 5 von 96 Läufen steht eine Köhlerei ohne Mine, weil zum Vorkommen keine brauchbare Straße führt. Sie kostet 5 Gold je Minute.
- Auf warmen Inseln kommt die KI weiter nie zu Bürgern (3.6).
