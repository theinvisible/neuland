# THREADING.md — Nebenläufigkeit: Zielbild, Regeln, Stufenplan

**Status:** M12–M16 gebaut. **M17 (Netzwerk-Lockstep) ist zurückgestellt** (2026-09-01) — der Grundstein
liegt (Slots, `seq`, Barriere, Journal, `--sync-*`), weitergebaut wird an M18–M23, siehe
[PLAN.md](PLAN.md) „Weiterer Fahrplan". Stand: nach Devlog 022.

Dieses Dokument beschreibt, wie `neuland` auf mehrere Threads gebracht wird — Sim, Rendering und
**je Gegner-KI ein eigener Thread** — ohne den Determinismus zu verlieren. Es ist bewusst ein
Regelwerk und kein Tutorial: Wer sich daran hält, kann Nebenläufigkeit einbauen, ohne die eiserne
Regel 2 aus [CLAUDE.md](CLAUDE.md) versehentlich zu brechen.

## 1. Ausgangslage: das ist Vorsorge, kein Notfall

Devlog 017 hat gemessen (Release, Demo-Szenario):

| Größe | Ist-Wert | Budget | Auslastung |
|---|---|---|---|
| Sim-Tick | ~3,4 µs | 100 ms | **0,003 %** |
| Tick-Durchsatz | 288 k Ticks/s | 10/s nötig | ~29 000× Echtzeit |
| `prepare()` CPU | 0,16–0,30 ms | ~4 ms @240 fps | ~6 % |

**Ein Sim-Thread bringt heute exakt null Performance.** Er lohnt erst, wenn der Tick ~30 ms
überschreitet — davon sind wir Faktor 10 000 entfernt. M15 hat das nachgemessen und bestätigt: mit
Thread 240 fps / 4,13 ms, ohne (`--sync-sim`) 240 fps / 4,24 ms, der Unterschied ist Rauschen.
Gebaut wird das hier aus zwei anderen Gründen:

1. **Gegner-KI.** 3–4 KIs, jede mit eigenem Thread, jede mit einem eigenen Zeitbudget zum Denken.
   Das ist ein Nebenläufigkeits-*Feature*, kein Performance-Fix.
2. **Kopfzeile für später.** Komplexe Produktionsketten und viele Interaktionen könnten den Tick
   irgendwann wirklich teuer machen. Wenn die Architektur dann schon stimmt, ist das ein Schalter
   statt eines Umbaus.

Die gute Nachricht: Die Grundsätze aus [PLAN.md](PLAN.md) haben die Engine bereits fast dorthin
gebracht, ohne dass das je das Ziel war.

| Was Threading braucht | Zustand heute |
|---|---|
| Sim ohne Fenster/GPU-Bindung | ✅ `neuland_core` (sim/data/core) ohne SDL, läuft headless |
| Ein einziger Mutationspunkt | ✅ `sim::step()`, `sim/commands.cpp:106` |
| Input nur über serialisierbare Befehle | ✅ Command-Queue, `sim/commands.h:69` |
| Kopierbarer Weltzustand | ✅ `World` ist POD-Aggregat ohne Zeiger, `sim/world.h:155` |
| Thread-lokaler Arbeitsspeicher | ✅ `static thread_local` Scratch, `sim/commands.cpp:107` |
| Interpolation zwischen Ticks | ✅ `alpha` aus `app.cpp:147`, genutzt von Karren und Schiffen |
| Keine Float-Reihenfolge-Abhängigkeit | ✅ der ganze Tick ist Ganzzahl-Arithmetik (siehe §6) |
| Spieler-/Besitzbegriff | ✅ M12 — `Player`, `owner`, `PlayerCommand`, Territorium (siehe §5) |
| Snapshot zwischen Sim und Render | ✅ M13 — `sim::Snapshot`, Welt privat in `game::SimHost` (siehe §4) |
| Sim auf eigenem Thread, eigene Uhr | ✅ M15 — `game::SimRunner`, Puffer-Ring + Lease (siehe §4, §10) |
| KI je Partei auf eigenem Thread | ✅ M16 — Planer-Pool, Barriere, `(tick, slot, seq)` (siehe §6, §7) |

## 2. Zielbild

```
┌─ Main-/Render-Thread ──────────────────────────────────────────┐
│  SDL_PollEvent · ImGui · GPU · HUD · Ton nachfüllen · Atlas    │
│  liest: Snapshot(N)            schreibt: Spieler-Commands      │
└────────────────────────────────────────────────────────────────┘
            ↑ Snapshot(N)                  ↓ Commands (Slot 0)
┌─ Sim-Thread ───────────────────────────────────────────────────┐
│  besitzt die World · führt sim::step() bei 10 Hz               │
│  sammelt Commands aller Slots, sortiert (slot, seq)            │
└────────────────────────────────────────────────────────────────┘
            ↑ Snapshot(N)                  ↓ Commands (Slot 1..n)
┌─ KI-Thread 1 ─┐ ┌─ KI-Thread 2 ─┐ ┌─ KI-Thread 3 ─┐
│ liest Snapshot│ │               │ │               │  (später: Netzwerk-
│ plant für N+1 │ │      …        │ │      …        │   Peers, gleiche Slots)
└───────────────┘ └───────────────┘ └───────────────┘
```

Der Sim-Thread hat ein fertiges Zeitfenster vorgefunden: Die einzige echte Blockade im Loop ist
`SDL_WaitAndAcquireGPUSwapchainTexture` (`gfx/gpu_device.cpp:58`), und der Tick lief davor. Diese
VSync-Wartezeit lag brach und wird seit M15 mitgenutzt — der Loop in `App::run` hat keinen
Akkumulator mehr, die Sim taktet sich selbst (`game/sim_runner.cpp`).

## 3. Eiserne Regeln der Nebenläufigkeit

Diese Regeln ergänzen die aus [CLAUDE.md](CLAUDE.md). Sie sind so gewählt, dass ihre Einhaltung
*prüfbar* ist — jede lässt sich per Grep oder Test kontrollieren.

**R1 — `neuland_core` bleibt thread-agnostisch.** Kein `<thread>`, `<mutex>`, `<atomic>`,
`<condition_variable>` in `src/sim`, `src/data`, `src/core`. Threading ist Orchestrierung
*oberhalb* der Sim. Sonst fällt Grundsatz 1 (headless in `sim_tests` und `sim_headless`).
`thread_local` bleibt erlaubt — es ist eine Aussage über Arbeitsspeicher, keine Synchronisation.

**R2 — Genau ein Thread besitzt die Welt schreibend.** Der Sim-Thread. Alle anderen lesen
ausschließlich Snapshots. Es gibt keine geteilte veränderliche Welt.

**R3 — Jede Mutation im laufenden Spiel geht durch `sim::step()`.** Also durch Commands. Kein
zweiter Schreibpfad, für niemanden — auch nicht für die KI.

**R4 — Command-Reihenfolge ist `(tick, slot, seq)`.** Niemals Ankunftszeit, niemals Thread-ID.
Das ist die zentrale Determinismus-Zusage; der Test "commands: replay ist deterministisch, reihenfolge zaehlt"
(`tests/test_buildings.cpp`) zeigt, dass vertauschte
Reihenfolge den `worldHash` ändert.

**R5 — Keine Uhr in Entscheidungen.** Kein `steady_clock`, kein `hardware_concurrency()`, keine
Thread-ID darf beeinflussen, *was* die Sim oder eine KI tut. Messen ja, entscheiden nein.

**R6 — Ein RNG-Strom je Slot.** Geseedet aus `(worldSeed, slot, tick)`. `core/rng.h` hat den
Zustand pro Instanz und ist dafür gebaut (SplitMix64). Achtung: RNG-Zustand, der über Ticks
*lebt*, gehört in die `World` — sonst ist der Lauf nicht replay-fähig und nicht speicherbar.

**R7 — Scratch-Puffer sind thread-gebunden.** Nie zwischen Threads geteilt. Die bestehenden
`ProduceScratch`/`NavScratch`/`RoadScratch`/`Visited` erfüllen das per `thread_local`; wer neuen
Arbeitsspeicher anlegt, hält sich daran.

**R8 — Kein Zeiger in die Welt überlebt eine Tick-Grenze.** Handles statt Zeiger. Das gilt heute
schon durchgängig — `Game::selected_` ist ein `u16`, und `selectedBuilding()` (`game.cpp:369`)
validiert gegen `origin`, um Handle-Wiederverwendung nach Abriss zu erkennen. Dieses Muster ist
der Maßstab.

**R9 — Die KI hat keine Sonderrechte.** Sie liest einen `const`-Snapshot und schreibt Commands.
Keine direkten Weltzugriffe, keine eigenen Sim-Funktionen, keine Ausnahmen bei der Prüfung.

