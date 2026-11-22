# Devlog 006 — M4-Nachschliff: Straßenpflicht, Effizienz, Karren auf Straßen

**Datum:** 2026-08-28 · **Stand:** Produktionsgebäude brauchen Hub-Reichweite **und** Straße; Effizienz
aus Rohstoff-Tiles im Radius; Karren fahren den Straßenweg; Boden-Layer beendet das Karren-Clipping;
25/25 Tests grün

## Anlass

Beim Anschauen der M4-Demo: Karren clippten hinter Kacheln, Holz kam zu schnell (1/6 s), Betriebe
produzierten unabhängig von Straßen und Rohstoffmenge, Karren fuhren geradeaus über alles.

## Was sich geändert hat

- **Straßenpflicht (`sim/roads.h`)**: Multi-Source-BFS von allen Straßen-Tiles neben einem Hub markiert
  pro Tile die Insel, von der die Straße erreichbar ist (`roadReach`). Ein Betrieb liefert nur, wenn ein
  4er-Nachbar seines Footprints so eine Straße ist (`hasRoadAccess`) — zusätzlich zur Hub-Reichweite.
  Neuer Status `NoRoad` („Keine Strasse", rotes Icon). Hubs selbst brauchen keine Straße.
  Berechnung **pro Tick** aus World + Defs — kein Cache: ein per-World-Versionszähler wäre mit dem
  prozessweiten `ProduceScratch` ein Determinismus-Bug (Tests kopieren Welten), und die Kosten sind ein
  Memset über 25 600 Tiles plus ein paar hundert Queue-Schritte.
- **Effizienz**: `resource { terrain [...], radius, tiles }` in `buildings.json` ersetzt `needsTerrain`.
  `Building::efficiency` (%) = passende Tiles im Radius ÷ `tiles`, geclampt 1–100 (0 Tiles ⇒ 0 %,
  Status `NoResource`). Holzfäller: 20 Wald-Tiles in Radius 6; Fischer: 12 Wasser-Tiles (flach + tief)
  in Radius 3; Farmen 100 %. `progress` zählt in Hundertsteln eines Ticks (`kProgressScale = 100`) und
  wächst um `efficiency` pro Tick — bei 100 % exakt das alte Verhalten (alle vorgerechneten Ketten-Tests
  gelten weiter), bei e % dauert ein Zyklus `ceil(cycleTicks·100/e)` Ticks. Ghost-Vorschau und Insel-Panel
  zeigen die Effizienz („12/20 Tiles im Radius 6").
- **Holz**: `cycleTicks 300` (1 Einheit / 30 s).
- **Karren auf Straßen**: `sim::roadPathToHub` (BFS mit Parent-Array) liefert den Straßenweg zum nächsten
  Hub; der Karren fährt Gebäudemitte → Straßen-Mitten → Hubmitte und zurück (2 Tiles/s, Präfixlängen).
  Karren toter Gebäude werden entfernt, damit ein wiederverwendeter Handle nicht blockiert.
- **Karren-Clipping**: Ursache war nicht der Anker, sondern dass **flache Kacheln** (Gras/Wasser/Strand,
  64×32) mit `tx+ty` am Tiefensort teilnahmen — sobald der Karren in die Raute des vorderen Nachbarn ragte,
  wurde er übermalt. Flache Sprites verdecken nie legitim etwas ⇒ **Boden-Layer** (`kGroundDepth`) für
  flaches Terrain und Straßen; nur Wald/Berg sortieren weiter mit `tx+ty`. Einheiten bekommen
  `gfx::entityDepth(pos) = floor-Summe + 0.25 + 0.25·(fx+fy)` — liegt zwischen den Streifen-Tiefen der
  Nachbargebäude (hinten ≤ s−0.5, vorn ≥ s+1.5, seitlich s+0.5 genau ab der vorderen Tile-Hälfte).
  Zusätzlich saß die Karren-Grafik 10 px zu tief in ihrem 64×48-Rahmen (Räder unter der Rautenmitte) —
  SVG verschoben, Anker-Konvention unverändert. Das ist auch die Vorlage für M6-Schiffe.
- **Demo-Szenario**: statt Straßenkreuz bekommt jedes Gebäude per BFS auf der Scratch-Welt eine Straße zum
  nächsten Hub oder zum bereits geplanten Netz (begehbar = Land, auf dem eine Straße stehen darf, oder
  Straße; Spots ohne Weg werden übersprungen). Spacing-Regel ignoriert Straßen. `roads: false` erzeugt
  bewusst eine Siedlung ohne Straßen (Test: alle Betriebe „Keine Strasse").

## Sichtprüfung

![Demo mit BFS-Straßen, Zoom 1.0](img/006-strassen-zoom2.png)

![Zoom 1.5: Karren auf der Straße, Straßenzüge zu jedem Betrieb](img/006-strassen-zoom4.png)

Lager-Panel: „6 aktiv, 1 warten" — alle Betriebe angebunden, nur die Mühle wartet auf Getreide.
49 Gebäude (davon ~35 Straßen-Tiles) + 3–6 Karren, weiter 1 Draw-Call, Prepare 0,2–0,3 ms.

## Balancing (`sim_headless --minutes 10`)

| Ware | Bestand nach 10 min | Anmerkung |
|---|---|---|
| Holz | 60 | Start 40 + 20 produziert = exakt 1 / 30 s; Holzfäller findet ≥ 20 Wald-Tiles (100 %) |
| Nahrung | 100 (voll) | Fischer + Bäckerei „Lager voll" |
| Mehl | 54 · Stoff 59 | unverändert zu Devlog 005 |

Alle sieben Betriebe angebunden (kein „Keine Strasse"), `worldHash 9a230597f45eb80d` bei zwei Läufen.
6000 Ticks in 0,061 s (~98 k Ticks/s, Debug) — der Straßen-BFS pro Tick kostet ~8 µs, immer noch
tausendfach schneller als Echtzeit. Mit `roads: false` melden alle sieben Betriebe „Keine Strasse".

## Tests (25 Fälle)

Neu: `roads: reach/pfad` (isolierte Straße zählt nicht, kürzester Weg zum Kontor, andere Insel nein) ·
`production: ohne strasse …` (NoRoad → Straße → Working → Abriss → NoRoad; Stichstraße ohne
Kontor-Anschluss zählt nicht) · `production: effizienz` (50 %: Tick 119 progress 5950, Tick 120 erste
Einheit; 3 Tiles → 100 %; 0 Tiles → NoResource) · `scenario: komplett angebunden` (+ `roads:false` ⇒ alle
NoRoad) · `iso: entityDepth`. Bestehende Produktionstests bekamen Straßen-Tiles und `kProgressScale`.
Suite 1,2 s inkl. 6000-Ticks-Lauf mit BFS pro Tick.

## Stolpersteine

- Perl-`s|…|…|` mit `||` im Muster: mit `|` als Delimiter wird `\|` zur Alternation und matcht leer —
  Ersetzung landete am Dateianfang. Bei Skript-Edits Delimiter wählen, der im Text nicht vorkommt.
- Die Shell des Tools behält das Arbeitsverzeichnis zwischen Aufrufen — relative `cd` kaskadieren.
- Smart App Control blockierte wieder erst `sim_headless.exe`, während `neuland.exe` sofort lief.
