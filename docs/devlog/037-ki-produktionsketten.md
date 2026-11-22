# 037 — Die KI baut ihre Ketten zusammen

*Stand: 2026-09-05. Vorher: [036 Rasterizer-Thread](036-rasterizer-thread.md) · Zwischenschritt nach M23.5, kein Meilenstein*

**Auftrag:** Die Gegner sollen klüger bauen: Gebäude einer Produktionskette möglichst nah beieinander bzw. mit
möglichst wenig Transportweg zueinander — und je höher die Schwierigkeitsstufe, desto besser gelingt ihnen das.

## Der Befund

Die Platzwahl der KI (`findSpot`, `sim/ai.cpp`) kannte seit M20 genau einen Maßstab:
`neue Straßentiles × 1000 + Chebyshev-Abstand zum Kontor`. Von Ketten wusste sie nichts. Die Mühle landete dort, wo
die Zeilensuche ab einem zufälligen Offset die nächste freie Lücke fand — Hauptsache kompakt.

Dass das etwas kostet, steht in der Logistik (Devlog 008, 033): ein Verarbeiter holt nur dann **direkt** beim
Produzenten, wenn der im `fetchRadius` (10) liegt **und** ein Straßenweg dorthin führt (`roadPath` läuft nicht
durch Hub-Footprints). Sonst geht die Ware Hof → Kontorkarren → Insellager → Verarbeiterkarren: zwei Fahrten statt
einer, an nur zwei Kontorkarren hängend, und jede Fahrt kostet `(Weg + 1) · 5` Ticks. Gemessen vor der ersten Zeile
Code, Standardkarte, 30 Minuten, Heimatinsel Ostwacht:

| Stufe | Verarbeiter | davon mit direktem Karrenweg | mittlerer Abstand zum nächsten Produzenten |
|---|---|---|---|
| leicht | 8 | 5 | 5,1 |
| normal | 7 | **2** | 5,9 |
| schwer | 8 | **2** | 5,6 |

Die schwere KI stand mit Weberei 109/31 und Bäckerei 121/42 auf „Rohstoff fehlt" — bei Wolle 100 im Lager.

## Was gebaut wurde

Drei Bausteine, alle in `sim/ai.cpp`, alle nur aktiv, wenn `economy[].chainRadii` in `ai.json` nicht leer ist.

**1. Der Kettenpartner (`chainPartner`).** Für die zu setzende Def D: ein eigener lebender Betrieb der Insel, der
einen Input von D erzeugt oder den Output von D verbraucht. Der Radius, der zählt, ist der `fetchRadius` des
Verarbeiters in diesem Paar — bis dahin holt sein Karren direkt. Gewählt wird der Partner mit den **wenigsten**
Gebäuden der Def D in diesem Radius, Tiebreak `builtTick`, dann Handle (die Rangfolge von `territoryCheck`). Damit
geht die zweite Mühle zum Hof ohne Mühle, und der dritte Hof zur Mühle mit den wenigsten Höfen — die Cluster
balancieren sich, ohne dass irgendwo „Cluster" steht. Gelesen wird der Sandkasten, damit ein in derselben Runde
gesetztes Gebäude schon zählt. Ohne Partner (Fischer, Holzfäller, Haus, der erste Hof) läuft der M20-Pfad
unverändert.

**2. Kettenfenster.** Je Radius `r` aus `chainRadii` das `reachRect(Partner, r)` — jeder Ursprung darin hat
`footprintDistance ≤ r` zum Partner — geschnitten mit jedem Hub-Fenster (außerhalb des Baugebiets lehnt `canPlace`
ohnehin ab, die Tries wären verschenkt). Diese Fenster kommen in `placeInTerritory` **vor** die Hub-Fenster; engster
Radius zuerst. Erst wenn dort nichts geht, das ganze Baugebiet wie bisher. `windowTries` verteilt `maxPlaceTries` auf
Hub- **und** Kettenfenster — die Arbeitsgrenze aus R5 bleibt eine je Platzsuche, nicht je Fenster.