**R10 — Jede Nebenläufigkeits-Änderung braucht einen Determinismustest mit variierender
Threadzahl _und_ den Gegentest** (siehe §7). Ein einzelner Vergleich beweist nichts: ein Race kann
zweimal hintereinander gleich ausgehen.

**R11 — Kein Mutex um die Welt.** Wer einen braucht, hat den Snapshot falsch geschnitten. Der
Datenfluss ist Einbahn: Sim → Snapshot → Leser, Leser → Command-Queue → Sim.

**R12 — `worldHash` bleibt sequenziell.** FNV-1a (`core/hash.h`) ist eine verkettete Funktion; sie
zu parallelisieren würde den Wert ändern und **alle** Referenz-Hashes in `docs/devlog/*`
entwerten. Falls Hashing je zum Engpass wird, ist das eine eigene, bewusste Entscheidung.

**R13 — Der Textkatalog gehört dem Main-Thread.** `tr`/`trn`/`trName` (`core/i18n.h`, Devlog 069) lesen ihn ohne Sperre, und
`Game::frame` tauscht ihn beim Sprachwechsel zwischen zwei Frames aus. Sim und KI liefern deshalb englische Namen
(`placeErrorName` …), übersetzt wird erst im HUD. Prüfbar: kein `tr(` in `src/sim`.

## 4. Snapshot-Design ✅ (M13, erledigt)

### Warum das der einfachste Teil war

`sim::World` stand an **genau einer Stelle** in `Game`. Direkten Namenszugriff gab es nur in
`game.cpp` (71×) und `game_hud.cpp` (73×) — und `game_hud.cpp` enthielt **keinen einzigen
Schreibzugriff**. Alles andere nahm die Welt bereits als `const sim::World&`-Parameter entgegen:
`ui/info_model.*`, `audio/soundscape.*`, `game/minimap.*`, `game/build_mode.*`, `game/carts.*`,
`game/ships.*`, `data/save.*`. Es gab also eine einzige Injektionsstelle und genau **drei**
Mutationsstellen (`resetWorld`, `loadFrom`, `tick`).

Und: **es existierte kein einziger über Frame-Grenzen gehaltener Zeiger in die Welt.** Alle
`const Building*`/`Island*`/`Cart*`/`Ship*` sind lokale Variablen oder `if`-Init-Statements.
Persistenter Zustand ist ausnahmslos Handle oder Wert (R8). Das war die Vorbedingung, und sie war
bereits erfüllt.

### Was M13 gebaut hat

```cpp
struct Snapshot {                              // sim/snapshot.h, neuland_core (headless testbar)
    World world;                               // volle Kopie, Stufe 1 wie unten begruendet
    std::vector<u8> hubActive;                 // Index = Handle, aus roadReach
    std::array<TierStats, kMaxTiers> tiers{};  // Kennzahlen der Sicht-Partei (frueher Game::stats_)
    i64 taxH = 0, upkeepH = 0;
    std::vector<i32> capacity;                 // je Insel (Index = Island::id)
    u8 viewPlayer = 1;
};
void publish(const World&, const SimDefs&, u8 viewPlayer, RoadScratch&, Snapshot& out);
```

Die lebende Welt liegt **privat** in `game::SimHost` (`src/game/sim_host.h`), nach außen gibt es nur
`const Snapshot&`. R2 ist damit vom Compiler durchgesetzt und nicht per Disziplin. Jede Methode, die
die Welt ändert, endet mit `publish()` — ein Snapshot kann nicht veralten, und `Game::statsTick_`
(die frühere Gültigkeitsmarke) ist ersatzlos entfallen.

Der `RoadScratch` gehört dem Aufrufer (R7), nicht dem Snapshot: sonst schleppte jeder Puffer 9 B/Tile
Arbeitsspeicher mit, den kein Leser anfasst.

**Puffer-Wiederverwendung ist Vertrag.** `out.world = w` recycelt die Kapazität der Vektoren (auch
der verschachtelten `Cart::path`/`Ship::path`); nach dem Aufwärmen ist publish reines memcpy ohne
Allokation. Der Snapshot darf deshalb nie als Ganzes neu angelegt oder per Wert herumgereicht
werden. Ein Test hält das über `snap.world.tiles.data()` fest.

**`hubActive` war der eigentliche Gewinn.** `sim::canPlace` fährt intern einen kartenweiten
`roadReach`, und der Ghost rief es je *gezogenem Tile* auf — ein Straßen-Drag über 20 Tiles waren 20
kartenweite BFS pro Frame. Dasselbe bei `sim::islandCapacity` aus `info_model` und dem Schiffs-Panel.
Beide haben jetzt eine Überladung mit `std::span<const u8> hubActive` (Muster wie `inHubReach`).
Gemessen am selben Drag: `prepare()` 0,38 → 0,25 ms. Der Posten skaliert mit der Kartenfläche.

### Warum die volle Kopie (Stufe 1) bleibt

Gemessen bei 160×160: **0,01 ms je publish**, im F1-Panel getrennt ausgewiesen. Gegen ein
Tickbudget von 100 ms ist das nichts. Bei 1024² wären allein die Tiles 8,4 MB, also grob 0,4 ms —
auch das trägt noch.

Verschlankt wird, wenn die Messung es fordert. Der Ansatzpunkt ist dann klar:

- `tiles` dominiert die Größe (8,4 MB bei 1024²), ändert sich aber **nur** über `placeBuilding` und
  `placeRoad` (seit Devlog 027 roden beide Wald unter dem Footprint), `demolish`, `PlantForest` und
  `ClearForest` — also eine Handvoll Tiles pro Tick. Copy-on-write oder ein Delta-Log liegt nahe; ein
  `tileEpoch` in `World` (aus `worldHash` ausgenommen, von diesen Schreibern erhöht) würde reichen, um
  die Kopie zu überspringen.
- Teuer sind sonst die verschachtelten Allokationen: `Cart::path`, `Ship::path`,
  `TradeRoute::stops[].goods`, `Island::name`. Solange der Snapshot wiederverwendet wird, fallen sie
  nach dem Aufwärmen weg — und bleiben es auch bei mehreren Puffern, weil jeder Slot recycelt wird
  (siehe unten).

### Mehrfachpufferung ✅ (M15)

Ein Puffer trägt nur, solange Schreiber und Leser derselbe Thread sind. Seit M15 hält `game::SimRunner`
einen **Ring aus drei Snapshots**; `SimHost` hat seinen Puffer dafür abgegeben und veröffentlicht in
einen, den der Aufrufer stellt.

```cpp
struct Slot { sim::Snapshot snap; f64 stamp; int refs; };   // stamp = Echtzeit der Veroeffentlichung
std::array<Slot, 3> pool_;   int published_ = -1;
SnapshotLease acquire();     // ++refs auf published_; solange das Lease lebt, bleibt der Puffer stehen
```

**Der Mutex schützt die Übergabe-Buchhaltung, nicht die Welt** (R11): welcher Slot ist veröffentlicht,
wer hält ihn. Er wird für Nanosekunden gehalten; `sim::publish` läuft außerhalb, in einen Slot, den
außer dem Sim-Thread niemand sehen kann. Der Sim-Thread wählt einen Slot mit `refs == 0`, der nicht
der veröffentlichte ist — `acquire()` gibt nur den veröffentlichten heraus, ein Puffer kann also nie
unter einem Leser wegbrechen. Findet er keinen (bei einem Leser praktisch nie), tickt die Welt in
einen Notpuffer weiter, der nicht veröffentlicht wird; das F1-Panel zählt solche Fälle.

**Ein Lease je Frame.** `Game` pachtet in `beginFrame()` genau einen Snapshot, den `event()`,
`frame()`, `gui()` und `prepare()` gemeinsam sehen. Pflicht, nicht Kosmetik: `prepare()` eicht mit
`overlay_` einen kartengroßen Cache darauf, und HUD-Funktionen halten Referenzen hinein über hunderte
Zeilen.

**Die Zusage „publish alloziert nicht" gilt weiter — je Slot.** Jeder Slot wird recycelt, also greift
`out.world = w` dort genauso. Die verschachtelten Allokationen (`Cart::path`, `Ship::path`,
`TradeRoute::stops[].goods`, `Island::name`) kommen deshalb **nicht** zurück; nur die *Anzahl* der
Puffer steigt. Gemessen: **+0,7 MB** bei 160×160 (295,5 gegen 294,8 MB Working Set). Bei 1024²
wären es ~+17 MB — dann lohnt der `tileEpoch`-Hebel oben, heute nicht.

`Game::stats_` und `Game::roads_` (aus Devlog 017) sind im Snapshot aufgegangen; die
Gültigkeitsprüfung ist damit weg, wie hier vorhergesagt.

### Was der Renderer zwischen zwei Ticks tut

