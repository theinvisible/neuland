# 065 — Ausbaustufen für Kontor und Markthaus, Ziegel, Produktion nach dem Vorbild

**Auftrag (2026-12-15):** „ich möchte das gameplay etwas polieren, vor allem die erzeugungszeit und konsum von
waren, orientiere dich da an anno 1602, kontore und markthäuser sollen ausgebaut werden können und so die
verfügbaren karren erhöhen. wenn man kontore ausbaut soll zudem die gesamt waren kapazität einer insel erhöht
werden"

Entschieden im Plan: **die Verhältnisse übernehmen, unser Tempo behalten**. Ausbaustufen sind an die
**Bevölkerungsstufe** gebunden. **Jede Stufe bekommt ein eigenes Modell.** Ausbauten kosten **Ziegel**, deshalb
gibt es jetzt einen Steinmetz.

## Was das Vorbild ansetzt

Quellen: Tim Howgegos FAQ (v1.02, mit den Tabellen von *Charlie*/anno-zone.de), die Tabellen „Production
Efficiency" und „Building Industry Data" einer Fan-Seite, die Gebäudeliste von GIGA und die Tipps aus
GameStar 06/1998. Die Recherche lief in einem eigenen Agenten.

| Gebäude | t/min | Eingang je t |
|---|---|---|
| Holzfäller | 2,8 | – |
| Fischerhütte | 0,75 | – |
| Getreidefarm | 3,0 | – |
| Windmühle | 3,0 | 2 t Getreide |
| Bäckerei | 3,0 | 2 t Mehl |
| Schaffarm | 1,95 | – |
| Webstube | 1,95 | 2 t Wolle |
| Tabakplantage / Tabakwaren | 1,9 / 2,0 | – / 2 t Tabak |
| Zuckerrohr / Rumbrennerei | 2,3 / 2,5 | – / 2 t Zuckerrohr |
| Steinmetz (am Steinbruch) | 2,9 | Stein vom Bruch (nur in der FAQ) |

Daraus folgen die bekannten Ketten **4 Farmen : 2 Mühlen : 1 Bäckerei** und **2 : 1** bei Wolle, Tabak und Zucker.

Die Kontorstufen I–IV des Originals:

| Stufe | Lager | Kosten | Verlangt |
|---|---|---|---|
| I | 30 t | – | – |
| II | 50 t | 180 Gold, 7 Holz, 3 Werkzeug | 30 Siedler |
| III | 75 t | 250 Gold, 4 Holz, 4 Werkzeug, 6 Ziegel | 100 Bürger |
| IV | 100 t | 250 Gold, 4 Holz, 5 Werkzeug, 10 Ziegel | 250 Kaufleute (GIGA: 250 Bürger) |

Wie viele Karren ein Kontor auf welcher Stufe hat, ist nirgends belegt. **Ein Markthaus mit Stufen gibt es im
Original nicht.** Der Marktplatz hat dort eine einzige Stufe und 2 Karren. Die Markthaus-Stufen sind deshalb eine
eigene Gestaltung im Stil des Kontors.

## Skalierung

Der Anker stammt aus [Devlog 042](042-nahrungsverbrauch.md): der Fischer liefert 2,5/min statt 0,75/min, also
**k = 10/3**.

- **Verbrauchsketten** skalieren mit k. Der Verbrauch aus `population.json` ergibt damit nachgerechnet genau die
  heutigen Werte (0,95 · 10/3 / 80 = 0,040; Stoff 0,019/0,021; Alkohol 0,015/0,019). Er bleibt **unverändert**.
- **Baumaterial** (Holz, Ziegel) skaliert mit **k = 1**. Unsere Baukosten in Holz liegen schon fast 1:1 beim
  Original (Haus 3, Markthaus 10). Würde Holz mit 10/3 skaliert, verdreifachte sich das Bautempo.

### Abweichung von der ersten Planung: Umwandlung 1:1

Die erste Fassung übernahm auch die Eingangsverhältnisse 2:1 (4 Getreide → 2 Mehl, 4 Mehl → 2 Nahrung). In der
Messung brach die Logistik ein. Je Einheit Nahrung bewegten die Karren **7** Waren (4 Getreide + 2 Mehl + 1
Nahrung), vorher waren es 2. Die Hubs standen dauerhaft über 90 % Auslastung, Mühlen meldeten „Rohstoff fehlt",
Getreide staute sich bis an die Kapazität. Auch der zweite Karren für Mühle, Bäckerei und Brennerei rettete das
nicht.

