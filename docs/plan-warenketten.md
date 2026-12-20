# Bauplan: Warenketten für die drei Wohnstufen

Stand 2026-12-17, **Entwurf**. Was die Waren sind und warum, steht in [warenketten.md](warenketten.md). Hier steht, in
welcher Reihenfolge sie gebaut werden. Ein Schritt ist eine Arbeitseinheit: bauen, testen, messen, ansehen, Devlog,
Freigabe. Nach jedem Schritt ist das Spiel spielbar.

Status: ⬜ offen · 🔶 in Arbeit · ✅ fertig. Aufwand: klein / mittel / groß, untereinander verglichen.

## Übersicht

| | Schritt | Aufwand | Spielstand | `worldHash` |
|---|---|---|---|---|
| | **Etappe 0: Vorarbeiten (im Spiel ändert sich nichts)** | | | |
| ✅ | 0.1 Messbasis festhalten | klein | – | – |
| ✅ | 0.2 Eigener Hausvorrat mit 12 Plätzen, leicht erhöhbar | mittel | **v11** | gleich |
| | **Etappe 1: Werkzeug** | | | |
| ✅ | 1.1 Eisenvorkommen auf der Karte | mittel | **v12** | bricht |
| ✅ | 1.2 Gebäude freischalten nach Einwohnern | mittel | **v13** | bricht |
| ✅ | 1.3 Mine | mittel | – | bricht¹ |
| ✅ | 1.4 Köhlerei | klein | – | bricht¹ |
| ✅ | 1.5 Schmelzerei und Werkzeugschmiede | mittel | – | bricht¹ |
| ✅ | 1.6 KI und Werkzeugkosten | mittel | – | bricht |
| | **Etappe 2: Fisch und Brot, Räucherfisch, Filzhüte, Einwohnerregel** | | | |
| ✅ | 2.1 Aus Nahrung werden Fisch und Brot | mittel | **v14** | bricht |
| ✅ | 2.2 Räucherei | mittel | – | bricht¹ |
| ✅ | 2.3 Alpakafarm und Hutmacher | mittel | – | bricht¹ |
| ✅ | 2.4 Neue Einwohnerregel | groß | – | bricht |
| ✅ | 2.5 Anzeige im Haus und in der Bauinfo | klein | – | gleich |
| ✅ | 2.6 KI und Balance | mittel | – | bricht |
| | **Etappe 3: Flugdrachen** | | | |
| ✅ | 3.1 Warme Inseln: Färberdistel | mittel | **v15** | bricht |
| ✅ | 3.2 Papiermühle | mittel | – | bricht¹ |
| ✅ | 3.3 Färberei | mittel | – | bricht¹ |
| ✅ | 3.4 Drachenmacher | mittel | – | bricht¹ |
| ✅ | 3.5 Bedürfnisse umstellen, Tabak und Alkohol freiwillig | mittel | **v16** | bricht |
| ✅ | 3.6 Zigarrenmacher: aus Tabak und Papier werden Zigarren | mittel | **v17** | bricht |
| ✅ | 3.7 KI segelt für Rohstoffe | groß | – | bricht |
| ✅ | 3.8 Baumenü für viele Gebäude | klein | – | gleich |
| | **Etappe 4: Sorbet und Edelpilze** | | | |
| ⬜ | 4.1 Eiswerk, Eiskeller, schmelzendes Eis | groß | **v18** | bricht |
| ⬜ | 4.2 Zuckerpresse und Sorbetmacher | mittel | – | bricht¹ |
| ⬜ | 4.3 Pilzwald in der Sim | groß | **v19** | bricht |
| ⬜ | 4.4 Pilzsammler und sichtbarer Bewuchs | mittel | – | bricht¹ |
| ⬜ | 4.5 Bedürfnisse umstellen | klein | – | bricht |
| ⬜ | 4.6 KI für Stufe 3 | mittel | – | bricht |
| | **Etappe 5: Abschluss** | | | |
| ⬜ | 5.1 Gesamtbalance, Szenarien, README, Release | mittel | – | – |

¹ Nur, wenn die KI das Gebäude baut oder sich Def-Indizes verschieben. Siehe „Rezept“.

## Vor dem Start zu entscheiden

Mit Empfehlung. Ohne Widerspruch baue ich nach der Empfehlung; alle Zahlen stehen in JSON und bleiben änderbar.

| | Frage | Empfehlung | Nötig vor |
|---|---|---|---|
| E1 | Wann steigt ein Haus ab? | Wenn seine Grenze (ohne Zusatzwaren) lange unter dem Maximum der vorigen Stufe liegt: Siedler unter 8, Bürger unter 15 | 2.4 |
| E2 | Steht die Räucherei an der Küste? | Nein, frei: den Fisch bringt der Karren. Küstenplätze sind knapp | 2.2 |
| E3 | Einwohner je Zusatzware | **Entschieden (2026-12-19):** +2 je Ware, also höchstens 19 und 29 | 3.5 |
| E5 | Verkaufen Dörfer die Färberdistel? | **Entschieden:** nein, sonst ist die zweite Insel nicht nötig (Test in 3.1) | 3.1 |
| E6 | Wie heißt die Farbpflanze? | **Entschieden (2026-12-19):** Färberdistel (engl. *Safflower*), orange-gelbe Blüten; kein Indigo | 3.1 |
| E7 | Wo schmilzt Eis? | Im Lager ohne Eiskeller und im Schiff; auf dem Karren erst, wenn es sich im Spiel zu harmlos anfühlt | 4.1 |
| E8 | Wie stark bremst ein Holzfäller den Pilzbewuchs? | Auf den Waldkacheln in seinem Radius wächst nichts nach, Vorhandenes bleibt | 4.3 |
| E9 | Was passiert, wenn ein Vorkommen leer ist? | Es bleibt leer, die Mine meldet „erschöpft“ und wird abgerissen. Nachschub kommt von anderen Inseln | 1.1 |
| E10 | Wie viele Vorkommen genau? | Kleine Inseln 1, große 2, Grenze in `islands*.json` | 1.1 |
| E11 | Wie viel Werkzeug gibt ein Vorkommen? | 1 Erz + 1 Kohle → 1 Barren → 1 Werkzeug, also 100 | 1.5 |
| E12 | Bremst die Köhlerei den Pilzbewuchs wie ein Holzfäller? | Ja, sie nutzt den Wald genauso | 4.3 |

Schon entschieden:

- **Freischaltung nach Einwohnern**, je Kette:

  | Kette | Gebäude | ab |
  |---|---|---|
  | Tuch | Schaffarm, Weide, Weberei | 20 Einwohnern der Stufe 1 |
  | Räucherfisch | Räucherei | 50 Einwohnern der Stufe 1 |
  | Brot | Getreidefarm, Feld, Mühle, Bäckerei | 20 Einwohnern der Stufe 2 |
  | Filzhüte | Alpakafarm, Alpakaweide, Hutmacher | 50 Einwohnern der Stufe 2 |
  | Alkohol | Zuckerrohrfarm, Feld, Brennerei | 50 Einwohnern der Stufe 2 |
  | Werkzeug | Mine, Köhlerei, Schmelzerei, Werkzeugschmiede | 50 Einwohnern der Stufe 2 |
  | Flugdrachen | Färberdistelhof, Feld, Papiermühle, Färberei, Drachenmacher | 100 Einwohnern der Stufe 2 |
  | Zigarren | Tabakfarm, Feld, Zigarrenmacher | 100 Einwohnern der Stufe 2 |
  | Sorbet | Eiswerk, Eiskeller, Zuckerpresse, Sorbetmacher | 50 Einwohnern der Stufe 3 |
  | Edelpilze | Pilzsammler | 100 Einwohnern der Stufe 3 |

  Fischerei, Holzfäller, Steinmetz und alles ohne Eintrag sind von Anfang an frei.

