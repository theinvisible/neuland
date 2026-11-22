# Devlog 008 — Pull-Logistik: Karren holen ab

**Datum:** 2026-08-28 · **Stand:** Betriebe liefern nicht mehr, sondern füllen einen eigenen Puffer; Kontor/Markthaus
schicken Karren zum Abholen, Verarbeiter holen Inputs direkt beim Produzenten (Fallback Insel-Lager); Karren sind
Sim-Zustand mit echter Fahrzeit; 34/34 Tests grün

## Anlass

Bisher landete jeder Output im Tick der Fertigstellung im Insel-Lager, Verarbeiter zogen Inputs direkt daraus, die
Karren waren Kosmetik. Gewünscht war das Modell des Vorbilds: Waren werden **abgeholt** — Kontor/Markthaus bei den Betrieben
in ihrem Radius, die Mühle direkt bei der Getreidefarm „wenn verfügbar", sonst beim Lager. Entfernung soll Zeit
kosten (Rückfragen geklärt: Lager als Ersatzquelle ja, echte Fahrt ja, Kontor 2 Karren / Markthaus 1).

## Was sich geändert hat

- **Puffer statt Lager** (`Building::outStock/outReserved/inStock[2]`): `produce()` nimmt Inputs aus `inStock`,
  legt Output in `outStock`; ist `outStock + amount > buffer` (Default 4) → `StorageFull` = „niemand holt ab".
  Das Insel-Lager wird nur noch von Karren befüllt/geleert. `kMaxInputs = 2` (Loader kappt mit Warnung).
- **Karren sind Sim-Zustand** (`World::carts`, `sim::Cart{home, source, sourceOrigin, state, fromStock, good,
  amount, reserved, inputSlot, path, progress}`), Reihenfolge = Erzeugung in `placeBuilding` (`BuildingDef::carts`),
  `demolish` entfernt sie und gibt Reservierungen frei. `worldHash` deckt Puffer und alle Karrenfelder inkl. Pfad ab.
