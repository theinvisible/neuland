# 097 — Die KI segelt für Rohstoffe

2026-12-20 · Schritt 3.7 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Seit [Devlog 095](095-beduerfnisse.md) steigen Siedler nur mit Flugdrachen auf. Die KI baute die Drachenkette nicht
und verschiffte keine Rohstoffe, also erreichte sie keine Bürger mehr (3.6: 0 von 96 Läufen). Dieser Schritt bringt sie wieder
dorthin:

- Sie baut daheim Papiermühle, Färberei und Drachenmacher und holt die Färberdistel aus der Kolonie.
- Sie baut in der Kolonie eine Tabakfarm und daheim einen Zigarrenmacher.
- Ihr Schiff versorgt die Kolonie mit Baumaterial.
- Eine KI auf einer warmen Insel bekommt Stoff und Brot aus ihrer Kolonie.

**Entschieden (2026-12-19):**
- Die Route bringt der Kolonie das Material, das ihren fälligen Bauten fehlt. Die Gründungsladung bleibt.
- So viele Drachenketten, wie die Insel trägt. Flussplätze, Werkzeug, Ziegel und Land deckeln.
- Tabak fährt als Rohstoff heim, der Zigarrenmacher steht daheim. Die Brennerei bleibt in der Kolonie.
- Die warme Heimat bekommt dasselbe Ziel wie die kalte.
- Abnahme: Normal und schwer erreichen in mindestens 80 % der Läufe Bürger.
- Die Demo zeigt Zigarren.

**Ergebnis in einem Satz:** Auf kalter Heimat erreichen normal und schwer in rund 90 % der Läufe Bürger, auf der großen Karte
ebenso, auf warmer Heimat in 67 % (normal) und 84 % (schwer). Das Ziel für die warme Heimat ist bei normal verfehlt, siehe
„Abnahme“.

![Die KI auf Ostwacht nach 75 Minuten: zwei Papiermühlen am Fluss, Drachenmacher und Färberei am Strand, links der Zigarrenmacher](img/097-ki-drachenkette.png)

## Was die KI jetzt tut

### Die Kette beim Freischalten, nicht erst mit der Kolonie

Geplant war: Die Kette wird fällig, sobald die Kolonie steht und die Partei Färberdistel hat. Das kam zu spät. Auf der
Standardkarte sind die Betriebe in Minute 18 frei, die Kolonie steht in Minute 28, und bis dahin haben Häuser und Höfe das Land
genommen und Bäckereien und Webereien das Werkzeug.

- **Neues Regelfeld `forGood`:** Die Regel gilt, solange die Partei die Ware herstellen kann. Eine Partei, die segelt und noch
  eine Kolonie gründen darf, zählt dabei die Inseln mit, die sie besiedeln könnte. Sie baut die Kette also gleich und holt die
  Färberdistel nach.
- **Leicht segelt nicht** und fängt die Kette nie an. Auf einer kalten Insel bleibt sie bei Siedlern.
- **Fluss:** Zur Herstellbarkeit gehört ein Platz für die Papiermühle. Ohne Mühle und ohne freien Flussplatz daheim gilt keine
  Regel der Kette.

### Was die Kolonie liefert

Die Importe folgen aus den Regeln (`aiImports`). Für jede Ware, die die Häuser wollen:

- Bauen die Regeln ihre ganze Kette daheim: nichts.
- Stellen die Regeln der Kolonie sie dort allein her: die Ware selbst. Das ist Alkohol, bei warmer Heimat Stoff und Brot.
- Sonst die Zutaten des Betriebs, den die Heimat dafür baut: Flugdrachen → gefärbter Stoff → Färberdistel, Zigarren → Tabak.

Eine Kolonie gründet die KI nur für Grundwaren und die Aufstiegsware. Alkohol und Zigarren fahren mit, wenn sie da sind.

### Lebende Route