Übernommen sind deshalb die **Gebäudeverhältnisse** und die **Leistung einer Kette**, umgewandelt wird **1:1**.
Eine Einheit Getreide steht damit sinngemäß für 2 t. Vier Höfe, zwei Mühlen und eine Bäckerei liefern 10 Nahrung
je Minute, so viel wie vier Fischer (im Original 3 t gegen 0,75 t). Je Nahrung sind es 3 Fahrten statt 7.

| Gebäude | vorher | jetzt | Zyklus (Ticks) | Ein → Aus |
|---|---|---|---|---|
| Holzfäller | 2,0/min | **2,8** | 214 | – → Holz |
| Fischer | 2,5 | 2,5 (Anker) | 240 | – → Nahrung |
| Getreidefarm | 4,0 | **2,5** | 240 | – → Getreide |
| Mühle | 4,0 | **5,0** | 120 | 1 → 1 |
| Bäckerei | 12 (1 Mehl → 2) | **10,0** | 60 | 1 → 1 |
| Schaffarm | 10,0 | **3,25** | 185 | – → Wolle |
| Weberei | 10,0 | **6,5** | 92 | 1 → 1 |
| Tabakfarm | 3,0 | **3,2** | 190 | – → Tabak (ohne Tabakwaren: halbe Fabrikrate, 2 Farmen = Kette des Originals) |
| Zuckerrohrfarm | 3,0 | **3,8** | 157 | – → Zucker |
| Brennerei | 4,0 | **8,3** | 72 | 1 → 1 (2,2 Farmen je Brennerei wie im Original) |
| **Steinmetz** (neu) | – | **2,9** | 207 | Berg im Radius 3 (6 Tiles = 100 %) → Ziegel |

Kontrolle: Ein Fischer trägt 63 Einwohner, eine Bäckerei 250 (Original 252), eine Weberei 310 (Original 312) und
eine Brennerei 438 Bürger (Original 444).

## Ausbaustufen

| Stufe | Kosten | Verlangt | Lager je Ware | Karren | Unterhalt |
|---|---|---|---|---|---|
| Kontor I | (Bau) | – | 100 | 2 | – |
| Kontor II | 900 Gold, 20 Holz | 30 Siedler | 170 | 3 | – |
| Kontor III | 1250 Gold, 12 Holz, 20 Ziegel | 100 Bürger | 250 | 3 | – |
| Kontor IV | 1250 Gold, 12 Holz, 30 Ziegel | 250 Bürger | 330 | 4 | – |
| Markthaus I | (Bau) | – | 0 | 2 | 10 |
| Markthaus II | 300 Gold, 8 Holz, 10 Ziegel | 30 Siedler | 0 | 3 | 12 |
| Markthaus III | 450 Gold, 8 Holz, 20 Ziegel | 100 Bürger | 0 | 4 | 14 |

- Das Lager ist das Original mal 10/3: 30/50/75/100 → 100/170/250/330. Gold steht bei ×5 (Kontorbau 500 statt
  100), Holz und Ziegel bei ×3.
- „Verlangt" zählt die Einwohner der Partei **auf allen Inseln** in Häusern dieser **oder einer höheren** Stufe.
  Kontor IV verlangt im Original Kaufleute, die es hier nicht gibt; ich habe die 250 Bürger von GIGA genommen.
- Bauradius und Gebiet bleiben auf allen Stufen gleich, wie im Original. Ein Ausbau verschiebt also keine Grenze.
- **Werkzeug: Abweichung.** Werkzeug lässt sich im Spiel nicht herstellen, es gibt nur die 20 Stück aus dem
  Startlager. Mit Werkzeug in den Ausbaukosten (Plan: 2/3/3) und beim Steinmetz (1) hätte die KI ihren letzten
  Vorrat in Ausbauten gesteckt und keine Bäckerei und keine Weberei mehr bauen können. Die Kosten enthalten deshalb
  **kein Werkzeug**. Die Werkzeugkette (Erz → Eisen → Werkzeug) bleibt ein offener Punkt.

## Umsetzung

