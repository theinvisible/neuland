# 089 — Neue Einwohnerregel und KI

2026-12-19 · Schritte 2.4 und 2.6 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Jede vorrätige Ware hebt die Grenze eines Hauses; die Aufstiegsware löst den Aufstieg aus. Dazu die KI und die
Balance für die neuen Ketten.

**Entschieden (2026-12-19):** 2.4 und 2.6 kommen zusammen. Mit der neuen Regel brauchen Pioniere Räucherfisch zum Aufstieg,
und ein volles Siedlerhaus braucht Brot und Filzhüte. Die KI baute weder Räucherei noch Alpakakette. 2.4 allein hätte sie
bei Pionieren stehen lassen.

## Die Regel

Bisher füllte sich ein Haus bis zum Maximum seiner Stufe, solange alle Grundbedürfnisse da waren. Fehlte eines, zog es bis
auf 0 aus und stieg nach `declineTicks` ab. Jetzt zählt jede Ware für sich:

| Platz | Ware | Einwohner | Rolle | Verbrauch je Einwohner und Minute |
|---|---|---|---|---|
| 0 | Fisch | +5 | ab Pionieren | 0,040 |
| 1 | Tuch | +3 | ab Pionieren | 0,020 (vorher 0,008 / 0,019 / 0,021) |
| 2 | Alkohol oder Tabak | +10 | Aufstieg der Siedler, dann Bürger | 0,015 (Zwischenstand bis 3.5) |
| 3 | Brot | +3 | ab Siedlern | 0,020 |
| 4 | Räucherfisch | +2 | Aufstieg der Pioniere, dann Siedler | 0,020 |
| 5 | Filzhüte | +2 | ab Siedlern | 0,012 |

- **Eine Liste** für alle Stufen in `population.json`. Der Platz in der Liste ist der Platz im Hausvorrat. Die alten Plätze
  bleiben, deshalb laden Spielstände v14 ohne Umzug. `PopulationDef::role(Platz, Stufe)` sagt, was eine Ware auf einer Stufe
  ist: nichts, Grundware, Zusatzware oder Aufstiegsware.
- **Grenze** (`residentCap`): die Einwohner aller vorrätigen Grundwaren, mit Zusatzwaren obendrauf. Die Grundwaren einer Stufe
  ergeben zusammen ihr Maximum (8 / 15 / 25); der Lader prüft das.
- **Zuzug und Auszug** laufen zur Grenze hin, je `moveInTicks` und `moveOutTicks` einer. Der Zeitgeber merkt sich die
  Richtung im obersten Bit von `Building::progress` und beginnt bei einem Wechsel neu. Eine kurze Lücke kostet also
  niemanden, auch nicht direkt nach einem Zuzug. Ein neues Haus füllt sich mit seiner ersten Ware.
- **Aufstieg:** volles Haus, alle Grundwaren und die Aufstiegsware vorrätig, `advanceTicks` wie bisher.
- **Abstieg (E1):** wenn die Grenze ohne Zusatzwaren `declineTicks` lang unter dem Maximum der Stufe darunter liegt. Siedler
  mit Fisch und Tuch (8) bleiben also Siedler, Siedler mit Fisch allein (5) nicht.
- **Zusatzwaren** (`optional`) sind angelegt und getestet, belegt werden sie erst in 3.5.
- **Träger:** ein Haus hat 1 + Einwohner / 10 Träger (`residentsPerWalker`). Fehlt einer, kommt er hinten an `World::carts`.
  Ist einer zu viel, geht er erst, wenn er leer zu Hause steht. Zwei Träger holen dieselbe Ware nicht doppelt: Die Wahl
  zählt mit, was die anderen schon bringen, und `roomFor` auch.
- **Warenverteilung (043):** Ungeteilt bleibt eine Ware nur für Häuser, deren Aufstiegsware sie gerade ist. Für Siedler ist
  Räucherfisch eine normale, geteilte Ware.