Bisher setzte die KI ihre Route einmal. Jetzt rechnet sie die Wunschroute jede Runde aus der Welt (`aiRoute`) und setzt sie nur
neu, wenn sie sich von der Route des Schiffs unterscheidet. Ein Gedächtnis braucht das nicht, der Spielstand bleibt v17.

- **Heim:** die Importe.
- **Hinaus:** was die fälligen Bauten der Kolonie kosten, weniger ihr Lager. Dazu der nächste Ausbau eines überlasteten Hubs dort.
- **Die Heimat geht vor:** Was der nächste Kettenbau daheim kostet, bleibt liegen. Stellt die Heimat eine Ware nicht selbst her
  (Werkzeug vor der Schmiede), bleibt sie für jeden fehlenden ersten Bau der Kette liegen.
- **Reste:** Was im Laderaum liegt und auf keiner Liste mehr steht, geht daheim von Bord.
- **Halt 0 ist die Heimat.** `SetRoute` schickt ein fahrendes Schiff zu Halt 0. Die KI setzt die Route deshalb nur, wenn das
  Schiff an einem Halt liegt oder heimwärts fährt. So dreht es nie auf See um.

![Die Kolonie der KI auf Südgold: Kontor, Färberdistelhöfe mit ihren Feldern, Tabakfarm, Markthaus](img/097-ki-kolonie.png)

### Freigehaltene Plätze

Die KI hielt schon neben jedem Erzvorkommen einen Minenplatz frei. Jetzt gehört jeder freigehaltene Platz einem bestimmten
Gebäude, und es gibt mehr davon:

- **Flussplatz:** der beste freie Platz am Fluss im eigenen Gebiet (`freeRiverSites`, die meisten freien Flusskacheln, mindestens
  die Hälfte). Er drängt keinen Minenplatz ab. Die Mühle wird nur auf einem dieser Plätze gebaut.
- **Kette:** ein 2×2-Platz für den ersten Drachenmacher, die erste Färberei und den ersten Zigarrenmacher nahe der Mühle, für
  Schmelzerei und Werkzeugschmiede nahe der Mine. Für einen Hof 4×4: Er steht in der Ecke, seine zwölf Felder liegen an zwei
  Seiten, die Straße kommt an die anderen zwei.
- **Der nächste Bau** einer weiteren Kette bekommt ebenfalls einen Platz, sobald seine Regel ihn verlangt.

### Warten, ohne aufzuhalten

Eine Regel, die nicht bezahlt werden kann, hielt die Liste bis zu zwölf Runden an.

- **Kolonie:** Dort ist das kein Fehlversuch mehr. Die Liste geht weiter, auch zur Heimat. Was die wartende Regel kostet, bleibt
  für sie liegen.
- **Heimat, Regeln mit `forGood`:** Fehlt ihnen Werkzeug oder Ziegel (etwas, das ein Haus nicht kostet), gehen sie vorbei, und
  diese Waren bleiben liegen. Fehlt nur Holz, gilt das alte Warten.
- **Ausbauten** lassen liegen, was fällige Kettenregeln kosten, und nehmen nur, was darüber liegt.

### Werkzeug

Zwanzig Werkzeuge gibt es zum Start. Die erste Weberei und Bäckerei kosten 4, die Kolonie 8, die Drachenkette 6, der
Färberdistelhof 2. Das geht genau auf, wenn nichts anderes dazwischenkommt.

- **Vorrat für die Kette:** Ein zweiter Betrieb seiner Art wartet, solange sein Werkzeug die Ladung der Kolonie oder den ersten
  Bau der Kette kosten würde und niemand auf der Insel Werkzeug herstellt.
- **Werkzeugkette früher:** Köhlerei und Mine kommen, sobald das Werkzeug unter 17 fällt (vorher 10), und warten nicht mehr auf
  Ziegel. Die Schmelzerei wartet auf ihre 8 Ziegel, die Werkzeugschmiede auf die Schmelzerei. Leicht behält die 10.