- **Einmal freigeschaltet bleibt freigeschaltet,** auch wenn die Einwohnerzahl wieder sinkt.
- **Träger:** jedes Haus hat einen, dazu je 10 Einwohner einen weiteren (10 Einwohner: 2, 20 Einwohner: 3).
- **Werkzeug als Baukosten:** erst die Gebäude ab der Flugdrachen-Kette (Etappe 3) kosten Werkzeug. Werkzeugkette,
  Räucherei und Hutmacher kosten keins. Jedes kostet 2, dazu 4 Ziegel (Höfe und Sammler) oder
  8 (Verarbeiter). Festgelegt in 1.6.

## Startwerte

Alles Vorschläge zum Messen, kein Endstand.

### Einwohner und Verbrauch

| Ware | Einwohner | ab Stufe | Verbrauch je Einwohner und Minute | heute |
|---|---|---|---|---|
| Fisch | +5 | 1 | 0,040 | Nahrung 0,040 |
| Tuch | +3 | 1 | 0,020 | 0,008 / 0,019 / 0,021 |
| Räucherfisch | +2 | Aufstieg 1, dann 2 | 0,020 | – |
| Brot | +3 | 2 | 0,020 | in Nahrung enthalten |
| Filzhüte | +2 | 2 | 0,012 | – |
| Flugdrachen | +4 | Aufstieg 2, dann 3 | 0,012 | – |
| Sorbet | +3 | 3 | 0,012 | – |
| Edelpilze | +3 | 3 | 0,015 | – |
| Zigarren (freiwillig, bis 3.5 Tabak) | +2 | 2 | 0,010 | zusammen 0,015 / 0,019 |
| Alkohol (freiwillig) | +2 | 2 | 0,010 | siehe Zigarren |

Ein volles Bürgerhaus verbraucht damit 3,8 Waren je Minute, mit Zusatzwaren (29 Einwohner) 5,0. Heute sind es 2,0.

### Betriebe

| Gebäude | Zutaten | Ergebnis | Takte | je Minute | reicht für |
|---|---|---|---|---|---|
| Fischerei (heute 1 je Fahrt) | – | 2 Fisch | 240 | 5,0 | **125** Einwohner (festgelegt: doppelt so viele wie heute) |
| Bäckerei (heute 60 Takte) | 1 Mehl | 1 Brot | 120 | 5,0 | **250** (festgelegt; braucht 1 Mühle und 2 Getreidefarmen) |
| Räucherei | 1 Fisch, 1 Holz | 2 Räucherfisch | 480 | 2,5 | 125 |
| Alpakafarm (mit 12 Weiden, jede Insel) | – | 1 Alpakawolle | 185 | 3,2 | 1 Hutmacher |
| Hutmacher | 1 Alpakawolle | 1 Filzhut | 185 | 3,2 | 270 |
| Mine | Vorkommen | 1 Eisenerz | 300 | 2,0 | 1 Schmelzerei; 100 Erz reichen 50 Minuten |
| Köhlerei | – | 1 Kohle | 240 | 2,5 | 1 Schmelzerei oder 2 Brennereien |
| Schmelzerei | 1 Eisenerz, 1 Kohle | 1 Eisenbarren | 300 | 2,0 | 1 Werkzeugschmiede |
| Werkzeugschmiede | 1 Eisenbarren | 1 Werkzeug | 300 | 2,0 | – |
| Papiermühle | 1 Holz | 1 Papier | 200 | 3,0 | 1 Drachenmacher oder 3 Zigarrenmacher |
| Färberdistelhof | – | 1 Färberdistel | 190 | 3,2 | 1 Färberei |
| Färberei | 1 Tuch, 1 Färberdistel | 1 gefärbtes Tuch | 200 | 3,0 | 1 Drachenmacher |
| Drachenmacher | 1 Papier, 1 gefärbtes Tuch | 1 Flugdrachen | 240 | 2,5 | 208 |
| Eiswerk | – | 1 Eis | 200 | 3,0 | 1 Sorbetmacher |
| Zuckerpresse | 1 Zuckerrohr | 1 Sirup | 120 | 5,0 | 2 Sorbetmacher |
| Sorbetmacher | 1 Eis, 1 Sirup | 1 Sorbet | 240 | 2,5 | 208 |
| Pilzsammler | – | 1 Edelpilze | 300 | 2,0 | 133 |
| Tabakfarm (in 3.5 kurz mit Papier, seit 3.6 wieder ohne) | – | 1 Tabak | 190 | 3,2 | anderthalb Zigarrenmacher |
| Zigarrenmacher | 2 Tabak, 1 Papier | 2 Zigarren | 600 | 2,0 | **200** Einwohner (festgelegt) |
| Zuckerrohrfarm (wie heute) | – | 1 Zuckerrohr | 157 | 3,8 | anderthalb Brennereien |
| Brennerei (heute 1 Alkohol in 72 Takten, ohne Kohle) | 2 Zuckerrohr, 1 Kohle | 2 Alkohol | 480 | 2,5 | **250** Einwohner (festgelegt; braucht 1 Zuckerrohrfarm und eine halbe Köhlerei) |

## Stolperstellen, die schon bekannt sind

1. **Werkzeug war endlich** (gelöst mit 1.5 und 1.6). Es gab 20 Stück zum Start, kein Betrieb stellte es her, und kein Dorf verkauft es.
   Bäckerei, Weberei und Brennerei kosten je 2, die Werft 4, ein Kontor 5. Etappe 1 löst das. Ihre vier Gebäude dürfen
   selbst kein Werkzeug kosten: sonst kommt man nie mehr an welches, wenn es einmal aufgebraucht ist.
   Auf dem Weg zu den 50 Siedlern braucht nur die Weberei Werkzeug (2 Stück), das deckt der Startvorrat.
   Auch danach bleibt es begrenzt: 100 je Vorkommen, auf der kleinen Karte mit drei Inseln also 300 bis 600.
2. **Höchstens zwei Zutaten je Betrieb.** `kMaxInputs` erlaubt drei, aber `pickForProcessor` (`src/sim/logistics.cpp`)
   holt die dritte nie. Alle Rezepte hier kommen mit zwei aus. Wer später drei braucht, muss das zuerst beheben.
3. **Alte Spielstände kennen die neuen Fruchtbarkeiten nicht.** Sie stehen je Insel im Spielstand. Ohne Migration
   (3.1) könnte dort nie eine Färberdistel wachsen. Ebenso wird „Nahrung“ in alten Ständen zu Fisch (2.1),
   und die Eisenvorkommen müssen beim Laden auf die alte Karte gesetzt werden (1.1).
4. **Die KI verschiffte keine Rohstoffe,** nur fertige Bedürfniswaren (gelöst mit 3.7). Sie leitet jetzt aus ihren Regeln ab, was
   heimfährt: die Ware selbst oder ihren Rohstoff.
5. **Der Schoner hat vier Laderäume.** Färberdistel, Tabak, Alkohol und Zuckerrohr oder Sirup füllen
   ihn genau. Für Baumaterial zur Kolonie bleibt dann kein Platz auf derselben Fahrt (4.6).
