# THREADING.md — Nebenläufigkeit: Zielbild, Regeln, Stufenplan

**Status:** Entwurf, noch nichts davon gebaut. Stand: Commit `a4b39c2` (nach Devlog 017).

Dieses Dokument beschreibt, wie `anno-poc` auf mehrere Threads gebracht wird — Sim, Rendering und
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
überschreitet — davon sind wir Faktor 10 000 entfernt. Gebaut wird das hier aus zwei anderen
Gründen:

1. **Gegner-KI.** 3–4 KIs, jede mit eigenem Thread, jede mit einem eigenen Zeitbudget zum Denken.
   Das ist ein Nebenläufigkeits-*Feature*, kein Performance-Fix.
2. **Kopfzeile für später.** Komplexe Produktionsketten und viele Interaktionen könnten den Tick
   irgendwann wirklich teuer machen. Wenn die Architektur dann schon stimmt, ist das ein Schalter
   statt eines Umbaus.

Die gute Nachricht: Die Grundsätze aus [PLAN.md](PLAN.md) haben die Engine bereits fast dorthin
gebracht, ohne dass das je das Ziel war.

| Was Threading braucht | Zustand heute |
|---|---|
| Sim ohne Fenster/GPU-Bindung | ✅ `anno_core` (sim/data/core) ohne SDL, läuft headless |
| Ein einziger Mutationspunkt | ✅ `sim::step()`, `sim/commands.cpp:106` |
| Input nur über serialisierbare Befehle | ✅ Command-Queue, `sim/commands.h:69` |
| Kopierbarer Weltzustand | ✅ `World` ist POD-Aggregat ohne Zeiger, `sim/world.h:155` |
| Thread-lokaler Arbeitsspeicher | ✅ `static thread_local` Scratch, `sim/commands.cpp:107` |
| Interpolation zwischen Ticks | ✅ `alpha` aus `app.cpp:147`, genutzt von Karren und Schiffen |
| Keine Float-Reihenfolge-Abhängigkeit | ✅ der ganze Tick ist Ganzzahl-Arithmetik (siehe §6) |
| Spieler-/Besitzbegriff | ❌ **existiert nicht** (siehe §5) |
| Snapshot zwischen Sim und Render | ❌ Render liest die lebende Welt (siehe §4) |

## 2. Zielbild

```
┌─ Main-/Render-Thread ──────────────────────────────────────────┐
│  SDL_PollEvent · ImGui · GPU · HUD · Ton nachfüllen · SVG      │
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
│ plant für N+2 │ │      …        │ │      …        │   Peers, gleiche Slots)
└───────────────┘ └───────────────┘ └───────────────┘
```

Der Sim-Thread hat schon ein fertiges Zeitfenster: Die einzige echte Blockade im Loop ist
`SDL_WaitAndAcquireGPUSwapchainTexture` (`gfx/gpu_device.cpp:58`), und `tick()` läuft heute
*davor* (`platform/app.cpp:138-146`). Die gesamte VSync-Wartezeit liegt brach.

## 3. Eiserne Regeln der Nebenläufigkeit

Diese Regeln ergänzen die aus [CLAUDE.md](CLAUDE.md). Sie sind so gewählt, dass ihre Einhaltung
*prüfbar* ist — jede lässt sich per Grep oder Test kontrollieren.

**R1 — `anno_core` bleibt thread-agnostisch.** Kein `<thread>`, `<mutex>`, `<atomic>`,
`<condition_variable>` in `src/sim`, `src/data`, `src/core`. Threading ist Orchestrierung
*oberhalb* der Sim. Sonst fällt Grundsatz 1 (headless in `sim_tests` und `sim_headless`).
`thread_local` bleibt erlaubt — es ist eine Aussage über Arbeitsspeicher, keine Synchronisation.

**R2 — Genau ein Thread besitzt die Welt schreibend.** Der Sim-Thread. Alle anderen lesen
ausschließlich Snapshots. Es gibt keine geteilte veränderliche Welt.

**R3 — Jede Mutation im laufenden Spiel geht durch `sim::step()`.** Also durch Commands. Kein
zweiter Schreibpfad, für niemanden — auch nicht für die KI.

**R4 — Command-Reihenfolge ist `(tick, slot, seq)`.** Niemals Ankunftszeit, niemals Thread-ID.
Das ist die zentrale Determinismus-Zusage; `tests/sim_tests.cpp:538-545` zeigt, dass vertauschte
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

