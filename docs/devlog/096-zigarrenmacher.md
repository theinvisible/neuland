# 096 — Zigarrenmacher: aus Tabak und Papier werden Zigarren

2026-12-19 · Schritt 3.6 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Seit [Devlog 095](095-beduerfnisse.md) machte die Tabakfarm aus Papier direkt die fertige Zusatzware Tabak. Das
ändert sich:

- Die Tabakfarm liefert wieder nur den Rohstoff Tabak.
- Der neue **Zigarrenmacher** rollt aus Tabak und Papier **Zigarren**.
- Die Häuser wollen Zigarren statt Tabak, weiter freiwillig mit +2 Einwohnern.

Tabak wächst nur auf den warmen Inseln, das Papier entsteht meist auf der Hauptinsel am Fluss. Der Tabak fährt also per Schiff
dorthin, wie die Färberdistel.

**Entschieden (2026-12-19):**
- **Eigener Schritt** vor der KI. Die KI lernt Drachen und Zigarren zusammen in 3.7, das Baumenü wird 3.8.
- **Das Dorf verkauft Zigarren** statt Tabak, als fertige Ware wie den Alkohol.
- **Name:** Zigarrenmacher (engl. *Cigar maker*), Ware Zigarren (*Cigars*).
- **Verspielte Animation:** Rauchringe.

## Rezepte

| Gebäude | Zutaten | Ergebnis | Takte | je Minute | reicht für |
|---|---|---|---|---|---|
| Tabakfarm (wie vor 095) | – | 1 Tabak | 190 | 3,2 | anderthalb Zigarrenmacher |
| **Zigarrenmacher** | 2 Tabak, 1 Papier | 2 Zigarren | 600 | 2,0 | 200 Einwohner |

- **Papier:** Der Bedarf ist derselbe wie in 095, 1 Papier je Minute für 200 Einwohner. Eine Papiermühle reicht für einen
  Drachenmacher oder drei Zigarrenmacher.
- **Zigarrenmacher:** 2×2, frei ab 100 Siedlern, auf jeder Insel. Er kostet 140 Gold, 6 Holz, 2 Werkzeug und 8 Ziegel wie die
  Färberei, der Unterhalt ist 8.
- **Tabakfarm:** Ohne Zutat ist sie wieder ein gewöhnlicher Hof. Ihren Karren verliert sie von selbst, weil sie kein Verarbeiter
  mehr ist.
- **Waren:** Tabak behält seine Fruchtbarkeit und kostet als Rohstoff 15 statt 35. Zigarren kosten 40 (Alkohol 45).
- **Bedürfnis:** Platz 7 der Häuser will Zigarren statt Tabak, mit +2 Einwohnern und 0,010 je Einwohner und Minute wie bisher.
- **Dorf:** Das Küstendorf verkauft Zigarren (Vorrat 60, 2 je Minute) statt Tabak.
- **Sim-Code:** Keiner. Verarbeiter mit zwei Zutaten gibt es seit der Färberei.

## Modell

Hinten steht ein verputzter Laden mit Ziegeldach. Links ist die Tür, rechts ein Schaufenster mit einer Auslage voller
Zigarrenkisten unter einer rot-weißen Markise. Neben dem Haus hängt Tabak an einem offenen Trockengestell: hinten grün, in der
Mitte gelb, vorn braun. Im Hof steht der Zigarrenmacher mit Strohhut hinter seinem Rolltisch, eine Zigarre im Mund. Links von
ihm liegen Blätter und eine Pressform, rechts die fertigen Zigarren. Dazu kommen ein Schild mit einer großen Holzzigarre, ein
Tabakballen und ein Stapel Kisten.

![Das Modell von vorn und mit Rauchringen](img/096-modell.png)

- **Arbeit (`rollen`):** Er beugt sich über den Tisch und rollt eine Zigarre unter beiden Handflächen, viermal vor und zurück.
  Dann legt er sie zur Seite. Die Zigarre dreht sich dabei so weit, wie die Hände sie schieben.
- **Spiel (`spiel`):** Die Spitze seiner Zigarre glüht auf, dann pafft er drei Rauchringe. Sie steigen schräg nach vorn auf und
  werden weit und dünn. Der dritte ist klein und schnell und fliegt durch den ersten.
- **Der Mann bewegt sich dafür nicht.** Ein Teil darf nur in einem Clip laufen, und er läuft schon in `rollen`. Das „Anzünden“
  ist deshalb das Aufglühen der Spitze.
- **Rauchringe gab es schon** bei der Schmelzerei (`workshopkit.ring`). Dort steigen sie senkrecht aus dem Ofen. Hier sind sie
  zur Kamera geneigt und kleiner.
- 2040 Dreiecke. Bauskript `tools/blender/build_cigar_maker.py`.

![Der Zigarrenmacher im Spiel](img/096-im-spiel.png)

![Drei Augenblicke: Ruhe, der erste Ring, zwei Ringe](img/096-ringe.png)

![Aus Spielhöhe](img/096-spielhoehe.png)

## Alte Spielstände

- **Version 17.** Version 16 gab es nur in diesem Entwicklungsstand, kein Release hat sie geschrieben.
- **Karren der Tabakfarm:** In Version 16 hatte die Farm einen Karren für das Papier. Die Migration nimmt ihn weg. War er
  gerade unterwegs zu einer Papiermühle, gibt sie das dort reservierte Blatt wieder frei.
