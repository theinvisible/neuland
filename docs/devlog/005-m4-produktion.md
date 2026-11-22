# Devlog 005 — M4: Produktion & Insellager

**Datum:** 2026-08-28 · **Stand:** Produktionsketten laufen gegen das Insel-Lager, Anbindung über
Kontor/Markthaus-Reichweite, `sim_headless` als Balancing-CLI, Status-Icons + Marktkarren im Spiel;
20/20 Tests grün, 6000 Ticks headless in 11 ms

## Was entstanden ist

- **Lager pro Insel:** `Island::stock` = `std::array<i32, kMaxGoods>` (32, dieselbe Grenze wie die
  Fruchtbarkeits-Maske). Kapazität je Ware = Summe `storage` aller lebenden Hubs der Insel — abgeleitet,
  nicht gespeichert (`islandCapacity`). Startlager aus `islands.json` (`startStock`, nur Nordland).
- **Produktion (`sim/production.h`)** — ein Durchlauf pro Tick, Handles aufsteigend:
  ```
  !hub && !connected -> NotConnected      !resourceOk -> NoResource
  progress == 0: alle Inputs da? sonst MissingInput; Inputs abziehen
  ++progress; bei cycleTicks: Platz im Lager? sonst StorageFull (progress bleibt bei cycleTicks)
  Output ins Lager, progress = 0, Working
  ```
  Ein Gebäude mit höherem Handle sieht den Output eines niedrigeren aus demselben Tick — deterministisch,
  weil Handles replay-stabil vergeben werden. Damit sind Ketten exakt vorhersagbar (Test unten).
- **Anbindung on-the-fly** statt vorberechnet: pro Tick Hub-Liste sammeln, pro Gebäude ein
  Rechteck-Chebyshev-Test gegen `hub.radius`. Kein Zustand, kein Hash-Feld, kein Hook in place/demolish,
  robust für `FoundKontor` (M7). Straßen haben (noch) keine Sim-Wirkung.
- **Rohstoffbindung:** `needsTerrain: "forest"` + `radius` (Holzfäller). Terrain ist statisch → beim Setzen
  berechnet (`Building::resourceOk`). Wald wird nicht verbraucht.
- **Daten:** `buildings.json` bekam `hub`, `storage`, `needsTerrain` und das neue Produktionsformat
  `{ input: {ware: n}, output: "ware", outputAmount, cycleTicks }`; Kosten sind jetzt `money` +
  Waren-Paare (M5-Hook, JSON unverändert). Der Parser lehnt das alte `rate`-Format mit Warnung ab.
- **Szenarien:** `assets/scenarios/demo.json` → `Defs::loadScenario` (ID-Auflösung in `data`) →
  `sim::buildSettlement` (Platzierungslogik aus dem alten `Game::queueDemoSettlement`, jetzt in der Sim).
  Spiel (`--demo`), `sim_headless` und Tests teilen sich denselben Code.
- **`sim_headless`** (`src/tools/sim_headless.cpp`, nur `neuland_core`): Lagertabelle, Status-Histogramm,
  CSV pro N Ticks, Ticks/s, `worldHash`.
- **Spiel:** Lager-Panel (rechts unten), Insel-Panel mit Kapazität/Bestand und pro Gebäude Produktion,
  Status, Fortschrittsbalken; Status-Icons über Gebäuden (rot: nicht verbunden/kein Rohstoff, gelb:
  Eingangsware fehlt/Lager voll); Marktkarren (`game/carts.*`) als reine Game-Schicht-Interpolation
  Gebäude ↔ nächster Hub, ausgelöst durch den `progress`-Wrap (Handle-Reuse über `origin` abgefangen).
- **Hash:** `worldHash` umfasst jetzt Stock, `progress`, `status`, `resourceOk`. Der alte Wrapper
  `step(World&)` ist weg — er hätte `produce` übersprungen und den Replay-Test auseinanderlaufen lassen.

## Sichtprüfung

![Demo-Siedlung, Zoom 1.0, Debug-Panels an](img/005-demo-zoom2.png)

![Demo-Siedlung, Zoom 1.5: gelbes Icon über der wartenden Mühle, Ochsenkarren, Straßenkreuz](img/005-demo-zoom4.png)

Sortierung (M3-Abnahme, nachgeholt): Häuser vor/hinter Wald, Mühle vor dem Kontor, Straßen unter den
Gebäuden — alles korrekt bei Zoom 1.0 und 1.5 (DPI 125 %). 35 Gebäude + 3 Karren: 805 Sprites,
1 Draw-Call, Prepare 0,30 ms.

## Erstes Balancing-Bild (`sim_headless --minutes 10`, Demo-Szenario)

| Ware | Bestand nach 10 min | Anmerkung |
|---|---|---|
| Holz | 100 (voll) | Holzfäller findet Wald im Radius 6 → „Lager voll" |
| Nahrung | 100 (voll) | Fischer + Bäckerei, Start 30 |
| Mehl | 54 | Mühle schneller (40 Ticks) als die Bäckerei verbraucht (60) |
| Stoff | 59 | Schaffarm 100 → Weberei 80: Weberei wartet zwischendurch |
| Getreide / Wolle | 0 | werden im selben Tick weiterverarbeitet |

Status am Ende: Holzfäller/Fischer/Bäckerei „Lager voll", Rest „Aktiv". Kapazität 100 wurde nie
überschritten; zwei Läufe liefern `worldHash d2a9408b6f9b64f8`. 6000 Ticks in 0,011 s (~570 k Ticks/s,
Debug-Build) — Balancing-Iterationen sind praktisch kostenlos.

Erkenntnis für M5: mit Kapazität 100 und ohne Verbraucher ist nach 10 Minuten alles voll — Bevölkerung
und Baukosten (M5) müssen die Senke bilden, sonst braucht die Kapazität ein Ventil.

## Tests (20 Fälle, 0,54 s)

Neu: Defs-Parsing (Produktion, Hub, Storage, needsTerrain, startStock, Szenario) ·
Holzfäller exakt (179 Ticks → 2 Holz, 180 → 3; ohne Wald `NoResource`) ·
Kette Getreide→Mehl→Nahrung mit vorgerechneten Ticks (Getreide 80/160/…, Mehl 119/199/…, Nahrung
178/258/338; nach 400 Ticks: 6 Nahrung, Mühle progress 1, Bäckerei progress 42) ·
nicht verbunden → Markthaus bindet an → Abriss trennt wieder ·
Lager voll (storage 2) hält bei `cycleTicks` · Szenario setzt alle Commands ohne Überlappung ·
Determinismus auf echter Karte (600 Ticks, zwei Welten) · 6000 Ticks < 1 s (gemessen ~10 ms).

## Stolpersteine

- Smart App Control ließ die frisch gebauten Binaries diesmal nach wenigen Minuten laufen —
  `sim_tests`, `sim_headless` und `neuland.exe` liefen alle auf diesem PC (Muster: direkt nach dem Linken
  blockiert, später frei). Die Verzögerung bleibt lästig; für zügiges Arbeiten SAC ausschalten.
- `std::array`-Member ohne `{}` wäre in `Island isl;` (mapgen, Tests) uninitialisiert gewesen → Hash
  nicht deterministisch. Jetzt `stock{}`.
- Mein Screenshot-Skript hatte einen Parameter `$Args` — das ist in PowerShell eine automatische
  Variable; die Defaults wurden benutzt, `--demo`/`--zoom` kamen nie an. Umbenannt.
- Die Streifen-Renderer-Konvention aus M3 trägt die Status-Icons gleich mit: `footprintScreenRect`
  liefert die Sprite-Oberkante für den Anker.