- **Freischaltung:** Tuchkette ab 20 Pionieren, Brot ab 20 Siedlern, Zuckerrohr und Brennerei ab 50, Tabak ab 100 Siedlern.

Ältere Spielstände brauchen keine Umwandlung. Ihren Bürgern fehlen Räucherfisch und Hüte. Sie schrumpfen auf 21 Einwohner
und bleiben Bürger (Test).

## KI

- **Neue Regeln:** Räucherei je 10 Häuser (höchstens 5), Alpakafarm und Hutmacher je 20 (höchstens 3). Die Weiden legt sie
  wie bei der Schaffarm.
- **Holz war der Engpass:** Die erste Messung lag bei 30 Minuten bei der Hälfte der Einwohner von 2.1. Bei Minute 13 hatte die
  KI 2 Holz und 100 Fisch, die Räucherei isst Holz mit. Jetzt sind es 2 Holzfäller zum Start, dann einer je 4 Häuser, höchstens 6.
- **Fischer bis 8:** Die normale KI baut nach 90 Minuten alle 8 und hat über 300 Fisch auf Lager. Die Küstenplätze reichen.
- **Steuern:** Kassiert wird, wenn die Einwohner die Summe der Grenzen erreichen, nicht Häuser × Maximum. Mit einer fehlenden
  Ware wäre das nie der Fall.
- **Kolonie:** Volle Häuser sind solche an ihrer Grenze. Gesucht werden alle Waren der obersten Stufe, die zu Hause nicht
  wachsen, nicht nur die Aufstiegsware. Auf einer warmen Insel wird ein Haus mit Fisch allein nie voll (5 von 8); sie hätte nie
  gesegelt.
- **Was nicht ging:** Mehr Alpakafarmen (je 14 Häuser, höchstens 4) brachten mehr Hüte, als gebraucht werden (148 auf Lager).
  Mit ihren Weiden nahmen sie der Köhlerei den Wald, und die Werkzeugkette kam im Abnahmetest nicht mehr. Mehr Räuchereien
  (je 8, höchstens 6) halfen der leichten KI und schadeten der normalen.

## Szenarien

Die Szenarien bauen über Baubefehle. Ein Gebäude, das zu seinem Takt noch gesperrt ist, fällt still aus. So stand die Demo
bei 56 Pionieren: Die Räucherei kam bei 49.

Ein Build-Schritt kann deshalb jetzt `"ensure": true` haben. Seine Zahlen sind dann Summen auf der Insel. Ab seinem Takt
prüft der Schritt alle 60 Takte, was fehlt, und setzt es, sobald es frei und bezahlbar ist. Er hängt nur am Zustand der Welt,
ist also deterministisch und baut nichts doppelt. Im Spielstand steht das Feld nur, wenn es gesetzt ist (keine neue Version).

Die Demo hat jetzt diese Stufen:
1. Tuch
2. Häuser und Holzfäller
3. Markthaus
4. Räucherei
5. Brot
6. Alpakakette
7. bei Minute 22 die Kolonie mit Zuckerrohr und Brennerei

Der erste Bürger kommt nach 29,6 Minuten, vorher nach 23,5. `bis_buerger.json` bleibt ohne Kolonie bei den Siedlern.

## Stolpersteine

- **Der Fischer der Demo fehlte von Anfang an.** Drei Holzfäller, vier Häuser und ein Fischer kosten 21 Holz, man hat 20. Bis
  Minute 16 lebten die Häuser vom Startfisch, dann fielen sie auf 3 Einwohner (Tuch). Jetzt kommt der Fischer vor den Häusern.
- **Das Schiff kam zu spät zur Gründung** („ship too far away“): Die Kolonie hat mehr Zeit zwischen Abfahrt und Gründung bekommen.
- **Der Hutmacher kostete 4 Ziegel.** Die Demo hat keinen Steinmetz, und ohne Hüte wird kein Siedlerhaus voll. Er kostet jetzt
  130 Gold und 8 Holz, wie die Räucherei ohne Ziegel.