6. **Ein Einwohner je Haus holt alles zu Fuß.** Bürger sind heute 33 % der Zeit unterwegs (078). Mit dem geplanten
   Verbrauch wären es grob 63 %, mit Tabak und Alkohol 82 %, entfernte Häuser kämen nicht mehr nach. Deshalb bekommt
   ein Haus je 10 Einwohner einen Träger mehr (2.4): ein volles Bürgerhaus hat drei, das wären grob 21 bis 27 % je Träger.
7. **Def-Indizes.** Das KI-Gedächtnis speichert Def-Nummern (`goalDef`, `demolish.def`). Neue Gebäude kommen deshalb ans
   **Ende** von `buildings.json`; das Baumenü sortiert ohnehin nach Kategorie. Waren sind per ID gespeichert und
   unkritisch.
8. **Tests mit festem Ablauf:** `bis_buerger.json`, `demo.json`, `demo_512.json` und die Referenz-Hashes setzen die
   heutigen Bedürfnisse voraus. Sie werden in 2.1, 2.4, 3.5 und 4.5 bewusst neu gesetzt, sonst nie.
9. **Fisch trägt mehr Last als Nahrung heute.** Brot deckt den Fisch nicht mehr mit ab, und die Räucherei braucht auch
   welchen. Dafür fängt eine Fischerei doppelt so viel. Ob die Küstenplätze reichen, zeigt die Messung (2.6).
10. **Die KI blieb manchmal stecken** (gelöst mit 1.6). Sie braucht für jede neue Kette weiter Platz: den ersten Betrieb seiner Art in
    `ai.json` mit `atLeast` führen, dann wartet sie auf ihn, statt das Land mit Häusern zuzubauen.
11. **„Schwer“ war schwächer als „normal“** (078). Seit 1.6 liegt es auf der kleinen Karte leicht vorn, auf der großen gleichauf. Der
    Abstand soll größer werden (2.6).
12. **Siedler ohne Brot stiegen ab** (2.1 bis 2.4, gelöst mit 2.4). Auf warmen Inseln gibt es kein Getreide: dort waren es 264
    statt 74 Abstiege je Lauf, seit 2.4 sind es 6. Brot hebt nur noch die Grenze; seit 3.7 backt die Kolonie für die Heimat.
13. **Zwei Verarbeiter an einem knappen Erzeuger** (gefunden in 2.3). Wer zuerst lädt, entscheidet der Prüftakt der Karren
    (alle 10 Takte, je Karren versetzt). Weil Erzeuger in festem Takt liefern, kann das immer derselbe sein. Für die Filzhüte
    umgangen (eigene Alpakawolle). Es gilt aber weiter, wo sich Betriebe einen Erzeuger teilen, etwa mehrere Mühlen an denselben
    Getreidefarmen. Wird es dort sichtbar, hilft „wer länger wartet, holt zuerst“.

## Rezept: ein neues Gebäude

Gilt für jeden Schritt, der eins bringt.

- [ ] `assets/defs/goods.json`: Ware mit Preis, `fertility` nur bei Rohstoffen einzelner Inseln
- [ ] `assets/defs/buildings.json`: am Ende anhängen; Kosten, Unterhalt, Rezept, Rohstoffquelle, Freischaltung
- [ ] `tools/blender/build_<id>.py` → `art/models/<id>.blend` → `export_glb.py` → `assets/models/<id>.glb`
- [ ] `assets/defs/models.json`: Eintrag unter der Def-ID, verspielte Animation `spiel` (Test), Arbeit in `work`
- [ ] `assets/svg/goods/<ware>.svg`
- [ ] `assets/lang/de.json`: alle neuen Namen und Texte
- [ ] `assets/defs/audio.json`: Arbeitsgeräusch, zuerst ein vorhandenes mitnutzen
- [ ] `assets/defs/ai.json`: Bauregel, erst im KI-Schritt der Etappe
- [ ] Test: Rezept läuft, Karren holen und bringen, Ware geht nirgends verloren
- [ ] Sichtprüfung: nur das Spielfenster, nah und aus Spielhöhe
- [ ] Devlog, Zeile in `PLAN.md`, Eintrag unter `[Unreleased]` in `CHANGELOG.md`, Häkchen hier

**Fertig ist ein Schritt**, wenn alle Tests in Release, Debug und mit `NEULAND_WERROR=ON` laufen, `--sync-sim` und
`--sync-ai` denselben Hash liefern und die Messung im Devlog steht. Commit erst nach Freigabe.

---

## Etappe 0: Vorarbeiten

### 0.1 Messbasis festhalten

**Ziel:** Zahlen von heute, gegen die jede Etappe verglichen wird.

- [x] KI-Läufe über viele Seeds je Stufe (leicht, normal, schwer): Einwohner je Stufe, Gold, erste Siedler und Bürger
- [x] Tickzeit, Karrenzahl und Auslastung der Einwohner auf 160² und 512²
- [x] Skript und Ergebnis abgelegt: `tools/measure-ai.py`, `docs/messungen/0-basis.json`

Ergebnis und Auffälligkeiten: [Devlog 078](devlog/078-messbasis-warenketten.md). Vergleichen in jeder Etappe:

```
tools/measure-ai.py --out docs/messungen/<etappe>.json
tools/measure-ai.py --compare docs/messungen/0-basis.json docs/messungen/<etappe>.json
```

### 0.2 Eigener Hausvorrat mit 12 Plätzen, leicht erhöhbar

**Ziel:** Häuser können bis zu 12 Waren führen (reicht bis Stufe 4). Die Regeln bleiben, nur der Speicher ändert sich.

- [x] `kMaxNeeds = 12` in `src/sim/world.h`, daneben `kMaxInputs = 3` für die Zutaten der Betriebe
- [x] **Mehr Plätze:** nur diese eine Zahl ändern. Spielstandformat und `worldHash` bleiben dabei gleich, ältere Stände laden
- [x] Spielstand v11: der Vorrat alter Häuser zieht beim Laden um
- [x] Gemessen: alle 648 Läufe bitgleich zu 0.1, Kosten nicht messbar

Einzelheiten: [Devlog 079](devlog/079-hausvorrat.md).

---

## Etappe 1: Werkzeug

Eigenständige Kette, hängt an keiner Wohnstufe. Sie kommt zuerst, weil die Gebäude ab der Flugdrachen-Kette
Werkzeug kosten. An den Bedürfnissen der Häuser ändert sie nichts.

### 1.1 Eisenvorkommen auf der Karte

**Ziel:** Jede Insel hat am Berg mindestens ein Vorkommen mit 100 Eisenerz.

- [x] Liste der Vorkommen in der Welt: Ort, Ware, Restmenge. Sie gehört in `worldHash` und Spielstand
- [x] Der Kartengenerator setzt sie an den Rand der Bergkette, mit freiem Bauland davor, und mit Abstand zueinander
- [x] Eigener Zufallsstrom: Küsten, Wald, Berge und Flüsse der Karten bleiben genau gleich (`terrainHash`)
- [x] Anzahl und Menge in `islands.json` und `islands_512.json`
- [x] Spielstand v12: dieselbe Funktion setzt die Vorkommen auf alte Karten, nur wo nichts gebaut ist
- [x] Sichtbar am Berg: rostrote Adern und Erzbrocken, aus Spielhöhe erkennbar. Info beim Anklicken: „Eisenerz 100/100“
- [x] Test über viele Seeds und beide Karten: jede Insel hat mindestens eins, und eine Mine findet daneben Platz
- [x] Dörfer und Kontore halten Abstand, sonst läge auf manchen Inseln das einzige Vorkommen im fremden Gebiet