- **Sim:**
  - `Building::level` (u8) liegt im Padding-Byte hinter `status`. Ein `static_assert` hält `sizeof == 72` und die
    Lage fest.
  - `worldHash` nimmt die Stufe **nur auf, wenn sie gesetzt ist**. So passen ältere Spielstände weiter zu ihrem
    mitgespeicherten Hash, und die Fixtures bleiben stehen.
  - `BuildingDef::upgrades` enthält je Stufe Name, Kosten, Lager, Karren, Unterhalt und die Bedingung. Leser gehen
    nur über `storageAt`/`cartsAt`/`upkeepAt`/`levelName`; umgestellt sind `islandCapacity`, `buildIndex`,
    Unterhalt, der Karren-Abgleich beim Laden und `sim_headless`.
  - Regel `canUpgrade`/`applyUpgrade` (`sim/buildings.h`), Command **`UpgradeBuilding{tile}`** hinten an der
    Variante. Neue Karren werden hinten an `World::carts` angehängt, also in Erzeugungsreihenfolge.
  - `hasMaterials`/`payCost` gibt es jetzt auch für einen beliebigen `Cost`.
- **Daten:**
  - `buildings.json`: `upgrades: [{ name, cost, requires { tier, residents }, storage, carts, upkeep }]`. Was eine
    Stufe weglässt, erbt sie von der Stufe davor. `requires.tier` wird in `resolveDefs` aufgelöst.
  - Save: `"level"` ist optional und wird nur geschrieben, wenn es gesetzt ist. **Keine neue Save-Version.**
- **Logistik:** `roomFor` zählt jetzt auch, was **andere Karren** desselben Verarbeiters schon bringen
  (`ProduceScratch::inbound`). Vorher stand das als bekannte Lücke im Kommentar: mit zwei Karren je Slot lagen 12
  Getreide in einem 8er-Puffer. Bei genau einem Karren bleibt das Verhalten bitgleich.
- **KI:**
  - Neue Phase „Ausbau" (2b′) vor der Erweiterung, Daten in `ai.json: upgrade`.
  - Ausgebaut wird, wenn ein Hub **überlastet** ist (≥ 85 % Auslastung) und die nächste Stufe mehr Karren hat,
    oder wenn eine **Ware am Lagerdeckel** steht (≥ 90 %) und die nächste Stufe mehr Lager hat.
  - Ein Ausbau wegen Überlast unterdrückt in derselben Runde das Entlastungs-Markthaus.
  - Die Stau-Bedingung (`minHubJam`) steht hier auf 0. Mit den Ketten des Originals zeigt sich der Stau als
    „Rohstoff fehlt" beim Verarbeiter, nicht als voller Puffer beim Erzeuger, und ein Ausbau kostet kein Land.
  - Bauregel Steinmetz (`atMost 1`, ab 10 Häusern) mit der neuen Bedingung **`needsResourceOnIsland`**: Berg in
    Baugebiet plus Ressourcenradius eines eigenen Hubs. Ohne sie scheiterte die Platzsuche jede Runde und hielt die
    Wachstumsphase fest; ein zweiter Steinmetz findet keine freien Berg-Tiles.
  - Die Kettenregeln stehen auf den neuen Verhältnissen. Holzfäller sind bis 4 erlaubt (vorher 3): Mit 3 kam die
    KI nie auf die 20 Holz für Kontor II, weil die Wachstumsphase jedes Holz sofort verbaute.
- **HUD:**
  - Knopf „Ausbauen zu Kontor II (900 Gold)" mit Tooltip: Material, Lager/Karren/Unterhalt alt → neu, Bedingung,
    Sperrgrund.
  - Das Info-Panel zeigt den Stufennamen als Titel, das Lager der Stufe und „Nächste Stufe: … verlangt 30 Siedler
    (hast N)".
  - Der Text für Berg-Ressourcen im Datenblatt lautet „Berg-Tiles" (vorher „Wasser-Tiles").
- **Modelle:**
  - Schlüssel `<id>@<stufe>` in `models.json`. Fehlt eine Stufe, nimmt der Renderer die darunter. Der Modelltest
    verlangt jede Stufe im Footprint.
  - `build_kontor.py`/`build_markthaus.py` haben einen Parameter `LEVEL` (exec-Namensraum oder `NEULAND_LEVEL`).
  - Quellen liegen in `art/models/kontor_{2,3,4}.blend` und `markthaus_{2,3}.blend`, exportiert über
    `export_glb.py`.
  - Kontor II hat einen geschlossenen Schuppen und mehr Ware; III einen Turm mit Haube in Parteifarbe; IV einen
    steinernen Seitenflügel und einen Wimpel. Markthaus II hat einen Seitenstand und Wimpelketten; III einen
    Dachreiter und eine Steinarkade.
  - Der Steinmetz besteht aus `parts`: Bruchsteinhütte, Werkschuppen, Quader und Ziegelstapel.

