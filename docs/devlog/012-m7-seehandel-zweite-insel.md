# Devlog 012 — M7: Seehandel & zweite Insel besiedeln

**Datum:** 2026-08-28 · **Stand:** Der komplette Aufbau-Loop läuft: Holz/Werkzeug aufs Schiff, Kontor auf Suedgold
gründen, Tabak- und Zuckerrohrfarm mit Feldern, Brennerei, Rückfracht nach Nordland — erster Bürger nach
9,8 Spielminuten (skriptiert über die Szenario-Zeitleiste); 58/58 Tests grün

## Anlass

M7 aus PLAN.md; M6 hatte Schiff, Docking (`dockedAt`) und den Laderaum in `ships.json` vorbereitet. Entscheidungen des
Users: der Spieler setzt Kontor B selbst per Ghost (Schiff muss nahe sein), Tabak/Zucker mit Feldern wie
Getreide/Schafe, und der Ablauf bis zum ersten Bürger ist als **Zeitleiste im Szenario** skriptbar (`--demo`,
`sim_headless`, Abnahmetest).

## Was entstand

- **Laderaum** (`Ship::hold`, 4 Slots × 50, gehasht; `sim/ship.h`: `holdFree/loadHold/unloadHold/holdHas`). Eine Ware
  darf mehrere Slots belegen; entladene Slots werden frei. **Command `Transfer{ship, good, amount}`** (+ Lager → Schiff,
  − Schiff → Lager) nur an einem Anleger einer Insel **mit** Kontor (`dockedIsland`), begrenzt durch Bestand,
  Laderaum-Platz und `islandCapacity`; Teilmengen werden ausgeführt, der Rest verfällt still.
- **Kontor gründen**: `canFoundKontor` (Kontor-Def per `kontorDefIndex`, `canPlace` mit `allowUnbuildable`, neue
  Fehler `IslandSettled` „Insel schon besiedelt" und `ShipTooFar` „Schiff zu weit weg" bei Abstand > `nav.foundRadius`
  4 oder fahrendem Schiff, Kontor-`cost.materials` im Laderaum → `NoMaterials`), **Command `FoundKontor{ship,
  origin}`**: setzt Kontor + Anleger (`placePierNextTo`, aus `placeStartKontor` herausgelöst wie `kontorSpot`), zieht
  Holz 20/Werkzeug 5 aus dem Laderaum und 500 Gold ab, Schiff dockt am neuen Anleger. Kein Startlager für B — alles
  kommt per Schiff, Bauen auf B braucht angeliefertes Holz im B-Lager.
- **Insel B**: `farm_tobacco` + `field_tobacco`, `farm_sugar` + `field_sugar` (Fruchtbarkeit `tobacco`/`sugar`, 12 Felder
  im Radius 3 = 100 %, 1 Ware / 30 s), `distillery` (1 Zuckerrohr → 1 Alkohol / 15 s, 1 Karren). Fruchtbarkeits-Check
  (`NoFertility`) und Bauradius von Kontor B gab es schon.
- **Zeitleiste** (`sim/scenario.h`: `TimelineStep { tick, Sail|Found|Load|Unload|Build, island, tile, goods, items }`,
  `timelineCommands(w, defs, sc, tick, ship, out)`): Ziele sind **symbolisch** — `sail island` fährt zum Anleger der
  Insel (unbesiedelt: zum prospektiven Anleger neben dem besten Kontor-Platz via `kontorSpot`), `found island` gründet
  dort, `build` ruft `buildSettlement` um Kontor B. Aufgelöst wird erst beim Ausführen aus dem aktuellen `World`, das
  Szenario hängt an keiner Koordinate. Tick = `World::tick` beim Anwenden; `Game::tick` (`--demo`), `sim_headless` und
  der Test rufen dieselbe Funktion vor `sim::step`.
- **UI**: Panel „Schiff" mit Laderaum-Zeilen, am Kontor-Anleger Tabelle **Umladen** (je Ware Lager/Schiff, Buttons
  +10/+50/−10/alle, deaktiviert ohne Platz/Bestand), Abschnitt **„Unbesiedelte Insel in Reichweite"** mit
  Materialliste (grün/rot) und Button **„Kontor gruenden"** → `BuildMode::Mode::Found` (Ghost = Kontor-Sprite, Farbe
  aus `canFoundKontor`, Insel-Panel zeigt den Fehlertext, ein Kontor je Klick). Lager-Panel mit **Insel-Combo**, sobald
  zwei Inseln besiedelt sind; es folgt der Auswahl (Gebäude-Insel, gedocktes Schiff). Taste **N** springt zum Kontor
  der nächsten besiedelten Insel (geplant war Shift+Tab — die Kombination kam mit ImGui-Keyboard-Nav nicht zuverlässig
  durch, Tab allein schon). `neuland.exe --skip N` spult N Ticks beim Start vor (Sichtprüfung später Zustände).
- **`sim_headless`** spielt die Zeitleiste ab, druckt „erster Buerger bei Tick N", Laderaum je Schiff und nur die Lager
  besiedelter Inseln.
- **SVGs**: `farm_tobacco` (Trockenscheune mit Lattenwand, Blattreihen), `farm_sugar` (Palmdach-Hütte, Rohrstängel),
  `distillery` (Steinhaus, Schlot, Kupferkessel, Fässer), `field_tobacco`, `field_sugar`.

## Sichtprüfung (`neuland --demo --skip N`)