Für 1.3: Die Mine (2×2) steht auf ebenem Grund und berührt die Kachel des Vorkommens mit einer Kante; dafür ist überall
Platz gelassen. Einzelheiten: [Devlog 080](devlog/080-eisenvorkommen.md).

### 1.2 Gebäude freischalten nach Einwohnern

**Ziel:** Eine Kette ist ab einer bestimmten Zahl Einwohner baubar und bleibt es danach für immer.

- [x] `"requires": { "tier": "settler", "residents": 50 }` in `buildings.json`, dieselbe Schreibweise wie bei den
      Ausbaustufen von Kontor und Markthaus
- [x] Gleiche Zählweise wie dort: alle Inseln zusammen, höhere Stufen zählen mit. „Stufe 1“ heißt also alle Einwohner
- [x] Damit es für immer gilt, merkt sich die Sim je Partei und Stufe den **Höchststand** der Einwohner. Das ist neuer
      Zustand: `worldHash` und Spielstand v13. Ändern wir später eine Schwelle, stimmt die Freischaltung trotzdem
- [x] Alte Spielstände: Höchststand = Einwohner beim Laden. Ketten, von denen schon ein Gebäude steht, gelten als
      freigeschaltet
- [x] Die Prüfung sitzt in der Sim (`canPlaceDef`) und gilt damit auch für die KI
- [x] Baumenü: gesperrte Gebäude ausgegraut, mit „ab 50 Siedlern (23/50)“. Meldung, wenn eine Kette frei wird
- [x] In diesem Schritt nur der Mechanismus. Die Werkzeugkette bekommt ihre Bedingung mit ihren Gebäuden (1.3 bis 1.5). Tuch, Räucherfisch, Brot, Tabak und Alkohol folgen in
      Etappe 2 zusammen mit der Einwohnerregel, die späteren Ketten mit ihren Gebäuden, sonst müssten KI-Eröffnung und Demos zweimal angepasst werden
- [x] Tests: 49 reicht nicht, 50 reicht; sinkt die Zahl danach auf 0, bleibt die Kette frei; jede Partei zählt für sich;
      Höchststand übersteht Speichern und Laden

Einzelheiten: [Devlog 081](devlog/081-gebaeude-freischalten.md).

### 1.3 Mine

**Ziel:** Baut ein Vorkommen ab, bis es leer ist.

- [x] Ware `iron_ore`, Gebäude `iron_mine`, nur neben einem Vorkommen baubar; Meldung „braucht ein Eisenvorkommen“
- [x] Neue Art Rohstoffquelle: sie **verbraucht** sich. Jedes geförderte Erz senkt die Restmenge um 1
- [x] Ein Vorkommen gehört der Mine, die zuerst da war; eine zweite daneben geht leer aus
- [x] Leer: Zustand „erschöpft“ mit eigener Meldung, nicht „Rohstoff fehlt“
- [x] Abriss und Neubau setzen die Restmenge nicht zurück. Test: insgesamt kommen genau 100 Erz heraus
- [x] Bauinfo zeigt die Restmenge
- [x] Modell: Stollen mit Holzrahmen im Hang, Gleis und Lore; `spiel`: eine Fledermaus flattert aus dem Stollen
- [x] Dazu: frei ab 50 Siedlern, und die Mine dreht sich selbst mit dem Rücken zum Berg

Einzelheiten: [Devlog 082](devlog/082-eisenmine.md).

### 1.4 Köhlerei

**Ziel:** Kohle aus Wald in der Nähe.

- [x] Ware `coal`, Gebäude `charcoal_burner`, Wald im Radius wie beim Holzfäller, ohne Holz als Zutat
- [x] **Ein Baum versorgt nur einen Betrieb** (festgelegt 2026-12-17, gebaut in 1.5): Holzfäller und Köhlerei konkurrieren um
      den Wald, wer zuerst gebaut hat, nimmt zuerst. Beide voll auszulasten braucht 40 Waldkacheln
- [x] Wald pflanzen muss auch im Umkreis der Köhlerei gehen
- [x] Modell: rauchender Erdmeiler, Holzstapel; `spiel`: der Meiler hustet eine dicke Rauchwolke

Einzelheiten: [Devlog 083](devlog/083-koehlerei.md).

### 1.5 Schmelzerei und Werkzeugschmiede

- [x] Waren `iron_bar`; `tools` gibt es schon
- [x] Gebäude `smelter`: Eisenerz + Kohle → Eisenbarren. Modell: Schachtofen mit Glut und Blasebalg
- [x] Gebäude `toolsmith`: Eisenbarren → Werkzeug. Modell: offene Schmiede mit Amboss; `spiel`: ein Nagel springt weg
- [x] Beide ohne Werkzeug baubar, Test über die Defs: kein Gebäude der Kette kostet Werkzeug
- [x] Die Kette läuft auch über zwei Inseln, Erz und Barren sind verschiffbar
- [x] Dörfer kaufen schon heute Werkzeug. Geprüft: nein. Ein Dorf nimmt erst 40 Stück, danach 1 je
      Minute zu 20 Gold; die Kette kostet 27 Gold Unterhalt je Minute

Einzelheiten: [Devlog 084](devlog/084-schmelzerei-und-werkzeugschmiede.md).

### 1.6 KI und Werkzeugkosten

- [x] Die KI baut die Kette nach der Freischaltung, bevor ihr Werkzeug ausgeht, und reißt eine erschöpfte Mine samt Kette ab
- [x] Für die Köhlerei genug eigenen Wald einplanen: Wald und bepflanzbares Gras zählen, was älteren Betrieben gehört, nicht
- [x] Geklärt, warum die KI in manchen Läufen stecken blieb: nicht der Startplatz, sondern fünf Fehler in der Planung, vor allem
      eigene Felder als Mauer und Häuser, die das Holz fürs Markthaus verbrauchen. 34 → 1 von 648 Läufen
- [x] Werkzeug für ein Kontor zurückhalten (8 Stück), sonst kann sie keine Kolonie gründen
- [x] Werkzeugkosten ab Etappe 3: je 2, dazu 4 Ziegel (Höfe, Sammler) oder 8 (Verarbeiter)
- [x] Messung gegen 0.1 (`docs/messungen/1.6-ki-werkzeug.json`): 60 bis 320 Einwohner mehr, überall mehr Gold

Einzelheiten: [Devlog 085](devlog/085-ki-werkzeug.md).

---

## Etappe 2: Fisch und Brot, Räucherfisch, Filzhüte, Einwohnerregel

### 2.1 Aus Nahrung werden Fisch und Brot

**Ziel:** Die Ware „Nahrung“ verschwindet. Fischereien liefern Fisch, Bäckereien Brot.

- [x] `goods.json`: `food` wird `fish` (das Symbol zeigt schon heute einen Fisch), neu `bread` mit eigenem Symbol
- [x] `buildings.json`: Fischerei → Fisch, Bäckerei → Brot. Die Bäckerei backt nur noch halb so schnell (120 statt 60
      Takte), eine versorgt damit 250 Einwohner. Ändert sich der Brotverbrauch, zieht die Taktzahl mit
- [x] Die Fischerei bringt 2 Fische je Fahrt statt 1. Die Fahrt dauert gleich lang, sonst würde das Boot doppelt so
      schnell rudern (die Animation folgt dem Produktionstakt). Ausgangspuffer 8 statt 4: gleich viel Zeit zum Abholen