## Messung (Demo, 160er-Karte, `sim_headless`)

| | vorher 30 min | nachher 30 min | vorher 60 min | nachher 60 min |
|---|---|---|---|---|
| KI: Häuser | 28 | 40 | 39 | 52 |
| KI: Einwohner (P/S/B) | 55/285/0 | 113/339/0 | 0/509/76 | 104/450/183 |
| KI: Steuern je min | +1158 | +1492 | +2197 | +2748 |
| KI: Kontor / Lager | I / 100 | II / 170 | I / 100 | III / 250 |
| Mensch (Szenario): Bürger | 100 | 100 | 100 | 100 |

Nach 30 Minuten hat die KI ihr Kontor auf Stufe II, 2 von 7 Markthäusern auf Stufe II und einen Steinmetz am Berg (Effizienz 100 %, Ziegel 55). Nach 60 Minuten stehen Kontor III und das erste Markthaus III. Der Mensch spielt
nur die feste Szenario-Siedlung (eine Schaffarm, eine Weberei). Sein Stoff steht nach 30 Minuten bei 18 statt 100,
weil die eine Schaffarm jetzt die halbe Weberei speist. Für 100 Bürger reicht das (Bedarf 2,1/min), und
`firstCitizenTick` bleibt bei 5751/5753.

## Stolpersteine

- **Mehr Ware je Nahrung heißt mehr Karrenfahrten.** Siehe oben. Der Unterschied zwischen den
  Eingangsverhältnissen des Originals und seinen Gebäudeverhältnissen ist für ein Karrenspiel nicht kosmetisch.
- **Schafe fressen Land.** Eine Schaffarm liefert jetzt 3,25 statt 10 Wolle bei gleich vielen Weiden (12). Mit
  `perHouses 7` setzte die KI 51 Weiden auf ihre kleine Insel (1271 Tiles) und blieb bei 21 Häusern stehen. Jetzt
  gilt `perHouses 10`, Weberei `20`.
- **Die zweite Bäckerei der KI meldet dauerhaft „Lager voll".** Sie ist für keinen Hub-Karren erreichbar: Das
  `roadReach` reicht über Markthaus-Footprints, `roadPath` nicht (bekannt seit [Devlog 044](044-ki-markthaeuser-logistik.md)).
  Das ist ein Layout-Problem der KI und keine Folge dieser Änderung, bleibt aber offen.
- **Werror auf GCC 15:** `tests/test_trade.cpp:258` hatte eine unbenutzte Variable, die entfernt ist.
  `src/ui/hud.cpp:611` (format-truncation) bestand schon vorher und ist nicht angefasst.

## Hash (Verifikation 7)

Absichtlich gebrochen, Save v9 unverändert:

| Lauf | vorher | nachher |
|---|---|---|
| 15 min | `2388e97031de06fc` | `f5ad57089d6dd738` |
| 30 min | `3ae014a3897496bb` | `77474dd0d515010b` |
| 30 min `--no-ai` | `8d90aa0a6cd027ee` | `d65a66c07cca31bc` |

Gegenprobe: `neuland --demo --skip 9000` liefert mit Threads, mit `--sync-sim --sync-ai` und
`sim_headless --minutes 15` denselben Wert `f5ad57089d6dd738`. Alle 316 Testfälle sind grün (Release, Linux/GCC).

## Nachtrag: Start mit 20 Holz, Kontor mit Unterhalt, Demo in Etappen

**Auftrag (2026-12-15, nach dem ersten Commit):** „man soll nur mit 20 Holz starten und auch der kontor kostet
unterhalt"

- **Startlager:** `population.json economy.startStock` hat jetzt 20 Holz statt 100. Die 512er-Karte hatte ein
  eigenes Startlager (130 Holz), das gilt nicht mehr; alle Karten starten gleich. Werkzeug (20) und Nahrung (30)
  bleiben, wie sie waren.