`alpha` wird von `CartRenderer::position()` und `ShipRenderer::position()` benutzt; beide lesen `path`
und `progress` aus dem Snapshot statt aus der lebenden Welt. **Woher `alpha` kommt, hat M15 geändert:**
statt aus dem Akkumulator im Render-Loop (den es nicht mehr gibt) aus dem **Alter des gehaltenen
Snapshots**:

```cpp
alpha = clamp((jetzt - lease.stamp()) * timeScale / kTickSeconds, 0, 1);
```

Bei Pause liefert der Runner −1 und `Game` hält den letzten Wert — zöge man `alpha` auf 0, sprängen
Karren und Schiffe im Moment des Pausierens zurück. Die Abnahme ist unverändert der Weg durch die
komplette Spielschleife: `neuland --demo --skip 9000` ⇒ `bed6175456f51221`, bitgleich mit
`sim_headless --minutes 15`, mit *und* ohne Thread.


## 5. Spieler- und Besitzmodell — die eigentliche Voraussetzung ✅ (M12, erledigt)

**Das war der Brocken, nicht das Threading.** Vor M12 gab es *keinen* Spielerbegriff: eine globale
Kasse, kein Owner-Feld, kein Absender am Command. Ohne Absender konnte `applyCommands` einen
KI-Befehl gar nicht gegen fremdes Eigentum prüfen — die Anforderung „die KI darf nicht cheaten" war
damit primär ein **Datenmodell**-Thema, nicht ein Threading-Thema.

### Was M12 gebaut hat

```cpp
enum class PlayerKind : u8 { None, Human, Ai, Neutral };
struct Player { PlayerKind kind; i64 money, moneyAcc; };
// World: std::array<Player, kMaxPlayers> players;   // Index = owner - 1, 1-basiert wie Island::id
// Building / Ship:                       u8 owner;  // Cart erbt ihn vom home-Gebaeude
// Command:                               PlayerCommand{ u8 player; Command cmd; }
```

Die offene Designfrage ist entschieden: **eine Insel trägt Kontore mehrerer Parteien** (wie im
Vorbild). Grundsatz 4 aus PLAN.md gilt seither als *Lager pro (Insel, Spieler)* — `Island::stock`,
`taxRate` und `kontor` sind in `IslandCity` gewandert, Zugriff über `World::city(island, player)`.
Feste Arrays statt Vektoren: kein Sizing beim Weltbau, konstanter Hash-Umfang.

Der Absender sitzt bewusst in der **Hülle** `PlayerCommand`, nicht als Feld in jeder der neun
Alternativen — sie nimmt in M16 zusätzlich `slot` und `seq` der Lockstep-Ordnung auf, ohne die
Alternativen noch einmal anzufassen. `applyCommands` baut den `Applier` je Absender und prüft in
jedem Handler gegen ihn; es gibt keinen zweiten Schreibpfad.

### Territorium — die einzige neue Spielregel

`territoryCheck` (`sim/buildings.h`) beantwortet in *einem* Hub-Durchlauf beide Hälften: „eigener
aktiver Hub in Reichweite?" (sonst `OutOfReach`) und „fremder in Reichweite?" (dann
`ForeignTerritory`). Bis M19 gewann der fremde — überlappende Baugebiete waren für beide Parteien tote Zone.
Seit M20 gilt **„wer zuerst da war"**: unter allen aktiven Hubs, deren Radius den Footprint deckt, entscheidet der
älteste (`Building::builtTick`, Tiebreak Handle); gehört er der Partei, darf sie bauen. Grenzen wandern damit in die
Mitte statt zu Sperrzonen zu werden, die mit jeder Partei wachsen (Devlog 026).
Neutrale Parteien (Eingeborenendörfer) blockieren über denselben Mechanismus, nehmen aber an Steuern
und Unterhalt nicht teil (`Player::economic()`).

Wichtig für die Anbindung: `inHubReach` bleibt daneben bestehen und *ignoriert* fremde Hubs, statt an
ihnen zu scheitern. Bauen und Anbinden sind zwei verschiedene Fragen — ein fremdes Markthaus
blockiert das Bauen, aber es macht einen Betrieb nicht „verbunden".

### Straßennetze trennen sich von allein

Weil jedes Straßen-Tile genau einen Besitzer hat, sind die BFS-Bäume verschiedener Parteien
**disjunkt**. `roadReach` startet weiterhin *einmal* von allen Kontoren und liest den Besitzer des
Astes aus dem Straßen-Tile selbst — kein Parallel-Array, kein Lauf je Spieler, keine
Kostenmultiplikation. Ein fremdes Netz aktiviert kein eigenes Markthaus.

### Der Preis, wie angekündigt bezahlt

- `worldHash` hasht jetzt zusätzlich `players` (alle `kMaxPlayers` Slots), `Building::owner`,
  `Ship::owner` und je Insel alle `cities`. Der Hash ist **einmalig gebrochen**; alle Referenzwerte
  in `docs/devlog/*` gelten nur noch für ihren Stand. Neuer Referenzwert:
  `sim_headless --minutes 30` ⇒ `d14e2f8abdfec7bd`.
