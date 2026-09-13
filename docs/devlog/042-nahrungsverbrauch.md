# 042 — Nahrungsverbrauch auf das Anno-1602-Verhältnis

**Auftrag (2026-09-13):** „wir müssen den nahrungsverbrauch pro wohnhaus/einwohner anpassen, dieser ist
noch viel zu hoch. als basiswert soll der von anno 1602 genommen werden, suche mal wie dort das
verhältnis war."

## Was Anno 1602 ansetzt

Die Verbrauchstabelle stammt von *Charlie* (anno-zone.de, Original offline), überliefert in Tim
Howgegos Anno-1602-FAQ, und ist über drei unabhängige Messreihen gegengeprüft (Guardian +1,1 %,
WGaryB −1,8 %, Regenbogen im AnnoZone-Forum verhältnisgleich):

> **0,95 t Nahrung je 80 Einwohner je Zyklus — flach über alle fünf Stufen, steuerunabhängig.**
> = 0,011875 t/Einwohner/Minute → 1 t/min ernährt 84 Einwohner.

Die Zahlen sind in sich konsistent: die Versorgungsliste der Community (Fischerhütte 63 Einwohner,
Jagdhütte 168, Metzger 202, Rinder-Kombinat 193, Bäckerei 252) ist exakt `Produktionsrate ÷ 0,011875`.
Das gilt auch für Nicht-Nahrung — Weberei 3,45 ÷ (0,55/80) = 501, Liste: 501.

Nicht-Nahrung je 80 Einwohner und Zyklus: Tuch 0,45 (Siedler) / 0,50 (Bürger), Alkohol 0,35 / 0,45.
Pioniere brauchen Tuch und Alkohol nur **einmalig zum Aufstieg**, nicht laufend. Einwohner je Haus
dort: 2 / 6 / 15 / 25 / 40.

