# Devlog 009 — Felder, Weiden, Wald pflanzen, neue Zykluszeiten

**Datum:** 2026-08-28 · **Stand:** Getreidefarm/Schaffarm brauchen Felder/Weiden (1×1-Nutztiles im Hofradius) für ihre
Effizienz; der Holzfäller kann Wald pflanzen; Effizienz wird pro Tick neu berechnet; Farm 30 s, Mühle 15 s, Bäckerei
10 s; 37/37 Tests grün

## Anlass

Farmen produzierten bisher unabhängig von Fläche; der Wald war statisch. Gewünscht: Felder und Weideland als
Effizienz-Grundlage der Höfe, Aufforstung über den Holzfäller, und die Zykluszeiten Getreide 1/30 s, Mühle 1/15 s,
Bäckerei 1/10 s.

## Was sich geändert hat

- **Felder/Weiden als flache 1×1-Gebäude** (`field: true`, `for: "<hof>"` in `buildings.json`: `field_grain` →
  `farm_grain`, `pasture` → `farm_sheep`). `canPlace` verlangt einen lebenden Hof dieser Def, in dessen
  `resource.radius` das Tile liegt (`PlaceError::NoResourceOwner`, „kein passender Betrieb im Radius"); dazu wie
  immer Bauradius/Terrain. Felder haben keine Produktion, keinen Karren, gelten aber im Szenario ohne
  Abstandsregel und ohne Straße.
- **`resource.buildings`**: `BuildingDef::Resource` zählt jetzt Terrain **oder** lebende Gebäude bestimmter Defs
  (`countResourceTiles`). Farm: 12 Felder in Radius 3 = 100 % (ein 2×2 hat dort 60 Nachbartiles), Schaffarm: 12
  Weiden. Loader löst `for`/`buildings` nach dem Laden aller Defs auf (Vorwärtsreferenzen).
- **Effizienz pro Tick** (`produce`): weil Felder kommen und gehen und Wald gepflanzt wird, berechnet `produce` die
  Effizienz jedes Betriebs mit `resource` jeden Tick neu (`Building::efficiency` bleibt Zustand für Panel/Hash).
- **Wald pflanzen**: neuer Command `PlantForest{tile}` (`canPlantForest`: Gras, frei, Insel, im `resource`-Radius
  eines Betriebs, der Wald zählt). Setzt `Tile::terrain = Forest` — der `terrainHash` ändert sich dadurch, die
  Mapgen-Determinismus-Tests messen weiterhin die frische Karte. Bedienung: Button „Wald pflanzen" im Panel des
  Holzfällers (oder Aktion im Baumenü) → Mal-Modus mit Cursor-Ghost (grün/rot), Ziehen pflanzt mehrere Tiles.
- **Felder anlegen**: Button „Getreidefeld anlegen"/„Weide anlegen" im Hof-Panel (oder Baumenü, Hotkeys 7/9) →
  Mal-Drag wie beim Wald (BuildMode unterscheidet L-Linie für Straßen und freies Malen für Felder/Wald). Die
  Auswahl bleibt dabei bestehen, das Radius-Overlay zeigt gelb, wo Felder erlaubt sind; im Feld-Modus werden
  die Radien **aller** passenden Höfe markiert, im Wald-Modus die aller Holzfäller. Zählende Felder werden wie
  Wald-Tiles grün getönt.
- **Zykluszeiten**: Getreidefarm 300 Ticks, Mühle 150, Bäckerei 100 (weiter 2 Nahrung).
- Demo-Szenario: 12 Getreidefelder und 12 Weiden hinter den Farmen — alle finden Platz, beide Höfe 100 %.

## Sichtprüfung

![Getreidefarm ausgewählt: Felder im Radius grün getönt, Panel mit Effizienz 12/12 und Button „Getreidefeld anlegen"](img/009-farm-felder.png)

## Balancing (`sim_headless --minutes 10 --list`)

| Ware | Bestand nach 10 min | Devlog 008 |
|---|---|---|
| Holz | 57 | 59 |
| Nahrung | 80 | 100 |
| Stoff | 50 | 57 |

Getreidefarm 100 % (12 Felder), Schaffarm 100 % (12 Weiden), Mühle aktiv, Bäckerei wartet auf Mehl (Mühle 15 s,
Bäckerei 10 s — die Bäckerei ist schneller als ihr Zulieferer; gewollt), Nahrung 80 statt voll, weil das Getreide
jetzt 30 s braucht. `worldHash cd6c03bd6e34a207` bei zwei Läufen. **Tempo**: 6000 Ticks in 0,18 s (~33 k Ticks/s,
vorher ~100 k) — 24 zusätzliche Gebäude plus Effizienz-Neuberechnung pro Tick und die BFS-Checks der
Hub-Karren. Weiter hundertfach Echtzeit; Optimierung (Effizienz nur bei Terrain-/Gebäudeänderung) als offener
Punkt notiert.

## Tests (37 Fälle)

Neu: `buildings: felder nur im radius des hofs, effizienz folgt den feldern pro tick` (ohne Hof `NoResourceOwner`;
Abstand 3 ja / 4 nein; Effizienz 0 → 50 → 100 → 50 nach Abriss, im selben Tick; Feld-Command außerhalb abgelehnt)
· `commands: wald pflanzen nur auf gras im holzfaeller-radius` (Occupied für Straße/Gebäude, Abstand 4 abgelehnt,
`terrainHash` ändert sich, Effizienz 100 im selben Tick, Holz nach 60 Ticks) · Defs-Test um Zykluszeiten,
`field/for`, `resource.buildings` erweitert. Test-Defs: Farm braucht 2 Felder (`placeFields`-Helfer), Holzfäller
Radius 3 wie im Spiel.

## Stolpersteine

- `far` ist unter Windows ein Makro (`windows.h`) — als Variablenname im Test ein Syntaxfehler.
- `Resource` hat mit dem `buildingDefs`-Vektor keine Aggregat-Init `{mask, radius, tiles}` mehr — Felder einzeln setzen.