**3. Transportweg als Score.** Mit Partner bewertet `findSpot` nicht mehr die Kontornähe, sondern das, was der
Karren fahren wird: die neue Straße (`s.route`) **plus** der bestehende Straßenweg von ihrem Ende zum Partner.
Den misst das vorhandene `roadPath` ab dem letzten Routen-Tile (Pseudo-Footprint 1×1; Route leer: ab dem
Kandidaten selbst) — nur über erreichbare eigene Straßen, nicht durch Hubs, exakt die Karrenlogik. Kein Weg oder
Partner außerhalb des `fetchRadius` heißt „geht übers Lager": Strafe 200 plus Luftlinie, damit unter solchen Plätzen
wenigstens der nächste gewinnt. Kontornähe und Zahl der neuen Straßentiles werden zum Tiebreak. Der BFS läuft je
bewertetem Kandidaten (≤ `spotSamples` je Fenster) und ist auf die eigene Straßenkomponente begrenzt; `roadPath`
schreibt nur `visited/parent/queue` des `RoadScratch`, `reach/hubActive` bleiben stehen — zwischen zwei
`findBuildSpot`-Aufrufen ist das sicher (geprüft in `roads.cpp`, `layout.cpp`).

**Die Stufe steckt in den Daten** (`assets/defs/ai.json`, Wirtschaftsachse):

| | leicht | normal | schwer |
|---|---|---|---|
| `chainRadii` | leer (aus, Platzwahl wie M20) | `[10]` — im Karrenradius | `[5, 10]` — erst dicht, dann im Karrenradius |
| `spotSamples` | 1 | 2 | 4 → **6** |

Kein neues Feld in `AiState`, also kein Save-Bump (`AiEconomyDef` ist ein Def-Datum). Zähler in `AiPartyStats`
(`chainSearches`, `chainHits`, `chainDirect`) und ein Bericht in `sim_headless --list`: „Ketten: N Verarbeiter, M mit
direktem Weg zum Produzenten, mittlerer Abstand" je KI-Partei, dazu die Liste der Verarbeiter ohne Weg — dieselbe
Frage, die auch der Abnahmetest stellt.

## Der Nebenbefund, der die Abnahme entschied

Mit der alten `ai.json` liefert die neue Binary alle drei alten Hashes bitgleich (`ef48…`, `f53c…`, `534f…`) — der
Aus-Pfad war sauber. Mit der neuen `ai.json` aber **stand die normale KI ab Minute 8**: 202 Commands bei Minute 10,
202 bei Minute 15, Gold 5 700, `Bauplaetze` steigend. Sie suchte und fand nichts. Die Debug-Ausgabe zeigte: Fischer
(4 von 5) und Haus (11 von 12) scheiterten jede Runde, und die Erweiterungsphase meldete in beiden Hub-Fenstern
„kein Platz". Die Insel war voll.

Warum die Basis das nicht hatte: beide Läufe setzten bei Tick 1040 ihr erstes Markthaus, die Basis auf **122/31 mit
Landgewinn 166**, der neue Lauf auf **132/35 mit Gewinn 57**. Derselbe Score `Weg × 1000 − hubGain`, nur ein
anderer Zufallsstrom (die Kettenfenster ziehen zusätzliche `rng.next()`): ein einziges gespartes Straßentile schlug
100 Tiles Land. Das Markthaus im Osten öffnete kaum Fläche, die Wachstumsphase lief in den Deckel, und weil ein
Fehlversuch in Phase 3 die Runde beendet, blieb es dabei. Eine Altlast von Devlog 033, die nur durch Glück nicht
gezündet hatte.

Behoben mit einer Währung: der Hub-Score ist jetzt `Weg × 20 − hubGain` — ein Straßentile wiegt 20 Tiles Bauland
(Straße kostet 5 Gold, das Markthaus 200). Das gilt für alle Stufen; die leichte KI wählt auf der Standardkarte
zufällig dieselben Plätze wie vorher und bleibt bei `ef48f15271a822fa`.

## Der zweite Nebenbefund, untersucht und liegen gelassen

