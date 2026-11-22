# 019 — M13: Snapshot-Layer

**Stand:** 2026-08-29 · **Vorher:** [018 M12 Spieler-/Besitzmodell](018-m12-spielermodell.md) ·
**Regelwerk:** [THREADING.md](../../THREADING.md) §4

Bis eben las **alles** die lebende `sim::World`: Renderer, HUD, Panels, Minimap, Ton, Ghost. Mit
einem Thread ist das korrekt — mit dem Sim-Thread aus M15 wäre es sofort falsch. M13 zieht die Naht
ein, **bevor** der erste Thread startet. Das ist die Reihenfolge, auf die sich der Stufenplan
festgelegt hat: die riskante Eigenschaft wird bewiesen, solange noch nichts nebenläufig ist.

Noch keine Threads. M13 ist ein Umbau, dessen Ergebnis single-threaded **identisch** aussehen muss —
und genau das ist die Abnahme.

## Die Ausgangslage war besser als gedacht

| Frage | Befund |
|---|---|
| Wo steht `world_`? | In **drei** Dateien: `game.cpp` (71×), `game_hud.cpp` (73×), `game.h` (2×) |
| Wer schreibt? | `game_hud.cpp` **gar nicht** — alle 73 Fundstellen sind Lesezugriffe |
| Wie viele Mutationsstellen? | **Drei**: `resetWorld()`, `loadFrom()`, `tick()` |
| Wer sonst? | Nimmt die Welt längst als `const sim::World&` entgegen |

Grundsatz 1 und der Command-Weg aus Grundsatz 3 haben die Engine über Jahre in diese Form gebracht,
ohne dass Threading je das Ziel war. Der Umbau war deshalb überwiegend mechanisch.

## Zwei Entscheidungen vorab

Beide kamen aus einer Rückfrage:

1. **Naht + Nutzen** statt nur Naht. Der Snapshot trägt zusätzlich `hubActive`, und `canPlace` /
   `islandCapacity` bekommen eine Überladung, die es entgegennimmt. Warum das mehr ist als
   Kosmetik, steht unten unter „Der eigentliche Gewinn".
2. **Die Nebenwirkungen von `Game::tick()` werden jetzt entkoppelt**, nicht erst in M15.

## Was gebaut wurde

### `sim::Snapshot` (`src/sim/snapshot.h`, neuland_core)

```cpp
struct Snapshot {
    World world;                               // Kopie zum Veroeffentlichungszeitpunkt
    std::vector<u8> hubActive;                 // Index = Handle, aus roadReach
    std::array<TierStats, kMaxTiers> tiers{};  // Kennzahlen der Sicht-Partei
    i64 taxH = 0, upkeepH = 0;
    std::vector<i32> capacity;                 // je Insel (Index = Island::id)
    u8 viewPlayer = 1;
};
void publish(const World&, const SimDefs&, u8 viewPlayer, RoadScratch&, Snapshot& out);
```

`tiers`/`taxH`/`upkeepH`/`capacity` sind genau das, was vorher `Game::stats_` hielt. Damit fällt
`statsTick_` weg — der Snapshot *ist* per Konstruktion gültig, es gibt keine Gültigkeitsmarke mehr
zu prüfen und keine zu vergessen.

Er liegt in `neuland_core`, weil er das ist, was die Sim veröffentlicht, und weil er dort ohne
CMake-Eingriff in `sim_tests` landet. Der `RoadScratch` gehört dem Aufrufer (R7), nicht dem
Snapshot — sonst schleppte jeder Puffer 9 B/Tile Arbeitsspeicher mit, den niemand liest.

**Puffer-Wiederverwendung ist Teil des Vertrags.** `out.world = w` recycelt die Kapazität der
Vektoren, auch der verschachtelten `Cart::path`/`Ship::path`. Nach dem Aufwärmen ist publish reines
memcpy ohne eine einzige Allokation. Der Snapshot darf deshalb nie als Ganzes neu angelegt werden —
und ein Test hält das fest, indem er `snap.world.tiles.data()` über zwei Veröffentlichungen
vergleicht.

