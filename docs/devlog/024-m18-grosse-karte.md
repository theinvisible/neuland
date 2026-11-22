# 024 — M18: Große Karte (512² spielbar, 1024² in Sicht)

*Entwurf, wird während M18 fortgeschrieben. Stand: 2026-09-02.*

## Ausgangslage und Reihenfolge

PLAN.md legt fest: alles, was verhaltensgleich sein soll, wird am 160²-Hash bewiesen, **bevor** die Karte
wechselt. Nach Rückmeldung am 2026-09-02 wechselt die Karte gar nicht: die 160²-Karte bleibt Standard, die
512²-Karte kommt als wählbare zweite Karte dazu (Startmenü, 18.8). Damit gilt der Referenz-Hash durch den
ganzen Meilenstein.

Referenz (Release, HEAD `ffc9fed`, vor jeder Änderung nachgemessen): `sim_headless --minutes 30` =
`36801cf12a4f7d9b`, `--no-ai` = `6fda83231bdee897`, `--minutes 15` = `bed6175456f51221`.

## 18.1 Messbarkeit

- `sim/stats.h`: `thread_local SimStats` mit Zählern für `roadReach`, `roadPath` (Aufrufe + Tiles), Wasser-A*
  (Suchen, Knoten, teuerste Suche), Kandidaten-Scans in `pickProducer` / `hasReachableConsumer` / `pickHub`.
  Nie in der `World`, hash- und save-neutral (Test).
- `sim_headless --map <islands.json>`, `--map-size WxH`, Zählerblock am Ende, teuerster Einzeltick, Peak Working
  Set (Win32/`/proc`). `neuland --map <islands.json>`.
