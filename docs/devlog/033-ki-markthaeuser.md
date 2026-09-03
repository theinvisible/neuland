# 033 — Die KI baut Markthäuser (und die Fläche hört auf, eine Schwierigkeitsschraube zu sein)

**Auftrag:** Die Gegner sollen Markthäuser bauen, um ihr Baugebiet zu vergrößern und die Logistik zu
verbessern. Nachgeschoben, und wichtiger als es klingt: die **Anzahl** der Markthäuser *und* der
Häuser soll nichts mit der Schwierigkeitsstufe zu tun haben — so viele, wie auf der Insel Sinn machen.
Eine schwerere KI soll nur **aggressiver** erweitern.

## Die Regel gab es längst — sie war nur wirkungslos

`assets/defs/ai.json` hatte seit M20 eine Zeile für das Markthaus
(`atLeast 0, perHouses 5, atMost 2, where home, minEconomy 2`). Gebaut wurde trotzdem fast keins:

| 90 Spielminuten, Standardkarte | Häuser | Markthäuser |
|---|---|---|
| leicht  | 5 | **0** |
| normal  | 7 | 1 |
| schwer  | 8 | 1 |

Drei Gründe, alle vor der ersten Zeile Code gemessen:

1. **Das Suchfenster hing am Kontor.** `ai.cpp` baute je Runde
   `IRect{kontor->origin ± eco.buildRange}` mit `buildRange` 10 (leicht) bzw. 11. Der Bauradius des
   Kontors ist **12** — das Fenster war also kleiner als der Kontorradius allein und wuchs nie. Ein
   Markthaus öffnet Fläche, die die KI anschließend nie durchsucht. Der Beleg steht im Spiel: die
   schwere KI setzte ihr eines Markthaus auf 135/39, das Kontor stand auf 133/29 und das Fenster
   endete bei y = 40. Der Streifen bis y ≈ 51, den das Markthaus erschloss, blieb leer.
2. **Die Platzbewertung wollte das Gegenteil.** Der Score war
   `route.size()*1000 + footprintDistance(cand, kontor)` — kürzester Weg, Gleichstand entscheidet
   *Nähe zum Kontor*. Für ein Gebäude, dessen einziger Zweck die Grenzverschiebung ist, ist das die
   falsche Richtung.
3. **Die Regel zählte Häuser, nicht Platz**, und `minEconomy: 2` schloss die leichte Stufe ganz aus.

## Was gebaut wurde

**`hubGain` (`sim/buildings.h/.cpp`).** Wie viele Bautiles ein Hub an dieser Stelle **neu**
erschließen würde: Landtiles der Insel auf Gras, Strand oder Wald, ohne Gebäude und ohne Straße, die
heute in *niemandes* Gebiet liegen. Ein neuer Hub ist immer der jüngste, also gewinnt jeder bereits
deckende Hub das Tile weiter — deshalb braucht die Funktion keinen `player`: eigenes Gebiet ist kein
Gewinn, fremdes ist keins zu holen. Nebenwirkung im Guten: die KI erweitert von selbst **vom Gegner
weg** statt in eine tote Zone, ohne dass das irgendwo als Regel steht.

**Das Suchfenster folgt den Hubs (`sim/ai.cpp`).** Statt eines Quadrats um das Kontor eine Liste von
Fenstern, eines je eigenem Hub: `reachRect(hub.origin, fp, defs[hub.def].radius)`, geclippt auf die
Insel-BBox. Das Fenster *ist* damit das Baugebiet — Kontor 12, Markthaus 10 — und keine davon
unabhängige Zahl mehr. Gebaut wird **ältester Hub zuerst** (`builtTick`, Tiebreak Handle — dieselbe
Rangfolge wie `territoryCheck` und `resolveResourceClaims`): das Kontor ist immer der älteste, die
Siedlung wächst weiter von innen nach außen, und das Markthausgebiet kommt dran, wenn innen nichts
mehr geht.

**`eco.buildRange` ist ersatzlos entfallen** — das ist die Antwort auf „die Häuserzahl soll nicht an
der Stufe hängen". In den *Daten* hing sie das nie (`house atMost 16` galt für alle drei Stufen); was
5/7/8 Häuser machte, war die Fläche, und die stand als `buildRange` auf der Wirtschafts-Achse.

