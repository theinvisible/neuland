# 040 — „Vorrat 9/6": warum Puffer keine Obergrenzen waren

**Auftrag (Nutzer, 2026-09-06):** „bei den häusern scheint noch ein bug zu sein, diese können normal nur
6 stück lagern, oft ist das aber drüber"

Stimmt — und es betraf nicht nur die Häuser.

## Der Befund

Ein Wohnhaus soll je Bedarf `houseBuffer` = 6 Einheiten lagern (`assets/defs/population.json`), ein
Verarbeiter je Input `inputBuffer` = 4 (`assets/defs/buildings.json`). Im Spielstand `rene22` nachgezählt:
**22 Haus-Slots über 6**, bis hinauf zu **9**, dazu sechs Verarbeiter über 4. Das Panel zeigt das
ungeschönt als „Vorrat 9/6" bzw. „Eingang 6/4" (`ui/info_model.cpp:138,153`) — und `README.md` behauptete
seit jeher „im Hausvorrat (`inStock`, **max `houseBuffer`**)". Die Doku beschrieb also eine Invariante, die
der Code nie hatte.

## Die Ursache: drei Zeilen, die nie miteinander gesprochen haben

```cpp
// 1. Disponiert wird nur *unterhalb* der Schwelle …
if (home.inStock[slot] >= pop.houseBuffer) continue;   // pickForResident
if (home.inStock[slot] >= hd.inputBuffer) continue;    // pickForProcessor

// 2. … geladen wird aber immer voll …
c.amount = std::min(hd.cartCapacity, st);              // load()

// 3. … und abgeladen ohne Grenze.
home.inStock[slot] += c.amount;                        // unload()
```

Der freie Platz zu Hause kam in keiner der Rechnungen vor. Aus 5 + 4 werden 9. Die Obergrenze war
`buffer - 1 + cartCapacity` — Haus 9, Verarbeiter 7, Werft 15 —, und mehr auch nicht, weil Wohnhäuser und
Verarbeiter je genau **einen** Karren haben und `pickFor*` zwischen zwei Fahrten neu prüft.

Entstanden ist der Überlauf in [Devlog 014](014-m9-polish-balancing.md): dort wurde `walkerCapacity` von 2
auf 4 und `houseBuffer` von 4 auf 6 gezogen, weil der Einwohner-Karren den Durchsatz nicht schaffte. Vorher
teilte 2 die 4 glatt auf, danach ging 4 in 6 nicht mehr auf. Niemand hat es gemerkt — auch die Testsuite
nicht, denn die Test-Defs haben bis heute `cartCapacity 2` bei `inputBuffer 4`.

## Geklemmt wird beim Beladen, nicht beim Abladen

Die naheliegende Stelle wäre `unload()` — genau dort ist sie falsch. Die Ware ist beim Beladen schon aus dem
Insel-Lager genommen und beim Handel bezahlt; ein Clamp würde sie vernichten. Zwei bestehende Tests halten
das fest, ohne es zu benennen: `m21: werft …` prüft `city.stock[gWood] + yard.inStock[0] == 16`, also
Erhaltung, und der Einwohner-Test prüft den Lagerstand nach zwei Gängen. Beide wären gebrochen.

Also ein dritter Summand im `std::min`, an allen drei Stellen, an denen eine Menge entsteht:

```cpp
i32 roomFor(const SimDefs& sd, const Building& home, const BuildingDef& hd, i32 slot) {
    if (slot < 0 || static_cast<usize>(slot) >= kMaxInputs) return hd.cartCapacity; // Hub/Handel: kein Slot-Puffer
    const i32 buffer = hd.residence ? sd.pop().houseBuffer : hd.inputBuffer;
    return std::max(0, buffer - home.inStock[static_cast<usize>(slot)]);
}
```

Auch die **Reservierung** in `dispatch()` bekommt sie: sonst blockiert der Karren fremden Ausgangspuffer für
eine Menge, die er gar nicht mitnehmen darf. Für Hubs und den Handel (`inputSlot < 0`) gibt `roomFor` die
Wagenkapazität zurück — dort klemmt weiterhin `unload()` auf die Inselkapazität, und der Überschuss verfällt
wie seit Devlog 008.

`unload()` bleibt unverändert. Die Grenze ist damit exakt, solange ein Verarbeiter oder Wohnhaus **einen**
Karren hat (Loader-Default). Mit mehreren auf denselben Slot wäre sie nur noch näherungsweise — dafür
bräuchte es eine Ziel-Reservierung analog zu `Building::outReserved`, und die kostet ein Feld in `Building`,
dessen `sizeof == 72` per `static_assert` festgenagelt ist. Steht als Kommentar an der Stelle.