## 4. Snapshot-Design

### Warum das der einfachste Teil ist

`sim::World world_` existiert an **genau einer Stelle**: `src/game/game.h:128`. Direkter
Namenszugriff gibt es nur in `game.cpp` (74×) und `game_hud.cpp` (82×). **Alles andere nimmt die
Welt bereits als `const sim::World&`-Parameter entgegen** — `ui/info_model.*`,
`audio/soundscape.*`, `game/minimap.*`, `game/build_mode.*`, `game/carts.*`, `game/ships.*`,
`data/save.*`. Es gibt also eine einzige Injektionsstelle.

Und: **es existiert kein einziger über Frame-Grenzen gehaltener Zeiger in die Welt.** Alle
`const Building*`/`Island*`/`Cart*`/`Ship*` sind lokale Variablen oder `if`-Init-Statements.
Persistenter Zustand ist ausnahmslos Handle oder Wert. Das ist die Vorbedingung für Snapshots,
und sie ist bereits erfüllt.

### Empfehlung

**Stufe 1: volle World-Kopie, dreifach gepuffert.** Einfach, offensichtlich korrekt, messbar.
Die Tests kopieren Welten ohnehin routinemäßig (`sim::World a = base, b = base;`), und
`buildSettlement` (`sim/scenario.cpp:89`) macht `World scratch = w;` bereits im Produktivcode.

Erst verschlanken, wenn die Messung es fordert. Dann ist der Ansatzpunkt aber schon klar:

- `tiles` dominiert die Größe (4 MB bei 1024²), ändert sich aber **nur** über `placeBuilding`,
  `demolish` und `PlantForest` — also eine Handvoll Tiles pro Tick. Copy-on-write oder ein
  Delta-Log liegt nahe.
- Teuer sind die verschachtelten Allokationen: `Cart::path`, `Ship::path`,
  `TradeRoute::stops[].goods`, `Island::name`. Bei vielen Karren sind das viele kleine
  Allokationen je Tick — der Punkt, an dem ein schlankerer `RenderView` sich lohnt.

`Game::stats_` und `Game::roads_` (aus Devlog 017) sind bereits tick-gekoppelter abgeleiteter
Zustand mit `statsTick_` als Gültigkeitsmarke. Sie gehören mit in den Snapshot — dann fällt die
Gültigkeitsprüfung ganz weg.

### Was der Renderer zwischen zwei Ticks tut

Nichts Neues: `alpha` existiert und wird bereits von `CartRenderer::position()` und
`ShipRenderer::position()` benutzt. Beide lesen dabei `path` und `progress` — die liegen dann im
Snapshot statt in der lebenden Welt. Kein konzeptioneller Unterschied.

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

Die offene Designfrage ist entschieden: **eine Insel trägt Kontore mehrerer Parteien** (wie Anno
1602). Grundsatz 4 aus PLAN.md gilt seither als *Lager pro (Insel, Spieler)* — `Island::stock`,
`taxRate` und `kontor` sind in `IslandCity` gewandert, Zugriff über `World::city(island, player)`.
Feste Arrays statt Vektoren: kein Sizing beim Weltbau, konstanter Hash-Umfang.

Der Absender sitzt bewusst in der **Hülle** `PlayerCommand`, nicht als Feld in jeder der neun
Alternativen — sie nimmt in M16 zusätzlich `slot` und `seq` der Lockstep-Ordnung auf, ohne die
Alternativen noch einmal anzufassen. `applyCommands` baut den `Applier` je Absender und prüft in
jedem Handler gegen ihn; es gibt keinen zweiten Schreibpfad.

### Territorium — die einzige neue Spielregel

`territoryCheck` (`sim/buildings.h`) beantwortet in *einem* Hub-Durchlauf beide Hälften: „eigener
aktiver Hub in Reichweite?" (sonst `OutOfReach`) und „fremder in Reichweite?" (dann
`ForeignTerritory`). Der fremde gewinnt — überlappende Baugebiete sind für beide Parteien tote Zone.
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

`kMaxPlayers` steht auf 8 (1 Mensch + bis 4 KI + Neutrale). Der replay-relevante Teil eines
späteren `AiState` (RNG-Zustand, langfristige Absichten) muss in die `World` — das ist noch nicht
gebaut, weil es noch keine KI gibt (M14).

