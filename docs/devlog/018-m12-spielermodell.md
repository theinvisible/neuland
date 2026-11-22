# 018 — M12: Spieler-/Besitzmodell und u32-Handles

**Stand:** 2026-08-29 · **Vorher:** [017 Skalierbarkeit](017-skalierbarkeit.md) ·
**Regelwerk:** [THREADING.md](../../THREADING.md) §5

Der Meilenstein, der das Datenmodell einmalig bricht — damit es danach lange hält. Zwei Dinge auf
einmal, weil beide `worldHash` **und** das Save-Format ändern: das Spieler-/Besitzmodell und die
Verbreiterung der Gebäude-Handles von `u16` auf `u32`. Getrennt wären es zwei Hash-Brüche und zwei
Save-Versionen gewesen.

Noch keine KI — M12 baut nur das Fundament, auf dem M14 sie aufsetzen kann.

## Zwei Entscheidungen vorab

Beide kamen aus einer Rückfrage und haben den Zuschnitt spürbar verändert:

1. **Eine Insel trägt Kontore mehrerer Parteien** (wie im Vorbild). Damit wird Grundsatz 4 aus
   PLAN.md von „Lager pro Insel" zu **„Lager pro (Insel, Spieler)"** — die deutlich größere der
   beiden Varianten, aber jetzt billiger als später.
2. **Straßen bleiben Gebäude.** Nur die Handle-Verbreiterung; sie ganz aus `World::buildings`
   herauszulösen wäre der größere Hebel, berührt aber Rendering und BuildMode und bleibt als
   möglicher M12b offen.

Dazu kam die Anforderung, die den Territoriumsteil überhaupt erst nötig machte: es soll **neutrale
Parteien** geben (Eingeborenenstämme, später Handelspartner), die Baugebiet blockieren — und man
soll **nicht im Baugebiet einer anderen Partei bauen** können.

## Datenmodell

```cpp
constexpr usize kMaxPlayers = 8;                    // 1 Mensch + bis 4 KI + Neutrale
enum class PlayerKind : u8 { None, Human, Ai, Neutral };
struct Player { PlayerKind kind; i64 money, moneyAcc; };

struct IslandCity {                                 // Niederlassung einer Partei auf einer Insel
    std::array<i32, kMaxGoods> stock;
    std::array<u8, kMaxTiers> taxRate;
    BuildingHandle kontor;
};
// World:    std::array<Player, kMaxPlayers> players;      // Index = owner - 1
// Island:   std::array<IslandCity, kMaxPlayers> cities;   // Index = owner - 1
// Building / Ship:  u8 owner;                             // Cart erbt ihn vom home-Gebaeude
```

**Owner ist 1-basiert, 0 heißt „niemand"** — dieselbe Konvention wie `Island::id` und
`Command::ship`. Ein lebendes Gebäude hat immer `owner >= 1`; `owner == 0` in einem lebenden Slot
ist eine Invariantenverletzung und damit billig prüfbar.

**Feste Arrays statt Vektoren** war eine bewusste Korrektur am ursprünglichen Entwurf. Ein
`std::vector<IslandCity>` hätte bei jeder Weltkonstruktion die richtige Größe gebraucht — und die
Testsuite baut Inseln von Hand (`w.islands.push_back(...)`), das wäre ein Feld voller
Nullzeiger-Äquivalente geworden. 8 Städte × 136 B ≈ 1 KB je Insel, bei einer Handvoll Inseln
irrelevant, dafür kein Sizing und ein konstanter Hash-Umfang.

### Der Absender sitzt in einer Hülle

```cpp
struct PlayerCommand { u8 player = 1; Command cmd; };
```

Statt `u8 player` in alle neun Command-Alternativen zu duplizieren. Der Grund ist nicht Bequem­lich­keit,
sondern M16: die Lockstep-Ordnung braucht dort zusätzlich `slot` und `seq` — die kommen in dieselbe
Hülle, ohne die Alternativen noch einmal anzufassen.

Weil `{}` zwischen `span<const PlayerCommand>` und `span<const Command>` mehrdeutig ist, gibt es
`sim::kNoCommands` als benannte leere Liste. Kleinigkeit, aber sie ersetzt 18 mehrdeutige Aufrufe.

## Territorium — die einzige neue Spielregel

`territoryCheck` beantwortet in **einem** Durchlauf über die Hubs beide Hälften:

| Ergebnis | Bedeutung | `PlaceError` |
|---|---|---|
| `Ok` | eigener aktiver Hub in Reichweite, kein fremder | — |
| `NoOwnHub` | kein eigener Hub in Reichweite | `OutOfReach` |
| `Foreign` | ein fremder aktiver Hub in Reichweite | `ForeignTerritory` |

**Der fremde Hub gewinnt immer** — auch wenn zusätzlich ein eigener in Reichweite ist. Überlappende
Baugebiete sind damit für *beide* Parteien tote Zone. Das ist die wörtliche Umsetzung von „man kann
nicht im Baugebiet des anderen bauen"; die Alternative („nächster Hub gewinnt", Grenze in der Mitte)
wäre ein Einzeiler und steht als Balancing-Entscheidung in den offenen Punkten.

Ein Detail, das beim Testen auffiel und die Regel schärft: Wer *außerhalb* seines eigenen Radius,
aber *innerhalb* eines fremden baut, bekommt `ForeignTerritory` — nicht `OutOfReach`. Die
spezifischere Meldung gewinnt, und sie ist auch die ehrlichere („das gehört jemand anderem" statt
„du bist zu weit weg").

Die Regel gilt auch für **Kontor und Anleger**, die vom eigenen Bauradius ausgenommen sind
(`buildable: false`) — sonst ließe sich ein Kontor mitten in ein Eingeborenendorf setzen.

**Nicht** in `territoryCheck` gewandert ist `inHubReach`: Bauen und *Anbinden* sind zwei
verschiedene Fragen. Ein fremdes Markthaus blockiert das Bauen, macht aber keinen Betrieb
„verbunden". `inHubReach` ignoriert fremde Hubs deshalb, statt an ihnen zu scheitern.

## Straßennetze trennen sich von allein

Die Befürchtung war, `roadReach` je Partei laufen lassen zu müssen — bei 1024² wäre das eine
Karten-BFS mal Spielerzahl, jeden Tick.

Das ist nicht nötig. **Jedes Straßen-Tile hat genau einen Besitzer**, also können sich die BFS-Bäume
verschiedener Parteien gar nicht überschneiden. Ein einziger Durchlauf, der von allen Kontoren
gleichzeitig startet, genügt — der Besitzer des Astes steht im Straßen-Tile selbst:

```cpp
const u8 owner = tileOwner(w, w.tiles[idx]);   // kein Parallel-Array noetig
if (isRoadTile(w, defs, t, owner)) { ... }     // nur eigene Strassen begehbar
```

Ein fremdes Straßennetz aktiviert entsprechend kein eigenes Markthaus — dafür gibt es einen Test.

## Handles: u16 → u32

Der Alias war das eigentlich Wichtige:

```cpp
using BuildingHandle = u32;  // Index in World::buildings, 0 = keins
```

Das Risiko dieses Umbaus ist nämlich nicht die Breite, sondern die **Verwechslung**. In derselben
Codebasis sind `u16` auch: Def-Indizes (`Building::def`, `PlaceBuilding::def`,
`Resource::buildingDefs`), Schiffsnummern (alle `Command::ship`, `Ship::def`), Zähler
(`residents`, `unmet`, `route.timer`) und `gfx::SpriteId` mit seinem eigenen `0xFFFF`-Sentinel. Ein
blindes `u16`→`u32` hätte die Def-Auflösung zerstört. Elf Felder sind echte Handles, alles andere
bleibt.

Zwei `u16{0xFFFF}` in `game.cpp` und `sim_headless.cpp` sahen aus wie Handle-Sentinels, sind aber
„kein Pier-**Def**" — die blieben unverändert.

`Tile` wächst ausrichtungsbedingt von 4 auf 8 Byte, die Kachelfläche bei 1024² also von 4,2 auf
8,4 MB. Neben den ~600 MB der Sprite-Atlanten (Devlog 017) irrelevant.

## Nebenbei geschlossen

`countResourceTiles` zählte Felder und Weiden im Radius **ohne Besitzerprüfung**. Mit zwei Parteien
auf einer Insel hätten fremde Felder die eigene Farm-Effizienz gespeist — ein stiller Cheat-Pfad.
Zählt jetzt nur eigene.

## Messungen

| | vorher | nachher |
|---|---|---|
| Tests | 84 / 157 351 Assertions | **94 / 157 465** (10 neu) |
| `--minutes 30` `worldHash` | `67a529dfe720b13a` | **`d14e2f8abdfec7bd`** (3 Läufe identisch) |
| Tempo (Release) | 286 k Ticks/s | 286–317 k Ticks/s |
| Balancing (30 min) | 100 Bürger, +308 Gold/min | **unverändert**: 100 Bürger, Gold 8705, +308/min |
| Save-Version | 3 | **4** |

Dass das Balancing exakt gleich bleibt (Steuern +400, Unterhalt −92), ist der beste Beleg dafür,
dass der Umbau reine Struktur war: dieselbe Simulation, nur mit Besitzer an jedem Objekt.

Die Territoriumsregel kostet nichts messbar — `territoryCheck` läuft über dieselbe Hub-Schleife wie
`inHubReach` vorher, nur mit einem zusätzlichen Vergleich je Hub.

### Sichtprüfung

Demo nach 15 Spielminuten: Gold 4135 mit **+308,0/min** — derselbe Wert wie im Headless-Lauf, jetzt
aus `Player::money` von Partei 1 statt aus der globalen Kasse.

![Demo-Siedlung nach 15 Spielminuten, Top-Bar mit Gold 4135 +308,0/min und 100 Einwohnern](img/018-demo-30min.png)

Der Lager-Tab liest seit M12 `World::city(insel, localPlayer_)` statt `Island::stock`. Kapazität,
Bestände und die Betriebszählung stimmen mit dem Headless-Report überein.

![Lager-Tab „Lager Nordland", Kapazität 100 je Ware, 11 Betriebe aktiv, Bestände mit Balken](img/018-lager-tab.png)

### Neue Tests

Neun Fälle, alle mit zwei Parteien auf **einer** Insel:

- Bauradius je Partei; Überlappung für beide gesperrt; außerhalb aller Radien `OutOfReach`
- Kontor gründen: zweites *eigenes* verboten, fremdes Baugebiet blockiert
- Abriss, Steuersatz und alle Schiffs-Commands nur auf eigenem Eigentum
- Lager und Geld je (Insel, Partei) getrennt; Baukosten belasten nur die bauende Partei
- Straßennetz von A aktiviert Markthaus von B nicht (dasselbe Markthaus in A's Hand schon)
- Neutrale blockiert Baugebiet, zahlt aber keinen Unterhalt
- **70 000 Straßen**: Handle jenseits von `0xFFFF` zeigt korrekt auf sein Tile, Free-List trägt
- Save v4 mit zwei Parteien: Round-Trip hash-gleich; Version 3 wird abgelehnt
- **Eine Command-Liste mit gemischten Absendern** (`PlayerCommand`): jeder Eintrag wird gegen *seinen*
  Absender geprüft, und bei zwei Geboten auf dasselbe Tile gewinnt der erste in der Liste — genau die
  Eigenschaft, auf der M16 die Lockstep-Ordnung `(tick, slot, seq)` aufsetzt

## Stolpersteine

**Der Hash-Bruch war billiger als befürchtet.** In `src/` und `tests/` stand **kein einziger**
hartkodierter World-Hash — alle Assertions sind relativ (`worldHash(a) == worldHash(b)`). Der Bruch
hat die Testsuite deshalb überhaupt nicht angefasst, nur die Prosa in PLAN.md und den Devlogs. Das
war vorher nicht klar und hat die Risikoeinschätzung des Meilensteins deutlich gesenkt.

**`kontorSpot` wäre fast quadratisch geworden.** `canPlaceDef` ruft jetzt `territoryCheck`, und das
braucht `roadReach` — eine BFS über die ganze Karte. `kontorSpot` prüft aber *jedes Tile der
Insel-BBox* als Kandidaten. Vorher war das gratis, weil das Kontor `buildable: false` ist und die
Radiusprüfung damit übersprungen wurde. Jetzt wird `roadReach` einmal vor der Schleife berechnet und
als `std::span` durchgereicht; die inneren Helfer rechnen bewusst nicht selbst nach. Fallstrick
dabei: der Scratch ist `thread_local` — wer eine Spanne darauf hält, darf `roadReach` nicht erneut
aufrufen, sonst zeigt die Spanne auf neu befüllten Speicher.

**Vier Testerwartungen mussten nachgezogen werden**, alle als Folge gewollter Änderungen:
`taxPerMinuteH` hat jetzt Partei *und* Insel als Filter (die Insel rutschte auf Position 4), die
Save-Manipulationstests greifen auf `world.players[0].money` und `islands[0].cities[0]` statt auf
die alten Felder, das Insel-Panel sagt „eigenes Kontor" statt „besiedelt", und `validateRoute`
meldet „dort kein eigenes Kontor" statt „Insel ohne Kontor".

**Die Testsuite hat zwei Helfer bekommen** (`canPlace1`, `place1`), die die alte Aufrufform
erhalten. Sonst wären ~156 Aufrufstellen nur wegen des neuen Parameters angefasst worden — Rauschen,
das den eigentlichen Diff unlesbar gemacht hätte. Tests, die Besitz prüfen, rufen `sim::canPlace` /
`sim::placeBuilding` direkt mit der gewünschten Partei auf.

## Was M12 bewusst nicht macht

- **Keine KI.** Nur das Modell; Verhalten kommt in M14.
- **Kein Handel mit Neutralen.** Dem Sim fehlen **Preise** komplett — `transferAtDock` ist reiner
  Tausch, `ShipDef` hat kein `cost`, und Umschlag geht nur am eigenen Anleger einer Insel mit
  eigenem Kontor. Eingeborenen-Handel braucht zuerst ein Preismodell. M12 stellt nur sicher, dass
  Besitz und Territorium ihn ausdrücken *können*.
- **Keine Save-Migration.** Version 3 wird mit `LoadError::Version` abgelehnt.
- **Kein Fog-of-War.** Solange alle alles sehen, ist ein ungefilterter KI-Snapshot korrekt
  (THREADING.md §6).


## Nachgereicht: Szenarien aus dem Debug-Panel laden

Kein M12-Thema, aber im selben Zug entstanden: Für manuelle Tests musste bisher jede ausgebaute
Siedlung von Hand gesetzt oder das Spiel mit `--demo --skip N` neu gestartet werden. Das F1-Panel
hat jetzt eine Sektion **„Szenario laden"** — je ein Knopf pro Datei in `assets/scenarios`, dazu ein
Feld „Spielminuten vorspulen".

Ein Klick ruft `Game::startScenario`: Welt verwerfen, `resetWorld()` (Karte, Wirtschaft, Startkontor,
Startschiff), Szenario als Commands einreihen, N Ticks vorspulen. Das ist wörtlich dieselbe Kette wie
`--demo --skip`, nur zur Laufzeit — `init()` und der Panel-Weg teilen sich `resetWorld()` und
`queueScenario()`, damit sie nicht auseinanderlaufen können.

Das Panel selbst ändert nichts: `drawDebugPanel` gibt eine `DebugAction` zurück, `Game` wertet sie
aus. Angewendet wird nach dem Zeichnen — `gui()` läuft vor `prepare()`, der Weltwechsel ist also
framesicher.

Nebenbei zeigt das Panel jetzt den **`worldHash`** (höchstens einmal je Sim-Tick berechnet — über alle
Tiles je Frame wäre bei 1024² zu teuer). Damit lässt sich ein Spielstand direkt gegen einen
Headless-Lauf halten.

### Dabei gefunden: `generateWorld` ließ Karren und Schiffe stehen

Die erste Fassung lud das Szenario korrekt, zeigte aber **„Schiffe 2"** statt 1 und zwei Karren zu
viel. Ursache: `sim::generateWorld` setzte `tiles`, `islands`, `buildings`, `freeHead`, `tick` und
`players` zurück — **nicht** aber `carts` und `ships`.

Das war nie aufgefallen, weil `generateWorld` bis dahin ausschließlich auf einer frisch
konstruierten `World` lief. Die Wiederverwendung hat es sofort sichtbar gemacht, und der Fehler ist
schlimmer als ein Geisterschiff: `Cart::home` ist ein Handle in `World::buildings`. Nach dem
Neuaufbau hätten die alten Karren in die *neue* Liste gezeigt und dort auf lebende Gebäude getroffen —
stille Fehlzuordnung statt sauberem Absturz.

Behoben in `mapgen.cpp` (dort gehört die Invariante hin: „`generateWorld` liefert eine frische Welt")
plus ein Regressionstest, der eine benutzte Welt neu erzeugt und auf den Hash der frischen prüft.

### Verifikation

`sim_headless --minutes 15` und der Panel-Weg (`demo`, 15 Spielminuten) liefern **denselben**
`worldHash 1a928393a056b0cd` — bitgleich. 94/94 Tests.

![F1-Panel mit Sektion „Szenario laden", worldHash und dem geladenen Demo-Stand bei Tick 9000](img/018-szenario-panel.png)

## Nächster Schritt

**M13 — Snapshot-Layer.** Renderer, HUD, Panels und Ton lesen einen Snapshot statt `world_`; eine
einzige Injektionsstelle. Danach M14: die KI als Command-Erzeuger im Tick, single-threaded — erst
dort wird sich zeigen, ob die Anti-Cheat-Eigenschaft aus M12 im Spiel auch trägt.