### `SimHost` (`src/game/sim_host.h`)

Der einzige Besitzer der Welt. `world_` liegt **privat** darin, nach außen gibt es nur
`const sim::Snapshot&`. Damit ist „ein Leser greift auf die lebende Welt zu" ein **Compilerfehler**
und keine Disziplinfrage — dieselbe Begründung, mit der M12 das Cheaten der KI strukturell
ausgeschlossen hat, statt sich darauf zu verlassen, dass niemand es tut.

Die drei Mutationsstellen aus `game.cpp` sind jetzt drei Methoden (`reset`, `load`, `step`), und
jede endet mit `publish()`. In M15 werden daraus Anfragen an den Sim-Thread, ohne dass die Aufrufer
sich noch einmal ändern.

`save()` liest den **Snapshot**, nicht die Welt: in M15 läuft das Schreiben nebenläufig, und der
Snapshot ist der Zustand an der Tick-Grenze.

### `Game::tick()` hat keine Nebenwirkungen mehr

THREADING.md §10 listete drei Main-Thread-Dinge mitten im Sim-Tick. `updateStats()` hat sich in den
Snapshot aufgelöst; die anderen beiden setzen jetzt nur noch eine Flagge, ausgeführt werden sie in
`frame()`:

```cpp
struct TickEvents { bool levelUp = false; bool autosave = false; };
```

Der Aufstiegs-Vergleich bleibt im Tick — er ist reine Leserei aus dem Snapshot, den `sim_.step()`
gerade veröffentlicht hat. Nur geklungen wird woanders.

## Der eigentliche Gewinn: die pro-Frame-BFS sind weg

Beim Nachmessen fiel auf, dass `sim::canPlace` intern einen kartenweiten `roadReach`-BFS fährt
(`buildings.cpp:126`) — und dass `BuildMode::drawGhost` es **je gezogenem Tile** aufruft
(`build_mode.cpp:158`). Ein Straßen-Drag über 20 Tiles waren damit 20 kartenweite BFS **pro Frame**,
bei 240 fps. Dazu kam `sim::islandCapacity` mit einem eigenen BFS, gerufen aus drei Stellen in
`info_model.cpp` und einer in `game_hud.cpp` — ebenfalls je Frame.

Der Snapshot berechnet `hubActive` ohnehin einmal je Tick. Die neuen Überladungen reichen es durch,
nach dem Muster, das `inHubReach` seit M12 schon hat: alte Signatur rechnet selbst, neue nimmt die
fertige Spanne.

Gemessen am selben Drag, derselben Kameraposition, denselben 987 sichtbaren Tiles:

| | `prepare()` | fps | Frametime |
|---|---|---|---|
| vorher (Ghost rechnet je Tile) | **0,38 ms** | 234 | 5,15 ms |
| nachher (Spanne aus dem Snapshot) | **0,25 ms** | 240 | 4,26 ms |

![Straßen-Drag vorher: Prepare 0,38 ms](img/019-drag-vorher.png)
![Straßen-Drag nachher: Prepare 0,25 ms](img/019-drag-nachher.png)

Ein Drittel weniger bei 160×160 — und der Posten skaliert mit der Kartenfläche. Bei 1024² sind es
41× mehr Tiles je BFS; dort hätte der Ghost alles andere erdrückt.

## Was der Snapshot kostet

Das F1-Panel weist publish jetzt getrennt aus: **`CPU ms: Tick 0.03 (Publish 0.01)`**. Eine volle
World-Kopie je Tick kostet bei 160×160 also 0,01 ms — gegen ein Tickbudget von 100 ms. `--demo
--skip 9000` (15 Spielminuten, 9000 Veröffentlichungen) läuft in 0,38 s.

Bei 1024² wären allein die Tiles 8,4 MB je Publish, also grob 0,4 ms. Auch das trägt noch, aber
dort greift der in THREADING.md §14 skizzierte Hebel: Tiles nur kopieren, wenn sie sich geändert
haben. Erst messen, dann bauen — die volle Kopie ist Stufe 1 und bleibt es, bis eine Messung etwas
anderes sagt.