- **Gegentest des Sim-Threads** (m15): Eine Steuer bei Takt 300 oder 301 ergab denselben Hash, weil die Häuser des Laufs noch leer
  waren. Die Befehle kommen jetzt bei Takt 600.
- **Leicht und schwer gleich viele Häuser** nach 20 Minuten (16 zu 16): Ein Haus wächst jetzt mit seinen Waren. Der Test
  vergleicht deshalb die Einwohner (118 / 171 / 166 für leicht / normal / schwer).

## Messwerte

Gegen 2.1, 96 Seeds je Karte (`docs/messungen/2.6-einwohnerregel.json`):

| Karte | KI | Einwohner 30 / 60 / 90 | Bürger 90 (2.1) | Gold 90 (2.1) | erster Siedler (2.1) | erster Bürger (2.1) | Abstiege (2.1) |
|---|---|---|---|---|---|---|---|
| 160 | leicht | 180 / 423 / 508 | 0 (0) | 62 568 (67 323) | 15 min (6) | – | 1,2 (86) |
| 160 | normal | 230 / 504 / 508 | 330 (169) | 110 982 (94 713) | 12 min (5) | 34 min (45) | 7,4 (91) |
| 160 | schwer | 238 / 561 / 573 | 363 (152) | 123 454 (103 146) | 12 min (5) | 33 min (43) | 8,2 (100) |
| 160 warm | normal | 206 / 353 / 368 | 0 (0) | 41 710 (58 233) | 25 min (29) | – | 6,3 (264) |
| 512 | normal | 227 / 616 / 762 | 189 (126) | 115 901 (98 709) | 13 min (5) | 37 min (47) | 19,7 (129) |
| 512 | schwer | 239 / 653 / 803 | 196 (115) | 121 840 (102 486) | 12 min (5) | 36 min (46) | 23,2 (136) |

- **Früh langsamer:** Der erste Siedler kommt 7 bis 10 Minuten später, weil Tuch erst ab 20 und Räucherfisch erst ab 50
  Pionieren frei werden.
- **Bürger früher, doppelt so viele, mehr Gold** bei normal und schwer.
- **Gesamt-Einwohner nach 90 Minuten** liegen bei normal und schwer 100 bis 130 unter 2.1, auf der großen Karte gleichauf.
  Bürgerhäuser fassen 25, aber ihnen fehlt oft eine Ware.
- **Leicht < normal < schwer** gilt bei Gold und Bürgern. Bei den Einwohnern liegen leicht und normal auf der kleinen Karte
  gleichauf (508 zu 508). In 2.1 lag leicht dort sogar vorn (637 zu 621).
- **Warme Inseln** bleiben unter 2.1 (368 statt 517 bei normal): Tuch und Brot kommen von der zweiten Insel. Abstiege gibt es
  dort kaum noch (6 statt 264).
- **Wege der Träger** (`--walkers`), normal, kleine Karte: Siedler 21 % unterwegs (2.1: 25 %), Bürger 16 % (26 %); das
  meistbelastete Haus 46 % (67 %).
- **Tickzeit** 26,1 µs, mit 2.1 nicht vergleichbar. Gegen die Messung von 2.3 unter denselben Bedingungen sind es 26,8 µs, also
  gleich, obwohl es mehr Träger gibt. Der langsamste Tick liegt bei 5,2 ms (2.3: 11,9 ms).
- **Tests:** 389, davon 9 neu in `tests/test_resident_rule.cpp`; Release, Debug, `NEULAND_WERROR=ON`, TSan für die Thread-Tests.
- **Spielstand:** unverändert **v14**.

## Offen

- 2.5: Die Haus-Info zeigt die Waren der Stufe, aber noch nicht „+3 Einwohner“ und „13 von 15, es fehlt: …“.
- Warme Inseln: Die KI verschifft Tuch und Brot erst mit 3.6.
- Leicht und normal liegen bei den Einwohnern gleichauf. Ob der Abstand größer werden soll, entscheiden wir mit Etappe 3.