**Phase 2c „Baugebiet erweitern".** Regeln mit dem neuen `AiRule::expand` laufen nicht in der
Wachstumsphase, sondern davor und in einer eigenen Phase. Zwei Gründe:

- Sie werden **nach Landgewinn** gesetzt, nicht nach Kontornähe: unter gleich langen Straßenwegen
  gewinnt der größte `hubGain`. Der Summand bleibt unter 1000 (Radius 10 ⇒ höchstens 484 Tiles),
  der kürzeste Weg bleibt also das erste Kriterium.
- Ein erfolgloser Versuch zählt **nicht** als `st.fails`. In Phase 3 würde er das Ziel drei Runden
  festhalten und die Wachstumsphase blockieren — hier ist „lohnt sich gerade nicht" aber der
  Normalfall. Ohne diese Trennung baut die KI *weniger* als vorher, statt mehr.

Die Zielzahl kommt weiter aus `atLeast`/`perHouses`, die **Obergrenze aus der Insel**: `AiRule::minGain`
(40) verlangt, dass ein Markthaus mindestens so viele Bautiles neu erschließt. Ist die Insel
ausgereizt, findet die Phase nichts mehr und hört von selbst auf. Genau deshalb steht `minGain` in
der **Regel** und nicht auf einer Profil-Achse: die Menge soll an der Küste hängen, nicht an der
Stufe. Der Beleg, dass das trägt, kommt von der großen Karte — auf den 512²-Inseln baut jede Partei
**4** Markthäuser und 16 Häuser, auf dem kleineren Ostwacht **2**. Dieselbe Regel, dieselben Zahlen,
anderes Ergebnis.

**Und die Aggressivität?** Die kommt aus dem Takt, nicht aus einem eigenen Wert. Ein Versuch mit
`minLandGain` je Expansionsstufe wurde wieder ausgebaut: zwischen 15 und 90 änderte er auf der
Standardkarte **gar nichts** (immer dieselben zwei Markthäuser) — eine Schraube, die nichts dreht, ist
schlimmer als keine. Was wirkt, ist `thinkTicks`: die schwere KI erreicht jede Siedlungsgröße früher
und setzt ihre Markthäuser entsprechend früher.

## Der Nebenbefund, der am Ende das Ergebnis entschied

Mit mehr Platz wuchs die KI von 7 auf 16 Häuser — und wurde **schlechter**: 252 statt 343 Steuern je
Minute, 16 Pionierhäuser, **null** Siedler. Die Ursache war weder das Markthaus noch die Fläche:

```
Weberei @130/23: Rohstoff fehlt      —      Insellager Ostwacht: Wolle 100
Mühle   @130/29: Rohstoff fehlt      —      Insellager Ostwacht: Getreide 100
```

`pickForProcessor` wählt einen Produzenten im `fetchRadius`; findet `dispatch` dorthin keinen
Straßenweg, gibt es auf — **ohne** den Lager-Zweig zu versuchen, den es nur für „gar kein Produzent
gefunden" gibt. Und „im Radius" heißt eben nicht „auf demselben Straßennetz": die Hub-Kette aus M6
verbindet Kontor → Markthaus über das *Gebäude*, nicht über Straßen, zwei Netzteile können also beide
angebunden und trotzdem getrennt sein. Der Defekt ist älter als dieser Schritt (auch die Basis zeigte
je eine hungernde Bäckerei und Brennerei), er skaliert nur mit der Siedlungsgröße.

Bemerkenswert: **README.md:361 beschrieb das richtige Verhalten schon** — „trennt ein
Kontor/Markthaus zwei Straßenäste, holt der Hub ab und der Verarbeiter bedient sich aus dem Lager".
Die Dokumentation stimmte, der Code nicht. Der Rückfall (`pickStockFallback`, ~10 Zeilen) macht sie
wahr. Preis: der `--no-ai`-Hash bricht — der erste Bruch dort seit den Flüssen. Nach Rückfrage
bewusst mitgenommen.

## Und die Versorgung musste mitwachsen

