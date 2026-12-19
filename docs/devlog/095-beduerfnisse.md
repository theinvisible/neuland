# 095 — Bedürfnisse umstellen, Tabak und Alkohol freiwillig

2026-12-19 · Schritt 3.5 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Seit [Devlog 094](094-drachenmacher.md) steht die Flugdrachen-Kette, aber kein Haus brauchte Drachen. Bis hierher
löste „Alkohol oder Tabak“ den Aufstieg zum Bürger aus und brachte dort +10 Einwohner. Das war der Zwischenstand aus
[Devlog 089](089-einwohnerregel.md). Jetzt gilt:

- Flugdrachen lösen den Aufstieg zum Bürger aus.
- Alkohol und Tabak sind zwei freiwillige Zusatzwaren mit je +2 Einwohnern.
- Die Brennerei braucht Kohle, die Tabakfarm Papier.

**Entschieden (2026-12-19):**
- **3.5 allein, 3.6 danach.** Die KI lernt die Drachenkette erst in 3.6 und bleibt bis dahin bei Siedlern. In 3.5 ändert sich an
  ihr nur, was sonst leerliefe.
- **Alte Spielstände:** Spielstand v16 ohne Datenänderung, dazu einmal eine Meldung beim Laden.
- **E3:** +2 Einwohner je Zusatzware, also höchstens 19 Siedler und 29 Bürger je Haus.

## Die Bedürfnisse

| Platz | Ware | Einwohner | Rolle | Verbrauch je Einwohner und Minute |
|---|---|---|---|---|
| 0 | Fisch | +5 | ab Pionieren | 0,040 |
| 1 | Tuch | +3 | ab Pionieren | 0,020 |
| 2 | Alkohol | +2 | **freiwillig**, ab Siedlern | 0,010 (vorher mit Tabak zusammen 0,015) |
| 3 | Brot | +3 | ab Siedlern | 0,020 |
| 4 | Räucherfisch | +2 | Aufstieg der Pioniere, dann Siedler | 0,020 |
| 5 | Filzhüte | +2 | ab Siedlern | 0,012 |
| 6 | **Flugdrachen** | +10 | **Aufstieg der Siedler**, dann Bürger | 0,012 |
| 7 | Tabak | +2 | **freiwillig**, ab Siedlern | 0,010 |

- **Plätze:** Die Plätze 0 bis 5 bleiben, Neues steht am Ende. Platz 2 war „Alkohol oder Tabak“ und ist jetzt Alkohol.
- **Summen:** Siedler 15, Bürger 15 + 10 = 25. Mit beiden Zusatzwaren sind es 19 und 29.
- **Übergang:** Die +10 der Drachen gelten bis Etappe 4. Dann sind es +4, Sorbet und Edelpilze bringen je +3.
- **Zusatzwaren** zählen weder für den Aufstieg noch für den Abstieg. Fehlt eine, steht sie in der Haus-Info grau statt gelb,
  und das Haus zeigt kein Warnsymbol.
- **Sim-Code:** Keiner. Die Regel aus Devlog 089 kannte Zusatzwaren und Aufstiegswaren schon, geändert ist nur
  `population.json`.

## Neue Rezepte

| Gebäude | vorher | jetzt | reicht für |
|---|---|---|---|
| Brennerei | 1 Zuckerrohr → 1 Alkohol in 72 Ticks | 2 Zuckerrohr + 1 Kohle → 2 Alkohol in 480 Ticks | 250 Einwohner |
| Tabakfarm | 1 Tabak in 190 Ticks | 1 Papier → 2 Tabak in 600 Ticks | 200 Einwohner |

- **Die Tabakfarm ist der erste Hof mit Zutat.** Mit einer Zutat ist sie für die Sim ein Verarbeiter. Karren und Eingangspuffer
  bekommt sie deshalb von selbst. Die Felder zählen weiter für ihre Effizienz, wie der Fluss bei der Papiermühle.
- **Freischaltung:** Köhlerei und Brennerei sind beide ab 50 Siedlern frei, Papiermühle und Tabakfarm beide ab 100. Ein Test
  prüft das für alle Ketten: Wird ein Gebäude frei, ist für jede Zutat schon ein Erzeuger frei.
- **Warme Insel allein:** Kohle braucht Wald, Papier einen Fluss. Beides geht auf der warmen Insel, oder die Zutat kommt per
  Schiff. Im Test schafft die Brennerei 17 von 18 Zyklen in 15 Minuten, die Tabakfarm 13 von 15.