## 6. KI-Architektur

### Die KI ist nur eine weitere Command-Quelle

Am Sim-Rand sind Mensch, KI und späterer Netzwerkspieler **ununterscheidbar**. Alle erzeugen
`sim::Command`; alle laufen durch dasselbe `applyCommands` mit `canPlace`, `payCost`,
`validateRoute`, `canFoundKontor`.

Damit ist „die KI darf nicht cheaten" keine Disziplinfrage, sondern **strukturell erzwungen**:
`sim::step()` ist der einzige Mutationspunkt, und die KI sieht die Welt nur als `const`-Snapshot.
Es gibt keine Hintertür, weil es keinen zweiten Schreibpfad gibt.

> Anmerkung zur Informationssymmetrie: Die KI sieht heute alles — aber der Mensch auch, denn
> Fog-of-War ist im POC ausgeschlossen (PLAN.md). Sobald es Aufklärung gibt, muss der KI-Snapshot
> gefiltert werden, sonst entsteht genau hier das erste echte Cheating.

### Das Interface existiert bereits

`sim::timelineCommands()` (`sim/scenario.cpp:144`) ist die Blaupause:

```cpp
void timelineCommands(const World& w, const SimDefs& d, const Scenario& sc,
                      u64 tick, u16 ship, std::vector<Command>& out);
```

Reine Funktion, `const` auf der Welt, kein verborgener Zustand, tick-gebunden. Eine KI bekommt
dieselbe Form plus einen eigenen Zustandsblock:

```cpp
void aiCommands(const World& snapshot, const SimDefs& d, AiState& ai,
                u8 slot, u64 targetTick, std::vector<Command>& out);
```

`AiState` gehört dem KI-Thread. **Der replay-relevante Teil davon (RNG-Zustand, langfristige
Absichten) muss in die `World`**, sonst lässt sich ein Spielstand nicht deterministisch
fortsetzen.

### Planung in einer Sandbox

`buildSettlement()` (`sim/scenario.cpp:89`) macht bereits `World scratch = w;` und führt darauf
`placeBuilding` + `payCost` aus, damit sich Folgebauten nicht überlappen und Kosten stimmen —
ausgegeben wird nur die Command-Liste. Genau das Muster braucht eine KI für Bauplanung, und es
ist im Repo erprobt. Ein KI-Thread darf beliebig viele solcher Sandkästen steppen; sein
`thread_local` Scratch gehört ihm allein (R7).

### Vorher zu erledigen

`findRoadRoute()` (`sim/scenario.cpp:30-34`) alloziert je Aufruf ein `std::vector<i32> parent(n, -1)`
über die **ganze Karte** — es hat den Stempel-Fix aus Devlog 017 nicht mitbekommen. Eine KI würde
das massenhaft aufrufen; bei 1024² sind das 4 MB je Aufruf. Vor M14 auf `sim/visited.h` umstellen.

### Kein Rückkanal

`applyCommands` verwirft ungültige Commands still (`sim/commands.cpp:26-90`, nur `log::debug`).
Für asynchrone Erzeugung ist das ideal — ein Plan, dessen Vorbedingung zwischen Snapshot und
Anwendung wegbricht, ist folgenlos. Aber die KI **erfährt nichts davon** und würde blind
wiederholen. `Transfer` hat zusätzlich Teilmengen-Semantik (`sim/commands.h:44`): die KI weiß
nicht, wieviel ankam.

Braucht ein Konzept — am saubersten: die KI prüft im nächsten Snapshot nach, statt einen
Rückkanal einzubauen. Ein Rückkanal wäre Sim-Zustand und damit hash-relevant.

## 7. Zeitmodell: feste Slots, feste Latenz

```
Tick N      : Sim steppt → Snapshot(N) veröffentlicht
              KI-Threads starten Planung auf Snapshot(N), Ziel: Tick N+2
Tick N+1    : Sim steppt (KI denkt noch)
Tick N+2    : Barriere — alle Slots haben ihre (evtl. leere) Liste abgegeben
              Sim sortiert nach (slot, seq) und steppt
```

**Warum N+2:** Die KI bekommt eine volle Tickdauer (100 ms) Wall-Clock, entkoppelt von
Scheduling-Jitter.