- `assets/defs/islands_512.json` (6 Inseln, „Neuland") und `assets/scenarios/demo_512.json`.
- Die drei Referenz-Hashes sind erstmals als **Test gepinnt** (`m18: referenz-hashes …`), dazu die Kennzahl
  „erster Bürger" (5723 mit KI, 5725 ohne — die dokumentierte `--no-ai`-Abweichung).

**Stolperstein 1 — das Szenario stand nur halb.** `buildSettlement` suchte Bauplätze in einem fest verdrahteten
Fenster von 21×19 Tiles um das Kontor. Auf der großen Nordland-Insel liegt das Kontor an der Südküste; im Fenster
passten nur Fischer und Häuser, Holzfäller, Farmen, Mühle, Bäckerei, Weberei und Markthaus fielen **still** aus —
der erste 512²-Lauf zeigte 30 Minuten lang null Siedler, während die KI auf Ostwacht 90 Einwohner hatte. Genau der
Stolperstein „Der Test muss die Zielgröße treffen" aus Devlog 017, nur an anderer Stelle.
Behoben durch Daten statt Code-Konstanten: `Scenario::window` (JSON `"window": {x,y,w,h}`, relativ zum Kontor,
Default = das alte Fenster ⇒ 160²-Hash unverändert), zusätzlich je Build-Schritt der Zeitleiste ein eigenes
Fenster — Kontor B liegt an einer anderen Küste und braucht eine andere Richtung. Und `buildSettlement` **warnt**
jetzt, wenn ein Posten nicht vollständig gesetzt wurde (mit Fenster, Holz, Geld), statt zu schweigen.

**Stolperstein 2 — Markthaus ohne Platz.** Nach dem größeren Fenster fehlte noch das Markthaus: Baumaterial reichte
(Holz 75), aber im Kontor-Radius 12 war nach 24 Feldern kein 2×2-Platz mit Straßenweg mehr frei (halber Radius liegt
im Wasser). Lösung im Szenario: Markthaus vor die Farmen. Danach steht `demo_512` vollständig, ohne Warnung:
Kontor B bei Tick 3000 gegründet, erster Bürger bei Tick **7305** (160²: 5723), 100 Bürger nach 30 Minuten.

**Messbasis 160² vs 512² (Release, `--minutes 30`, vor 18.3):**

| | 160² demo | 512² demo_512 |
|---|---|---|
| Gebäude + Straßen | 111 + 125 | 141 + 145 |
| `roadPath` Aufrufe (Tiles) | 2 123 (39 069) | 4 822 (67 648) |
| Wasser-A* Suchen / Knoten / max | 49 / 71 544 / 1 506 | 16 / 109 360 / **7 305** |
| Scans Produzenten / Verbraucher / Hubs | 1,94 M / 0,96 M / 0,14 M | 1,83 M / 1,52 M / 0,15 M |
| teuerster Tick | ~300 µs (Tick 1601, `sail`) | **~1 650 µs** (Tick 1601, `sail`) |
| Ticks/s | ~141 000 | ~73 000 |
| Peak Working Set | 6,8 MiB | 24,4 MiB |

Der teuerste Tick ist auf beiden Karten der Segelbefehl — eine einzelne Wasser-A*-Suche (7 305 Knoten bei 512²):
die Spitze aus 18.5.

## 18.2 Minimap

`ui/minimap_image.*` (SDL-frei, in `sim_tests`): Block = `ceil(max(size)/256)`, zweistufige Dominanzregel
(gebaut > häufigste Landklasse > häufigstes Wasser, Gleichstände geregelt). Bei Block 1 bitgleich zur alten
Direktabtastung (Test über die bebaute Demo-Welt). `Minimap::rebuild` legt bei Größenwechsel die 256er-Seite neu
an — der Shelf-Packer kennt keine Freigabe, vorher blieb die Minimap nach dem Laden eines Stands anderer Größe leer
(„Atlas voll"). `Minimap::size()` bleibt die Weltgröße, das HUD blieb unverändert.

## 18.3 consumerMemo

Ergebnisgleich per Konstruktion (Test mit zwei Welten gleicher Tick-Nummern im Wechsel), Hash bitgleich. **Gemessen
bringt es fast nichts:** `roadPath` 2 123 → 2 118, Verbraucher-Scans −1,4 % bei 160², bei 512² unverändert. Grund:
mit den echten `retryTicks` fahren die beiden Kontor-Karren in verschiedenen Ticks los, die Frage wird je Tick nur
einmal je Produzent gestellt. PLAN.md nannte das Memo „den billigsten großen Hebel" — das stimmte für die Struktur,
nicht für die Zahlen. Bleibt drin (O(B) Bytes je Tick, wirkt sobald mehrere Hubs dieselben Produzenten sehen), der
Hebel ist 18.4.

## 18.4 Spatial Index

Im `ProduceScratch`, je Tick neu (`buildIndex`, ein O(B)-Lauf mit Zähl- und Füllpass): Hub-Listen je (Insel, Partei)
mit Handle (CSR) und ein 16-Tiles-Gitter über die Ursprünge aller Betriebe. Abfragen: `pickProducer`,
`hasReachableConsumer` (Rechteck mit dem **maximalen** Fetch-Radius aller Verarbeiter, weil der exakte Filter den
Radius des Verbrauchers nutzt), `pickHub`, `hubConnected` in `produce()` und `updatePopulation`. Gleichstände
brechen explizit über den kleineren Handle — was der handle-aufsteigende Vollscan implizit tat. Tests: Superset
(300 Zufallsrechtecke gegen Brute-Force), Auswahl gegen das kopierte alte Orakel über 40 Runden gewürfelter
Bestände (> 1 000 Vergleiche, viele Gleichstände), Hub-Listen gegen den linearen `hubActive`-Lauf.

**Nicht umgestellt** (Abweichung zu PLAN.md 18.4): `territoryCheck`/`inHubReach`/`islandCapacity`/
`coveredByResourceOwner` in `buildings.cpp` — sie laufen auf dem Command- und Frame-Pfad mit der `hubActive`-Spanne
und ohne `ProduceScratch`, O(B) je Command, kein B²-Posten.

| Release, `--minutes 30` | 160² vorher | 160² nachher | 512² vorher | 512² nachher |
|---|---|---|---|---|
| Scans Produzenten | 1 935 563 | **65 956** | 1 831 174 | **59 947** |
| Scans Verbraucher | 941 507 | **38 649** | 1 524 971 | **51 959** |
| Scans Hubs | 139 519 | **914** | 147 605 | **1 054** |
| Ticks/s | ~141 000 | ~132 000 | ~73 000 | ~68 000 |
| `worldHash` | `36801cf1…` | **gleich** | `d4ba66e4…` | **gleich** |

Ehrlich gelesen: die Scans fallen um 96–99 %, die Zeit je Tick steigt um ~4 %. Bei 236 bzw. 286 Gebäuden kostet
der Indexaufbau (zwei Läufe über alle Gebäude je Tick) so viel wie die gesparten Frühausstiege (`!alive`,
`island !=`, ~1–2 ns je Kandidat). Der Gewinn ist **asymptotisch**: die Arbeit je Dispatch hängt jetzt an der
lokalen Dichte, nicht an B — und B wächst mit Straßen (M19: ~70 % von B) und Karte. Auf der heutigen Karte ist es ein
Nullsummenspiel; die Superlinearität aus Devlog 017 ist strukturell weg (Skalierungsprobe am Ende).

## 18.5 Pfad-Spitzen

`NavDef::maxNodes` (Heap-Pops, danach „kein Weg") und `NavDef::waterSearchRadius` (Ringe von `nearestWater`) aus
`ships.json`: 120 000 und 48. Defaults (4 M / 4096) so hoch, dass keine Karte sie erreicht. Gemessen braucht die
160²-Demo maximal 1 506 Knoten je Suche, die 512²-Demo 7 305 — beide Hashes unverändert. `nearestWater` hatte genau
einen Aufrufer (`findWaterPath`), also keine Signaturänderung nach außen. Der teuerste Tick der 512²-Demo bleibt der
Segelbefehl mit ~1,65 ms (eine Suche, 7 305 Knoten) — im 100-ms-Budget kein Problem; die Grenze schützt vor der
erfolglosen Suche, die den ganzen Ozean (~200 k Wasser-Tiles bei 512², ~1 M bei 1024²) durchkämmen würde.

## 18.6 Publish und Speicher — gemessen, nicht gebaut

Auslösebedingung stand vorab fest: `tileEpoch` nur bei publish > 1 ms oder gerissenem Speicherbudget.

| `neuland --demo --skip 9000 --novsync --nosound`, Release, F1 | 160² | 512² (`--map islands_512 --scenario demo_512`) |
|---|---|---|
| Tick / Publish | 0,07 / **0,03 ms** | 0,29 / **0,22 ms** |
| KI Denken / Barriere | 0,04 / 0,04 ms | 0,20 / 0,16 ms |
| Working Set / Private Bytes | 341 / 586 MiB | 364 / 612 MiB |
| fps (1280×720) | 2 079 | 1 607 |

Publish 0,22 ms (PLAN.md rechnete 0,1) — weit unter der Schwelle; +23 MiB Working Set für die 8-fache Tile-Zahl,
gegen ~340 MiB Grundlast der Atlanten. **Nicht gebaut**, wie erwartet. Die Atlanten dominieren weiter (18.7).

Nebenbefund derselben Läufe: das F1-Panel zeigte `worldHash` bei Tick 9093 (160²) bzw. 9119 (512²);
`sim_headless --ticks 9093` und `--ticks 9119` (mit `--map`/`--scenario`) liefern **dieselben** Werte
(`6cf021040ce8f0d1`, `0e2b71d8c2569603`) — Sim-Thread plus KI-Thread im Spiel gegen den einthreadigen Lauf,
bitgleich auch auf 512². Dafür bekam `neuland` den Schalter `--scenario <file>` (wie `sim_headless`).

## 18.7 Atlas-Schattenkopie — vertagt

Entscheidungsregel aus dem Plan: nur bauen, wenn das Working Set bei 512² über ~700 MiB liegt. Gemessen 364 MiB
(Private Bytes 612 MiB). Die 64-MB-Schattenkopie je Atlas-Seite bleibt der größte Posten, hängt aber nicht an der
Karte — **vertagt**, Hebel und Entwurf stehen in PLAN.md 18.7.

## 18.8 Kartenwahl statt Kartenwechsel, Save v6

**Rückmeldung während der Arbeit (2026-09-02):** die alte Karte bleibt, die große kommt dazu, beim Spielstart wählt
man. Das ersparte den geplanten Hash-Bruch komplett — und machte aus 18.8 ein Menü plus die Naht.

- **Startmenü** „Neues Spiel — Karte wählen" (Sprite-HUD, Muster Spielstand-Panel): eine Zeile je
  `assets/defs/islands*.json` mit Name, Größe, Inselzahl (`Defs::peekMap`, reines JSON-Lesen) und „Spielen";
  dazu „Laden…" und „Schließen". Beim Start offen, wenn weder `--demo`, `--load`, `--map` noch `--skip` den
  Start bestimmen; später über „+" in der Top-Bar. „Spielen" = `startMap`: Sim anhalten und leerlaufen lassen
  (der Sim-Thread liest `mapgen()` nur im Reset — deshalb erst `waitIdle`, dann `loadIslands`, dann
  `requestReset`), Zeitleiste verwerfen, Kamera aufs Kontor. Die Standardkarte heißt jetzt „Kleine See".
- **Save v6**: `kSaveVersion = 6`, `kMinReadableVersion = 5`. `decodeSave` prüft den Bereich und reicht die
  Container-Version durch; `loadGame`/`saveInfo` verlangen, dass Container- und Dokument-Version übereinstimmen
  (zusammengeklebte Payload ⇒ `Corrupt`). `worldFromJson` arbeitet auf dem Migrationspfad auf einer Kopie
  (`migrateChain` → `migrate5to6`: `meta.mapName = "unbekannt"`, `mapSize` aus `world.size`), `readWorld` und
  seine Strukturprüfungen bleiben unverändert. **Hash-Regel:** für die aktuelle Version hart wie immer
  (`HashMismatch`); migriert wird der gespeicherte Hash nur protokolliert, `SaveMeta::migrated` sagt es dem Spiel
  (Toast „v5 migriert"). `mapSize` kommt beim Schreiben **und** Lesen aus `World::size` — eine Quelle, kein
  „{0,0} für v5" wie im Plan angenommen.
- `SaveMeta::mapName` stammt aus `islands.json "name"` → `MapGenConfig::name` → `Game::mapName_`; beim Laden aus dem
  Stand, ein v5-Stand bleibt auch nach erneutem Speichern „unbekannt" — nichts wird geraten. Die Slot-Liste zeigt
  Karte und Größe (zwei kleine Zeilen) und „wird migriert" bei v5; sie wird nur noch beim Öffnen und nach dem
  Speichern neu gelesen — `saveInfo` dekodiert die ganze CBOR-Payload, bei 512² Millisekunden je Slot, das war je
  Sekunde × 5 Slots zu viel.
- **Fixture** `tests/fixtures/v5_demo.sav` (48 KB): mit dem v5-Schreiber erzeugt (`sim_headless --minutes 3 --save`)
  **bevor** die Version wechselte — sonst wäre es eine v6-Datei mit einer 5 drin. Der Test lädt sie migriert, prüft
  Tick 1800, 160², Hash `4650e9ff20b4084e`, spielt 100 Ticks weiter und speichert als v6 zurück. Er pinnt bewusst
  die Def-IDs: ändern sich `buildings.json`/`goods.json`-IDs, fällt er mit `UnknownId`, und das ist dann eine
  Entscheidung, keine Überraschung.

Sichtprüfung (1280×720, Release): Menü mit beiden Karten, „Spielen" auf Neuland ⇒ neue 512²-Welt (Minimap 6 Inseln,
Uhr auf null), F5 ⇒ `quick.sav` mit `NEULANDS` Version 6 und `Karte 'Neuland' 512x512` (headless `--load`),
`neuland --load quick.sav` startet direkt in der 512²-Welt.

## Skalierungsprobe und Abnahme

HEAD-Baseline auf **dieser** Maschine (zweiter PC) per `git stash`, weil die Devlog-017-Zahlen von einem anderen
Rechner stammen (dort 288 k Ticks/s für die Demo, hier ~135 k — Faktor 2 Maschine, nicht Code):

| Release, 30 Spielminuten, µs je Tick | HEAD `ffc9fed` | nach M18 |
|---|---|---|
| 160² `start` (6 Karren) | 4,2–4,4 | 4,6 |
| 160² `bis_buerger` (10 Karren) | 6,0 | 6,2 |
| 160² `demo` (13 Karren) | 7,2–7,5 | 7,5 |
| 512² `start` | — | 10,9 |
| 512² `demo_512` (25 Karren) | — | 14,4 |

Die Reihe `start → demo` wächst hier 1 : 1,4 : 1,7 — vorher wie nachher. Die Superlinearität aus Devlog 017
(1 : 2,1 : 3,4) ist auf dieser Maschine schon in der Baseline nicht sichtbar: die festen Kosten je Tick
(`roadReach` über die ganze Karte, Snapshot-Publish im Spiel) dominieren bei diesen Größen, und genau dort ändert
M18 nichts. Was M18 geändert hat, zeigen die Zähler: die Arbeit je Dispatch hängt an der lokalen Dichte (Scans
−96 … −99 %), nicht mehr an B. Bei 512² kostet ein Tick etwa das Doppelte — `roadReach` und die Scratch-Puffer sind
8× größer — und bleibt bei ~14 µs von 100 000 µs Budget.

**Abnahme:** 512²-Karte läuft 30 Spielminuten mit Gegner (100 Bürger, KI 90 Siedler); `d4ba66e4726a604a` dreimal
identisch und bitgleich zwischen Spiel (Sim-Thread + KI-Thread) und `sim_headless`; die drei 160²-Referenzen
unverändert und gepinnt; Minimap sichtbar, klickbar, Kamera-Raute am Kontor; teuerster Tick 1,65 ms (Segelbefehl);
Peak Working Set 6,8 → 24,4 MiB headless, 341 → 364 MiB im Spiel; Debug und Release warnungsfrei, 135/135 Tests.

## Abweichungen vom Plan (PLAN.md 18.x)

1. 18.4 nannte `inHubReach`/`territoryCheck`/`islandCapacity`/`coveredByResourceOwner` als Index-Nutzer — sie leben
   auf dem Command-Pfad ohne `ProduceScratch`; umgestellt wurden die fünf Stellen im Tick.
2. 18.4 „`reachRect(origin, fp, radius)`" — für `hasReachableConsumer` muss es der def-weite maximale Fetch-Radius sein.
3. 18.8 wurde zur Kartenwahl; der Hash-Bruch entfiel; `mapSize` kommt aus `world.size`, nicht „{0,0} für v5".
4. 18.5 `nearestWater` brauchte keinen `NavDef`-Parameter (einziger Aufrufer `findWaterPath`).
5. 18.3 war nicht „der billigste große Hebel" — gemessen ~0 %.
6. Neu und nicht geplant: Szenario-Fenster als Daten samt Warnung, `neuland --scenario`, `Defs::peekMap`.