- **Ziegel:** bis zu zwei Steinmetze, und keiner mehr auf einem Platz mit weniger als der Hälfte seines Bergs
  (`minEfficiency`).

### Erweiterung

Die Zahl der Markthäuser hing an der Zahl der Häuser. Mit den längeren Ketten war das Gebiet voll, bevor genug Häuser standen.

- **Knappes Land (`minFree`):** Liegt im eigenen Gebiet weniger als 80 Kacheln freies Gras und will die Liste dort noch bauen,
  darf ein weiteres Markthaus kommen. Es muss weiter genug Land erschließen (`minGain`), die Insel deckelt also wie bisher.
  Das gilt erst, wenn auf der Insel vier Häuser oder Betriebe stehen.
- **Kein Platz:** Dasselbe, wenn ein bezahlbarer Bau mehrere Runden keinen Platz fand.
- **Erz und Fluss:** Liegt der Bauplatz der Mine oder der Mühle knapp außerhalb des Gebiets, darf ein Markthaus kommen, das ihn
  erreicht. Nur ein Schritt weit: Ein Marsch über eine große Insel kostete das Holz von zwanzig Häusern.
- **Straße zum Hub:** Minen und Mühlen haben keinen anderen Platz. Schließt die nächste Straße an einen Ast an, den die Karren
  des zuständigen Markthauses nicht erreichen, bekommt der Betrieb eine Straße bis vor dessen Tür.

### Warme Heimat

Getreide- und Tuchkette gelten jetzt überall, wo die Fruchtbarkeit passt (`where: any`). In einer Kolonie zählt `perHouses` die
Häuser der Heimat. Die Kolonie einer warmen Heimat baut damit Schaffarmen, Webereien, Getreidefarmen, Mühlen und Bäckereien für
die Stadt, dazu zwei Holzfäller. Daheim steht die Drachenkette mit eigenem Färberdistelhof.

## Regeln

| Gebäude | wo | Zielzahl | Bedingung |
|---|---|---|---|
| Drachenmacher | Heimat | je Färberei | `forGood` Flugdrachen |
| Färberei | Heimat | je Papiermühle | `forGood` Flugdrachen |
| Färberdistelhof | wo sie wächst | 1, dann je Papiermühle | `forGood` Flugdrachen |
| Papiermühle | Heimat | 1, dann je Drachenmacher eine weitere | `forGood` Flugdrachen, weniger als 20 Flugdrachen im Lager, Flussplatz |
| Zigarrenmacher | Heimat | je zwei Papiermühlen | `forGood` Zigarren |
| Tabakfarm | wo er wächst | je Zigarrenmacher | `forGood` Zigarren |
| Holzfäller | Heimat | wie bisher, dazu je Papiermühle einer | der zusätzliche nur bei weniger als 30 Holz |
| Holzfäller | Kolonie | 2 | Wald in Reichweite |
| Schaffarm, Weberei | wo Wolle wächst | bis 6 und 3 nach Häusern, dazu je Färberei eine | |
| Getreidefarm, Mühle, Bäckerei | wo Getreide wächst | wie bisher daheim | |

- **Reihenfolge von hinten:** Drachenmacher, Färberei, Papiermühle. Eine zweite Mühle kommt so nie vor dem ersten Drachenmacher.
- **Zigarrenmacher erst ab der zweiten Mühle:** Eine Mühle macht 3 Papier je Minute, ein Drachenmacher braucht 2,5, ein
  Zigarrenmacher 1.

## Demo

