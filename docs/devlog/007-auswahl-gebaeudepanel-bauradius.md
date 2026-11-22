# Devlog 007 — Gebäude-Auswahl, Panel „Gebaeude", Radius-Anzeige, Bauradius

**Datum:** 2026-08-28 · **Stand:** Linksklick wählt Gebäude aus (Panel + Radius-Overlay), Kontor/Markthaus
erzeugen einen **Bauradius**, der nur über weitere Markthäuser wächst; 26/26 Tests grün

## Anlass

Gebäude-Infos gab es nur im Debug-Insel-Panel (F1, Hover), Radien (Hub-Reichweite, Wald-Radius des Holzfällers)
waren unsichtbar, und gebaut werden durfte überall auf der Insel. Wunsch: Einflussbereich wie im Vorbild —
Klick auf ein Gebäude zeigt Infos und Arbeitsradius, Kontor/Markthaus bestimmen, wo gebaut werden darf.

## Was sich geändert hat

- **Bauradius (Sim)**: `canPlace` prüft als letzte Regel `sim::inHubReach` — für jede *baubare* Def muss der
  Footprint im `radius` eines lebenden Hubs derselben Insel liegen (`footprintDistance`, Chebyshev), sonst
  `PlaceError::OutOfReach` („ausserhalb des Bauradius"). Ein Radius für Bauen **und** Anbindung (kein neues
  JSON-Feld; Kontor 12, Markthaus 10). Straßen und Markthäuser unterliegen der Regel — ein Markthaus muss
  selbst im Radius stehen und erweitert ihn dann um seinen eigenen. Kontor/Anleger (`buildable: false`) sind
  exempt (Startkontor, später `FoundKontor`). Spezifischere Fehler (Terrain, belegt, Fruchtbarkeit, Küste)
  haben Vorrang, damit der Ghost-Text aussagekräftig bleibt. Abriss eines Markthauses lässt bestehende
  Gebäude stehen — sie melden dann wie bisher „Nicht verbunden".
  `footprintDistance` ist von `production.h` nach `buildings.h` umgezogen, dazu `reachRect(origin, fp, r)`
  (Chebyshev-Rechteck, auch für `countTerrainInRadius` und das Overlay).
- **Auswahl** (Game-Schicht, kein Sim-Zustand): LMB ohne Baumodus → `Game::selected_` (Handle) + Ursprung
  (erkennt Slot-Reuse nach Abriss). Klick auf Straße/frei hebt auf; Esc: Baumodus → Auswahl → Beenden;
  Rechtsklick ohne Bewegung hebt Baumodus und Auswahl auf. Marker: Tile-Cursor auf den Footprint-Tiles.
- **Panel „Gebaeude"** (`ui/building_panel.*`, unten links): Name, Footprint/Insel/Handle, bei Hubs
  „Bauradius r (Gebaeude im Radius: n)" und „Lager +s (Insel gesamt c)", Produktion, Status, Effizienz mit
  Tile-Zahl, Fortschrittsbalken, Buttons **Abreissen** (disabled bei unzerstörbar, reiht `sim::Demolish`
  ein) und **Schliessen**. `drawBuildingInfo` ist der gemeinsame Kern — das Debug-Insel-Panel nutzt ihn
  jetzt für das Gebäude unter der Maus statt eigener Kopie.