- [x] `population.json`: Fisch auf allen Stufen, Brot ab den Siedlern; Startlager 30 Fisch statt 30 Nahrung
- [x] `trade.json`: das Bergdorf verkauft Brot statt Nahrung
- [x] `ai.json`: `belowStock` der Fischer auf Fisch; Getreide, Mühle und Bäckerei erst, wenn Siedler da sind (`fromTier`),
      dafür bis zu 4 Bäckereien statt 2
- [x] Spielstand v14: `food` wird überall zu `fish`, also in Lagern, Karren, Laderäumen, Routen und Aufträgen; die Häuser
      bekommen den Brotplatz leer dazu (letzter Platz, kein Umzug)
- [x] Tests und Szenarien, die „food“ benutzen, umstellen; die Demos haben je Etappe eine Fischerei weniger

Auf warmen Inseln wächst kein Getreide. Wer dort startet, braucht für Brot die zweite Insel, wie heute schon für Tuch.

**Bis 2.4** ist Brot Grundbedürfnis der Siedler und Bürger (festgelegt 2026-12-19): Ohne Bäckerei steigen Siedlerhäuser ab
und wieder auf. Dazu behoben: Die KI baute die Köhlerei für eine Mine, zu der keine Straße führt. Einzelheiten:
[Devlog 086](devlog/086-fisch-und-brot.md).

### 2.2 Räucherei

**Ziel:** Fisch + Holz → Räucherfisch.

- [x] Ware `smoked_fish`, Gebäude `smokehouse`, frei ab 50 Einwohnern der Stufe 1; steht frei, nicht an der Küste (E2)
- [x] Häuser und Räucherei teilen sich den Fisch **ohne Vorrang** (entschieden 2026-12-19): Man muss genug Überschuss fangen.
      Test: mit Überschuss bleiben die Häuser satt, und die Räucherei arbeitet. Mit knappem Überschuss (10 Fang gegen 9,25
      Bedarf) fehlte den Häusern ein Drittel der Zeit kurz Fisch
- [x] Modell: Blockhaus mit Räucherkammer, Fische an der Stange, Rauch; `spiel`: eine Möwe stiehlt einen Fisch

Bis 2.4 braucht niemand Räucherfisch. Einzelheiten: [Devlog 087](devlog/087-raeucherei.md).

### 2.3 Alpakafarm und Hutmacher

**Ziel:** Alpakawolle → Filzhut.

**Entschieden (2026-12-19):** Filzhüte werden aus **Alpakawolle** gemacht, nicht aus der Wolle der Schafe. Die Alpakafarm ist
ein eigener Hof mit eigenen Weiden und geht auf jeder Insel. Weber und Hutmacher teilen sich also nichts. Grund: An derselben
Schaffarm hätte bei knapper Wolle der Karren gewonnen, dessen Prüftakt zuerst kommt, und der andere Betrieb wäre leer ausgegangen.

- [x] Waren `alpaca_wool` und `felt_hat`, Gebäude `farm_alpaca`, `alpaca_pasture` und `hatter`, alle frei ab 50 Siedlern
- [x] Die Alpakaweide gehört nur zur Alpakafarm; Test: eine Weide an einer anderen Farm geht nicht, ein fremdes Feld zählt nicht
- [x] Modell Hutmacher: Werkstatt mit großem Hut als Ladenschild; `spiel`: ein Hut fliegt weg und kommt zurück
- [x] Modell Alpakafarm: Steinhütte mit Pferch und drei Alpakas; `spiel`: ein Alpaka spuckt den Hirten an

Bis 2.4 braucht niemand Filzhüte. Einzelheiten: [Devlog 088](devlog/088-alpakas-und-filzhuete.md).

### 2.4 Neue Einwohnerregel

**Ziel:** Jede vorrätige Ware hebt die Grenze des Hauses, die letzte Ware löst den Aufstieg aus.

Zusammen mit 2.6 gebaut (entschieden 2026-12-19): Ohne Räucherei und Alpakakette wäre die KI bei Pionieren stecken geblieben.

- [x] `population.json`: **eine** Liste für alle Stufen. Je Eintrag: Ware(n), ab welcher Stufe, Einwohner, Verbrauch,
      Aufstiegsware von Stufe, freiwillig. Die Position in der Liste ist der Platz im Hausvorrat und bleibt beim
      Aufstieg gleich. Die alten Plätze bleiben (Fisch, Tuch, Alkohol/Tabak, Brot), Räucherfisch und Filzhüte kommen dahinter
- [x] `sim::residentCap(Haus)`: Summe der vorrätigen Waren der Stufe, mit und ohne Zusatzwaren
- [x] Zuzug bis zur Grenze, Auszug bis zur Grenze, **nicht** mehr bis 0. Steuerregeln bleiben. Ein neues Haus füllt sich mit
      der ersten Ware
- [x] Aufstieg: Einwohner mindestens am Maximum der Stufe, alle Grundwaren und die Aufstiegsware vorrätig, `advanceTicks` wie heute
- [x] Abstieg nach E1
- [x] Kurze Lücken flackern nicht: Der Zeitgeber merkt sich die Richtung und beginnt bei einem Wechsel neu. Test dafür
- [x] Warenverteilung (Devlog 043): Aufstiegswaren bleiben ungeteilt, aber nur für Häuser, deren Aufstiegsware sie sind
- [x] Tuchkette (Schaffarm, Weide, Weberei) erst ab 20 Einwohnern der Stufe 1
- [x] Brot erst ab 20, Alkohol ab 50, Tabak ab 100 Einwohnern der Stufe 2 (Filzhüte ab 50 seit 2.3)
- [x] Träger nach Einwohnern: 1 + Einwohner / 10. Einer, der zu viel ist, geht erst, wenn er leer zu Hause steht
- [x] Zwei Träger desselben Hauses holen nicht dieselbe fehlende Ware doppelt. Wege gemessen (`--walkers`): weniger unterwegs
      als vorher
- [x] Laden prüft: die Summe je Stufe ergibt genau `maxResidents`
- [x] `bis_buerger.json`, Demos und Referenz-Hashes angepasst. Die Zeitleisten bauen jetzt mit `ensure`-Schritten: Summen, gesetzt,
      sobald sie frei und bezahlbar sind. Feste Takte verloren ein Gebäude, das zu seinem Takt noch gesperrt war

**Zwischenstand bis Etappe 3,** damit Stufe 3 erreichbar bleibt: „Alkohol oder Tabak“ löst weiter den Aufstieg zum
Bürger aus und bringt dort +10. Stufe 1 und 2 stehen schon mit den endgültigen Werten.

**Tests:** 5 → 8 → Aufstieg auf Stufe 1; jede Ware einzeln weg und wieder da; Abstieg und Wiederaufstieg; ein älterer Stand
mit Bürgern; gleicher Lauf mit und ohne Sim-Thread. Einzelheiten: [Devlog 089](devlog/089-einwohnerregel.md).

### 2.5 Anzeige

- [x] Haus-Info: je Ware Symbol, Vorrat und „+3 Einwohner“; Zeile „13 von 15 Einwohnern · es fehlt: Filzhüte“; Aufstiegsware
      eigens benannt („für den Aufstieg zu Siedler“); freiwillige Waren mit „(freiwillig)“ gekennzeichnet