Danach fuhr die **schwere KI nicht mehr zur See** (nach 30 Minuten `See: idle`, in der Basis `trading`). Der
Auslöser war erfüllt, Werkzeug 8 lag, Gold 12 000 — aber Holz stand bei Minute 6, 10 und 14 auf **2**. Die
See-Prüfung läuft vor der Bauphase, doch jede Bauphase gab das Holz sofort wieder aus (Häuser 3, Markthaus 10), und
die 60 der Ladung kamen nie zusammen. Die Basis war nur losgefahren, weil ihre Insel früher voll war und nichts mehr
zu bauen blieb. Mit dem besseren Markthaus-Score hat die KI länger etwas zu bauen — und spart deshalb später.

Der naheliegende Griff war eine **Ladungsreserve**: sobald die KI losfahren will (Ware fehlt, genug volle Häuser,
Kolonie offen, Ladung nicht an Bord), verbaut sie die Ladungswaren nicht mehr. Gemessen, Heimatinsel:

| | Häuser min 20 | See min 30 | Gold min 90 | Steuern/min min 90 | Bürgerhäuser min 90 |
|---|---|---|---|---|---|
| normal, Basis | 15 | trading | 47 999 | 699,6 | 4 |
| normal, ohne Reserve (**gewählt**) | 15 | idle (trading ab ~min 45) | 50 323 | 699,6 | 4 |
| normal, mit Reserve | **9** | trading | 52 821 | 957,6 | 5 |
| schwer, Basis | 15 | idle | 45 039 | 826,0 | 4 |
| schwer, ohne Reserve (**gewählt**) | 16 | idle (trading ab ~min 45) | 57 619 | 967,2 | 4 |
| schwer, mit Reserve | **9** | trading | 60 030 | 1 176,4 | 4 |

Die Reserve ist nach 90 Minuten die stärkste Variante — und kostet bei Minute 20 sechs Häuser, weniger als die
leichte KI (12). Das bricht das Versprechen aus Devlog 033, dass die Stufe **Tempo** heißt, und den Test
`m20: profil-wirkung`. Deshalb nicht mitgenommen; die Zeilen sind wieder draußen, die Zahlen stehen hier für die
Entscheidung. Ohne Reserve fahren normal und schwer zwischen Minute 30 und 60 los (Kolonie steht, Bürger kommen), und
beide enden über der Basis.

## Zahlen

**Ketten (Heimatinsel, 90 Spielminuten, Release):**

| Stufe | direkt vorher | direkt nachher | Abstand vorher | Abstand nachher |
|---|---|---|---|---|
| leicht | 5/9 | 5/9 (unverändert) | 6,0 | 6,0 |
| normal | 2/8 | **6/7** | 6,4 | 5,9 |
| schwer | 4/7 | **8/10** | 5,0 | **3,3** |

Nach 30 Minuten: normal 5 von 6 direkt (5,3), schwer 7 von 9 (3,3). Die zwei ohne Weg bei schwer (Mühle 140/40,
Bäckerei 132/48) liegen im Radius ihres Partners, ihr Straßenanschluss hängt aber an einem anderen Netzast — die
Hub-Topologie aus Devlog 033. Der Score sieht das (Strafe 200), nur gab es unter den Kandidaten keinen besseren.

**Wirtschaft (Heimatinsel):** Gold nach 90 min normal 48,0 k → 50,3 k, schwer 45,0 k → **57,6 k**; Steuern/min
schwer 826 → 967. Häuser bei Minute 20 leicht/normal/schwer 12/15/15 → **12/15/16** — das Tempo der Stufen bleibt,
`m20: profil-wirkung` besteht unverändert.

**Aufwand (30 min):** Denkzeit je Runde normal 0,061 → 0,067 ms, schwer 0,082 → 0,080 ms. `roadPath`-Aufrufe der
**Karren** sinken: normal 16,9 k → 14,8 k, schwer 22,7 k → **11,2 k** — wer direkt fährt, sucht seltener. Teuerster
Tick schwer 8,0 ms → 4,2 ms (Koloniegründung, siehe Devlog 033). 512² mit vier normalen Gegnern, 60 min: 31,7 k
Ticks/s (vorher 30,1 k), Denkzeit je Runde 0,09–0,28 ms, zweimal `6a6cf168562c2bb0`; vier schwere
`723d682307df255c`.

## Determinismus und Format