- **Papier im Eingang der Farm** verfällt. Das sind höchstens ein paar Blatt.
- **Platz 7 der Häuser:** Was dort als Tabak lag, zählt als Zigarren. Das sind höchstens 6 Stück je Haus.
- **Tabak im Insellager** bleibt Tabak und ist jetzt Rohstoff.
- **Meldung:** Wer einen älteren Stand lädt, liest einmal: „Neue Regeln: Bürger brauchen Flugdrachen, Brennereien Kohle, und aus
  Tabak werden mit Papier Zigarren“. Bei einem Stand der Version 16 kommt sie nur, wenn die Partei eine Tabakfarm hat.
  Flugdrachen und Kohle galten dort schon.

![Meldung beim Laden](img/096-meldung.png)

## Anzeige

Die Panels brauchten keine Codeänderung. Links ein Bürgerhaus mit allen Waren und 29 Einwohnern, in der Mitte die Tabakfarm ohne
Zutat, rechts das Küstendorf mit Zigarren im Angebot.

![Haus, Tabakfarm und Dorf](img/096-anzeige.png)

## KI

Die KI hat weder für die Tabakfarm noch für den Zigarrenmacher eine Regel. Beides lernt sie in 3.7, zusammen mit der
Drachenkette. Der Tabak fährt dann als Rohstoff heim wie die Färberdistel. Papier muss dafür nicht mehr in die Kolonie.

## Tests

Neu in `tests/test_cigar_maker.cpp`:

- **Defs:** Rezept, Kosten, Freischaltung, Platz 7 der Bedürfnisse, das Dorf verkauft Zigarren und niemand handelt Tabak.
- **Tabakfarm:** keine Zutat, kein Karren, bei vollen Feldern ein Blatt alle 19 Sekunden.
- **Rezept:** 2 Tabak und 1 Papier ergeben nach 600 Ticks 2 Zigarren. Fehlt das Papier oder das zweite Blatt, wartet der
  Betrieb und verbraucht nichts.
- **Warme Insel allein:** Tabakfarm, Holzfäller, Papiermühle am Fluss und Zigarrenmacher schaffen 13 von 15 Zyklen in 15
  Minuten. Kein Blatt geht verloren.
- **Kalte Insel:** Tabak aus dem Lager, Papier von der eigenen Mühle oder ebenfalls aus dem Lager.
- **Stand der Version 16:** lädt als 17, der Karren ist weg, die Reservierung frei, das Haus behält seinen Vorrat, die Farm
  arbeitet weiter.

Angepasst sind die Tests zu den Bedürfnissen, zur Haus-Info, zum Dorf und zu den Rezepten. Die Fälle „Tabakfarm mit Papier“ aus
095 sind entfallen.

## Stolpersteine

- **Die Aufnahme im Spiel blieb einmal hängen.** Bei ausgeschaltetem Bildschirm wartet das Spiel schon beim Anlegen des Fensters,
  und `xwd` bekommt kein Bild. Mit eingeschaltetem Bildschirm ging es sofort. Mein Aufnahmeskript (nicht im Repo) beendet das
  Spiel jetzt auch dann, wenn es nicht antwortet.
- **Ein Vordach über dem Arbeiter** hätte ihn aus der Spielkamera verdeckt. Der Rolltisch steht deshalb frei im Hof, die
  Markise hängt über der Auslage.

## Messwerte

Gegen 3.5, 96 Seeds je Karte (`docs/messungen/3.6-zigarrenmacher.json`). Erwartet war: An der KI ändert sich nichts, sie baut
weder Tabakfarm noch Zigarrenmacher.

| Karte | KI | Einwohner 60 / 90 | Bürger 90 | Gold 90 | Abstiege | Unterschied zu 3.5 |
|---|---|---|---|---|---|---|
| 160 | leicht | 423 / 508 | 0 | 62 568 | 1,2 | keiner |
| 160 | normal | 429 / 449 | 0 | 64 292 | 0,1 | keiner |
| 160 | schwer | 483 / 511 | 0 | 72 109 | 0,1 | keiner |
| 160 warm | normal | 353 / 368 | 0 | 41 710 | 6,3 | keiner |
| 512 | normal | 564 / 797 | 0 | 77 660 | 0,6 | keiner |
| 512 | schwer | 591 / 801 | 0 | 80 689 | 0,7 | keiner |

- **Die KI spielt wie in 3.5.** In allen neun Gruppen ist die Differenz in jedem Seed-Paar 0, bei Einwohnern, Bürgern, Gold und
  Abstiegen. Neu sind nur die Hashes: Der Zigarrenmacher verschiebt die Def-Nummern der Dörfer.
- **Die Demo** verläuft ebenfalls gleich. Nach 45 Minuten stimmen Gold, Einwohner und Lager mit den Defs aus 3.5 überein.
- **Tickzeit:** gemessen 28,4 µs auf 160² und 42,3 µs auf 512² (3.5: 22,1 und 32,7). Das liegt am Rechner, nicht am Schritt: Mit
  den Defs aus 3.5 läuft dasselbe Programm gleich schnell (35 000 gegen 35 150 Ticks je Sekunde), und am Sim-Code ist nichts
  geändert. Der Rechner lief bei dieser Messung im Energieprofil „balanced“. Die Zeiten in dieser Datei taugen deshalb nicht als
  Vergleich für 3.7.
- **Determinismus:** Die Demo nach 45 Minuten hat mit und ohne Sim-Thread und KI-Threads denselben Hash wie `sim_headless`
  (`5e6666ba06ea0fda`).
- **Tests:** 431, davon 6 neu in `tests/test_cigar_maker.cpp`, einer aus 095 entfallen; Release, Debug und `NEULAND_WERROR=ON`.
- **Spielstand:** **v17**.

## Offen

- 3.7: Die KI baut die Drachenkette, die Tabakfarm in der Kolonie und den Zigarrenmacher daheim. Die zwei KI-Tests gehen dann
  zurück auf Bürger.
- Die Demo zeigt keine Zigarren.