- **Kontor-Unterhalt:** 15 Gold pro Minute, wie im Original, und zwar auf allen Stufen (die Stufen erben den Wert).
- **Die Demo baut in Etappen.** Mit 20 Holz konnte `demo.json` nur 4 Fischer setzen. Es gab kein Haus, die Ladung
  für die Kolonie (40 Holz) fehlte, und es kam nie ein Bürger. Auf Wunsch des Users ist die Demo jetzt
  umgebaut, statt ein eigenes Szenario-Lager zu bekommen:
  - Zum Start gibt es 3 Holzfäller, 2 Häuser und 1 Fischer.
  - Danach folgen `build`-Schritte auf Insel 1 bei Tick 1200, 2400, 3300, 4200 und 5700. Jede Etappe ist so groß,
    wie die rund 6 Holz pro Minute der drei Holzfäller bis dahin tragen.
  - Die Kolonie folgt ab Tick 9600 (Ladung), gegründet wird sie bei Tick 10100 (vorher 2000).
  - Der **erste Bürger kommt bei Tick 13894** (23,2 Minuten, vorher 5751 = 9,6 Minuten).
  - Das Suchfenster wächst auf 31×27, weil die Straßen früherer Etappen das 21×19-Fenster zerstückeln. Die Kolonie
    behält das alte Fenster.
  - `demo_512.json` und `bis_buerger.json` folgen demselben Muster. In der 512er-Demo kommen die Etappen 300 Ticks
    später und mit einem Fischer weniger.
- **Szenario-Platzwahl:** `buildSettlement` setzt Betriebe mit Terrain-Ressource (Holzfäller, Fischer,
  Steinmetz) erst an Plätze mit mindestens 50 % Effizienz, dann an solche über 0 %, zuletzt an jeden. Vorher stand
  der erste Holzfäller der Demo bei 0 %. Mit 100 Holz fiel das nicht auf, mit 20 hängt alles daran.

**Stolperstein:** Die erste Fassung der Platzwahl lief über
`terrainRes ? std::initializer_list<u8>{50, 1, 0} : std::initializer_list<u8>{0}`. Das Feld hinter einer
`initializer_list` lebt im Bedingungsoperator nicht über den Ausdruck hinaus, die Schleife las also freigegebenen
Speicher. Aufgefallen ist das, weil `sim_headless --report` einen **anderen worldHash** lieferte als ohne
`--report`: Das `printf` der Berichtszeile hatte den Stack überschrieben. Jetzt sind es feste Arrays. Seitdem ist
der Hash mit und ohne `--report` gleich, und die Szenario-, Demo-, Save- und Ausbau-Tests laufen unter ASan/UBSan
ohne Befund.

**Tests:** Die Prüfungen behalten ihren Inhalt, nur Zeitpunkte und Laufzeiten ändern sich:
- Der Save-Rundlauf wartet bis Tick 9800 auf das fahrende Schiff.
- Die 512er-Abnahme läuft 30 statt 15 Minuten.
- Die Ketten-Abnahme der KI läuft 40 statt 30 Minuten und verlangt für „leicht" mindestens 3 statt 4 Verarbeiter.
  Mehr als je eine Mühle, Bäckerei und Weberei baut sie erst ab 16 Häusern.
- Die Ausbau-Abnahme läuft 45 Minuten.
- „Bevölkerung 30 Minuten" spielt die Etappen der Heimatsiedlung mit.

**KI mit 20 Holz** (Demo-Partie, normal):

| | 30 min | 60 min |
|---|---|---|
| Häuser | 24 | 29 |
| Einwohner (P/S/B) | 41/234/0 | 0/281/220 |
| Kontor / Markthäuser ausgebaut | I / 0 | II / 1 |

Sie kommt langsamer in Gang als mit 100 Holz (nach 30 Minuten 24 statt 40 Häuser), erreicht nach einer Stunde aber
mehr Bürger als vor diesem Devlog (220 gegen 76).

**Hash:**

| Lauf | Wert |
|---|---|
| 15 min | `e5546846861baa8b` |
| 30 min | `aa6f8b929b957eb4` |
| 30 min `--no-ai` | `832b964ed116cf0a` |

`neuland --demo --skip 9000` liefert mit Threads, mit `--sync-sim --sync-ai` und `sim_headless --minutes 15`
denselben Wert. Alle 316 Tests sind grün.