Die Regeln für Mühle, Bäckerei, Weberei und die Höfe waren auf eine 7-Häuser-KI eingestellt
(`atMost 1..2`, kein `perHouses`). Mit 16 Häusern reichte das nicht, und die KI stand mit lauter
unversorgten Pionierhäusern da. Sie wachsen jetzt mit: `mill`/`bakery` `perHouses 8, atMost 3`,
`weaver` `perHouses 6, atMost 3`, `farm_grain`/`farm_sheep` `perHouses 5, atMost 4`. Reine Daten.

Dazu eine Messerschneide, die vorher zufällig auf der anderen Seite lag: die schwere KI fuhr nicht
mehr zur See, weil ihre Kolonie-Ladung `tools: 9` verlangte und Ostwacht genau **8** Werkzeug hält.
Jetzt 8 wie bei normal — das Kontor kostet ohnehin nur 5.

## Zahlen

**90 Spielminuten, Standardkarte, Release:**

| Stufe | Markthäuser | Häuser | Steuern/min | Unterhalt | Bürgerhäuser (neu) |
|---|---|---|---|---|---|
| leicht | 0 → **4** | 5 → **16** | 270 → **835** | 54 → 192 | 0 (ohne See, wie vorgesehen) |
| normal | 1 → **2** | 7 → **15** | 343 → **700** | 92 → 164 | **4** (vorher 2) |
| schwer | 1 → **2** | 8 → **14** | 544 → **933** | 102 → 164 | **4** |

Alle Zahlen je Heimatinsel der KI (Ostwacht), vorher und nachher mit derselben Auswertung erhoben.

**Der Maßstab für die Schwierigkeit ist jetzt das Tempo, nicht der Endstand.** Gebäude der KI:

| Spielminute | 10 | 15 | 20 | 30 | 90 |
|---|---|---|---|---|---|
| leicht | 39 | 69 | 89 | 114 | 116 |
| normal | 90 | 107 | 110 | 110 | 110 |
| schwer | **103** | **113** | 113 | 113 | 113 |

Die schwere KI ist nach 15 Minuten fertig, die leichte erst nach 30. Nach 90 Minuten hat jede Stufe
dieselbe Insel ausgereizt — das ist die direkte Folge davon, dass die Fläche nicht mehr an der Stufe
hängt, und genau so gewollt. Der Profil-Test (`m20: profil-wirkung`) misst deshalb jetzt bei
**Minute 20** und nicht mehr die Steuerrate bei Minute 90; die qualitativen Zusagen (leicht kommt ohne
See nie zu Bürgern, normal und schwer schon; die Achsen wirken getrennt; jeder Lauf deterministisch)
bleiben unverändert.

**Aufwand.** `Bauplaetze` bei normal 433 k → 568 k (+31 %) — das Fenster ist größer und die
Erweiterungsphase sucht mit. Damit das nicht mit jedem Markthaus weiterwächst, gilt `maxPlaceTries`
als Budget **einer Platzsuche** und wird auf die Fenster aufgeteilt (Mindestbudget 64, nie über dem
eingestellten Wert — sonst wäre die Arbeitsgrenze aus THREADING.md R5 wirkungslos, was ein Test auch
prüft); die Erweiterungsphase nimmt davon ein Viertel, weil sie in *jeder* Runde nachsieht.
Teuerster Tick 350/514/580 µs → 2741/1007/2121 µs. Auf 512² mit vier Gegnern 18 ms — das ist
allerdings **nicht** diese Änderung: mit vier Gegnern *ohne* See sind es 3,0 ms, der Ausschlag ist die
Koloniegründung (`kontorSpot`, Wassersuche), wenn vier Parteien sie im selben Tick machen.

## Determinismus und Format

Hash **zweimal absichtlich gebrochen**, beides dokumentiert:

- KI: 30 min `8c9e4b56a5662e4f` → **`f53c7f5f2484c130`**, 15 min `25c0d277dc175a44` →
  **`6c120d1977f7ba8f`**, 512² mit 4 Gegnern 60 min → **`bc4313bab0e6b1c3`**.
- `--no-ai` (der Logistik-Rückfall): `7c36550235d6c541` → **`5323d1e69719bc58`**.
  `firstCitizenTick` **5751 / 5753 unverändert** — die Demo-Zeitleiste steht, nur die Karren fahren
  klüger.