- [x] Bauinfo des Hauses: was jede Stufe neu braucht und womit sie aufsteigt
- [x] Warnung, wenn ein Abstieg droht, und warum: Zeile mit Sekunden und Grund in der Haus-Info, eine Meldung bei halber
      Abstiegszeit. Das Warnschild über dem Haus steht nur noch, wenn es Leute verliert (entschieden 2026-12-19)
- [x] Passt die Liste bei 10 Waren noch ins Feld? Das volle Bürgerhaus mit 6 Waren endet bei 1600×1000 auf halber Höhe der
      Seitenleiste; 4 Waren mehr sind 4 Zeilen (~100 px), das passt. Bei kleineren Fenstern scrollt die Leiste

### 2.6 KI und Balance

- [x] Regeln für Räucherei, Alpakafarm (mit Weiden) und Hutmacher; mehr Fischer (bis 8) und Holzfäller (2, dann je 4 Häuser
      einer, bis 6). Holz war der Engpass: Die Räucherei braucht es auch
- [x] Küstenplätze reichen: Die normale KI hat nach 90 Minuten 8 Fischereien und Fisch im Überfluss (über 300 im Lager)
- [x] Eröffnung: Die KI baut Häuser zu 5 Einwohnern weiter, bis Tuch frei ist, und wartet nicht auf die Sperre
- [x] `perHouses` gegen die Tabelle „reicht für“ geprüft: Räucherei je 10 Häuser (höchstens 5), Alpakafarm und Hutmacher je 20
      (höchstens 3). Mehr Alpakafarmen nahmen der Köhlerei den Wald, die Werkzeugkette kam nicht mehr
- [x] Steuern und Kolonie richten sich nach der Grenze der Häuser statt nach dem Maximum der Stufe
- [x] Messung gegen 2.1 (`docs/messungen/2.6-einwohnerregel.json`): früh langsamer (erster Siedler nach 12–15 statt 5–6 Minuten),
      dafür Bürger nach 33–37 statt 43–47 Minuten und doppelt so viele, mehr Gold bei normal und schwer. Leicht < normal <
      schwer beim Gold und bei den Bürgern; Abstiege fast weg. Warme Inseln bleiben unter 2.1, sie brauchen Tuch und Brot von
      der zweiten Insel

---

## Etappe 3: Flugdrachen

### 3.1 Warme Inseln: Färberdistel

**Ziel:** Ein Rohstoff, den es nur auf den warmen Inseln gibt.

- [x] Ware `safflower` (Färberdistel) mit `fertility`
- [x] `islands.json` und `islands_512.json`: die warmen Inseln (Tabak und Zuckerrohr) bekommen sie
- [x] Färberdistelhof mit Feld nach dem Muster der Tabakfarm, frei ab 100 Siedlern. Modell: Trockenhof mit offenem
      Schuppen, Blüten auf Tüchern; ein Windstoß wirbelt Blüten auf, der Mann jagt ihnen nach. Feld mit orange-gelben
      Köpfen und einer Hummel
- [x] Hauptmenü und Inselinfo zeigen die neue Fruchtbarkeit (ohne Codeänderung, beide lesen die Defs)
- [x] Spielstand v15: warme Inseln alter Stände bekommen die Fruchtbarkeit
- [x] Test: auf jeder Karte hat mindestens eine Insel Färberdisteln, und das Schiff des Spielers erreicht sie
- [x] Dabei gefunden und behoben: Auf der 512er-Karte stand bei einem von 20 Seeds das Startkontor an einem Binnensee, das
      Schiff kam nirgendwohin. Kontor und Anleger wählen jetzt Küste am offenen Meer zuerst ([Devlog 091](devlog/091-faerberdistel.md))

### 3.2 Papiermühle

**Ziel:** Holz → Papier, nur am Fluss.

- [x] Gebäude `paper_mill`: grenzt an einen Fluss (`river`, sonst „braucht einen Fluss“), Flusskacheln im Radius 2 als
      Rohstoffquelle (4 = 100 %), 1 Holz → 1 Papier in 200 Ticks, frei ab 100 Siedlern. Dreht sich selbst zum Fluss
- [x] Rohstoffquelle **und** Zutat zugleich gab es noch nie. Die Sim konnte es schon (erst Effizienz, dann Eingang); Bauinfo,
      Geist und Panel nennen Fluss-Tiles. Die KI baut die Mühle erst ab 3.7, ihre Platzsuche prüft `canPlace` und damit den Fluss
- [x] Vorher prüfen: Auf beiden Karten hat über je 20 Seeds jede Insel einen Platz mit 100 % (am knappsten Ostwacht mit 4
      möglichen Ursprüngen)
- [x] Meldung beim Bauen: „braucht einen Fluss“
- [x] Modell mit Wasserrad und Stampfwerk, die sich beim Arbeiten drehen und stampfen; `spiel`: Der Papiermacher wirft einen
      Papierflieger, der eine Schleife fliegt, und fängt ihn wieder (entschieden 2026-12-19)
- [x] Nachgezogen: Werkzeug- und Ziegelkosten aus 1.6 auch für den Färberdistelhof (2 Werkzeug, 4 Ziegel)
- [x] Dabei behoben: Das Panel nannte überzählige Kacheln „an älteren Betrieben“ ([Devlog 092](devlog/092-papiermuehle.md))

### 3.3 Färberei

**Ziel:** Tuch + Färberdistel → gefärbtes Tuch.

- [x] Ware `dyed_cloth` (im Spiel „Gefärbter Stoff“, weil Tuch dort „Stoff“ heißt), Gebäude `dye_works`: 1 + 1 → 1 in
      200 Ticks, frei ab 100 Siedlern, auf jeder Insel, 2 Werkzeug und 8 Ziegel
- [x] Tuch ist zugleich Bedürfnis und Zutat. Entschieden (2026-12-19): kein Vorrang für die Häuser, wie bei der Räucherei.
      Test: mit genug Webereien bleiben die Häuser versorgt (keinen Tick ohne Stoff) und die Färberei schafft 44 von 45 Zyklen.
      In der Demo mit nur einer Weberei kostet sie 6 Bürger
- [x] Beide Wege gehen (Test): Färberdistel im Lager einer kalten Insel mit Weberei, Stoff im Lager einer warmen Insel mit
      Färberdistelhof
- [x] Modell: Bottiche in Rot, Orange und Gelb, Haspel über dem roten, bunte Tuchbahnen; `spiel`: eine weiße Katze fällt in
      den roten Bottich und springt rot wieder heraus (entschieden 2026-12-19) ([Devlog 093](devlog/093-faerberei.md))

### 3.4 Drachenmacher

**Ziel:** Papier + gefärbtes Tuch → Flugdrachen.

- [x] Ware `kite` (Preis 100), Gebäude `kite_maker`: 1 Papier + 1 gefärbter Stoff → 1 Flugdrachen in 240 Ticks, frei ab 100
      Siedlern, auf jeder Insel, 2 Werkzeug und 8 Ziegel. Noch ohne Abnehmer, die Häuser brauchen ihn ab 3.5
- [x] Test: die ganze Kette auf einer Insel (Weberei, Färberei, Papiermühle am Fluss, Drachenmacher) schafft 35 von 37 Zyklen
      in 15 Minuten, kein Drachen geht verloren; Zutaten aus dem Lager gehen auch
- [x] Modell: ein Rauten-Drache in Rot und Orange mit gelben Schleifen fliegt an einer Schnur vom First; `spiel`: er wiegt sich
      und dreht einen Looping. Arbeit: der Drachenmacher bespannt und bemalt ein Gestell (entschieden 2026-12-19)
      ([Devlog 094](devlog/094-drachenmacher.md))