`demo.json` und `demo_512.json` bauen in der Kolonie eine Tabakfarm und daheim einen Zigarrenmacher, die Route lädt 30 Tabak.
Beides kommt nach dem ersten Bürger (ab Minute 39 auf der kleinen Karte, ab Minute 43 auf der großen), damit die Drachenkette
Ziegel und Papier zuerst bekommt. Mit dem Zigarrenmacher kommt ein achter Holzfäller: Die Papiermühle verbraucht so viel Holz,
wie einer schlägt (3 je Minute). Ohne ihn lag in der Partie mit Gegner daheim kein Holz mehr im Lager, und der Zigarrenmacher
wurde nie gebaut; ohne Gegner reichte es knapp. Die Kolonie der kleinen Karte fährt mit 44 statt 40 Holz los. Der erste Bürger
kommt wie vorher nach 37 und 40 Minuten.

![Die Demo nach 75 Minuten: ein Bürgerhaus mit 29 Einwohnern und Zigarren, rechts unten der Zigarrenmacher](img/097-demo-zigarren.png)

## Stolpersteine

Die meisten Läufe ohne Bürger hatten eine von wenigen Ursachen. Gefunden habe ich sie mit einem Skript, das für viele Seeds je
Lauf eine Zeile ausgibt: Gebäude, Lager, Kolonie.

- **Die Papiermühle neben dem einzigen Minenplatz.** Sie war von allen Freihaltungen ausgenommen und baute sich direkt daneben.
  Die Mine fand keinen Platz mehr, die Partei hatte das ganze Spiel kein Werkzeug.
- **Eine Werkzeugschmiede ohne Schmelzerei** zählte als Werkzeugquelle. Der Vorrat war damit aufgehoben, und das letzte Werkzeug
  ging an eine zweite Bäckerei.
- **Das Schiff nahm vor dem Freischalten alles Werkzeug mit.** Der Vorrat der Heimat zählte nur Regeln, die schon galten.
- **Drei Papiermühlen und keine Färberei.** Die Mühle stand in der Liste vorn und nahm die Ziegel jeder Runde. Seit die Kette von
  hinten gebaut wird, passiert das nicht mehr.
- **Flussplatz im Gebiet des Dorfs.** Die Platzsuche kannte kein fremdes Gebiet.
- **Ein Platz, den kein Karren erreicht.** Er liegt im Radius eines Markthauses, aber dessen Straßenast endet an einem anderen
  Hub. Die Mühle probiert jetzt bis zu acht Plätze, und der Betrieb bekommt notfalls eine Straße zum Hub.
- **Der Steinmetz der schweren KI** stand auf der Standardkarte an einem Platz mit 16 %: ein halber Ziegel je Minute.
- **Die Kolonie konnte ihre Hubs nicht ausbauen.** Ziegel kamen dort nie an. In der Kolonie einer warmen Heimat liefen Kontor und
  Markthäuser bei 85 bis 97 %. Daheim stehen die meisten Markthäuser nach 80 Minuten bei 10 bis 60 % und auf Stufe I oder II.
  Eine vierte Ausbaustufe des Markthauses war deshalb nicht nötig: Die dritte wird kaum erreicht.
- **Zwei Markthäuser statt eines Holzfällers.** Die Regel für knappes Land griff schon beim Start, wenn das Kontor im Wald
  steht. Das Startholz war weg, bevor ein Holzfäller stand, und die Partei baute nie wieder etwas. Aufgefallen ist das an einer
  Partie ohne Dörfer; mit dem Stand von 3.6 wuchs dieselbe Partie auf 74 Häuser.
- **Das Erz im Radius, der Minenplatz zwei Kacheln daneben.** Die Erweiterung maß den Abstand zur Erzkachel und hielt das
  Vorkommen für erreicht. Auf der Standardkarte gab es deshalb keine Mine, kein Werkzeug und keine zweite Weberei, und die
  Färberei bekam keinen Stoff. Sie misst jetzt zum Bauplatz.
- **Freigehaltene Plätze rund ums Kontor.** Ohne Flussplatz lagen die Plätze der Kette im Ring um das Kontor. Sie liegen jetzt
  nur noch bei Mühle oder Mine.