Hash **einmalig gebrochen**: 15 min `6c120d1977f7ba8f` → **`d82f95beabe8bfb6`**, 30 min `f53c7f5f2484c130` →
**`d46d4363444f21c5`**. `--no-ai` **`5323d1e69719bc58` unverändert**, `firstCitizenTick` 5751/5753 unverändert.
Spiel `neuland --demo --skip 9000` mit Threads, `--sync-sim`, `--sync-ai` und beiden: viermal `d82f95beabe8bfb6` =
Headless 15 min. Debug = Release (Testlauf gegen Release-Hashes). **Kein Save-Bump**, `kSaveVersion` bleibt 9.

Die Zahl der `rng.next()`-Aufrufe je Runde ändert sich mit den Kettenfenstern — deterministisch, aber der Grund,
warum jeder KI-Hash bricht, auch wo ein Gebäude am Ende an derselben Stelle steht.

## Tests

242 (vorher 237), 5 neue mit `kette:`-Präfix:

- **Mühle am Hof:** mit `chainRadii {5}` steht die Mühle höchstens 5 vom Hof und `roadPath` erreicht ihn;
  `chainHits`/`chainDirect` 1; deterministisch. Gegenprobe `chainRadii {}`: keine Partnersuche, kein Kettenfenster.
- **Partnerwahl:** Hof A hat seine Mühle, Hof B (11 entfernt) nicht — die zweite Mühle geht zu B, obwohl A älter ist.
- **Transportweg schlägt Kontornähe:** die Topologie aus `markthaus: verarbeiter faellt aufs lager zurueck`, zwei
  Taschen im Gebirge — P1 drei Tiles vom Kontor ohne Straßenweg zum Hof, P2 elf vom Kontor mit zwölf Tiles Weg.
  Mit Radius P2 (`chainDirect` 1), ohne Radius P1. Beide im `fetchRadius`: die Luftlinie sieht keinen Unterschied.
- **Arbeitsgrenze:** `maxPlaceTries 1` prüft mit zwei Ketten- und einem Hub-Fenster höchstens 24 Tiles.
- **Abnahme (160er-Karte, 30 min):** schwer steht dichter als leicht (Summe der Abstände), mindestens zwei Drittel
  ihrer Verarbeiter holen direkt. Die Quote gegen leicht ist bewusst **kein** Kriterium: die leichte KI baut kompakt
  und ohne See, ihre 5 von 7 sind Glück der kleinen Siedlung.

Angepasst: `m20: ai.json` (`spotSamples 6`, `chainRadii` je Stufe), die gepinnten Hashes in `m18: referenz-hashes`
und im Nav-Test (alte Werte als Kette im Kommentar).

## Offen

- **Anschluss an den falschen Netzast.** Die Straßenroute (`findRoadRoute`) verbindet zur *nächsten* eigenen
  Straße — nicht zu der, an der der Partner hängt. Zwei von neun Verarbeitern der schweren KI liegen deshalb im
  Radius ohne Weg. Eine Route, die den Netzast des Partners bevorzugt, wäre der nächste Hebel (Devlog-033-Rückfall
  fängt es funktional ab, kostet aber die doppelte Fahrt).
- **Ladungsreserve** (Tabelle oben): +5 %/+4 % Gold nach 90 min gegen −6 Häuser bei Minute 20. Wer die Stufen lieber
  am Endstand als am Tempo misst, hat hier ~15 Zeilen und einen Test `profil-wirkung` umzustellen.
- **`chainSearches` zählt Versuche, nicht Ketten:** eine Regel, die drei Runden am Geld hängt, zählt dreimal
  (schwer 15 Suchen für 13 Treffer bei 30 min ist deshalb schon nach der Vorprüfung auf Geld).
- **Fischer-Regel scheitert dauernd** (`fisher perHouses 3` bei voller Küste) und beendet damit zwei von drei Runden
  der Wachstumsphase. Älter als dieser Schritt, aber mit voller Insel häufiger sichtbar.
- **Felderhunger** um dicht gesetzte Höfe (`r = 5`) war die befürchtete Nebenwirkung — nicht eingetreten: eine
  Schaffarm der schweren KI steht bei 91 %, alle anderen Höfe bei 100 %.