## Alte Spielstände

- **Version 16.** Die Nummer unterscheidet ältere Stände. An den Daten ändert sich nur eins, siehe Brennerei.
- **Brennereien und Tabakfarmen** warten auf die neue Zutat. Die Tabakfarm bekommt beim Laden ihren Karren, über den Abgleich
  aus Devlog 044.
- **Zuckerrohr in der Brennerei:** Der Eingangspuffer liegt nach Plätzen im Spielstand, und die Plätze folgen den Waren-IDs.
  Zuckerrohr lag auf Platz 0, dort liegt jetzt Kohle. Die Migration schiebt das Zuckerrohr auf seinen neuen Platz, im Gebäude und
  bei seinen Karren. Sonst wäre aus Zuckerrohr Kohle geworden.
- **Bürger** schrumpfen auf 15, mit Alkohol auf 17. Sie bleiben Bürger, solange alle fünf Grundwaren der Siedler da sind. Fehlt
  eine, steigen sie ab.
- **Platz 2 der Häuser:** Was dort lag, zählt als Alkohol. Das sind höchstens 6 Stück je Haus.
- **Meldung:** Wer einen älteren Stand mit Brennerei, Tabakfarm oder Bürgern lädt, liest einmal: „Neue Regeln: Bürger brauchen
  Flugdrachen, Brennereien Kohle und Tabakfarmen Papier“.

![Meldung beim Laden](img/095-meldung.png)

**Lange Meldungen** passten bisher nicht in die obere Leiste und wurden abgeschnitten, bei 1600 Pixeln Breite nach etwa 36
Zeichen. Eine Meldung, die dort nicht passt, steht jetzt in voller Länge unter der Leiste. Das hilft auch den Warnungen vor
einem Abstieg.

## KI

Die KI baut die Drachenkette erst mit 3.6. Bis dahin erreicht sie keine Bürger. Geändert ist nur dies:

- **Köhlerei in der Kolonie:** Sie kommt, sobald dort die Brennerei steht (`"with": "distillery"`).
- **Keine Tabakfarm:** Die Regel entfällt bis 3.6. Ohne Papiermühle stünde die Farm still.
- **`chainDead` kennt die Insel:** Die Köhlerei hat jetzt zwei Regeln, eine für die Heimat (mit der Mine) und eine für die Kolonie
  (mit der Brennerei). Die Prüfung nimmt die Regel der Insel. Sonst hätte die KI ihre Köhlerei zu Hause abgerissen, bevor die
  Schmelzerei steht.
- **Tests:** „see-automat“ und „profil-wirkung“ in `tests/test_ai.cpp` prüfen bis 3.6 Alkohol in den Häusern statt Bürger.

## Szenarien

Die Demos bauen jetzt die ganze Drachenkette:

1. wie bisher: Tuch, Häuser, Markthaus, Räucherei, Brot, Hüte
2. neu bei Minute 7: ein Steinmetz
3. bei Minute 22 die Kolonie mit Zuckerrohr, Brennerei und Köhlerei
4. danach die Werkzeugkette zu Hause
5. ab 100 Siedlern: Färberdistel in der Kolonie, zu Hause Papiermühle, Färberei und Drachenmacher
6. eine zweite Schaffarm, eine zweite Räucherei und ein zweiter Getreidehof

- **Werkzeug:** Die 20 Stück vom Start reichen genau. Weberei und Bäckerei kosten je 2, die Kolonie 9 (Kontor 5, Brennerei 2,
  Färberdistelhof 2), die drei Werkstätten der Drachenkette je 2.
- **Erster Bürger:** nach 35,4 Minuten (vorher 29,6), auf der 512er-Karte mit Gegnern nach 40,6.
- **`bis_buerger.json`** bleibt ohne Seefahrt bei Siedlern. Alle acht Häuser werden mit 15 voll, keins steigt auf.
- **512er-Karte:** Berg, Fluss und Fischgründe liegen dort außerhalb des Kontors. Nordland bekommt zwei Markthäuser mehr, eins
  zum Berg für Steinmetz und Mine und eins zum Fluss für die Papiermühle. Die Schritte dafür haben eigene Baufenster.

![Die Demo nach der Umstellung](img/095-demo.png)

## Anzeige

Links ein Siedlerhaus mit Alkohol: 17 Einwohner, Flugdrachen und Tabak stehen grau. Rechts ein Bürgerhaus mit allem: 29.

