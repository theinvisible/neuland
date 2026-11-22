# 035 — Gebäude beim Bau drehen: der Sim-Teil zur Kartendrehung

**Auftrag:** Es soll die Möglichkeit geben, dass Gebäude beim Bau gedreht werden können.

Abgestimmt vorab: **volle** Drehung, der Footprint dreht mit (Werft 3×2 → 2×3), nicht nur die Optik;
**alle** Gebäude drehbar, aber mit Zyklus je nach Sprite; Tasten `,`/`.`.

Das ist M23.5 aus [PLAN.md](../../PLAN.md) und war zur Hälfte schon gebaut: `Building::rot` steht seit
M12 im Struct, liegt im `worldHash` (`sim/world.cpp:36`) und im Spielstand (`data/save.cpp:329/358`) —
und war immer 0. Die Renderseite kam mit der Kartendrehung ([Devlog 034](034-kartendrehung.md):
`gfx::RotatedSprite`, Spiegel-Rückfall, `ViewRot::toViewRect`), und `Game::prepareBuildings` wählte
schon `(b.rot + vr.r) & 3`. Gefehlt hat der Weg vom Tastendruck bis in die Welt.

## Die eine Naht: `footprintOf`

Ein gedrehtes Gebäude belegt ein anderes Rechteck. Wer `defs[b.def].footprint` roh liest, vergisst das.
Statt jede Regel um eine Drehung zu erweitern, kam **eine** Frage dazu (`sim/buildings.h`, neben
`reachRect`/`footprintDistance`):

```cpp
constexpr IVec2 rotFootprint(IVec2 fp, u8 rot) { return (rot & 1) ? IVec2{fp.y, fp.x} : fp; }
inline IVec2 footprintOf(BuildingDefs defs, const Building& b) { return rotFootprint(defs[b.def].footprint, b.rot); }
```

`origin` bleibt dabei die obere linke Ecke des **belegten** Rechtecks — dieselbe Konvention, die
`ViewRot::toViewRect` für die Kamera benutzt. Beides zusammen komponiert sauber: die Welt-Fläche ist
T^`b.rot`(fp), die View-Fläche T^`cam.rot`(davon) = T^(`b.rot`+`cam.rot`)(fp), und genau dieser Index
wählt schon die Sprite-Variante. Nichts an der Iso-Geometrie musste angefasst werden.

Danach war der Rest Fleißarbeit: **35 Fundstellen**, an denen ein *gesetztes* Gebäude seine Fläche
braucht, wurden auf `footprintOf` umgestellt — `buildings.cpp`, `logistics.cpp`, `production.cpp`,
`population.cpp`, `roads.cpp`, `trade.cpp`, `ship.cpp`, `ai.cpp`, `save.cpp`, `game.cpp`,
`game_hud.cpp`, `info_model.cpp`, `soundscape.cpp`, `carts.cpp`. Unangetastet blieben die Stellen,
an denen ein *Kandidat* gesucht wird (KI-Bauplatzsuche `layout.cpp`, Kontorsuche, Dorfplatzierung) —
dort ist `rot` 0 —, und `production.cpp:58`, wo `maxFootprint` ohnehin das Maximum beider Achsen nimmt
und deshalb drehungsinvariant ist.

Durch die Platzierungs-API wandert `rot` als **angehängter** Parameter mit Vorgabe 0 (`canPlace`,
`placeAny`, `placeBuilding`, `resourceEfficiency`, `claimableResourceTiles`, `claimedResourceTileList`,
`canFoundKontor`) und als drittes Feld in `PlaceBuilding` und `FoundKontor`. So blieb jeder bestehende
Aufruf gültig — KI, Szenario, Startaufbau und rund hundert Testzeilen mussten nicht angefasst werden.

**Eine Reihenfolge ist scharf:** `placeBuilding` muss `b.rot` setzen, *bevor* `resourceEfficiencyOf`
läuft — die Effizienz rechnet über `footprintOf` und hätte sonst mit dem ungedrehten Rechteck gezählt.

## Der Stolperstein: `save.cpp`