- `kSaveVersion` 3 → 4 (`data/save.h`). Alte Spielstände werden mit `LoadError::Version` abgelehnt;
  ein Remapping ist weiterhin nicht gebaut (siehe „Offene Punkte" in PLAN.md).
- Glücksfall bei der Umsetzung: in `src/` und `tests/` stand **kein einziger hartkodierter
  World-Hash** — alle Test-Assertions sind relativ (`worldHash(a) == worldHash(b)`). Der Bruch hat
  die Testsuite deshalb nicht angefasst, nur die Prosa in den Dokumenten.

### Was danach noch offen ist

`kMaxPlayers` steht auf 8 (1 Mensch + bis 4 KI + Neutrale). Der replay-relevante Teil des `AiState`
(RNG-Zustand, laufendes Ziel) liegt seit M14 in der `World` — siehe §6.

## 6. KI-Architektur ✅ (M14/M16, erledigt)

### Die KI ist nur eine weitere Command-Quelle

Am Sim-Rand sind Mensch, KI und späterer Netzwerkspieler **ununterscheidbar**. Alle erzeugen
`sim::Command`; alle laufen durch dasselbe `applyCommands` mit `canPlace`, `payCost`,
`validateRoute`, `canFoundKontor`.

Damit ist „die KI darf nicht cheaten" keine Disziplinfrage, sondern **strukturell erzwungen**:
`sim::step()` ist der einzige Mutationspunkt, und `aiCommands` nimmt die Welt `const`. Es gibt keine
Hintertür, weil es keinen zweiten Schreibpfad gibt. Seit M14 ist das an einem echten Gegner geprüft:
Mensch und KI auf *einer* Insel, der Mensch untätig — Gebäude, Gold, Lager und Steuersätze des
Menschen sind danach identisch zum Lauf ohne Gegner, und die KI hat aus der eigenen Kasse gezahlt.

> Anmerkung zur Informationssymmetrie: Die KI sieht heute alles — aber der Mensch auch, denn
> Fog-of-War ist im POC ausgeschlossen (PLAN.md). Sobald es Aufklärung gibt, muss der KI-Snapshot
> gefiltert werden, sonst entsteht genau hier das erste echte Cheating.

### Die Form, die M14 gewählt hat

```cpp
// Zustand kommt per Wert herein und als Folgezustand heraus: "gleicher Weltzustand + gleicher
// Zustand => gleiche Commands und gleicher Folgezustand" steht damit im Typ.
AiState aiCommands(const World& w, const SimDefs& d, u8 player, AiState st, std::vector<Command>& out);
void aiThink(World& w, const SimDefs& d, std::vector<PlayerCommand>& out);
```

Das war bewusst genau die Form, die M16 brauchte — und sie hat getragen: seit M16 liefert ein
KI-Thread aus einem Snapshot ein Paar {Commands, Zustand}, und der Sim übernimmt beides in
Slot-Reihenfolge. `aiThink` ist dafür in drei Bausteine zerlegt (`aiSlots`, `aiPlanFor`, `aiApply`),
die sich der einthreadige Pfad und die Threads **teilen** — Gleichheit ist Konstruktion, nicht
Zufall. Die Zerlegung liegt in `neuland_core` und bleibt frei von Threading-Primitiven (R1); wer auf
welchem Thread rechnet, entscheidet `game::SimRunner`.

> Eine Gleichwertigkeit, die dabei geprüft statt geglaubt wird: vor M16 schrieb `aiThink` den
> Folgezustand jeder Partei sofort in die Welt, Slot 3 plante also gegen eine Welt mit dem schon
> aktualisierten `ai`-Feld von Slot 2. Auf Threads planen alle auf **demselben** Snapshot. Das trägt
> nur, weil `aiCommands` fremde `ai`-Einträge nicht liest — ein Test verbiegt sie und verlangt
> dieselben Commands.

**Der replay-relevante Teil liegt in der `World`** (`World::ai`, `std::array<AiState, kMaxPlayers>`):
RNG-Zustand, laufendes Ziel, Fehlversuche, nächster Denk-Tick. Ohne das ließe sich ein Spielstand
nicht deterministisch fortsetzen — ein Test speichert mitten im KI-Spiel, lädt und lässt beide
weiterlaufen: gleicher Hash. Der Preis war ein Hash-Bruch und Save-Version 5, gebündelt mit der
dritten Insel.

### Wo im Tick

`sim::step` hat eine KI-Phase am Anfang, *vor* `applyCommands`:

```
merged = [Commands des Menschen]   // Slot 0
aiThink(w, defs, merged)           // dann je KI-Partei, aufsteigend
applyCommands(w, defs, merged)
```

Damit war die Reihenfolge **schon** `(tick, slot, seq)` (R4) — M16 hat nur die Erzeugung auf Threads
gehoben, nicht die Ordnung. Die KI liest den Zustand vom Ende des Vorticks, also genau das, was ein
Snapshot-Leser sieht; Mensch und KI planen gegen dieselbe Welt. **Genau deshalb kostet der Umzug auf
Threads kein Bit:** derselbe Zustand steht als Snapshot(N) schon bereit, bevor der Tick beginnt, in
dem er gebraucht wird (siehe §7).

### Planung in einer Sandbox

`buildSettlement()` machte schon immer `World scratch = w;` und führte darauf `placeBuilding` +
`payCost` aus, damit sich Folgebauten nicht überlappen und Kosten stimmen — ausgegeben wird nur die
Command-Liste. `aiCommands` nutzt dasselbe Muster, und beide teilen sich seit M14 die Platzsuche in
`sim/layout.h` (`findRoadRoute`, `findBuildSpot`).

### Vorher zu erledigen ✅

`findRoadRoute()` allozierte je Aufruf ein `std::vector<i32> parent(n, -1)` über die **ganze Karte** —
es hatte den Stempel-Fix aus Devlog 017 nicht mitbekommen. Erledigt: es liegt in `sim/layout.cpp` und
nutzt `sim/visited.h`.

Dabei fiel ein größerer Posten auf: `walkable()` in dieser BFS ruft `canPlace`, und `canPlace` fährt
seit M12 intern einen kartenweiten `roadReach` — **je geprüftem Nachbarn**. Die Suche war
O(Tiles × Karte). Jetzt wird `roadReach` einmal je Suchlauf berechnet und über die `hubActive`-Spanne
aus M13 durchgereicht.

### Abbruch nach Arbeitseinheiten, nie nach der Uhr

`AiDef::maxPlaceTries` begrenzt die geprüften Tiles, `AiDef::maxCommands` die Commands je Denk-Tick und
`AiDef::fieldsPerRound` die Ressourcenfelder (eigenes Budget, Devlog 041).
In `sim/ai.cpp` steht kein `chrono` — eine Zeitmessung im Abbruch bräche R5 und wäre nicht
deterministisch. Ein Test zeigt, dass die Grenze wirkt.

### Kein Rückkanal

`applyCommands` verwirft ungültige Commands still. Für asynchrone Erzeugung ist das ideal — ein Plan,
dessen Vorbedingung zwischen Snapshot und Anwendung wegbricht, ist folgenlos. Die KI merkt sich
deshalb nur `AiState::fails` und prüft in der nächsten Runde am Weltzustand nach, statt einen
Rückkanal zu bekommen: der wäre Sim-Zustand und damit hash-relevant.

### Was M14 nicht tat — und M20 nachgeliefert hat

Die M14-KI fuhr nicht zur See (kein `FoundKontor`, kein `Transfer`, keine Route), riss nichts ab und
plante nicht um. Sie plateaute bei Siedlern, weil Bürger Alkohol oder Tabak brauchen — der Design-Anker aus
M5/M7. **M20** (Devlog 026) hat all das in dieselbe Form gegossen: Abriss, Bauplatzqualität, mehrere Inseln und
ein See-Automat (`AiSea` in `AiState`, acht Phasen) erzeugen weiterhin nur Commands, planen weiterhin auf dem
Snapshot, und der Zustand liegt weiterhin ausschließlich in `World::ai`. Neu ist ein **Profil** je Partei
(`AiProfile`, drei Achsen × drei Stufen, Zahlen in `ai.json`) — Schwierigkeit ist Daten, nie Würfeln und nie ein
zweiter Schreibpfad. `aiSlots`/`aiPlanFor`/`aiApply` sind unverändert die Komposition; der Headless-Schalter
`--ai-timing` fährt genau diesen Pfad mit der Uhr um jede Planung und ist bitgleich zu `sim::step` mit KI.

## 7. Zeitmodell: feste Slots, N+1 ✅ (M16, erledigt)

```
Tick N endet : Snapshot(N) veroeffentlicht
               KI-Threads planen auf Snapshot(N)
Tick N+1     : Barriere — alle Slots haben ihre (evtl. leere) Liste abgegeben
               Sim mischt nach (slot, seq) und steppt
```

### Warum N+1 und nicht N+2

**Dieses Kapitel stand bis M16 auf N+2** — die KI plant auf Snapshot(N) für Tick N+2, um eine volle
Tickdauer Wanduhr zu haben. Der Stufenplan in §12 versprach für M16 gleichzeitig `worldHash`
„unverändert". Beim Bauen fiel auf, dass beides nicht zusammengeht, und die Nachrechnung ergab, dass
N+2 auch gar nicht nötig ist:

`aiThink` lief immer schon **am Anfang** des Ticks, der `world.tick` von N auf N+1 hebt — die KI liest
also den Zustand am *Ende des Vorticks*. Genau den trägt Snapshot(N). Die Planung dorthin zu
verschieben ist deshalb **keine Latenz**, sondern nur ein anderer Rechenzeitpunkt: gleiche Eingabe,
gleicher Anwendungspunkt, bitgleiches Ergebnis.

Und das Zeitbudget stimmt trotzdem: die Planer haben die ganze Lücke zwischen zwei Ticks — ~100 ms
bei 1×, 25 ms bei 4× — gegen **0,03 ms** gemessene Denkzeit. N+2 hätte nur mehr Jitter-Reserve
gekauft, und dafür drei Dinge gekostet:

- **den Hash** (die KI entschiede auf 200 ms alten Daten),
- **`AiState::nextThink`**, das als `w.tick + thinkTicks` fortgeschrieben wird und um zwei Ticks
  verschoben in `worldHash` landete,
- **die Einfachheit von Speichern/Laden**: bei N+2 liegt an jeder Tick-Grenze ein Plan „in der Luft",
  der weder in der `World` steht noch in Save v5. Bei N+1 ist der Plan eine reine Funktion des gerade
  veröffentlichten Snapshots — nach jedem Laden neu berechenbar, ohne Command-Serialisierung.

**Für M17 stellt sich die Frage neu.** Über eine Leitung ist die Latenz nicht wegzurechnen; ein
Netzwerk-Slot braucht mehr als N+1, und das ist dort eine eigene, bewusste Entscheidung — nicht eine,
die M16 vorwegnimmt.

### Warum eine Barriere

„Wer nicht fertig ist, wird übersprungen" hinge von der Uhr ab und wäre damit nicht deterministisch —
derselbe Spielstand liefe zweimal unterschiedlich. Der Sim-Thread wartet also lieber. Gemessen
blockiert er **0,00–0,01 ms**; damit man es sähe, wenn es je anders wäre, steht die Wartezeit im
F1-Panel.

### Wer wann plant

`aiSlots` filtert gleich mit, wer wegen `nextThink` diesen Tick gar nicht denkt. Bei `thinkTicks: 80`
ist die Liste in **79 von 80 Ticks leer** — es wird also fast nie ein Thread geweckt.

**Folge für die KI:** Ein Abbruch bei Zeitmangel zählt **Arbeitseinheiten** („höchstens 400 Bauplätze
geprüft"), nicht die Uhr. Anytime-Algorithmen sind erwünscht — aber deterministisch abgeschnitten.
Wer eine Zeitmessung zum Abbrechen benutzt, bricht R5. Ein Test hält das seit M14 fest.

### Die Ordnung ist jetzt prüfbar

`PlayerCommand` trägt seit M16 `seq`; `lockstepBefore`/`lockstepSort` machen aus `(tick, slot, seq)`
einen Vergleich statt einer Gewohnheit. Der Slot ist dabei die Partei — ein Netzwerk-Peer ist genau
das. Ein eigenes Slot-Feld kommt hinzu, wenn ein Slot einmal *nicht* mit einer Partei zusammenfällt.

`sim::step` sortiert **nicht** selbst: dort ist die Liste Eingabe, und die Gegentests bauen sie
absichtlich verdreht, um zu zeigen, dass die Reihenfolge zählt. Sortiert wird beim Zusammenführen im
`game::SimHost`, wo es heute ein No-op ist und als Zusicherung steht.

**Netzwerk später:** Ein Netzwerkspieler ist derselbe Slot-Mechanismus mit größerem `k`. Es entsteht
kein zweites Konzept — genau die Netzwerkfähigkeit, die Grundsatz 3 in PLAN.md in Aussicht stellt.

## 8. Intra-Tick-Parallelität (für komplexe Produktionsketten)

Nur relevant, wenn der Tick irgendwann wirklich teuer wird. **Heute nicht bauen.**

Die Regel dafür ist: **parallel lesen und entscheiden, seriell in fester Reihenfolge anwenden.**

| Phase | Parallelisierbar? | Warum |
|---|---|---|
| `produce()` | ja, mit *fester* Partitionierung | schreibt nur je eigenes Gebäude (`status`, `progress`, `outStock`) |
| `runCarts()` | nein, oder zweiphasig | mutiert Insel-Lager und *fremde* Gebäude (`outReserved`) — Reihenfolge ist Semantik |
| `updatePopulation` / `updateEconomy` | Aggregation, Vorsicht | summiert über Gebäude in die Insel/Kasse |
| `roadReach` / Pfadsuchen | ja, sind reine Leser | schreiben nur in thread-eigenen Scratch |

Feste Partitionierung heißt: Bereich *i* gehört immer Worker *i*, unabhängig von Threadzahl und
Scheduling. Work-Stealing mit dynamischen Bereichen ist verboten, sobald die Reihenfolge das
Ergebnis beeinflusst.

**Erleichterung, die dieses Projekt hat:** Der komplette Tick ist **Ganzzahl-Arithmetik**.
Fließkomma gibt es in `src/sim` nur in `mapgen.cpp` (läuft einmalig vor allem Threading), in
`mapgen.h` (Konfiguration) und als Startwert in `ship.cpp` `isqrt()` — dort mit exakter
Integer-Korrektur, also ergebnis-exakt. Es gibt somit **keine Float-Reduktion, deren Reihenfolge
wackeln könnte**. Nur die Reihenfolge der Integer-Mutationen zählt, und die ist über R4 und feste
Partitionierung kontrolliert.

## 9. Teststrategie

### Das etablierte Muster

Die Sim-Tests (`tests/test_*.cpp`, bis Review 2026-09 eine Datei `sim_tests.cpp`) prüfen Determinismus durchgängig so: zwei Welten aus derselben Quelle,
identische Command-/Tick-Sequenz, `worldHash` vergleichen (z. B. in `test_buildings.cpp`, `test_ships.cpp`,
`test_threads.cpp`).

### Was für Threads dazukommt ✅ (M15 umgesetzt)

1. **Referenzlauf** ohne Thread (`--sync-sim`) → `hRef`.
2. **Derselbe Lauf auf dem Sim-Thread**, mehrfach wiederholt → jedes Mal `hRef`. Mehrfach ist
   Pflicht: ein Race kann zweimal hintereinander gleich ausgehen. M15 fährt fünf Wiederholungen
   über 1200 Ticks.
3. **Der Gegentest.** Ohne ihn beweist Punkt 2 nichts — er zeigt nur, dass der Test einen
   Unterschied überhaupt bemerken *würde*. M15 speist denselben Command **einen Tick später** ein
   und verlangt einen **anderen** Hash. Vorbild war `tests/test_buildings.cpp`, wo zwei überlappende
   Häuser in vertauschter Reihenfolge nachweislich verschiedene Hashes ergeben.
4. **Jitter-Injektion** (`SimRunner::setJitter`, künstliche variable Verzögerungen aus einem eigenen
   Zufallsstrom, nie `core/rng.h`) — der Hash muss stabil bleiben. Seit M16 sitzt sie im
   Planer-Thread und trifft damit auch die Barriere.
5. **Kein Test hängt an einer Wanduhr.** Alle Fälle steuern den Takt von Hand (`timeScale 0` +
   `runTicks`), sonst täten sie genau das, was R5 der Sim verbietet. Die einzige Ausnahme prüft die
   freilaufende Uhr selbst — und dort wird keine exakte Tickzahl zugesichert, nur dass sie läuft,
   nicht davonläuft und der Lauf reproduzierbar bleibt.
6. **Journal-Replay** (M15): eine live gespielte Sitzung wird aus dem Ursprung nachgefahren und
   gegen den laufenden Stand geprüft. Auch hier mit Gegentest — derselbe Ursprung *ohne* die
   Commands muss abweichen, sonst wäre das Journal wirkungslos.
7. **Zeitbudget** wie bisher (`CHECK(sec < …)`), damit die Barriere in M16 nicht unbemerkt zum
   Bremsklotz wird.

### Sanitizer

**ThreadSanitizer gibt es unter MSVC nicht.** MSVC kennt nur `/fsanitize=address` (und `fuzzer`);
`clang-cl` hilft nicht, weil TSan nicht auf Windows portiert ist. Für Windows bleiben nur
Application Verifier und `/analyze` — kein Ersatz.

**Unter Linux geht es, und zwar bequem:** `neuland_core` hat keine SDL-Abhängigkeit, also sind
`sim_tests` und `sim_headless` trivial instrumentierbar — und genau dort gehören die
Determinismus- und Nebenläufigkeitstests hin. Vorschlag: ein Preset `linux-gcc-tsan` nach dem
Muster von `linux-clang-asan` in `CMakePresets.json`, mit `-fsanitize=thread
-fno-omit-frame-pointer -g` in Compiler- **und** Linker-Flags. ASan und TSan schließen sich
gegenseitig aus, also ein eigener Preset. Unter Windows ist WSL2 der praktische Weg.

**Gefahren am 2026-09-20** (Ubuntu, GCC 15.2, Kernel 7.0; [Devlog 047](docs/devlog/047-sanitizer-linux.md)),
zuvor lag der Preset seit M15 ungenutzt. Ergebnis:

- **`sim_tests` unter TSan** (274 Fälle, 8 min 55 s statt ~1 min): **ein** Fund — `SimRunner::jitterState_`,
  der Zähler des Test-Jitters, wurde von allen Planer-Threads gleichzeitig fortgeschrieben (nur die
  Schlafdauer, nie die Sim; trotzdem UB). Jetzt `thread_local`, pro Thread aus der Thread-Id gesät.
  Danach null Reports. Die Barriere, der Snapshot-Ring, `SnapshotLease`, Planer-Pool und `RasterWorker`
  sind damit erstmals **gemessen** racefrei, nicht nur entworfen.
- **Das volle Spiel unter TSan** (`linux-gcc-tsan-game`, 150 s `--demo --speed 4`, 5904 Ticks, Main +
  Sim + KI-Planer + Raster-Pool + Disk-Thread): **kein** Report aus `src/`. Einziger Eintrag: eine
  Lock-Reihenfolge-Inversion **innerhalb von libdbus** zwischen `SDL_Init` und `SDL_Quit`, beide auf dem
  Main-Thread — harmlos, in `tools/sanitizers/tsan.supp` unterdrückt.
- **ASan+UBSan** (`linux-gcc-asan`, GCC statt clang — clang war nicht installiert): `sim_tests` 274/274
  sauber (5 min 13 s), `sim_headless --minutes 30` sauber, das Spiel 100 s ohne Fehler; LSan meldet
  78 KB in 928 Blöcken, **alle** aus `SDL_Init` (X11/Xkb/XRandR unter XWayland), nichts aus `src/`.
- **Zeitbudgets** (`CHECK(sec < …)`) reißen unter TSan um Faktor 1,2–4; sie sind jetzt mit
  `kTimeBudgetScale` (10 unter Sanitizer, sonst 1) skaliert, statt die Grenze im Normalbuild zu lockern.

Zwei Stolpersteine für den nächsten Lauf: **der NVIDIA-Treiber verträgt sich nicht mit TSan** — ein
vom Treiber selbst gestarteter Thread ruft `calloc`, die TSan-Laufzeit hat für ihn keinen
Allokator-Cache und stürzt in `user_alloc_internal` ab (SEGV bei 0x1048). Ausweg: Mesa/Intel erzwingen
(`VK_DRIVER_FILES=/usr/share/vulkan/icd.d/intel_icd.json`). Und ein `called_from_lib:`-Eintrag in den
Suppressions muss genau **eine** Bibliothek treffen, sonst bricht TSan beim Start ab (`libnvidia` trifft zwei).

Kosten: TSan ~9× auf `sim_tests`, das Spiel läuft unter TSan mit `--speed 4` noch ~40 Ticks/s; ASan ~5×.
Alle Abhängigkeiten kommen per FetchContent aus den Quellen (`cmake/Deps.cmake`) und werden mit
instrumentiert — seit Devlog 047 auch die C-Bibliotheken (`CMAKE_C_FLAGS` im Preset), sonst sähe TSan
die Atomics in SDL nicht. SIGINT reicht SDL als `SDL_EVENT_QUIT` weiter, `Game shutdown` läuft durch,
deshalb kommt der Leak-Report am Ende auch wirklich.

### Was in sim_tests liegt — und was nicht

`sim::Snapshot` und `publish()` liegen in `neuland_core` und sind damit voll headless testbar (M13).
`sim_tests` kompiliert zusätzlich `ui/info_model.cpp` und `audio/soundscape.cpp` direkt mit — und
seit M15 auch `game/sim_host.cpp` und `game/sim_runner.cpp`. Beide sind SDL-frei; sie im
`neuland`-Target zu lassen hätte den Sim-Thread **per Konstruktion untestbar** gemacht, und R10 verlangt
Determinismustests mit variierender Nebenläufigkeit. `sim_tests` linkt dafür `Threads::Threads` —
`neuland_core` ausdrücklich **nicht** (R1).

Außen vor bleiben `game/carts.cpp`, `ships.cpp`, `minimap.cpp` und `build_mode.cpp`: sie hängen an
`gfx/` und damit an SDL. Wer sie abdecken will, muss sie SDL-frei schneiden oder einen eigenen
Testpfad bauen.

## 10. Projektspezifische Fallstricke ✅ (M13/M15, erledigt)

**`Game::tick()` gibt es nicht mehr** ✅ (M15). Was M13 als Flaggen entkoppelt hatte, ist jetzt ein
Ereigniskanal vom Sim- zum Main-Thread (`TickEvent`), und die Funktion selbst ist entfallen:
`IGame::tick` ist aus dem Interface verschwunden, der Akkumulator aus `App::run`.

Drei Dinge daraus mussten **sim-seitig** werden, sonst wäre die Tick-Treue weg:

- **Die Szenario-Zeitleiste.** `timelineCommands` lief im Main-Thread. Wäre sie dort geblieben, hinge
  die Zuordnung Command → Tick an der Render-Schleife, und `neuland --demo --skip 9000` wäre nicht mehr
  bitgleich zu `sim_headless`. Sie läuft jetzt in `SimHost::step`, in derselben Reihenfolge wie vorher
  (eingereihte Siedlung → Spieler-Commands → Zeitleiste); ein Test baut die alte Schleife von Hand nach.
- **Die Aufstiegserkennung** (`tierSeen_`) ist ein Vortick-Delta und verlangt **lückenlose**
  Tick-Sicht. Der Main-Thread sieht nur noch den jeweils neuesten Snapshot — bei 4× und einem
  Frame-Einbruch überspringt er Ticks.
- **Die Autosave-Schwelle** (`tick % intervall == 0`) bricht, sobald ein Tick übersprungen wird.

**Alle Weltwechsel sind Anfragen** ✅ (M15). §10 nannte ursprünglich nur `loadFrom` aus dem F9-Event.
Beim Umbau kamen zwei weitere heraus:

- `loadFrom` aus dem **Spielstand-Panel**, das mitten in `prepare()` läuft — nach Kacheln, Karren,
  Minimap und Ton, aber vor dem HUD. Die Welt wechselte dort mitten im Frame.
- `startScenario` aus dem **F1-Panel**, aufgerufen aus `gui()`: `reset()` plus eine synchrone
  Tick-Schleife. Kam mit dem Szenario-Panel dazu und stand in keiner Liste.

Alle drei laufen jetzt über die Anfrage-Queue des `SimRunner` und werden an einer **Tick-Grenze**
ausgeführt; die Antwort (`LoadError` + `SaveMeta`) kommt in `frame()` an und tauscht dort das Lease.
`saveTo` lag schon seit M13 richtig — es liest den **Snapshot**, nicht die Welt, und läuft damit
nebenläufig zum Sim-Thread.

**Der Sim-Thread startet nach dem Aufbau.** `Game::init` baut die Welt, spult `--skip` vor und lädt
`--load` — alles synchron, weil `SimRunner::start()` erst am Ende steht. Anfragen vor `start()`
führen sich selbst inline aus, dieselbe Codebahn wie `--sync-sim`.

**Die riskanteste Leserstelle war `carts.cpp:58`** — Range-for über `w.carts`, während
`logistics.cpp` in *jedem* Tick `std::erase_if` darauf ausführt. Doppelte Invalidierung: der
Container *und* der verschachtelte `Cart::path`. Ebenso `ships.cpp:14`, das `s.path[s.pathIdx]` als
zwei getrennte Reads liest. Genau deshalb kam der Snapshot **vor** dem Sim-Thread (M13 vor M15):
beide Stellen lesen eine Kopie, und seit M15 hält das Lease sie auch dann still, wenn die Sim
nebenher tickt. Ein Test hält ein Lease über 50 Ticks und prüft, dass Tick, Hash und `tiles.data()`
stehen bleiben.

**`thread_local` Scratch ist pro Thread, nicht pro Welt.** Ein KI-Thread, der Sandbox-Welten
steppt, teilt seinen Scratch mit niemandem. Das ist bewusst unbedenklich — der Run-Zähler in
`sim/visited.h` lebt im Scratch, nicht in der World, genau damit Weltkopien ihn nicht entwerten
(siehe Devlog 006 und 017). Der Scratch für `publish()` gehört dem `SimHost` und ist *nicht*
`thread_local`: seit M15 besitzt ihn der Sim-Thread zusammen mit der Welt, wie hier vorhergesagt.

**Die u16-Handle-Grenze ist weg** (M12): Handles sind `sim::BuildingHandle = u32`. Sie wurde
gebündelt mit dem Spielermodell verbreitert, weil beide `worldHash` und das Save-Format brechen und
das nur einmal passieren sollte. Der Alias ist dabei der Sicherheitsgurt — das Risiko war nicht die
Breite, sondern die Verwechslung mit **Def-Indizes** und **Schiffsnummern**, die `u16` bleiben
mussten. Straßen belegen weiterhin je einen `Building`-Slot; sie ganz aus `World::buildings`
herauszunehmen war der größere Hebel — umgesetzt in **M19** (Straßen sind `Tile::roadOwner`, Devlog 025), siehe [PLAN.md](PLAN.md)
„Weiterer Fahrplan".

## 11. Was ausdrücklich nicht getan wird

- Den Sim-Thread bauen, bevor der Snapshot-Layer single-threaded steht und grün ist (eingehalten:
  M13 kam vor M15).
- Einen Mutex um die Welt legen. Der eine Mutex in `sim_runner.cpp` schützt die
  Übergabe-Buchhaltung des Puffer-Rings — welcher Slot ist veröffentlicht, wer hält ihn — und wird
  für Nanosekunden gehalten. `sim::publish` läuft außerhalb davon.
- Die KI nach der Uhr abbrechen lassen.
- Commands nach Ankunftszeit sortieren.
- Threading-Primitive in `neuland_core` einbauen.
- `worldHash` parallelisieren.
- Threads einführen, um Performance zu gewinnen, die noch niemand gemessen hat.

## 12. Stufenplan

Jede Stufe ist einzeln lauffähig, einzeln testbar und einzeln abbrechbar. **Die riskante
Eigenschaft — Determinismus — wird bewiesen, bevor der erste Thread startet.**

| | Inhalt | Threads? | `worldHash` |
|---|---|---|---|
| ✅ **M12** | Spieler-/Besitzmodell: `Player`, `owner` auf Building/Ship, `IslandCity` je (Insel, Partei), `PlayerCommand` als Absender-Hülle, Territoriumsregel, Eigentumsprüfung in `applyCommands`, u32-Handles, Save v4 | nein | **einmalig gebrochen** (`d14e2f8abdfec7bd`) |
| ✅ **M13** | Snapshot-Layer: `sim::Snapshot` (World-Kopie + `hubActive` + Kennzahlen), Welt privat in `game::SimHost`, `Game::tick()` ohne Nebenwirkungen | nein | unverändert |
| ✅ **M14** | KI als Command-Erzeuger, im Tick, single-threaded. Anti-Cheat am echten Gegner geprüft, `findRoadRoute` auf `visited.h` umgestellt. `AiState` in der `World` + dritte Insel | nein | **einmalig gebrochen** (`36801cf12a4f7d9b`) |
| ✅ **M15** | Sim-Thread mit eigener Uhr statt App-Akkumulator. Puffer-Ring aus 3 Snapshots + Lease, Weltwechsel als Anfragen, Command-Journal | **ja** | unverändert |
| ✅ **M16** | KI-Threads mit Slots und Barriere (N+1). `PlayerCommand` mit `seq`, Ordnung `(tick, slot, seq)` prüfbar. Determinismustests mit 1/2/4/7 Threads | **ja** | unverändert |
| ✅ **M19** | Straßen als `Tile::roadOwner` statt Gebäude: eine Wahrheit in `roads.h`, `placeRoad`/`removeRoad`/`placeAny`, Save v7 mit `migrate6to7`. Kein Threading-Anteil; `RoadScratch::hubActive` bleibt handle-indiziert | nein | **einmalig gebrochen** (`1d31b5dadfe6c00f`, vorher `36801cf12a4f7d9b`) |
| ✅ **M20** | KI mit Tiefe: Profil je Partei, Abriss, mehrere Inseln, See-Automat, Territorium „wer zuerst da war", `MatchSetup` als eine Startsequenz, Save v8. Kein Threading-Anteil; `Stats::aiThinkMsBy` misst je Partei, `--ai-timing` im Headless | nein | **einmalig gebrochen** (`668405b7384f2267`, vorher `1d31b5dadfe6c00f`) |
| ✅ **Rodung** | Zwischenschritt (Devlog 027): Command `ClearForest`, Bauen auf Wald rodet den Footprint, zweistufige Bauplatzsuche (Wald erst, wenn es ohne keinen Platz gibt), `keepForest` in `findBuildSpot`. Kein Threading-Anteil, kein neuer Zustand ausser Terrain | nein | **einmalig gebrochen** (`668405b7384f2267` → `7c568185111f2488`, `--no-ai` unverändert) |
| ✅ **M21** | Handel & Preise (Devlog 028): neutrale Partei mit Dörfern, Karrenhandel über `pickTrade`/`tradeLoad` im Tick (Pull in beide Richtungen, Geld beim Aufladen), `IslandCity::trade`, Routen mit 2..8 Stops, Werft. Kein Threading-Anteil; die KI handelt über dieselben Commands wie der Mensch (Phase 1b auf dem Snapshot) | nein | **einmalig gebrochen** (`7c568185111f2488` → `666513704a7ecbb1`) |
| ✅ **Flüsse** | Zwischenschritt (Devlog 029): `Terrain::River` aus dem Mapgen (lattice-hash, kein RNG), Brücke = Straße auf Fluss, vierstufige Wegsuche (Wald/Brücke) in `layout.cpp`, `hubSpot` meidet Mündungen. Kein Threading-Anteil, kein neuer Zustand außer Terrain; die KI brückt über dieselbe Suche wie Szenario und Mensch | nein | **einmalig gebrochen** (`666513704a7ecbb1` → `a842243a1ecb0c9a`, `--no-rivers` = M21) |
| ✅ **KI-Tempo** | Zwischenschritt (Devlog 030): Bautakt der KI über alle drei Stufen halbiert (`thinkTicks` 60/40/30 → 120/80/60, nur `ai.json`). Kein Threading-Anteil und kein neuer Zustand — im Gegenteil, der Planer-Pool wird seltener geweckt (79 von 80 Ticks denkt niemand). Spiel, `--sync-sim`, `--sync-ai` und beide liefern denselben Hash | nein | **einmalig gebrochen** (`a842243a1ecb0c9a` → `7c959a3dfb186abc`, `--no-ai` unverändert) |
| ✅ **Arbeitsradius** | Zwischenschritt (Devlog 031): gleiche Defs teilen ihren `resource.radius` nicht mehr, Rangfolge `(builtTick, Handle)`. Kein Threading-Anteil und kein neuer Weltzustand: der Anspruchslauf arbeitet auf einem `thread_local` Gitter mit Epochen-Stempel (Muster `checkScratch()`, R7), die Effizienz bleibt in `Building::efficiency`. Spiel, `--sync-sim`, `--sync-ai` und beide liefern denselben Hash | nein | **einmalig gebrochen** (`7c959a3dfb186abc` → `8c9e4b56a5662e4f`, `--no-ai` unverändert) |
| ⏸ **M17** | Netzwerk-Lockstep über dieselben Slots — **zurückgestellt**, der Grundstein liegt | **ja** | unverändert |

M13 und M14 waren bewusst ohne Nebenläufigkeit. Nach M14 gab es eine spielbare KI, die nachweislich
nicht cheatet und den Hash nicht wackeln lässt — und erst danach kam mit M15 der erste Thread. Diese
Reihenfolge ist der eigentliche Gewinn: tritt ab hier ein Determinismusbruch auf, kann er **nur** aus
der Nebenläufigkeit kommen, und `--sync-sim` beweist das in einem Lauf.

M16 hat danach nur noch die *Erzeugung* der KI-Commands auf eigene Threads gehoben — die Ordnung
stand seit M14, die Uhr und die Barriere-Aufhängung seit M15. Zwei A/B-Schalter machen jeden
Determinismusverdacht in einem Lauf entscheidbar: `--sync-sim` nimmt den Sim-Thread heraus,
`--sync-ai` die KI-Threads.

Was M17 daran neu entscheiden muss, ist die **Latenz**: N+1 trägt, solange alle Slots im selben
Prozess rechnen. Über eine Leitung ist die Verzögerung nicht wegzurechnen — und dann stellt sich auch
die Frage, wo die noch nicht angewendeten Command-Listen liegen (siehe §7).

**M17 ist seit 2026-09-01 zurückgestellt** — Mehrspieler ist am Anfang nicht wichtig, wichtig war,
dass der Grundstein liegt. Genau das ist der Zustand: Slots sind Parteien, `PlayerCommand` trägt
`seq`, `lockstepSort` macht `(tick, slot, seq)` prüfbar, die Barriere steht, das Journal belegt eine
gespielte Sitzung, und `--sync-sim`/`--sync-ai` sind die A/B-Referenzen. Ein Netzwerk-Peer ist damit
ein weiterer Slot; offen bleibt allein die Latenzfrage oben. Weitergebaut wird an M18–M23
([PLAN.md](PLAN.md) „Weiterer Fahrplan"), von denen nur einer überhaupt einen Thread anfasst — der
Rasterizer-Thread als M23.

**Entfallen mit [Devlog 070](docs/devlog/070-hud-grafik-verkleinert.md):** den Rasterizer-Thread gibt es nicht mehr. Seit
Devlog 054 sind nur noch 38 kleine HUD-Grafiken zu rastern, das dauert 4 ms und läuft wieder im Main-Thread. Die beiden
folgenden Absätze beschreiben den früheren Stand.

Der Rasterizer-Thread aus Devlog 017 (gegen Zoom-Ruckler) war von dieser Kette unabhängig und ist als
**M23.2 gebaut** ([Devlog 036](docs/devlog/036-rasterizer-thread.md), `gfx/raster_worker.*`): ein
Worker-Thread macht aus SVG-Dateien Bitmaps (Disk-Cache lesen, sonst plutosvg), der Main-Thread packt sie
in den Atlas und lädt hoch. Er berührt die Sim nicht — kein Slot, kein Command, kein Snapshot — und
folgt trotzdem den Regeln hier: ein Mutex nur um die Übergabe (zwei Queues, R11 sinngemäß), kein
SDL/GPU vom Worker, `--sync-raster` als Inline-Referenz wie `--sync-sim`, Tests mit Gegenprüfung
(A/B-Gleichheit Thread/inline, Reihenfolge, Stop mit offenen Jobs) in `sim_tests`.

Seit [Devlog 046](docs/devlog/046-vorwaermen.md) ist daraus ein **Pool** geworden: beim Start werden alle acht
Zoomstufen vorgewärmt (1160 Jobs statt ~300), und damit ist Durchsatz sehr wohl ein Ziel — M23.2 hatte
ausdrücklich das Gegenteil gesagt. Der Schnitt bleibt: der Pool produziert Bitmaps, Atlas und GPU sieht nur
der Main-Thread, der Mutex schützt nur die Übergabe. Dazu ein `ISvgRasterizer` **je Thread** (R7),
`--raster-threads N` zum Festnageln für Messungen und Tests (R10 — der A/B-Test läuft über 1/2/4/7 Threads)
und eine **Entnahme-Nummer** in `RasterResult`: mit mehreren Threads kann die Reihenfolge, in der Jobs *fertig*
werden, keine Zusage mehr sein, die Reihenfolge, in der sie *gezogen* werden, aber sehr wohl. Belegt ist, dass
plutosvg im Renderpfad keinen globalen veränderlichen Zustand hat. `hardware_concurrency()` steckt allein in
der Voreinstellung der Poolgröße und entscheidet über Durchsatz, nicht darüber, *was* gerechnet wird — R5
bleibt unberührt.

## 13. Im Browser (M24, [Devlog 110](docs/devlog/110-browser.md))

Dieselben Threads, derselbe Code: Emscripten macht aus jedem `std::thread` einen Web Worker. R1–R11 gelten unverändert, und
`sim_tests` belegen es als WebAssembly unter Node. Drei Dinge sind anders:

- **Ein neuer Thread braucht den Main-Thread.** Nur der darf Worker anlegen, und erst, wenn er die Kontrolle abgibt. Die KI-Planer
  entstehen aber im Sim-Thread, während der Main-Thread in `SimRunner::runTicks` auf genau diesen wartet — ein Deadlock. Darum stehen
  alle Worker vorher bereit: `-sPTHREAD_POOL_SIZE=8` in `cmake/Web.cmake` = Sim-Thread + `kMaxPlayers` − 1 Planer. **Wer
  `kMaxPlayers` erhöht oder einen weiteren Thread einführt, erhöht den Pool.**
- **Warten im Main-Thread friert die Seite ein** (er dreht sich im Kreis, statt zu schlafen). Kurze Wartezeiten wie `waitIdle` sind in
  Ordnung, neue lange nicht.
- **Dateizugriffe und Log-Zeilen anderer Threads laufen über den Main-Thread.** Sie sind langsam, aber richtig.

Ein verdeckter Tab bekommt fast keine Rechenzeit mehr; das Spiel pausiert dort (`Game::onTabHidden`). Das Tempo ändert dabei nur der
Main-Thread über `setTimeScale`, die Sim merkt davon so wenig wie von einer Pause.

## 14. Speicherbudget — der Posten, der sich mit Threads multipliziert

Nachgetragen nach einer Messung am 160×160- und am 1024×1024-Stand. **Der Scratch-Speicher der
Pfadsuchen ist `thread_local`** (`sim/commands.cpp:98,107-108`, `sim/production.cpp:10`,
`sim/buildings.cpp:106`) — jeder Thread, der echte Sim-Schritte ausführt, bekommt einen eigenen
kompletten Satz. Bei 1024² ist das der zweitgrößte Speicherposten überhaupt, und er wächst linear
mit der Threadzahl.

### Je Tile

| Puffer | Felder | vor Devlog 017 | heute |
|---|---|---|---|
| `RoadScratch` | `reach` u8 + `parent` i32 + `visited.mark` u32 | 5 B | **9 B** |
| `NavScratch` | `g` i32 + `parent` i32 + `seen.mark` u32 + `closed.mark` u32 | 9 B | **16 B** |

Die Stempel aus Devlog 017 kosten je 4 B/Tile, und `closed` wurde dabei von `u8` auf `u32`
verbreitert. Das war der Preis für 2,4× Tempo bei 1024² — bei kleinen Karten unsichtbar, bei
großen spürbar.

### Je Thread bei 1024×1024 (1 048 576 Tiles)

| Instanz | Größe |
|---|---|
| `NavScratch` in `applyCommands` | 16,8 MB |
| `ProduceScratch` in `step` (enthält `RoadScratch`) | 9,4 MB |
| `NavScratch routeNav` in `step` | 16,8 MB |
| `RoadScratch` in `production.cpp` (`localRoads`) | 9,4 MB |
| `RoadScratch` in `buildings.cpp` | 9,4 MB |
| **Summe je Thread** | **~62 MB** |

Dazu seit M13 der `RoadScratch` in `game::SimHost` für `publish()` — nicht `thread_local`, sondern
einer je Host, also 9,4 MB für den Sim-Thread und keiner für die KI-Threads.

**Gemessen für den Sim-Thread (M15):** der Ring aus drei Snapshots kostet bei 160×160 **+0,7 MB**
(295,5 gegen 294,8 MB Working Set, Release, Demo). Bei 1024² wären es ~+17 MB — dann lohnt das Teilen
der Tiles zwischen den Puffern, siehe unten.

Gemessen mit `sim_headless --minutes 3000`: Peak Working Set **6,3 MB** bei 160×160 gegen
**52,1 MB** bei 1024×1024 — also ~48 MB tatsächlich angefasster Scratch plus 4,2 MB `tiles`. Nicht
alle fünf Instanzen werden in jedem Lauf voll berührt; 62 MB ist die Obergrenze.

### Hochrechnung für das Zielbild

Sim-Thread + 4 KI-Threads bei 1024×1024:

| Posten | ca. |
|---|---|
| Sprite-Atlanten, Font, Audio (**kartengrößen-unabhängig**, Stand vor Devlog 054) | 600 MB |
| Main-Thread: `overlay_` + `Game::roads_` | 10 MB |
| Sim-Thread: Scratch | 62 MB |
| 4 × KI-Thread: Scratch + je eine Sandbox-Weltkopie | ~270 MB |
| Snapshot-Puffer (dreifach, §4) | ~15 MB |
| **Summe** | **~960 MB** |

Zum Vergleich: heute (160×160, ein Thread) sind es 600 MB Private Bytes. **Der Sprung auf 1024²
allein kostet nur ~+10 %** — die Threads kosten mehr als die Karte.

### Konsequenzen für den Stufenplan

- **Das Speicherbudget je KI ist entschieden** ✅ (M16): **die KI plant, sie simuliert keine Varianten
  durch.** Sie füllt `applyCommands`/`routeNav` gar nicht und liegt damit in der billigen Kategorie —
  ein `AiScratch` ist eine Weltkopie plus ~17 B/Tile Suchpuffer (`sim/ai.cpp`), also ~0,6 MB je
  Partei bei 160×160 und ~26 MB bei 1024². Die Variante „simuliert Varianten durch" hätte ~50 MB je
  Thread gekostet.
  Gemessen beim ersten Gegner: **295,7 MB Working Set mit KI-Thread gegen 296,3 MB ohne**. Der
  Scratch ist nicht dazugekommen, sondern nur vom Sim- auf den Planer-Thread **umgezogen** (beide
  halten ihn `thread_local`). Erst der zweite Gegner kostet wirklich.
- **Sandbox-Weltkopien nicht dauerhaft halten.** Eine `World`-Kopie bei 1024² sind ~5 MB, davon
  4,2 MB `tiles`. Wer je Variante eine Kopie hält, ist schnell im dreistelligen MB-Bereich.
- **Snapshots teilen sich die Tiles — sobald die Karte groß wird.** M15 hat drei Puffer und kopiert
  weiter voll: gemessen 0,01 ms je publish und +0,7 MB bei 160×160, also nichts. Bei 1024² wären es
  ~0,4 ms und ~+17 MB; dann sollten die Tiles zwischen den Puffern geteilt werden (copy-on-write),
  statt 8,4 MB je Puffer zu kopieren — der Grund ist derselbe wie in §4: Tiles ändern sich nur über
  Commands, wenige je Tick. Bewusst noch nicht gebaut: erst messen, dann verschlanken.
- **Falls es eng wird:** `u16`-Stempel mit periodischem Reset halbieren die Stempel-Arrays
  (`RoadScratch` 9 → 7 B/Tile, `NavScratch` 16 → 12 B/Tile). Kostet einen Reset-Lauf alle 65 535
  Suchen — bei 10 Hz praktisch nie.

### Was hier *nicht* wächst

Sprite-Atlanten, Font-Atlas und Audio hängen an Zoomstufen, Sprite-Anzahl und Assets — **nicht** an
der Kartenfläche und **nicht** an der Threadzahl. Sie sind der größte Posten (siehe „Offene Punkte" in
[PLAN.md](PLAN.md)), aber für dieses Dokument eine Konstante.

**Überholt seit [Devlog 054](docs/devlog/054-sprite-pfad-entfernt.md) und
[070](docs/devlog/070-hud-grafik-verkleinert.md):** die Atlanten der Zoomstufen sind weg, die HUD-Grafik braucht noch 4 MB
auf der GPU und nichts auf der CPU. Der folgende Absatz und die 600 MB in der Hochrechnung beschreiben den Stand davor.

**Diese Konstante ist seit [Devlog 046](docs/devlog/046-vorwaermen.md) größer:** beim Start werden alle acht
Zoomstufen vorgewärmt, also acht 4096²-Atlanten statt der früheren drei — gemessen **631 MB Working Set /
1234 MB Private Bytes** statt 319 / 600 MB. Die Summe des Zielbilds oben steigt damit von ~960 MB auf
~1,4 GB. Der Raster-Pool selbst kostet dabei fast nichts: je *gleichzeitig laufendem* Job ein
plutosvg-Dokument, ein Surface und die Ziel-Bitmap, zusammen grob 1–1,5 MB; bei vier Threads unter 6 MB und
gegen die Atlanten ein Rundungsfehler. Der Hebel gegen die 512 MB CPU ist M18.7, nicht die Threadzahl.

## 15. Verwandte Dokumente

- [PLAN.md](PLAN.md) — Meilensteine, Architektur-Grundsätze, offene Punkte
- [docs/devlog/017-skalierbarkeit.md](docs/devlog/017-skalierbarkeit.md) — die Messung, auf der
  §1 beruht, und die Bewertung, warum Threading heute keine Performance bringt
- [CLAUDE.md](CLAUDE.md) — die eisernen Regeln, die dieses Dokument ergänzt