![Siedlerhaus und Bürgerhaus](img/095-haeuser.png)

Die Panels der Betriebe zeigen die neuen Zutaten ohne Codeänderung. Die Tabakfarm stammt aus einem Szenario, das Papier in die
Kolonie verschifft.

![Brennerei und Tabakfarm](img/095-betriebe.png)

Die Ware heißt im Englischen jetzt „Kites“ statt „Kite“, wie „Felt hats“ und „Tools“.

## Stolpersteine

- **Die Demo hing am Werkzeug.** Mit einer zweiten Weberei reichte der Startvorrat nicht für den Drachenmacher, und ohne Dörfer
  auf der Karte stand die Köhlerei ohne Wald da. Eine Weberei verarbeitet die Wolle von zwei Schaffarmen, die zweite war nie
  nötig.
- **Holz:** Papiermühle und zwei Räuchereien holen ihr Holz direkt beim Holzfäller. Für den Bau blieb nichts im Lager. Die Demo
  hat jetzt sieben Holzfäller, und die Drachenkette kommt vor den Erweiterungen.
- **Ein Steinmetz ohne Berg:** Findet ein `ensure`-Schritt keinen Platz mit Rohstoff, setzt er das Gebäude an irgendeinen Platz.
  Auf der 512er-Karte stand der Steinmetz so für immer bei 0 %. Er hat jetzt ein Baufenster am Berg.
- **Zwei Regeln für ein Gebäude:** siehe `chainDead` oben. Zwei Tests nahmen die letzte Regel der Köhlerei und zählten ihre
  Gebäude auf allen Inseln; sie fragen jetzt nach der Heimat.

## Messwerte

Gegen 3.4, 96 Seeds je Karte (`docs/messungen/3.5-beduerfnisse.json`). Erwartet war: keine KI-Bürger, weniger Gold.

| Karte | KI | Einwohner 30 / 60 / 90 | Bürger 90 (3.4) | Gold 90 (3.4) | erster Siedler | Abstiege (3.4) |
|---|---|---|---|---|---|---|
| 160 | leicht | 180 / 423 / 508 | 0 (0) | 62 568 (62 568) | 15 min | 1,2 (1,2) |
| 160 | normal | 230 / 429 / 449 | 0 (330) | 64 292 (110 982) | 12 min | 0,1 (7,4) |
| 160 | schwer | 238 / 483 / 511 | 0 (363) | 72 109 (123 454) | 12 min | 0,1 (8,2) |
| 160 warm | normal | 206 / 353 / 368 | 0 (0) | 41 710 (41 710) | 25 min | 6,3 (6,3) |
| 512 | normal | 227 / 564 / 797 | 0 (189) | 77 660 (115 901) | 13 min | 0,6 (19,7) |
| 512 | schwer | 239 / 591 / 801 | 0 (196) | 80 689 (121 840) | 12 min | 0,7 (23,2) |

- **Keine KI-Bürger,** wie erwartet. Normal und schwer verlieren auf der kleinen Karte rund 60 Einwohner und 40 % ihres Golds.
- **Leicht und die warmen Inseln** sind unverändert: Sie hatten nie Bürger.
- **Normal liegt auf der kleinen Karte unter leicht** (449 zu 508 Einwohner, Gold etwa gleich). Normal spart für eine Kolonie, die
  jetzt nur Alkohol bringt. Das behebt 3.6 mit der Drachenkette.
- **Abstiege** gibt es fast keine mehr, weil niemand mehr Bürger wird.
- **Läufe ohne Siedler:** Auf den kalten Inseln erreichen alle Läufe Siedler, auf den warmen 95 und 97 % wie in 3.4.
- **Tickzeit:** 22,1 µs auf 160² (3.4: 25,2) und 32,7 µs auf 512² (38,9). Die Siedlungen sind kleiner.
- **Determinismus:** Die Demo nach 45 Minuten hat mit und ohne Sim-Thread und KI-Threads denselben Hash wie `sim_headless`
  (`79bfb32ea798568d`).
- **Tests:** 426, davon 9 neu in `tests/test_needs.cpp`; Release, Debug und `NEULAND_WERROR=ON`.
- **Spielstand:** **v16**.

## Offen

- 3.6: Die KI baut die Drachenkette und verschifft die Färberdistel. Die zwei KI-Tests gehen dann zurück auf Bürger.
- Die Tabakfarm hat bei der KI keine Regel mehr.
- Die Demo zeigt keinen Tabak.