Alle vier Pfade bitgleich (Spiel mit Threads, `--sync-sim`, `--sync-ai`, beide), Debug = Release,
Spiel = Headless, 512² dreimal identisch. **Kein Save-Bump:** `AiState` bekommt kein Feld,
`kSaveVersion` bleibt 9, `tests/fixtures/v5_demo.sav` lädt, Speichern/Laden ist hash-gleich.

`AiGoal::Expand` kam hinten an die Aufzählung (`kAiGoalCount` 9 → 10). Dabei fiel eine Falle auf:
`data/save.cpp` hält eine Id-Tabelle `kAiGoalIds[kAiGoalCount]`, die über die Enum-Größe dimensioniert,
aber von Hand gefüllt ist — der zehnte Eintrag wäre ein `nullptr` gewesen und erst beim Speichern
aufgefallen. Der neue Test geht über **alle** Enum-Werte, nicht nur über den neuen.

## Tests

215 (vorher 209), 6 neue mit `markthaus:`-Präfix:

- `hubGain` — mitten im Kontorgebiet 0, am Rand mehr, draußen am meisten; Berg zählt nicht, ein
  älterer *fremder* Hub nimmt den Gewinn weg, eine Nicht-Hub-Def liefert 0.
- Das Fenster folgt den Hubs: mit angebundenem Markthaus baut die KI außerhalb des Kontorradius,
  ohne bleibt sie drin (Gegenprobe).
- Die Erweiterungsphase baut nach Landgewinn; mit unerreichbar hohem `minGain` baut sie nichts —
  **und `st.fails` bleibt 0** (der Blockade-Gegentest).
- `ruleApplies` lässt die Regel auf jeder Stufe zu, auch der leichten; Gegenprobe mit `minEconomy 2`.
- Der Lager-Rückfall, an genau der Topologie, die ihn braucht (zwei Straßennetze, verbunden nur über
  das Markthaus; der Hof im `fetchRadius` der Mühle, aber außerhalb beider Hub-Radien, sonst holt ein
  Hub-Karren ihn leer und die alte Logik käme gar nicht in die Bredouille). Ohne den Fix schlägt der
  Test fehl — nachgeprüft.
- Jeder `AiGoal`-Wert überlebt den Spielstand.

Angepasst: die gepinnten Referenz-Hashes, `rules[9]` (Regelform), der `buildRange`-Test (entfällt),
`m20: resourceCheck` (Kontorradius 10 statt der gestutzten 3, sonst wählen 1 und 4 Kandidaten im
9×9-Fenster zwangsläufig gleich) und `m20: profil-wirkung` (Tempo statt Endstand). Der Kolonie-Test
prüft jetzt, dass am Ende ein bewohntes Bürgerhaus **steht**, statt dass Tabak/Alkohol im Lager
**liegt** — seit die Karren zuverlässiger fahren, ist das Lager am Stichtag gerade dann leer, wenn
alles funktioniert.

## Offen

- **Die 18 ms auf 512² mit vier Gegnern** sind die gleichzeitige Koloniegründung, nicht die
  Erweiterung. Lohnt einen eigenen Blick (`kontorSpot` scannt eine Insel-BBox, dazu die Wassersuche).
- **Nach 90 Minuten liegt leicht bei den Steuern vor normal** (835 gegen 700). Der Grund ist nicht die
  Fläche, sondern die Kolonie: normal und schwer zahlen für sie und ernten Bürger, leicht baut
  daheim dicht und günstig. Als Wettlauf ist die Reihenfolge intakt (siehe Tempo-Tabelle), als
  Dauerzustand nicht. Wer das ändern will, dreht an der Kolonie, nicht am Baugebiet.
- Die Erweiterungsphase sucht in jeder Runde, auch auf einer längst ausgereizten Insel — gebremst nur
  durch das Viertel-Budget. Ein Merker in `AiState` wäre billiger, kostet aber Hash und Save.
- `AiRule::minGain` ist bewusst absolut (Tiles). Auf einer sehr kleinen Insel könnte ein Anteil am
  Inselland die bessere Größe sein.