- **Radius-Overlay**: pro Frame eine Tile-Maske (`overlay_`, 25 KB) mit Bits *Reach* (blau), *Area* (gelb),
  *Hit* (gezähltes Rohstoff-Tile). Gezeichnet in der bestehenden Terrain-Schleife (Culling gratis) mit der
  neuen flachen Raute `ui/tile_overlay.svg` bei `gfx::overlayDepth(t) = tileDepth(t) − 0.25`: nach Boden
  und Straßen, vor dem hohen Terrain-Tile gleicher Summe und vor allen Gebäude-Streifen (≥ Summe + 0.5) —
  die Raute des vorderen Nachbarn überlappt Baum/Gebäude am Bildschirm nicht, das Overlay liegt also „auf
  dem Boden" unter allem, ohne Sortierfehler (Test in `iso: entityDepth`). Gezählte Wald-/Wasser-Tiles
  bekommen statt einer (unter dem Baum unsichtbaren) Raute einen grünen **Tint des Terrain-Sprites**.
  Quellen: ausgewählter Hub → Bauradius (nur Tiles derselben Insel); ausgewählter Betrieb mit `resource` →
  Radius + Hit; im Baumodus Bauradius **aller** Hubs plus Radius des Ghosts (Markthaus: künftiger
  Bauradius, Holzfäller: Wald-Radius). Kontor r12 = 27×27 = 729 Rauten — Batch (65 536) unkritisch.
- `sim_headless --list`: Gebäudeliste mit Handle/Ursprung/Status/Effizienz (zum Finden von Klick-
  Positionen für Screenshots, allgemein zum Debuggen von Szenarien).
- Baumenü: Tooltip „Hub: Bauradius/Reichweite …", Fußzeile „Bauen nur im Bauradius von Kontor/Markthaus".

## Sichtprüfung

![Holzfäller ausgewählt: Panel, gelber Wald-Radius, gezählte Wald-Tiles heller](img/007-holzfaeller-radius.png)

![Ausschnitt 2x: Radius-Fläche und Tint](img/007-holzfaeller-radius-crop.png)

Panel: „Effizienz: 100 % (62/20 Tiles im Radius 6)", Status Aktiv, 16 % Fortschritt. Die gelbe Fläche
(Pixelprobe Gras innen (173,187,85) vs. (106,168,79) außen) endet exakt 6 Tiles um den Footprint; Wald
innerhalb ist heller grün als der Wald oben rechts außerhalb.

![Baumodus Markthaus: Bauradius von Kontor und Demo-Markthaus, Ghost auf dem Berg rot](img/007-markthaus-ghost.png)

![Kontor ausgewählt: Bauradius 12, 13 Gebäude im Radius](img/007-kontor-bauradius.png)

## Balancing / Determinismus

`sim_headless --minutes 10`: unverändert Holz 60, Nahrung 100, Mehl 54, Stoff 59, alle sieben Betriebe
angebunden, `worldHash 9a230597f45eb80d` bei zwei Läufen — das Demo-Szenario liegt komplett im Kontor-Radius,
die neue Regel ändert dort nichts. 98 k Ticks/s (Debug).

### Balancing-Nachtrag (gleicher Tag)

`buildings.json`: Holzfäller-Arbeitsradius **6 → 3** (weiter 20 Wald-Tiles für 100 %; ein 2×2 hat in r3
60 Nachbar-Tiles, ein Drittel Wald reicht), Fischer **50 → 300 Ticks** (1 Nahrung / 30 s wie der Holzfäller).
`sim_headless --minutes 10 --list`: Holzfäller der Demo bleibt bei 100 % (genug Wald in r3), Holz 60,
Nahrung 100 (voll — die Bäckerei liefert 2 / 6 s, der Fischer ist jetzt Nebenquelle), Mehl 42, Stoff 59;
`worldHash 8d85e568a9b2a2a3` bei zwei Läufen. Die Screenshots oben zeigen noch „Radius 6".

### Nachtrag: Markthaus braucht Straße zum Kontor

Ein Markthaus zählt nur noch als Hub, wenn es über das Straßennetz mit dem Kontor verbunden ist. Umsetzung
in der bestehenden Straßen-BFS (`roadReach`): Quellen sind jetzt nur die Straßen neben **Kontoren**; trifft
die Suche eine Straße neben einem noch inaktiven Markthaus derselben Insel, wird es aktiviert
(`RoadScratch::hubActive[handle]`) und seine Nachbarstraßen werden weitere Quellen — so entsteht die Kette
Kontor → Markthaus → Markthaus in einem Durchlauf. Konsequenzen:

- `produce()` nimmt nur aktive Hubs in die Reichweiten-/Kapazitätsliste; ein inaktives Markthaus bekommt
  Status `NoRoad` (rotes Icon, Panel „Strasse zum Kontor: nein -> inaktiv").
- `inHubReach` (Bauradius) und `isConnected`/`islandCapacity` filtern auf aktive Hubs; die Varianten ohne
  übergebenes `hubActive` berechnen die BFS selbst in einem `thread_local`-Scratch (Ghost pro Frame,
  Szenario-Routing, Tests) — reine Arbeitsdaten, kein Zustand, daher determinismus-neutral.
- Das Overlay zeigt den Bauradius nur für aktive Hubs; Karten-Pfad (`roadPathToHub`) unverändert, denn ein
  Hub neben einer erreichbaren Straße ist per Definition aktiv.
- Ein „Straßennetz ohne Kontor" (Markthaus + Betriebe untereinander verbunden) ist komplett tot: Betriebe
  „Nicht verbunden", Markthaus „Keine Strasse", Bauen dort „ausserhalb des Bauradius". Wird die Lücke zum
  Kontor geschlossen, springt alles im nächsten Tick an; wird sie aufgerissen, fällt alles dahinter ab —
  Gebäude bleiben stehen.

Tests: neu `roads: markthaus zaehlt nur mit strassenverbindung zum kontor, kette ueber markthaeuser`
(inaktiv → verbinden → Kette über zweites Markthaus → Netz trennen); die Tests „nicht verbunden →
Markthaus" und „Bauradius" bekamen eine Straße Kontor → Markthaus. 27/27 grün, Demo-Hash unverändert
(`8d85e568a9b2a2a3` — das Demo-Markthaus hängt per BFS-Straße am Netz).

## Tests (26 Fälle)

Neu `buildings: bauradius von kontor und markthaus, erweiterung nur per markthaus`: ohne Hub `OutOfReach`
(auch Straße/Markthaus), Kontor/Anleger exempt; Haus Abstand 12 ok / 13 nein; Straße 1×1 analog; Markthaus
nur innerhalb setzbar, danach Haus im reinen Markthaus-Radius ok (Abstand 10 ja, 11 nein); abgelehnter
Command lässt den `worldHash` wie ein Leerlauf-Tick; `isConnected` ⇔ `inHubReach`; nach Abriss des
Markthauses schrumpft der Radius, Gebäude bleiben, Anbindung fällt. `reachRect`-Ecken, `overlayDepth`-
Ordnung. Angepasst: `canPlace`-Test bekommt ein Kontor (vorher gab es keins — jetzt `OutOfReach`),
Replay-Test setzt `placeStartKontor` und prüft die Straßen-Tiles einzeln.

## Stolpersteine

- Ein 1×1 (Straße) am selben Ursprung liegt **weiter** vom Hub entfernt als ein 2×2 an derselben Stelle —
  `footprintDistance` misst Rechteck zu Rechteck. Der Replay-Test schloss aus „Haus bei x+1/x+2 gültig" auf
  „Straßen bei x+2/x+3 gültig"; das galt nur ohne Bauradius.
- ImGui mit `NavEnableKeyboard` hält die Tastatur (`WantCaptureKeyboard`), solange ein Fenster Nav-Fokus
  hat — direkt nach dem Start bis zum ersten Klick ins Spielfeld gehen Hotkeys 1–9/X ins Leere (F1 ist nicht
  gegated und ging). Für die Screenshot-Automation: erst klicken, dann Taste. Offener Punkt in PLAN.md.
- Screenshot-Skript kann jetzt klicken/bewegen (`-Click x,y`, `-Move x,y`, `-KeysAfter`), Positionen aus
  `sim_headless --list` + `screen = viewport/2 + (tileToWorld(t) − tileToWorld(cam)) · scale`.