Der Spielstand speichert kein `Tile::building`; das Laden baut es aus Footprint und `origin` neu auf.
Mit der Def-Größe statt der gedrehten belegte die geladene Welt ein anderes Rechteck als die
gespeicherte — bei einer gedrehten Werft heißt das im besten Fall „Footprints überlappen" beim Laden,
im schlechteren eine Welt, die anders aussieht als der Hash sagt. Eine Zeile (`save.cpp:518`), aber
sie hätte man beim Durchsehen der „Sim-Dateien" nie gefunden. Dafür gibt es jetzt einen Test.

## Wie viele Stufen? Die Regel steht in einer Funktion

Nur fünf Gebäude haben gezeichnete Ansichten (`_r1.._r3.svg`: Kontor, Fischer, Mühle, Werft, Anleger),
davon sind drei von Hand baubar. Alle anderen leben vom Rückfall aus Devlog 034 — und der liefert bei
180° wieder das **Basis**-Sprite. Ein voller 4er-Zyklus zeigte dort also zweimal „nichts passiert".

```cpp
// game/build_mode.h
constexpr u8 buildRotSteps(bool drawnViews, IVec2 fp, bool directionless) {
    return directionless ? u8{1} : ((drawnViews || fp.x != fp.y) ? u8{4} : u8{2});
}
```

- **1** — Straße und Feld sind richtungslos (1×1, Mal-Drag): die Knöpfe sind ausgegraut, `rot` bleibt 0.
- **4** — gezeichnete Ansichten (`RotatedSprite::drawnViews()`, neu) **oder** nicht-quadratischer
  Footprint: dann ändert die Drehung die belegte Fläche und ist auch ohne eigenes Bild sinnvoll.
- **2** — sonst: 0 ↔ 1, also Basis und Spiegelung. Wichtig ist die **1**, nicht die 2: `rot 2` wäre
  ohne gezeichnete Ansicht wieder das Basis-Sprite.

Die Regel ist eine reine Funktion und liegt im Header, damit `sim_tests` sie prüft, ohne den Renderpfad
dazuzulinken; dasselbe gilt für `BuildMode::rotate`/`clampRot`. Zusammengeführt werden die beiden
Eingaben in `Game::buildRotSteps` — Sprites kennt nur das Spiel, der Footprint kommt aus der Def.

`rot_` bleibt über einen Def-Wechsel hinweg stehen (eine Häuserzeile in einer Ausrichtung bauen),
`clampRot` holt es auf den Zyklus des neuen Defs. `select()` läuft deshalb über `Game::selectBuild`.

## Bedienung: `,`/`.` — und was das mit dem Tempo macht

`,` und `.` waren Langsamer/Schneller. Die beiden ziehen auf `Bild ↑`/`Bild ↓` um; dort lag die
Zweitbelegung der Kartendrehung, die mit `Q`/`E` auskommt. Zwei neue Keymap-Aktionen
(`buildRotateLeft`, `buildRotateRight`) — Hilfe-Fenster und Einstellungen erzeugen sich seit M22
selbst aus der Tabelle.

Beim ersten Lauf im Spiel stand im Hilfe-Fenster trotzdem noch die alte Belegung: eine vorhandene
`settings.json` gewinnt gegen die Vorgabe, und sie kennt `buildRotate*` nicht. Ergebnis wäre eine
**doppelt belegte** Taste gewesen — `.` hätte gedreht (kleinerer Enum-Index) und das Tempo wäre stumm
geblieben, ohne dass irgendwo etwas gemeldet wird. Deshalb migriert `keymap::fromJson` einmalig: fehlt
`buildRotateLeft`/`buildRotateRight` in der Datei, wandern Schneller/Langsamer auf ihre neue Vorgabe —
aber **nur**, wenn sie noch auf `,`/`.` stehen. Wer selbst umbelegt hat, behält seine Wahl. `bind()`
räumt die neue Taste dabei aus der Kartendrehung.