## Zwei Fehler, die dabei auffielen

Beide saßen in genau dem Code, den M13 umgeschrieben hat:

- **`game_hud.cpp:950`** rief `taxPerMinuteH(world_, sd, cityIsland_)`. Die Signatur ist
  `(w, defs, player = 0, island = 0)` — `cityIsland_` landete also im **Spieler**-Parameter.
  Folgeschaden der M12-Signaturänderung. Im Demo-Szenario fällt es nicht auf, weil alle 100
  Einwohner auf Nordland wohnen und beide Lesarten dieselbe Zahl liefern. Mit Einwohnern auf zwei
  Inseln zeigte der Stadt-Tab die **Gesamtsumme** für Insel 1 und **0** für Insel 2 (die Testwerte
  in `sim_tests.cpp:1789-1793` rechnen es vor: 4320 statt 1600, und 0 statt 2720).
- **`sim::tierStats` hatte keinen Spielerfilter.** Die obere Leiste hätte die Einwohner eines
  Gegners mitgezählt. Latent, weil bisher nur Partei 1 existiert — der neue `viewPlayer`-Test des
  Snapshots deckt es sofort auf.

## Verifikation

**Der Gegentest ist der wichtigere Test.** Dass `worldHash(snap.world) == worldHash(w)` gilt,
beweist für sich genommen nichts: bei einem Alias wäre es genauso wahr. Also die Welt ändern und
*nicht* veröffentlichen — dann müssen die Hashes auseinanderlaufen. Erst das zeigt, dass der Test
einen Unterschied überhaupt bemerken **würde**. Dasselbe Muster wie bei den Command-Reihenfolge-Tests
aus M3 und wie es R10 für die Threading-Stufen verlangt.

Dazu: `hubActive`/Kennzahlen gegen die direkte Berechnung, die Puffer-Wiederverwendung über
`tiles.data()`, die Trennung nach `viewPlayer` mit zwei Parteien auf einer Insel, die Gleichheit
beider `canPlace`-Überladungen über 240 Tiles, und publish auf einer leeren und einer unbesiedelten
Welt. **99/99 Tests** (5 neu), Debug und Release warnungsfrei unter MSVC `/W4`.

Der Hash bleibt, wie versprochen, unverändert:

- `sim_headless --minutes 30` ⇒ **`d14e2f8abdfec7bd`** (drei Läufe identisch, wie in M12)
- **Die eigentliche Abnahme:** `neuland --demo --skip 9000` läuft durch die komplette Spielschleife
  inklusive 9000 Veröffentlichungen und liefert **`1a928393a056b0cd`** — bitgleich mit
  `sim_headless --minutes 15`. Damit ist bewiesen, dass die Naht nichts verschoben hat.
  Der Startlauf loggt den Wert jetzt selbst (`{} Ticks vorgespult, worldHash {:016x}`), damit dieser
  Abgleich eine Zeile ist statt eines Screenshots.
- F5 → F9 am selben Stand: derselbe `worldHash`. Gespeichert wird aus dem Snapshot, geladen in die
  lebende Welt — der Umweg ändert nichts.

Sichtprüfung: HUD-Zahlen, Radius-Overlay, Minimap, Karren, Schiffe, Ghost und Toasts unverändert;
Stadt-Tab Nordland „100 Einwohner · Steuern +400.0", Lager Südgold „Kapazität 100 je Ware".

## Stand danach

`Game` hält keine veränderliche Welt mehr, `Game::tick()` ruft nichts außerhalb der Sim, und jeder
Leser bekommt einen Zustand, der sich unter ihm nicht bewegen kann. Damit sind die zwei roten Zeilen
aus der Tabelle in THREADING.md §1 abgehakt — Spieler-/Besitzbegriff (M12) und Snapshot (M13).

Als Nächstes M14: die KI als Command-Erzeuger, im Tick, single-threaded. Vorher fällig und dort
notiert: `findRoadRoute()` (`sim/scenario.cpp:30`) alloziert je Aufruf ein `parent`-Array über die
ganze Karte und hat den Stempel-Fix aus Devlog 017 nicht mitbekommen.