- [x] Dabei: neues Feld `"marker"` in `models.json`, damit das Statussymbol über dem Dach bleibt statt über dem Drachen

### 3.5 Bedürfnisse umstellen

Entschieden (2026-12-19): 3.5 kommt allein, die KI lernt die Drachenkette danach (jetzt Schritt 3.7) und bleibt bis dahin bei Siedlern. Alte
Spielstände bekommen die Version 16 und einmal eine Meldung.

- [x] Flugdrachen lösen den Aufstieg zum Bürger aus
- [x] Tabak und Alkohol einzeln und freiwillig, +2 je Ware. Sie zählen nicht für Aufstieg und Abstieg; eine fehlende
      Zusatzware steht in der Haus-Info grau, nicht gelb
- [x] Neue Rezepte: die Brennerei braucht auch Kohle (2 Zuckerrohr + 1 Kohle → 2 Alkohol in 480 Ticks), die Tabakfarm auch
      Papier (1 Papier → 2 Tabak in 600 Ticks). Mit dem neuen Verbrauch von je 0,010 versorgt eine Tabakfarm 200, eine
      Brennerei 250 Einwohner
- [x] Erst hier umgestellt, nicht früher: bis dahin lösten Alkohol oder Tabak den Aufstieg aus
- [x] Die Tabakfarm ist der erste Hof mit Zutat: Karren und Eingangspuffer bekommt sie von selbst, weil sie damit ein
      Verarbeiter ist. Kein Sim-Code war nötig
- [x] Beides geht auf der warmen Insel allein (Wald für Kohle, Fluss für Papier) oder per Schiff (Tests)
- [x] Alte Spielstände (v16, ohne Datenänderung): stehende Brennereien und Tabakfarmen warten auf die neue Zutat, die Tabakfarm
      bekommt beim Laden ihren Karren, Bürger schrumpfen auf 15 bis 19. Der Spieler bekommt einmal eine Meldung
- [x] Dabei: Die Migration schiebt das Zuckerrohr der Brennerei auf seinen neuen Eingangsplatz (Platz 0 ist jetzt Kohle). Lange
      Meldungen stehen unter der oberen Leiste statt abgeschnitten darin
- [x] Test über die Defs: wenn eine Kette frei wird, sind auch die Betriebe für alle ihre Zutaten frei
- [x] Zwischenstand aus 2.4 zurückgenommen
- [x] Übergang für Stufe 3 bis Etappe 4: Flugdrachen zählen dort +10 (statt +4), damit 25 erreichbar bleibt
- [x] Test: auf einer kalten Heimatinsel wird ein Siedlerhaus ohne Seefahrt mit 15 voll, steigt aber nicht auf
- [x] `demo.json` und `demo_512.json` bauen die ganze Drachenkette, erster Bürger nach 35 und 41 Minuten (vorher 30)
- [x] KI, nur das Nötige: Köhlerei zur Brennerei in der Kolonie, keine Tabakfarm ohne Papier. Sie erreicht bis 3.7 keine
      Bürger ([Devlog 095](devlog/095-beduerfnisse.md))

### 3.6 Zigarrenmacher

Entschieden (2026-12-19): Die Tabakfarm liefert nur den Rohstoff. Er fährt per Schiff zur Hauptinsel und wird dort mit Papier zu
Zigarren. Eigener Schritt vor der KI; das Dorf verkauft Zigarren; die verspielte Animation sind Rauchringe.

- [x] Ware `cigars` (Zigarren, Preis 40). Tabak bleibt mit seiner Fruchtbarkeit und ist Rohstoff (Preis 15 statt 35)
- [x] Tabakfarm wie vor 3.5: 1 Tabak in 190 Ticks, ohne Zutat und ohne Karren
- [x] Gebäude `cigar_maker`: 2 Tabak + 1 Papier → 2 Zigarren in 600 Ticks, frei ab 100 Siedlern, auf jeder Insel, 2 Werkzeug und
      8 Ziegel. Der Papierbedarf ist derselbe wie in 3.5 (1 je Minute für 200 Einwohner)
- [x] Die Häuser wollen Zigarren statt Tabak, auf demselben Platz 7 und weiter freiwillig mit +2
- [x] Das Dorf auf Südgold verkauft Zigarren statt Tabak
- [x] Spielstand v17: Die Karren stehender Tabakfarmen entfallen (mit ihrer Reservierung bei der Papiermühle), Papier in ihrem
      Eingang verfällt. Was in Platz 7 eines Hauses lag, zählt als Zigarren. Die Meldung beim Laden nennt die Zigarren
- [x] Tests: Rezept, warme Insel allein (13 von 15 Zyklen in 15 Minuten, kein Blatt geht verloren), Tabak per Schiff auf der
      kalten Insel, alter Stand
- [x] Modell: Laden mit gestreifter Markise und Auslage, Trockengestell mit Tabakblättern von grün bis braun, der Zigarrenmacher
      mit Strohhut am Rolltisch, eine große Holzzigarre als Schild. `spiel`: Die Spitze seiner Zigarre glüht auf, er pafft drei
      Rauchringe, der dritte fliegt durch den ersten ([Devlog 096](devlog/096-zigarrenmacher.md))
- [x] KI: keine Regeln. Tabakfarm und Zigarrenmacher lernt sie in 3.7

### 3.7 KI segelt für Rohstoffe

Entschieden (2026-12-19):
- Die Route versorgt die Kolonie mit dem Baumaterial, das ihren fälligen Bauten fehlt. Die Gründungsladung bleibt.
- Die KI baut so viele Drachenketten, wie die Insel trägt. Flussplätze, Werkzeug, Ziegel und Land deckeln, keine feste Obergrenze.
- Tabak fährt als Rohstoff heim wie die Färberdistel, der Zigarrenmacher steht daheim. Die Brennerei bleibt in der Kolonie.
- Die warme Heimat bekommt dasselbe Ziel wie die kalte. Abnahme: Bürger in mindestens 80 % der Läufe.
- Die Demo zeigt Zigarren.

- [x] Fehlende Ware bis zum Rohstoff zurückverfolgen, aus den Regeln abgeleitet (`aiImports`): Flugdrachen → gefärbtes Tuch →
      Färberdistel, Zigarren → Tabak; Alkohol fährt fertig; bei warmer Heimat Stoff und Brot
- [x] Die Kette wird beim Freischalten gebaut, nicht erst mit der Kolonie (`forGood` zählt die Inseln mit, die die Partei noch
      besiedeln kann). Sonst ist die Insel voll und das Werkzeug verbaut
- [x] Die KI rechnet ihre Route jede Runde neu (`aiRoute`): heim die Importe, hinaus Werkzeug, Ziegel und Holz für die fälligen
      Bauten und den nächsten Hub-Ausbau; die Heimat geht vor. Halt 0 ist die Heimat, das Schiff dreht nie um
- [x] Freiwillige Waren lösen keine Kolonie aus, fahren aber mit, wenn sie da sind
- [x] Freigehaltene Plätze je Gebäude: Papiermühle am Fluss, erste Betriebe der Kette bei der Mühle, Schmelzerei und Schmiede bei
      der Mine, ein Hof mit seinen Feldern
- [x] Regeln, die nur auf Material warten, halten weder die Heimat noch die Häuser auf; Ausbauten lassen ihr Material liegen
- [x] Werkzeug: Vorrat für Kolonie und Kette, Werkzeugkette ab 17 statt 10 (leicht bleibt bei 10), zwei Steinmetze mit
      brauchbarem Platz