- **Der Holzfäller je Papiermühle** kostet auf der kleinen Karte Land (sein Wald bleibt stehen), auf der großen fehlt ohne ihn
  das Holz: 626 statt 884 Einwohner. Deshalb kommt er nur, solange Holz knapp ist.
- **Leicht wurde schwächer,** weil auch sie die Werkzeugkette früh baute, ohne das Werkzeug je zu brauchen (−20 Einwohner,
  −7 % Gold). Mit dem alten Schwellwert für leicht bleibt ein kleiner Abstand zu 3.6, siehe „Messwerte“.
- **Eine Brücke eine Kachel daneben.** Ein Test verlangte die genaue Kachel. Beide Wege sind gleich lang; welcher gewinnt, hängt
  davon ab, wo das erste Haus jenseits des Flusses steht.

## Rechenzeit

Nach den ersten Messrunden kostete ein Tick 49 statt 28 µs, der teuerste 14 ms.

- **Ursache:** Eine Platzsuche ohne Treffer flutet die Insel, um erreichbare Kacheln zu finden, und zwar je Baugebiet und je
  Suchvariante neu, bis zu vierzigmal. Früher suchte auf einer vollen Insel nur das Haus vergeblich. Jetzt sind es ein halbes
  Dutzend Regeln.
- **Flut einmal je Gebäude:** Die Welt ändert sich nicht, bis ein Platz genommen ist. `LayoutScratch::keepOpen` behält das
  Ergebnis je Suchvariante.
- **Aufgegebene Regeln suchen jede vierte Runde,** jede in einer eigenen. Regeln, auf die noch gewartet wird, suchen jede Runde.
- **Erweiterung über die Zielzahl hinaus:** ein Baugebiet je Runde, reihum.
- **Freies Gras** wird gegen eine kleine Liste der Hubs gezählt statt gegen alle Gebäude.

Am Ende fiel noch eine Stelle auf: In der Demo will die KI ab Minute 54 eine dritte Papiermühle. Ihre fünf freien Flussplätze
liegen im Radius eines Markthauses, die Straße bis vor dessen Tür wäre aber 55 Kacheln lang, und so viel baut keine Runde. Die
Suche rechnete diesen Weg für jeden Platz zweimal aus, in jeder Runde: 10 ms.

- **Der Weg zum Hub wird je Suche einmal gerechnet.** Der zweite Durchgang (Straßen dürfen eigene Felder kreuzen) kommt zu
  denselben Plätzen, und der Weg zum Hub kreuzt nie Felder.
- **Einmal herum ist genug:** Ein Suchfenster mit einem einzigen Platz, der danach verworfen wird, wurde bis zu viermal
  durchsucht.
- Beides ändert kein Ergebnis: Alle 600 Läufe der Messung haben denselben Hash wie davor.

Gemessen im Energieprofil „balanced“, wie 3.6:

| Karte | µs je Tick | teuerster Tick | 3.6 |
|---|---|---|---|
| 160 | 38,5 | 8,3 ms | 28,4 und 3,3 ms |
| 512 | 42,3 | 4,5 ms | 42,3 und 5,4 ms |

Auf der kleinen Karte bleibt ein Aufschlag von einem guten Drittel, und der teuerste Tick ist 8,3 ms lang: Das sind die
Runden, in denen die dritte Mühle ihre fünf Plätze prüft (5 ms). Im Spiel plant die KI auf ihrem eigenen Thread, bei 100 ms je
Tick fällt das nicht auf. Der Wert hängt am Verlauf dieser einen Partie; mit einer früheren Fassung der Regeln und der Demo
waren es 30,7 µs und 3,6 ms.

## Messwerte

96 Seeds je Karte, 24 auf der großen (`docs/messungen/3.7-ki-rohstoffe.json`).