## Eine Leitplanke im Loader

Bisher rettete das Überschießen eine Def, deren `inputBuffer` unter dem Bedarf eines Zyklus liegt. Mit dem
Deckel könnte so ein Betrieb nie starten — `production.cpp` verlangt `inStock[k] >= inputs[k].second`.
`data/defs.cpp` hebt den Puffer deshalb beim Laden auf den Zyklusbedarf an und sagt es per `log::warn`.
Keine ausgelieferte Def ist betroffen: die Werft trifft die Grenze exakt (Puffer 12 bei Bedarf 12 Holz /
8 Stoff), alle übrigen brauchen 1 je Zyklus.

## Balancing: praktisch unverändert

Die Sorge war die Pufferreichweite — ein volles Bürgerhaus hält jetzt 6 statt 9 Einheiten je Bedarf. 30
Spielminuten auf der 160er-Karte, vorher gegen nachher:

| | vorher | nachher |
|---|---|---|
| Einwohner, Mittel über 30 Minuten | 227,3 | 223,3 (−1,7 %) |
| Betriebe „aktiv" (Anteil) | 0,802 | **0,820** |
| Gold nach 30 Minuten | 8653 | 8657 |
| erster Bürger | Tick 5751 | Tick 5751 |

Die −1,7 % liegen im Rauschen der Auf- und Abstiege (die Kurve schwankt zwischen den Minuten stärker). Dass
die Betriebe *häufiger* laufen, ist kein Zufall: Rohstoffe, die vorher in einem übervollen Eingangspuffer
lagen, bleiben jetzt im Insel-Lager, wo der nächste Betrieb sie holen kann. `houseBuffer` bleibt bei 6.

## Determinismus

Diesmal bricht auch der Menschen-Pfad — Logistik ist Logistik:

- 15 min mit KI: `358835ef457d4f3c` → `c727504e883af865`
- 30 min mit KI: `0b15989fcec9f0df` → `393f62b2ef1ae9f2`
- 30 min `--no-ai`: `5323d1e69719bc58` → `ffc1147572d42e9c`

Beide `firstCitizenTick` (5751 / 5753) bleiben **unverändert** — der Aufstieg hängt an `inStock > 0`, nicht
an einer Reserve. Am Spielstand geprüft: zwei gleiche Läufe und `--ai-timing` liefern denselben Hash.

## Geprüft

- Drei neue Fälle in `sim_tests.cpp`. Die beiden Logistik-Fälle setzen die Kapazität lokal auf einen Wert,
  der nicht aufgeht (Mühle `cartCapacity 3` bei Puffer 4; Haus `cartCapacity 4` bei `houseBuffer 6`) —
  ohne den Fix melden sie `6 == 4` und `8 == 6`, mit ihm laden die Karren 3 + 1 bzw. 4 + 2 und hören auf.
  Beide prüfen zusätzlich Erhaltung, damit die Deckelung nicht heimlich Ware vernichtet. Der dritte Fall
  lädt eine gepatchte `buildings.json` und prüft die Loader-Leitplanke.
- Der bestehende Fall `logistics: kette bis nahrung im lager …` schrieb den Überlauf als Invariante fest
  (`inStock[0] <= 4 + 2`, „Nachholen unter 4 plus eine Ladung"); jetzt steht dort `<= 4`.
- Am Spielstand: kein Verarbeiter mehr über seinem Puffer. Die 14 Haus-Slots, die nach 20 Minuten noch über
  6 liegen, sind Altbestand aus dem Save (Stoff zehrt bei Pionieren mit 0,02/Einwohner/Minute sehr langsam)
  — sie werden abgebaut, nicht migriert. Im frischen 30-Minuten-Spiel: **kein** Haus über 6, kein
  Verarbeiter über 4.
- Volle Suite grün in Debug und Release (253 Fälle).

## Geändert

`sim/logistics.cpp` (`roomFor`, drei Aufrufstellen, Begründung an `unload`), `sim/logistics.h`,
`sim/population.h`, `sim/buildings.h` (Kommentare: Schwelle **und** Obergrenze), `data/defs.cpp`
(Leitplanke), `README.md`, `tests/sim_tests.cpp` (drei neue Fälle, eine verschärfte Invariante, vier
Referenz-Hashes neu gepinnt).