- [x] Markthäuser auch bei knappem Land (`minFree`) und einen Schritt auf den Bauplatz von Mine oder Mühle zu
- [x] Leicht segelt nicht und handelt nicht, bleibt auf kalten Inseln also bei Siedlern; gegen 3.6 kaum verändert (−3 ±14
      Einwohner nach 90 Minuten, 3 bis 4 % weniger Gold), aber nicht hashgleich wie geplant
- [x] Warme Heimat: Getreide- und Tuchkette `where: any`, die Kolonie zählt die Häuser der Heimat. 564 und 629 Einwohner statt
      368 und 393, Bürger in 67 % (normal) und 84 % (schwer) der Läufe. **Ziel 80 % bei normal verfehlt:** Dort fehlt meist die
      Werkzeugkette, weil sie spät frei wird
- [x] Messung gegen 3.6 und 2.6 (`docs/messungen/3.7-ki-rohstoffe.json`): Bürger auf kalter Heimat in 91 und 89 % der Läufe, auf
      der großen Karte in 91 %, erster Bürger nach 46 bis 58 Minuten (2.6 mit Alkohol: 34). Normal liegt beim Gold über leicht,
      bei den Einwohnern nur auf der großen Karte
- [x] Demo: Tabakfarm in der Kolonie, Tabak auf der Route, Zigarrenmacher und ein achter Holzfäller daheim, alles nach dem ersten
      Bürger ([Devlog 097](devlog/097-ki-segelt-fuer-rohstoffe.md))

### 3.8 Baumenü

- [x] Angesehen bei 1600×1000 und bei 1280×720 mit 150 % Schrift: Bei 1600×1000 lagen Verarbeitung, Drehen und Abriss unter der
      Kante, bei 720 px sah man fünf Gebäude
- [x] Statt nach Wohnstufe (13 Pioniere gegen 21 Siedler) drei Unterreiter: Infrastruktur mit Wohnen, Rohstoffe, Verarbeitung
      (`"menu"` in `buildings.json`). Die Tasten 1–9 wählen in der offenen Gruppe
- [x] Felder und Weiden sind nicht mehr im Raster: Nach einem Hof ist sein Feld gewählt, später bietet es die Info des Hofs an
- [x] Aktionen fest unten, nur das Raster scrollt; die Minimap nimmt höchstens ein Viertel der Fensterhöhe
      ([Devlog 098](devlog/098-baumenue.md))

---

## Etappe 4: Sorbet und Edelpilze

### 4.1 Eiswerk, Eiskeller, schmelzendes Eis

**Ziel:** Eis vom Berg, das ohne Kühlung verloren geht.

- [ ] Gebäude `ice_works`: Bergkacheln im Radius, wie der Steinmetz
- [ ] Ware mit Feld `"melts"` in `goods.json` (Anteil je Minute). Die Regel steht in den Daten, nicht beim Eis
- [ ] Schmelzen im Lager je Insel und Partei in festem Takt, mit ganzen Zahlen und Restspeicher (Spielstand v18)
- [ ] Gebäude `ice_cellar`: schützt eine feste Menge der Insel
- [ ] Schmelzen im Laderaum der Schiffe
- [ ] Anzeige: Verlust je Minute im Lager, Warnung ohne Keller
- [ ] Tests zur Warenerhaltung kennen Schmelzverlust als eigenen Posten

### 4.2 Zuckerpresse und Sorbetmacher

- [ ] Gebäude `sugar_press` (Zuckerrohr → Sirup) und `sorbet_maker` (Eis + Sirup → Sorbet)
- [ ] Beide Wege müssen gehen: Sirup zum Eis oder Eis zum Zucker
- [ ] Brennerei und Presse teilen sich das Zuckerrohr

### 4.3 Pilzwald in der Sim

**Ziel:** Bewuchs wächst langsam auf Waldkacheln und kommt nach einer Rodung wieder, solange genug Wald da ist.

- [ ] Bewuchs je Kachel als eigene Schicht (`Tile` ist mit 8 Byte voll): 25 KB auf 160², 262 KB auf 512²
- [ ] Wachstum reihum, je Tick nur ein kleiner Teil der Kacheln, ohne Zufall oder mit dem eigenen RNG
- [ ] Regeln in den Defs: Wachstumszeit, wie viel Wald im Umkreis „genug“ ist, Bremse durch Holzfäller und Köhlerei (E8, E12)
- [ ] Rodung setzt die Kachel auf 0; neu gepflanzter Wald fängt bei 0 an; die übrigen Kacheln wachsen weiter
- [ ] Spielstand v19, platzsparend gespeichert wie die Straßen; alte Stände und neue Karten starten mit etwas Bewuchs
- [ ] Tests: Wachstum, Rodung und Rückkehr, zu wenig Wald, Holzfäller daneben, gleicher Hash mit und ohne Threads
- [ ] Tickzeit und Snapshot-Kosten auf 512² messen

### 4.4 Pilzsammler und sichtbarer Bewuchs

- [ ] Gebäude `mushroom_hut`: zählt reife Pilzkacheln im Radius. Das ist eine neue Art Rohstoffquelle neben Gelände und
      Feldern
- [ ] Ernten verbraucht nichts (Vorschlag), die Zahl der reifen Kacheln bestimmt das Tempo
- [ ] Wald pflanzen muss auch im Umkreis des Pilzsammlers erlaubt sein
- [ ] Gelände: Pilze in zwei bis drei Stufen, dichter und größer als die heutigen. Der Chunk baut sich nur neu, wenn eine
      Kachel die Stufe wechselt, nicht bei jedem Wachstum
- [ ] Sammler geht zu einer Pilzkachel und zurück, wie der Holzfäller (`workers.h`)

### 4.5 Bedürfnisse umstellen

- [ ] Sorbet +3 und Edelpilze +3 auf Stufe 3, Flugdrachen zurück auf +4
- [ ] Warenverteilung und Wege der Einwohner mit vollen Bürgerhäusern messen (Stolperstelle 6)

### 4.6 KI für Stufe 3

- [ ] Regeln für Eis, Sorbet und Pilze; Eiskeller vor dem zweiten Eiswerk
- [ ] Wald für Pilze freihalten (`keepForest` kennt heute nur Holzfäller)
- [ ] Laderaum ist mit vier Waren voll: Rangfolge, freiwillige Waren zuletzt, oder ein zweites Schiff

---

## Etappe 5: Abschluss

### 5.1 Gesamtbalance, Szenarien, README, Release

- [ ] Eine Partie von Hand vom Start bis zu vollen Bürgerhäusern
- [ ] KI über viele Seeds gegen 0.1, alle drei Stufen, beide Karten
- [ ] Steuern und Unterhalt: trägt sich eine Stadt auf jeder Stufe?
- [ ] Demo-Szenarien zeigen die neuen Ketten, README mit neuem Bild
- [ ] Release nach [RELEASE.md](../RELEASE.md), Tag nur auf Ansage

## Nicht in diesem Plan

Stufe 4, Feuerwerk mit Festen, Heißluftballon, weitere Erze außer Eisen, verschmutzte Flüsse, Algen und Glas (kämen mit den
Schneekugeln der Stufe 4). Platz ist vorgesehen: 12 Plätze im Hausvorrat, vier Stufen, und nach diesem Plan sind 25
von 32 Waren belegt.