| Karte | KI | Einwohner 60 / 90 | Bürger 90 | Gold 90 | erster Bürger | Abstiege |
|---|---|---|---|---|---|---|
| 160 | leicht | 413 / 505 | 0 | 60 919 | nie | 1,5 |
| 160 | normal | 428 / 476 | 262 | 67 045 | 47 min (91 %) | 2,1 |
| 160 | schwer | 450 / 487 | 259 | 70 420 | 46 min (89 %) | 2,6 |
| 160 warm | leicht | 277 / 319 | 0 | 24 101 | nie | 0,0 |
| 160 warm | normal | 512 / 564 | 199 | 72 082 | 51 min (67 %) | 5,2 |
| 160 warm | schwer | 564 / 629 | 256 | 83 716 | 50 min (84 %) | 4,0 |
| 512 | leicht | 409 / 593 | 0 | 60 356 | nie | 1,5 |
| 512 | normal | 515 / 870 | 360 | 78 544 | 58 min (91 %) | 2,2 |
| 512 | schwer | 517 / 855 | 354 | 78 365 | 58 min (91 %) | 2,6 |

- **Empfindlichkeit:** Die Quote „Läufe mit Bürgern“ reagiert schon auf kleine Änderungen. Drei volle Messungen im Lauf dieses
  Schritts, dazwischen jeweils eine Regel oder eine Korrektur, ergaben auf kalter Heimat 85 bis 91 %, auf warmer 67 bis 84 %,
  auf der großen Karte 87 bis 100 %. Schon ein anderer Platz für das erste Markthaus ändert den Verlauf einer Partie.
- **Gegen 3.6:** Normal hat auf kalter Heimat 27 Einwohner mehr und 262 Bürger statt keiner, schwer 24 Einwohner weniger und
  259 Bürger. Auf warmer Heimat +196 und +236 Einwohner und +30 000 und +40 000 Gold.
- **Leicht** ist etwas schwächer als in 3.6: nach 90 Minuten −3 ±14 Einwohner auf der kleinen und −14 ±19 auf der großen
  Karte, aber 3 bis 4 % weniger Gold und nach 60 Minuten 10 und 26 Einwohner weniger. Geplant war derselbe Hash wie in 3.6.
  Das geht nicht auf: Auch leicht bekommt die Regeln für Steinmetz, Werkzeugkette und knappes Land.
- **Gegen 2.6,** als der Aufstieg noch mit Alkohol ging: weniger. Normal hatte dort 508 Einwohner, 330 Bürger und 111 000 Gold,
  der erste Bürger kam nach 34 Minuten in 94 % der Läufe. Die Kette zum Flugdrachen ist viel länger als eine Brennerei.
- **Abstiege** liegen bei normal und schwer unter 2.6 (dort 7,4 und 8,2 auf der kleinen Karte, 6,3 und 6,5 auf warmer Heimat,
  19,7 und 23,2 auf der großen Karte). Leicht hat 1,5 statt 1,2 und 1,1.

### Abnahme

| Ziel | Stand |
|---|---|
| Kalte Heimat: Bürger in mindestens 80 % der Läufe | erreicht: 91 und 89 %, große Karte 91 und 91 % |
| Warme Heimat: dasselbe | **bei normal verfehlt:** 67 %. Schwer 84 % |
| Normal über leicht beim Gold | erreicht: +10 % auf der kleinen, +30 % auf der großen Karte |
| Normal über leicht bei den Einwohnern | **nur auf der großen Karte** (870 zu 593). Auf der kleinen 476 zu 505 |
| Abstiege nicht über 2.6 | erreicht bei normal und schwer. Leicht 1,5 statt 1,2 |

- **Warme Heimat:** In den Läufen ohne Bürger fehlt fast immer die Werkzeugkette daheim. Dort gibt es Siedler erst ab Minute 26,
  die Kette ist entsprechend spät frei, und bis dahin fehlt der Köhlerei der Wald oder die Mine hat keinen Weg. Ohne Schmiede
  reichen die zwölf Werkzeuge nach der Gründung nicht für die Drachenkette und die Betriebe der Kolonie.