- **`sim/logistics.h` (`runCarts`, nach `produce` im Tick)**:
  - Idle-Karren suchen nur alle `retryTicks` (10) Ticks, gestaffelt nach Index — die Kandidatenprüfung ist billig,
    die BFS läuft nur bei echtem Dispatch. 6000 Ticks weiter ~50 ms.
  - **Hub-Karren**: Betrieb derselben Insel im Hub-Radius mit Straßenzugang, größtes `outStock − outReserved`,
    Tie kleinster Handle, nur wenn das Insel-Lager für die Ware noch Platz hat. **Verarbeiter haben Vorrang**
    (Nachtrag): erreicht ein Verarbeiter der Ware den Betrieb direkt per Straße (in seinem `fetchRadius`), holt
    der Hub dort erst ab, wenn der Puffer voll ist — so geht Getreide an die Mühle statt ins Lager, und der
    Kontor springt nur ein, wenn der Verarbeiter nicht nachkommt. Reserviert `min(verfügbar, cartCapacity)`
    (keine Doppelabholung durch mehrere Karren), fährt hin, lädt, fährt zurück.
  - **Verarbeiter-Karren**: für den Input-Slot mit niedrigstem Füllstand (< `inputBuffer`) ein Produzent der Ware im
    `fetchRadius` (10); ersatzweise der nächste **aktive** Hub, in dessen Radius der Verarbeiter liegt, wenn das
    Insel-Lager Bestand hat (keine Reservierung, geladen wird bei Ankunft).
  - **Fahrzeit**: `progress += cartSpeed` (20 Hundertstel-Tiles/Tick = 2 Tiles/s), Weglänge
    `(path.size()+1)·100`. Pfad = `sim::roadPath` (BFS) **nur über Straßen** — nicht über Kontor/Markthaus.
    Trennt ein Hub zwei Straßenäste (Farm links, Mühle rechts), gibt es keine direkte Verbindung: der Hub holt
    bei der Farm ab, die Mühle nimmt das Getreide per Fallback aus dem Lager (Vorgabe des Users; eine erste
    Variante ließ Karren über den Hub-Footprint fahren).
  - Quelle während der Fahrt abgerissen oder Slot wiederverwendet (`alive`, `sourceOrigin`, Ware) → leer zurück.
  - Abladen am Hub bis zur Kapazität; **Überschuss verfällt**. Erste Variante („Karren wartet am Hub, bis Platz
    ist") war ein Deadlock: sobald Nahrung voll war, standen alle drei Hub-Karren mit Fisch am Kontor und nichts
    wurde mehr abgeholt (Holz/Wolle „Lager voll"). Da der Dispatch ohnehin nur bei freiem Platz startet, betrifft
    das Verfallen nur die Ladung, die während der Fahrt keinen Platz mehr fand.
- **Defs**: Top-level `"logistics": { cartSpeed 2.0, cartCapacity 2, outputBuffer 4, inputBuffer 4, fetchRadius 10,
  retryTicks 10 }` in `buildings.json`, vom Loader in jede `BuildingDef` kopiert (Sim-Signaturen unverändert);
  per Def `carts` (Kontor 2, Markthaus/Verarbeiter Default 1), `buffer`, `inputBuffer`, `fetchRadius`.
- **Game**: `game/carts.*` ist nur noch Renderer (`CartRenderer`): Polyline Home-Mitte → Straßen → Ziel-Mitte,
  Position = Bogenlänge × `progress/total`, Rückweg umgekehrt; Idle-Karren sind „im Gebäude". Panel „Gebaeude":
  „Puffer 3/4 Holz", „Eingang 2/4 Getreide", Karren-Zeilen (frei / unterwegs zu X (holt Y) / bringt n Y).
  `sim_headless --list` zeigt Puffer (`in`/`out`) und Karren-Zustände.

## Sichtprüfung

![Kontor ausgewählt: zwei Karren unterwegs (zur Mühle für Mehl, zurück mit Getreide), Karren auf der Straße](img/008-kontor-karren.png)

![Mühle: Puffer 0/4 Mehl, Eingang 0/4 Getreide, eigener Karren frei](img/008-muehle-panel.png)

## Balancing (`sim_headless --minutes 10 --list`)

| Ware | Bestand nach 10 min | vorher (Instant) |
|---|---|---|
| Holz | 59 | 60 |
| Nahrung | 100 (voll) | 100 |
| Mehl | 32 | 42 |
| Stoff | 57 | 59 |

Fischer/Bäckerei „Lager voll" (Nahrung 100 — korrekt, kein Platz), alle anderen aktiv. Die Mühle holt direkt bei
der Farm (gemeinsame Straße; der Kontor lässt ihr den Vortritt), die Weberei bekommt ihre Wolle über den Kontor:
Schaffarm und Weberei hängen an getrennten Ästen, der Kontor-Karren trägt die Wolle ins Lager, der Weberei-Karren
holt sie dort. Fahrzeiten kosten wenige Prozent Durchsatz. `worldHash 0c112ab2c3ed05eb` bei zwei Läufen,
~100 k Ticks/s (Debug). Mit `roads: false` bleibt alles „Keine Strasse".

## Tests (35 Fälle)

Neu: `logistics: hub-karren holt beim holzfaeller` (Tick 60 Puffer 1 + Reservierung, 70 geladen, 80 im Lager;
zweiter Karren bleibt frei) · `muehle holt direkt bei der farm, baeckerei bei der muehle` (exakte Fahrten mit
3-Tile-Pfaden: 80/100/120 → Intake 121 → Mehl 160 → Bäckerei 200 → Nahrung 260; ohne Hub-Karren bleibt das Lager
leer) · `fallback insel-lager` (6-Tile-Pfad, 35 Ticks, lädt 2) · `ohne abholung fuellt sich der puffer` ·
`lager voll -> ueberschuss verfaellt` (Kapazität 3, zwei Holzfäller, Karren blockieren nicht, Puffer füllen sich) ·
`abriss der quelle / des heimatgebaeudes` (leer zurück, Reservierung frei, Slot-Reuse) · `kein direkter weg durch
den kontor` (ohne Hub-Karren steht die Mühle; mit Hub-Karren: Kontor holt bei 110 ab, Mühle holt bei 125 aus dem
Lager) · `hub laesst dem verarbeiter den vortritt` (Kontor-Karren bleiben stehen, solange die Mühle holt; bei
vollem Farm-Puffer fahren bei 320 beide Kontor-Karren und holen je zwei; ohne Verarbeiter sofort) · `kette bis nahrung im lager`
(3000 Ticks mit Puffer-/Kapazitäts-Invarianten). Bestehende Exakt-Tests
prüfen jetzt `outStock` plus Fahrzeit (Holzfäller: Lager 2 bei 179, 3 bei 200).

## Stolpersteine

- Der Deadlock durch wartende Karren (oben) fiel erst im 10-Minuten-Lauf auf — die Tests hatten nur einen Hub-Karren
  mit einer Ware. Lehre: Balancing-Läufe mit `--list` gehören zur Abnahme jeder Logistikregel.
- Weberei fand die Schaffarm nicht: beide hängen in der Demo an verschiedenen Straßenästen, die sich nur am
  Kontor-Footprint treffen. Erst dachte ich an „Karren fahren über den Marktplatz"; die Vorgabe ist aber
  „direkte Straßenverbindung, sonst holt der Hub ab" — genau das leistet der Lager-Fallback: der Kontor-Karren
  bringt die Wolle ins Lager, der Weberei-Karren holt sie dort. Test `kein direkter weg durch den kontor`.
- Die Screenshot-Automation muss vor Hotkeys einmal ins Spielfeld klicken (ImGui-Tastaturfokus, Devlog 007).
- **Ruckelnde Karren**: die Sim setzt `progress` nur 10× pro Sekunde, das Rendering lief mit 165 fps — der Karren
  sprang in 10-Hz-Schritten. Der `CartRenderer` bekommt jetzt das Tick-Alpha aus `App::frame` (Anteil des laufenden
  Ticks im Accumulator) und schiebt den Fortschritt um `alpha · cartSpeed` vor (am Wegende geclampt). Die Sim
  bleibt unberührt; dasselbe Muster brauchen die M6-Schiffe.