**Warum eine Barriere:** „Wer nicht fertig ist, wird übersprungen" hinge von der Uhr ab und wäre
damit nicht deterministisch — derselbe Spielstand liefe zweimal unterschiedlich. Bei 3,4 µs Tick
gegen 100 ms Budget blockiert die Barriere praktisch nie.

**Folge für die KI:** Ein Abbruch bei Zeitmangel muss nach **Arbeitseinheiten** zählen („höchstens
200 Bauplätze geprüft"), nicht nach der Uhr. Anytime-Algorithmen sind erwünscht — aber
deterministisch abgeschnitten. Wer eine Zeitmessung zum Abbrechen benutzt, bricht R5.

**Netzwerk später:** Ein Netzwerkspieler ist derselbe Slot-Mechanismus mit größerem `k`. Es
entsteht kein zweites Konzept — genau die Netzwerkfähigkeit, die Grundsatz 3 in PLAN.md in
Aussicht stellt.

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

`tests/sim_tests.cpp` prüft Determinismus durchgängig so: zwei Welten aus derselben Quelle,
identische Command-/Tick-Sequenz, `worldHash` vergleichen (z. B. `:471-548`, `:878-906`,
`:2555-2601`).

### Was für Threads dazukommen muss

1. **Referenzlauf** single-threaded → `hRef = worldHash(w)`.
2. **Derselbe Lauf mit 1 / 2 / 4 / 8 Threads**, je mehrfach wiederholt → jedes Mal `hRef`.
   Mehrfach ist Pflicht: ein Race kann zweimal hintereinander gleich ausgehen.
3. **Der Gegentest.** Eine absichtlich *nach Ankunftszeit* sortierte Merge-Variante muss einen
   **anderen** Hash liefern. Ohne ihn beweist Punkt 2 nichts — er zeigt nur, dass der Test die
   Reihenfolge überhaupt bemerken *würde*. Vorbild: `tests/sim_tests.cpp:538-545`, wo zwei
   überlappende Häuser in vertauschter Reihenfolge nachweislich verschiedene Hashes ergeben.
4. **Jitter-Injektion** in die KI-Threads (künstliche, variable Verzögerungen) — der Hash muss
   stabil bleiben.
5. **Zeitbudget** wie bisher (`CHECK(sec < …)`), damit die Barriere nicht unbemerkt zum Bremsklotz wird.

### Sanitizer

**ThreadSanitizer gibt es unter MSVC nicht.** MSVC kennt nur `/fsanitize=address` (und `fuzzer`);
`clang-cl` hilft nicht, weil TSan nicht auf Windows portiert ist. Für Windows bleiben nur
Application Verifier und `/analyze` — kein Ersatz.

**Unter Linux geht es, und zwar bequem:** `anno_core` hat keine SDL-Abhängigkeit, also sind
`sim_tests` und `sim_headless` trivial instrumentierbar — und genau dort gehören die
Determinismus- und Nebenläufigkeitstests hin. Vorschlag: ein Preset `linux-gcc-tsan` nach dem
Muster von `linux-clang-asan` in `CMakePresets.json`, mit `-fsanitize=thread
-fno-omit-frame-pointer -g` in Compiler- **und** Linker-Flags. ASan und TSan schließen sich
gegenseitig aus, also ein eigener Preset. Unter Windows ist WSL2 der praktische Weg.

Für das volle Spiel unter TSan: alle Abhängigkeiten kommen per FetchContent aus den Quellen
(`cmake/Deps.cmake`), sind also mit-instrumentierbar. Kosten ~5–15× Laufzeit; der GPU-Treiber
bleibt uninstrumentiert und braucht Suppressions.

### Einschränkung, die man kennen muss

`sim_tests` kompiliert `ui/info_model.cpp` und `audio/soundscape.cpp` direkt mit — diese beiden
World-Leser sind also headless testbar. `game/carts.cpp`, `ships.cpp`, `minimap.cpp` und
`build_mode.cpp` hängen dagegen an `gfx/` und damit an SDL; sie kommen so nicht in `sim_tests`.
Wer den Snapshot-Layer testbar haben will, muss diese Leser entweder SDL-frei schneiden oder mit
einem eigenen Testpfad abdecken.

## 10. Projektspezifische Fallstricke

**`Game::tick()` ruft heute Main-Thread-Dinge.** Alle drei müssen zu Queue-Einträgen werden,
bevor der Sim-Thread startet:
- `playCue(audio::Cue::LevelUp)` (`game.cpp:290`) — SDL-Audio aus dem Sim-Tick.
- `requestSave(paths::save("autosave.sav"))` (`game.cpp:278`) — Dateisystem.
- `updateStats()` (`game.cpp:285`) — schreibt `stats_`/`roads_`, die das HUD liest.

**`loadFrom` ersetzt die ganze Welt und kann mitten im Event-Handling laufen** (F9 →
`game_hud.cpp:119` → `game.cpp:225`). Muss ein Request an den Sim-Thread werden. `saveTo` liegt
dagegen bereits korrekt an der Tick-Grenze (`game.h:78-79`).

**Die fünf Schreibstellen außerhalb von `step()`** sind alle in `game.cpp` und alle im Aufbau:
`generateWorld` (:58), `initEconomy` (:59), `placeStartKontor` (:181), `placeStartShip` (:183),
`loadGame` (:225). Der Sim-Thread startet nach dem Aufbau — insbesondere nach `--skip`, das
`tick()` in einer Schleife aufruft (`game.cpp:199`).

**Die riskanteste Leserstelle ist `carts.cpp:58`** — Range-for über `w.carts`, während
`logistics.cpp:195` in *jedem* Tick `std::erase_if` darauf ausführt. Doppelte Invalidierung:
der Container *und* der verschachtelte `Cart::path`. Ebenso `ships.cpp:14`, das
`s.path[s.pathIdx]` als zwei getrennte Reads liest — das kann auch ohne Reallokation
out-of-bounds gehen. Diese Stellen sind der Grund, warum ein Snapshot **vor** dem Sim-Thread
kommen muss und nicht danach.

**`thread_local` Scratch ist pro Thread, nicht pro Welt.** Ein KI-Thread, der Sandbox-Welten
steppt, teilt seinen Scratch mit niemandem. Das ist bewusst unbedenklich — der Run-Zähler in
`sim/visited.h` lebt im Scratch, nicht in der World, genau damit Weltkopien ihn nicht entwerten
(siehe Devlog 006 und 017).

**Die u16-Handle-Grenze ist weg** (M12): Handles sind `sim::BuildingHandle = u32`. Sie wurde
gebündelt mit dem Spielermodell verbreitert, weil beide `worldHash` und das Save-Format brechen und
das nur einmal passieren sollte. Der Alias ist dabei der Sicherheitsgurt — das Risiko war nicht die
Breite, sondern die Verwechslung mit **Def-Indizes** und **Schiffsnummern**, die `u16` bleiben
mussten. Straßen belegen weiterhin je einen `Building`-Slot; sie ganz aus `World::buildings`
herauszunehmen wäre der größere Hebel und bleibt als möglicher M12b offen, siehe [PLAN.md](PLAN.md).

## 11. Was ausdrücklich nicht getan wird

- Den Sim-Thread bauen, bevor der Snapshot-Layer single-threaded steht und grün ist.
- Einen Mutex um die Welt legen.
- Die KI nach der Uhr abbrechen lassen.
- Commands nach Ankunftszeit sortieren.
- Threading-Primitive in `anno_core` einbauen.
- `worldHash` parallelisieren.
- Threads einführen, um Performance zu gewinnen, die noch niemand gemessen hat.

## 12. Stufenplan

Jede Stufe ist einzeln lauffähig, einzeln testbar und einzeln abbrechbar. **Die riskante
Eigenschaft — Determinismus — wird bewiesen, bevor der erste Thread startet.**

| | Inhalt | Threads? | `worldHash` |
|---|---|---|---|
| ✅ **M12** | Spieler-/Besitzmodell: `Player`, `owner` auf Building/Ship, `IslandCity` je (Insel, Partei), `PlayerCommand` als Absender-Hülle, Territoriumsregel, Eigentumsprüfung in `applyCommands`, u32-Handles, Save v4 | nein | **einmalig gebrochen** (`d14e2f8abdfec7bd`) |
| **M13** | Snapshot-Layer: Renderer, HUD, Panels und Ton lesen einen Snapshot statt `world_`. Eine Injektionsstelle (`game.h:128`) | nein | unverändert |
| **M14** | KI als Command-Erzeuger, im Tick, single-threaded. Balancing und Anti-Cheat hier validieren. `findRoadRoute` auf `visited.h` umstellen | nein | unverändert |
| **M15** | Sim-Thread. `playCue`/Autosave/Load entkoppeln. Eigene Uhr statt App-Akkumulator | **ja** | unverändert |
| **M16** | KI-Threads mit Slots und Barriere. Determinismustests mit variierender Threadzahl | **ja** | unverändert |
| **M17** | Netzwerk-Lockstep über dieselben Slots | **ja** | unverändert |

M13 und M14 sind bewusst ohne Nebenläufigkeit. Nach M14 gibt es eine spielbare KI, die
nachweislich nicht cheatet und den Hash nicht wackeln lässt — und erst danach wird sie auf einen
Thread gehoben. Wenn dann ein Determinismusbruch auftritt, kann er nur aus der Nebenläufigkeit
kommen.

Der Rasterizer-Thread aus Devlog 017 (gegen Zoom-Ruckler) ist von dieser Kette unabhängig und
jederzeit einschiebbar — er berührt die Sim nicht.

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

Gemessen mit `sim_headless --minutes 3000`: Peak Working Set **6,3 MB** bei 160×160 gegen
**52,1 MB** bei 1024×1024 — also ~48 MB tatsächlich angefasster Scratch plus 4,2 MB `tiles`. Nicht
alle fünf Instanzen werden in jedem Lauf voll berührt; 62 MB ist die Obergrenze.

### Hochrechnung für das Zielbild

Sim-Thread + 4 KI-Threads bei 1024×1024:

| Posten | ca. |
|---|---|
| Sprite-Atlanten, Font, Audio (**kartengrößen-unabhängig**) | 600 MB |
| Main-Thread: `overlay_` + `Game::roads_` | 10 MB |
| Sim-Thread: Scratch | 62 MB |
| 4 × KI-Thread: Scratch + je eine Sandbox-Weltkopie | ~270 MB |
| Snapshot-Puffer (dreifach, §4) | ~15 MB |
| **Summe** | **~960 MB** |

Zum Vergleich: heute (160×160, ein Thread) sind es 600 MB Private Bytes. **Der Sprung auf 1024²
allein kostet nur ~+10 %** — die Threads kosten mehr als die Karte.

### Konsequenzen für den Stufenplan

- **M16 braucht ein Speicherbudget je KI.** Eine KI, die nur *plant* und keine Sandbox-Welten
  steppt, braucht einen Bruchteil davon — sie füllt `applyCommands`/`routeNav` gar nicht. Der
  Unterschied zwischen „KI plant" und „KI simuliert Varianten durch" ist ~50 MB je Thread. Diese
  Entscheidung gehört in den KI-Entwurf, nicht in die Optimierung danach.
- **Sandbox-Weltkopien nicht dauerhaft halten.** Eine `World`-Kopie bei 1024² sind ~5 MB, davon
  4,2 MB `tiles`. Wer je Variante eine Kopie hält, ist schnell im dreistelligen MB-Bereich.
- **Snapshots teilen sich die Tiles.** Beim Snapshot-Layer (M13) sollten die Tiles zwischen den
  Puffern geteilt werden (copy-on-write), statt 4,2 MB je Puffer zu kopieren — der Grund ist
  derselbe wie in §4: Tiles ändern sich nur über Commands, wenige je Tick.
- **Falls es eng wird:** `u16`-Stempel mit periodischem Reset halbieren die Stempel-Arrays
  (`RoadScratch` 9 → 7 B/Tile, `NavScratch` 16 → 12 B/Tile). Kostet einen Reset-Lauf alle 65 535
  Suchen — bei 10 Hz praktisch nie.

### Was hier *nicht* wächst

Sprite-Atlanten, Font-Atlas und Audio hängen an Zoomstufen, Sprite-Anzahl und Assets — **nicht** an
der Kartenfläche und **nicht** an der Threadzahl. Sie sind mit ~600 MB zwar der größte Posten
(siehe „Offene Punkte" in [PLAN.md](PLAN.md)), aber für dieses Dokument eine Konstante.

## 15. Verwandte Dokumente

- [PLAN.md](PLAN.md) — Meilensteine, Architektur-Grundsätze, offene Punkte
- [docs/devlog/017-skalierbarkeit.md](docs/devlog/017-skalierbarkeit.md) — die Messung, auf der
  §1 beruht, und die Bewertung, warum Threading heute keine Performance bringt
- [CLAUDE.md](CLAUDE.md) — die eisernen Regeln, die dieses Dokument ergänzt