- **Einwohner auf der kleinen Karte:** Die Insel von normal trägt 28 bis 30 Häuser, die von leicht 39. Normal schont den Wald
  ihrer Holzfäller und braucht Land für die Ketten. Sie holt das über Bürger nur zum Teil auf.

## Tests

Neu in `tests/test_ai_sea.cpp`, 10 Fälle:

- **Importe:** kalte Heimat mit warmer Kolonie (Alkohol, Färberdistel, Tabak), umgekehrt (Stoff, Brot).
- **`forGood`:** ohne Fluss falsch, ohne Aussicht auf Färberdistel falsch, mit Kolonie wahr.
- **Zielzahl:** `perOwn` folgt den Gebäuden einer anderen Art, eine Kolonie zählt die Häuser der Heimat.
- **Flussplatz:** bleibt frei, während die Insel sich mit Häusern füllt, und die Mühle steht danach genau dort.
- **Route:** Importe heim, fehlende Ziegel hinaus, die Heimat behält ihren Teil, Reste gehen daheim von Bord.
- **Warten:** Eine Kolonie ohne Material hält die Heimat nicht auf, eine Kettenregel ohne Werkzeug die Häuser nicht.
- **Zusatzwaren** gründen keine Kolonie.
- **Knappes Land:** kein Markthaus, bevor vier Häuser stehen; danach eines über die Zielzahl hinaus, aber nur, solange die Liste
  dort noch bauen will.
- **Minenplatz:** Das Erz liegt im Radius des Kontors, der einzige Bauplatz eine Kachel außerhalb. Das Markthaus kommt, die Mine
  steht.
- **Abnahme warme Heimat** auf der Standardkarte: Kolonie mit Webereien und Bäckerei, Drachenkette daheim, Bürger.

Die letzten beiden gehören zu den zwei späten Fehlern aus „Stolpersteine“. Gegenprobe: Ohne die jeweilige Korrektur schlagen
beide fehl.

Angepasst: „see-automat“ und „profil-wirkung“ prüfen wieder Bürger. Die Regelliste wird nach Gebäude geprüft statt nach Nummer.
Dazu die Tests der Werkzeugkette, der Demo-Ladung, der Brücke und die Referenz-Hashes. Der Abstandstest der Ketten lässt die
Betriebe aus, die auf freigehaltenem Grund bei Mühle oder Mine stehen, und verlangt, dass die Hälfte der übrigen direkt holt
(vorher 60 %): Die schwere KI hat neun Verarbeiter je Partie statt sechs, die späteren finden den Ring um ihren Erzeuger besetzt.
Gemessen holen 27 von 54 direkt, bei 6,4 Kacheln Abstand (Devlog 086: 22 von 34 bei 4,9); leicht steht bei 7,5.

- **Tests:** 441, Release, Debug und `NEULAND_WERROR=ON`.
- **Determinismus:** Die Demo nach 45 Minuten hat mit und ohne Sim-Thread und KI-Threads denselben Hash wie `sim_headless`.
- **Spielstand:** weiter **v17**. Alte Stände mit einer KI-Kolonie bekommen die neue Route von selbst.

## Offen

- **Warme Heimat bei normal unter 80 %.** Der nächste Hebel ist die Werkzeugkette dort: Die KI könnte Wald für die Köhlerei
  freihalten wie den Minenplatz.
- **Normal hat auf der kleinen Karte weniger Einwohner als leicht.**
- **Mühlenplätze jenseits des Flusses.** Die Straße zum Hub sucht erst einen Weg ohne Brücke und nimmt ihn, auch wenn er zu
  lang ist, um je gebaut zu werden. Über eine Brücke wäre er kurz. Bis dahin prüft die KI solche Plätze in jeder Runde neu.
- **3.8:** das Baumenü für viele Gebäude.