In der Bauleiste stehen zwei Knöpfe „Drehen (,)" / „Drehen (.)" (ausgegraut bei richtungslosen Defs),
die Modus-Zeile nennt die Ausrichtung („Modus: Kleine Werft setzen · Ausrichtung: Ost"), und der Ghost
zeigt die Drehung sofort — Sprite-Variante `(rot_ + view.r) & 3`, Footprint `rotFootprint(fp, rot_)`,
und `canPlace`/`placeLine` urteilen über dasselbe Rechteck, das gleich gesetzt wird.

## Warum der Hash nicht bricht

Alle Defs außer der Werft sind quadratisch (1×1, 2×2, 3×3), und für quadratische Footprints ist
`rotFootprint` die Identität. KI, Szenario und Startaufbau drehen nicht — deshalb ist der ganze
Umbau für eine bestehende Partie beweisbar ein No-op. Aus demselben Grund wurde der Anleger
**nicht** zum Wasser ausgerichtet, so hübsch das wäre: das trüge `rot != 0` in den Startaufbau und
bräche den Referenzwert.

Gemessen: `sim_headless --minutes 30` ⇒ **`f53c7f5f2484c130`**, mit `--no-ai` ⇒
**`5323d1e69719bc58`** — beide unverändert gegenüber Devlog 033/034. Kein Save-Bump (`kSaveVersion` 9).

## Ist-Stand

232 Tests (vorher 225), 7 neue mit `m23:`-Präfix:

- `rotFootprint`/`footprintOf`: transponiert nur bei ungerader Drehung, quadratisch bleibt invariant,
  zweimal dieselbe Vierteldrehung ist die Ausgangsform, die Fläche bleibt gleich.
- Gedrehte 3×2-Werft belegt genau 6 Tiles als 2×3; `canPlace` nimmt sie in einer 2 Tiles breiten Lücke
  an und lehnt die ungedrehte dort ab; `demolish` gibt genau diese Tiles frei.
- `PlaceBuilding` trägt `rot` durch den Command bis ins `Building`; **Gegentest**: dieselbe
  Command-Liste mit anderer Drehung ⇒ anderer `worldHash`, gleiche Eingabe ⇒ gleicher.
- Save-Rundlauf einer gedrehten Werft aus den echten Defs: `worldHash` gleich, `Tile::building` deckt
  dieselben Tiles (scheitert ohne den Fix in `save.cpp`).
- `buildRotSteps` über alle vier Fälle, plus `RotatedSprite::drawnViews`.
- Die zwei Zyklen laufen rund (vier Schritte = Ausgangslage, rückwärts über die Null), `clampRot` holt
  eine stehengebliebene Drehung ein, richtungslos bleibt 0.
- Keymap-Migration: alte `settings.json` zieht das Tempo um und lässt `,`/`.` frei, konfliktfrei;
  eine selbst umbelegte Tempo-Taste bleibt stehen; eine neue Datei wird nicht noch einmal migriert.

Angepasst: `m22: keymap` (Bild ↑/↓ gehört jetzt dem Tempo). Nebenbei fielen in `logistics.cpp` drei
Parameter weg, die nach dem Umbau niemand mehr las (`pickProducer`, `pickHub`, `pickForResident`).

Sichtprüfung im Spiel (Client-Rect, 1600×900 und 1600×1000): Werft durch alle vier Stufen — Halle und
Slip wandern, der Footprint wechselt sichtbar zwischen 3×2 und 2×3; dasselbe bei Kartendrehung 1;
Fischer vier Stufen; Haus pendelt zwischen Basis und Spiegelung; Straße lässt die Knöpfe grau.

## Offen

- Die 23 Gebäude ohne gezeichnete Ansichten haben zwei Stufen statt vier. Wer eines in
  `tools/gen-sprites/gen_rot.py` aufnimmt, bekommt alle vier Ansichten und damit den vollen Zyklus —
  ohne eine Zeile C++.
- Die KI dreht nicht. Für die Werft an einer schrägen Küste wäre es ein echter Gewinn, kostet aber
  den Referenz-Hash.
- Der Anleger steht weiter in Vorgaberichtung neben dem Kontor (siehe oben).
- Gedreht wird um die obere linke Ecke, nicht um die Mitte: bei der Werft springt das Rechteck unter
  dem Cursor. Das Vorbild dreht um die Mitte — eine Frage des Gefühls, keine der Korrektheit.