Quellen: [Population per Industry](https://anno-capsu.netlify.app/1602/population_per_industry.html),
[Production Efficiency](https://anno-capsu.netlify.app/1602/production_efficiency.html),
[AnnoZone-Forum „Produktions-Listen" (Regenbogen, 2007)](https://www.annozone.de/forum/thread/4689-produktions-listen/).

## Übernommen wird das Verhältnis, nicht die Absolutzahl

Unsere Produktionsraten sind anders skaliert (Fischer 2,5/min statt 0,75) und in
[Devlog 014](014-m9-polish-balancing.md) auf den Karren-Durchsatz getrimmt — die bleiben unangetastet.
Übernommen ist Annos **Relation**: ein Fischer soll rund 63 Einwohner tragen.

`2,5 ÷ 63 = 0,0397` ⇒ **0,04 Nahrung je Einwohner und Minute, flach über alle Stufen.**

Gegenprobe: 100 Bürger brauchen 4 Nahrung/min = 1,6 Fischer. In Anno 1602 brauchen 100 Bürger
`100/63` = 1,6 Fischerhütten. Identisch. Die Getreidekette trägt 300 (Anno: 252).

Flach ist kein Sparen an der Staffelung, sondern die Mechanik von Anno 1602: der Aufstiegsdruck kommt
dort über **zusätzliche Warenarten**, nicht über mehr Nahrung pro Kopf. Unsere wachsenden
`maxResidents` (8 → 15 → 25) erzeugen den Mehrverbrauch je Haus von allein.

| Stufe | max EW | Nahrung | Stoff | Alkohol/Tabak | Waren/min (volles Haus) |
|---|---|---|---|---|---|
| Pioniere | 8 | 0,12 → **0,040** | 0,02 → **0,008** *(forAdvance)* | – | 1,12 → **0,38** |
| Siedler | 15 | 0,15 → **0,040** | 0,05 → **0,019** | 0,03 → **0,015** *(forAdvance)* | 3,45 → **1,11** |
| Bürger | 25 | 0,20 → **0,040** | 0,08 → **0,021** | 0,05 → **0,019** | 8,25 → **2,00** |

Die Sekundärgüter sind mit demselben Faktor auf Annos Verhältnis gezogen (`0,04 / 0,011875 = 3,3684`):
Tuch ≈ 0,53 × Nahrung, Alkohol ≈ 0,47 × Nahrung. Pionier-Tuch 0,008 heißt: ein volles Pionierhaus
verbraucht 1 Stoff alle 15,6 Minuten, `advanceTicks` sind 1,5 — **eine** Lieferung reicht bis zum
Aufstieg. Das ist Annos „einmalig 1 Einheit" im vorhandenen `forAdvance`-Mechanismus, ohne neue Mechanik.

## Hundertstel reichten nicht mehr

`data/defs.cpp` lud `perResidentPerMinute × 100`, die Raten waren also auf 0,01 gerastert. 0,019 /
0,021 / 0,015 / 0,008 kollabieren darauf zu 0,01–0,02 — Siedler und Bürger wären bei den
Sekundärgütern ununterscheidbar, Siedler-Alkohol läge 33 % zu hoch. Also **Tausendstel**:
`rateH` → `rateM`, `kNeedScale` 100 · 600 → 1000 · 600 = 600 000, Loader × 1000.

Die Umstellung ist erwartungstreu, weil Skala und Raten gemeinsam ×10 gehen: in `makeTestPop` wurde
aus 25 eine 250, und **alle** Tick-Erwartungen der Bevölkerungstests blieben Zeichen für Zeichen
stehen. Überlauf ist unkritischer als vorher — `residents × rateM` erreicht höchstens 25 × 40 = 1000
je Tick gegen 600 000 (vorher 500 gegen 60 000). Der JSON-Feldname und seine Einheit ändern sich nicht,
`ui/info_model.cpp` liest die Defs dynamisch, kein HUD-Text war anzufassen.

**Keine Save-Migration.** `needAcc` wird roh persistiert und liegt in v9-Ständen auf der 60000er-Skala.
Ein `migrate9to10` wäre formal sauber, kostet aber eine Save-Version **und vier gepinnte
Fixture-Hashes** (die prüfen den `worldHash` direkt nach `loadGame`, vor jedem `step`). Der Nutzen
dagegen: ein Altstand-Haus beginnt seinen laufenden Verbrauchszyklus einmalig neu — höchstens eine
Spielminute, selbstheilend, im Spiel unsichtbar, kein ungültiger Zustand (60 000 < 600 000, der Deckel
korrigiert von allein). Das Verhältnis stimmt nicht, also nicht migriert.

## Messung (Demo, 160er-Karte, 30 Spielminuten)

Der Befund vor der Änderung war nicht der erwartete: **Nahrung war beim Menschen gar nicht der
Engpass** (Lager stabil 80 von 100), sondern **Stoff**. Der fiel auf 0, ein Bürgerhaus stieg ab.
Beide Seiten hingen an derselben Ursache — ein volles Bürgerhaus zog 8,25 Waren/min durch einen
einzigen Einwohner-Karren mit Kapazität 4.

| | alt | neu |
|---|---|---|
| Mensch: Häuser | 1 Siedler (0 versorgt) + 3 Bürger | **4 Bürger, alle 4 versorgt** |
| Mensch: Einwohner | 89, mit Abstieg | **100** |
| Mensch: Gold / Steuern je min | 8657 / +342 | 8830 / **+400** |
| Insel 1: Nahrung | 80 | 99 |
| Insel 1: **Stoff** | **0** | **99** |
| Insel 1: Tabak / Alkohol | 26 / 3 | 62 / 25 |
| Insel 3 (KI): Nahrung | 26 | 98 |
| Einwohner gesamt (alle Parteien) | 16 / 194 / 75 = **285** | 29 / 261 / 100 = **390** |
| Gold je min gesamt | +754,4 | **+1130,2** |
| Häuser gesamt | 25 | 32 |
| Fischer gesamt | 10 | 9 |
| Bäckerei-Status | 2 Aktiv, 1 „Rohstoff fehlt" | **3 „Lager voll"** |

Ohne KI dasselbe Bild: 1 Siedlerhaus (15 Einwohner, unversorgt) + 3 Bürgerhäuser → 4 versorgte
Bürgerhäuser mit 100 Einwohnern, Stoff 2 → 100.

„Lager voll" bei Bäckerei und Fischer ist der eigentliche Beleg: die Produktion steht, weil das Lager
voll ist, nicht weil jemand hungert. `firstCitizenTick` bleibt bei 5751 / 5753 — der erste Aufstieg
war nie nahrungslimitiert.

## Stolpersteine

**Die KI-Regel `belowStock food 60` ist jetzt inert.** Sie ist die einzige, die Fischer von 2 auf bis
zu 6 hochzieht, und der Inselvorrat der KI geht von 26 auf 98 — die Schwelle wird nie mehr
unterschritten. Absenken hilft nicht: die Getreidekette (`farm_grain perHouses 5`, `mill`/`bakery`
perHouses 8) wächst mit der Hauszahl mit und trägt die Nahrung allein. Die Regel bleibt deshalb
unverändert stehen; die Ursache ist strukturell, nicht die Zahl. Der offene M20-Punkt „Nahrung wird
bei Bürgern knapp" ist damit erledigt. Was stattdessen auffällt: die KI staut Getreide (75) und Mehl
(66) — die `perHouses`-Zahlen der Kette sind für den alten Bedarf gesetzt und wären ein eigener Schritt.

**Die dichtere Siedlung kostete die schwere KI ihre Kettenabstände.** `chainRadii [5, 10]` suchte einen
Platz dicht am Partner, dann im Karrenradius, dann im ganzen Baugebiet. Mit mehr Häusern sind 5 und 10
voll, der Sprung ging direkt auf das Baugebiet: mittlerer Abstand 3,22 → **3,56** Tiles, direkte Wege
9/9 → 8/9, und damit fiel das Abnahmekriterium aus [Devlog 037](037-ki-produktionsketten.md)
(„schwer steht dichter als leicht") zum ersten Mal um. Bemerkenswert: mit **nur** der Nahrungssenkung
war es deutlich schlimmer (4,44) — die Sekundärgüter mitzuziehen hat den Großteil selbst repariert.
Der Rest ist eine gestufte Suche: `chainRadii [5, 8, 12]` ⇒ **3,11** Tiles, besser als vor der
Änderung, leicht unverändert bei 3,33. Datenwert in `ai.json`, keine Codeänderung.

**Die Demo-Siedlung ist jetzt überversorgt.** 4 Fischer plus volle Getreidekette decken rund 500
Einwohner, das Szenario setzt 4 Häuser = höchstens 100 Bürger; Nahrung und Stoff stehen am
Kapazitätslimit (99/100), Mehl staut sich auf 76. Das ist eine Szenario-Frage, keine Raten-Frage, und
ein unveränderter Referenzlauf hielt den A/B-Vergleich sauber — bewusst nicht angefasst, gehört in
einen eigenen Schritt (zusammen mit `startStock food 30`).

## Hash (Verifikation 7)

Es bricht auch der Menschen-Pfad — `population.json` trifft beide Seiten.
15 min `2bb7d3587191a7cc` → `9c9e40eada07ed22`, 30 min `ace191ebcb6b1efd` → `ba250e292b67e995`,
30 min `--no-ai` `ffc1147572d42e9c` → `3c75568bcac2419a`. Beide `firstCitizenTick` (5751 / 5753)
bleiben stehen, Save-Format unberührt. `chainRadii` bewegt die Referenzläufe **nicht** — die
Demo-Gegner spielen nicht auf „schwer".

Gegenprobe: `anno --demo --skip 9000` liefert mit Sim- und KI-Threads denselben Hash wie mit
`--sync-sim --sync-ai` und wie `sim_headless --minutes 15`. 260 Testfälle grün, Debug und Release.