![Tick ~1520: Schiff am Anleger von Nordland, Laderaum 40 Holz / 8 Werkzeug geladen, Panel „Umladen" mit Lager Nordland](img/012-umladen.png)

![Tick ~2070: Kontor B mit Anleger steht, das Schiff liegt dort (Laderaum nach der Gründung 20 Holz / 3 Werkzeug), Lager-Panel wechselt auf Suedgold](img/012-kontor-b-gegruendet.png)

![Tick ~2780 (Taste N): Suedgold mit Kontor B und Anleger, Tabak-/Zuckerrohrfelder, Lager-Panel zeigt Suedgold (Tabak 1, Alkohol 1)](img/012-kontor-b.png)

![Tick ~7080: Bürgerhäuser (Ziegel) auf Nordland, HUD zählt Bürger](img/012-buerger.png)

## Messwerte (`sim_headless --minutes 25`)

Zeitleiste: Tick 1500 laden (40 Holz, 8 Werkzeug) → 1600 nach Suedgold → 2000 Kontor gründen → 2100 entladen → 2110
Farmen/Felder/Brennerei bauen → ab 4500 alle 3000 Ticks Tabak/Alkohol holen und nach Nordland bringen (4 Runden).
Ergebnis: **erster Bürger bei Tick 5845 (9,7 Spielminuten)**; nach 25 Minuten 80 Einwohner (Siedler 30, Bürger 50, alle
versorgt), Gold 6154 (+290 Steuern −92 Unterhalt je Minute, Kontor B kostete 500), Nordland Nahrung 58 / Tabak 4,
Suedgold Tabak 5 / Alkohol 5. `worldHash 10b8b456b5fcc68c` bei zwei Läufen, 15 000 Ticks in 0,85 s (~17,5 k Ticks/s —
zweite Insel mit eigenem Hub-BFS).

Balancing: mit einem Fischer ließen die 25 Bürger (0,20 Nahrung/min je Einwohner) die Pioniere verhungern; mit drei
Fischern kippte es beim zweiten Bürgerhaus erneut (Nahrung 1). Demo-Szenario jetzt mit **5 Fischern** (10 + 4
Nahrung/min) ⇒ alle vier Häuser versorgt. Die Sim ist unverändert — Balancing gehört ins Szenario/JSON.

## Tests (58 Fälle, 5 neu)

`defs: m7 defs laden` (Defs, Feld-Bindung, Kontor-Kosten, `foundRadius`, Zeitleiste aus `demo.json`) · `ship: laderaum
transfer round-trip` (Slots füllen/überlaufen in den nächsten Slot, 5. Ware ohne Slot, Entladen bis Bestand/Kapazität,
nicht gedockt ⇒ ignoriert, Hash gleich) · `ship: kontor gruenden` (Zwei-Insel-Wasserwelt: `ShipTooFar` → Überfahrt →
`NoMaterials` → `None`; Kontor + Anleger, Geld/Laderaum, `Docked`, `dockedIsland == 2`, zweites Kontor abgelehnt,
Bauen auf B erst nach Entladen, Felder nur im Radius, Tabakfarm auf A `NoFertility`) · `scenario: zeitleiste mit
symbolischen zielen` (Sail vor/nach Gründung, Found, Load/Unload, Build ohne/mit Kontor B, explizites Tile) · `demo: bis
zum ersten buerger` (echte Karte mit Zeitleiste: Kontor B < Tick 2500, Import > 0, Bürger ≤ 25 min, Geld > 0, Hash
zweier Läufe gleich, < 5 s).

## Stolpersteine

- nlohmann iteriert JSON-Objekte alphabetisch: `{"wood": 40, "tools": 8}` kommt als tools, wood — Testerwartungen auf
  Reihenfolge unabhängig gemacht (`std::find`).
- Reihenfolge der Prüfungen in `canFoundKontor`: `IslandSettled` vor `ShipTooFar`, damit das Panel auf der Heimatinsel
  nicht „zu weit weg" meldet; ein Platz, der schon vom Kontor belegt ist, liefert `Occupied` (aus `canPlace`).
- Bürger essen mehr: ohne weitere Fischer kippt Nordlands Nahrungsbilanz — Balancing gehört ins Szenario/JSON,
  nicht in die Sim.
- Screenshots später Zustände: `--skip N` spult vor, aber das Spiel läuft danach in Echtzeit weiter — zwischen Start und
  Capture vergehen ~8 s (80 Ticks). Zeitleisten-Schritte, die man sehen will, brauchen ein Fenster von ≥ 100 Ticks
  (deshalb Laden 1500 / Abfahrt 1600, Gründung 2000 / Entladen 2100).
- Ein altes `bin/sim_tests.exe` (Morgen-Build) lag neben dem echten `build/windows-msvc-debug/sim_tests.exe` — direkt
  gestartet zeigte es 13 Fälle mit JSON-Fehlern. `ctest`/`build-win.cmd` nutzt das richtige; das alte ist gelöscht.
- „Shift+Tab geht nicht" war ein Messfehler: der Skript-Klick landete auf dem Render-Debug-Panel bzw. wählte ein Gebäude
  aus, dessen **neu erscheinendes** ImGui-Fenster den Nav-Fokus bekommt (`NavEnableKeyboard`) — danach schluckt ImGui
  alle Hotkeys. Die Taste N bleibt (einfacher als Shift+Tab); für die Sichtprüfung gilt: F1 → Klick auf leeres Gelände
  → Hotkey. Der offene Punkt in PLAN.md ist damit präzisiert: nicht nur nach dem Start, sondern nach jedem neu
  geöffneten Panel.
