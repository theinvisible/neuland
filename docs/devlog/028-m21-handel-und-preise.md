# 028 — M21: Handel & Preise

*Stand: 2026-09-03. Vorher: [027 Rodung](027-rodung.md) · Regelwerk: [THREADING.md](../../THREADING.md) §6*

Bis M20 kannte der Sim keine Preise: `transferAtDock` war reiner Tausch gegen das eigene Lager, `PlayerKind::Neutral`
existierte, wurde aber nirgends erzeugt, und Handelsrouten hatten genau zwei Stops. M21 bringt Eingeborenendörfer, mit
denen man **über Land** handelt, statische Preise, Routen mit bis zu acht Stops und Wartebedingung, und eine kleine Werft,
die Schoner baut. Der Schnitt ist gegenüber PLAN.md in drei Punkten anders geworden, alle aus der Rückfrage.

![Dorfpanel: Angebot, Nachfrage, Anschluss-Status, Kauf-/Verkaufsknöpfe](img/028-dorf.png)

## Entscheidungen vorab (Rückfrage 2026-09-02)

1. **Nur Eingeborenendörfer** als Handelspartner, keine KI-Kontore (die KI müsste erst wollen, was sie verkauft).
2. **Nachwachsender Vorrat**: je Dorf eine Warenliste mit Limit und Nachwuchs bzw. Verbrauch je Minute; der Vorrat liegt
   im vorhandenen `IslandCity::stock` der neutralen Partei — kein neues Feld.
3. **Koexistenz**: Kontor gründen auf der Dorfinsel ist erlaubt. Handeln darf nur, wer dort ein Kontor hat **und** dessen
   eigene Straße an eine **Dorfstraße** grenzt.
4. **Physisch, kein Cheating, auch für die KI**: Wer kauft, dessen Karren holen die Ware am Dorf ab. Verkauf symmetrisch —
   die Dorf-Karren holen beim Kontor des Verkäufers. Kein Schiffshandel am Dorf, das Dorf hat keinen Anleger.
5. **Dörfer aus Kartendatei plus Menü**: `islands*.json` legt je Insel ein Dorf-Profil fest, im Hauptmenü ist die Rolle
   „Eingeborene" je Insel wählbar.
6. **KI handelt mit Dörfern** (Expansions-Achse, `ai.json`).
7. **„Kleine Werft"** statt Schiffskauf: Küstengebäude, baut aus Holz und Stoff einen Schoner.

## Was entstand

### Sim (`neuland_core`)

- **`sim/trade.h`**: `TradeDef` (Preis je Ware aus `goods.json`, `sellPercent` aus `trade.json`), die Auftragskodierung
  `IslandCity::trade[good]` (`> 0` kaufen bis Lagerstand, `< 0` verkaufen bis `(-t-1)` bleiben, `encodeSell`/`sellKeepOf`),
  `villageOf`, `nativePlayer`, `villageLinked` (eigene erreichbare Straße 4-adjazent an erreichbare Dorfstraße) und
  `updateTrade` (Nachwuchs/Verbrauch je `cycleTicks` an `World::tick`, Stapellauf der Werften).
- **Dorf = Gebäude-Def** (`BuildingDef::village`, aus `trade.json` erzeugt und hinten an `buildings()` gehängt — die
  Indizes der normalen Gebäude bleiben). Hub mit eigenem Baugebiet (`radius`), unzerstörbar, **kein Kontor**: `settled()`,
  `setupOpponent` und die KI-Zählungen bleiben unberührt. `setupVillage` setzt die neutrale Partei (Slot von oben, einer
  für alle Dörfer), den Platz über `hubSpot` (die Verallgemeinerung von `kontorSpot`), vier Dorfstraßen-Arme (N/O/S/W,
  `roads >= radius + 1`, sonst könnte niemand außerhalb des Dorfgebiets anschließen) und den Startvorrat. `setupMatch`
  setzt **Dörfer zuerst**: die Kontore weichen ihrem Gebiet aus, und das Dorf ist der älteste Hub („wer zuerst da war").
- **Beide Handelsrichtungen sind Pull** (`logistics.cpp: pickTrade`, `tradeLoad`): Hub-Karren einer wirtschaftenden Partei
  nehmen das Dorf als Quelle, wenn Produzenten nichts zu holen haben, ein Kaufauftrag offen ist, der Anschluss steht und
  das Geld für eine Einheit reicht (**kein Kredit**). Dorf-Karren holen beim Kontor einer angeschlossenen Partei mit
  Verkaufsauftrag, bis ihr Limit voll ist. Geld fließt beim Aufladen; Dörfer selbst buchen nie (`bookTrade` überspringt
  Neutrale). `roadPath` kennt dafür `viaOwner`: Karren laufen über die Straßen der Gegenseite bis an deren Gebäude.
- **Routen**: `TradeRoute::stops` ist ein Vektor (Default-Länge 2, `kMaxRouteStops = 8`), je Stop `waitGood/waitAmount`.
  `validateRoute` verlangt 2..8 Stops und verschiedene Inseln für aufeinanderfolgende Stops; `updateRoutes` bleibt bei
  Wartebedingung liegen und schlägt nach der Liegezeit erneut um (Entladen wiederholt sich folgenlos, Laden füllt auf).
  `SetRoute` beginnt am Stop, an dessen Insel das Schiff liegt.
- **Werft**: `production.ship` (Schiffstyp statt Ware), Inputs holen die Werft-Karren wie bei jedem Verarbeiter — aber
  erst mit Auftrag (kein Horten). Aufträge liegen in `Building::residents` (Doppelnutzung mit Kommentar, `sizeof(Building)
  == 72` bleibt), `BuildShip` zieht `ShipDef::costMoney`, `produce()` hält den Zyklus bei `goal`, `updateTrade` lässt das
  Schiff am ersten Wasser-Nachbarn vom Stapel. Neuer Status `NoOrder`.
- **KI** (`exp.trade`, normal/schwer): Phase 1b baut die Anschlussstraße vom Dorfarm ans eigene Netz
  (`findRoadRoute(…, viaOwner)`, ganzer Weg oder keiner) und setzt `SetTrade` für Aufstiegswaren, die das Dorf verkauft und
  keine eigene Insel herstellen kann; der See-Automat zählt ein Dorf auf eigener Insel als Deckung, bevorzugt Zielinseln
  mit passendem Dorf und nimmt Dorfwaren auf die Kolonie-Route. Alles über Commands, kein RNG. `AiGoal::Trade`.
- **Save v9**: `cities[].trade` (spärlich), `route.stops` variabel mit `wait`, `migrate8to9`; echter Fixture `v8_demo.sav`.
  Hash: `trade`-Block je Stadt, `stops.size()` und Wartebedingung je Stop.

### Spiel und Werkzeuge

- **Dorfpanel** (Info-Tab): Verkauft/Kauft mit Preisen, Vorrat und Platz, Anschluss-Status („Keine Straße zur Dorfstraße",
  „Straße angeschlossen — Karren handeln", „Kein eigenes Kontor auf dieser Insel"), eigene Aufträge; darunter je Ware
  „Kaufen" mit Zielstand-Regler bzw. „Verkaufen" mit Behalten-Regler (`sliderInt`, Schritt 5) → `SetTrade`.
- **Werftpanel**: „Schoner bauen (200 Gold)" → `BuildShip`, Aufträge, Stapellauf-Balken, Eingänge gegen den Bedarf.
- **Routen-Editor** neu: Stop-Liste (Zeile wählt, `>` schaltet die Insel weiter, `×` entfernt), „+ Stop" bis acht, je Ware
  des gewählten Stops „– / Laden / Entladen" mit Mengen-Regler, Zeile „Warten bis an Bord" mit Ware und Menge. Die
  Minimap zeichnet den Rundkurs als Polylinie, der Schiffstext nennt alle Stops und die Wartebedingung.
- **Hauptmenü**: Rolle „Eingeborene" im Zyklus frei → KI-Presets → Eingeborene → frei (exklusiv je Insel), Vorbelegung
  aus der Karte, Fußzeile „N Gegner · M Dörfer", `settings.json newGame.villages`.
- CLI: `neuland --village N[:profil]`, `--no-villages`; `sim_headless` dieselben Flags, Endblock je Dorf (Vorrat,
  angeschlossene Parteien), „Handel gesamt" und die Route je Schiff.
- Neue Sprites `buildings/village.svg`, `buildings/shipyard.svg`.

![Routen-Editor mit Stop-Liste](img/028-route.png)

## Messungen (Release)

| Lauf | vorher (Rodung) | M21 |
|---|---|---|
| 160² demo 30 min | 120 752 Ticks/s | 109 549 |
| 160² `--no-ai` | 265 483 | 231 537 |
| 512² 4 Gegner 60 min, `--ai-timing` | 29 839, teuerster Tick 3,1 ms | 27 060, teuerster Tick 3,0 ms, Denkzeit 0,09–0,19 ms je Runde |

Der Mehraufwand ist `updateTrade` (ein Gebäudedurchlauf je Tick) und `villageLinked` je Tick in `buildIndex`; beides
O(B) bzw. O(Dörfer × Armlänge²).

Profile 160², 90 Spielminuten (Steuern je Minute): leicht 270 (unverändert), normal 336 (Rodung: 395), schwer 620 → 590.
Die normale KI gründet ihre Kolonie auf Suedgold **neben dem Dorf**, schließt es an („angeschlossen: Partei 2") — kauft
aber nichts: Tabak und Alkohol kann sie dort selbst anbauen, und genau das ist die Regel (nur kaufen, was keine eigene Insel
herstellt). Auf der 512er-Karte erreicht in 60 Minuten niemand ein Dorf mit Kontor. Der KI-Handel ist damit im Test belegt
(`m21: ki kauft beim dorf`), auf den Standardkarten aber noch selten — Balancing-Stoff für später.

## Kennzahlen und Hashes

Alle ×3, Debug = Release, Spiel (`--demo --skip 9000`, F1) = Headless 15 min, auch mit `--sync-sim --sync-ai`:

| Lauf | Rodung | M21 Schritt 2 (Routen/Aufträge, ohne Dorf) | M21 (Dorf auf Suedgold, KI-Handel) |
|---|---|---|---|
| 160² demo 15 min | `bf14b2d2dfaded3c` | `762ca7e8bbb73c68` | **`b78bf50b72a28f2b`** |
| 160² demo 30 min | `7c568185111f2488` | `f751f902c8d74420` | **`666513704a7ecbb1`** (erster Bürger 5731) |
| 160² `--no-ai` 30 min | `f33badd33561cf69` | `df61b5a669cce057` | **`a1bc926d145a534d`** |
| 512² demo_512 | `377b9fcdb21c9a09` | — | **`a7982b0f44e67306`** |
| 512² 4 Gegner 60 min | `fb6a8b3c1e0a4b6f` | — | **`aff2f7c7678f8d59`** |
| Fixtures v5/v6, v7, v8 migriert | `119263820b6f1f7a`, `eb7b159ee2354d42`, — | `5bc7256dd0112d58`, `650762434a34fe20`, `ed5a79ae74411384` | unverändert |

Gates, die gehalten haben: nach Schritt 2 war `--no-ai --report --csv` **byteidentisch** zur Baseline (nur der Hash
bewegt sich, weil `stops.size()` und der leere `trade`-Block hineinlaufen); `--no-villages` liefert bis heute genau die
Schritt-2-Werte — die Dörfer sind die einzige Verhaltensänderung auf der Karte. 184/184 Tests (16 neu mit Präfix `m21:`).

## Stolpersteine

- **Insel zu klein für Dorf und Kontor**: im Abnahmetest brauchte Insel B eine eigene, breitere Landmasse — ein
  Dorfgebiet mit Radius 3 um ein 3×3-Dorf ist 9×9, auf einer 11×9-Insel bleibt für ein Küsten-Kontor kein Platz. Für die
  Standardkarten passt es (Suedgold, Westkap), aber ein Dorf-`radius` ist damit eine Karten-Entscheidung.
- **`w.buildings` wächst**: eine `const Building&` über ein zweites `setupVillage` hinweg festzuhalten war ein baumelnder
  Verweis (Test grün/rot je nach Reallokation). Handles statt Referenzen halten.
- **Perl-Delimiter**: `~ownMask` im Quelltext beendete das `s~…~…~` des Patch-Skripts — zweimal. Andere Delimiter nehmen,
  sobald der Patch Bit-Negationen enthält.
- **Erster Stop im selben Tick**: `SetRoute` plus `updateRoutes` im selben Tick fertigen den Stop ab, an dem das Schiff
  liegt — `next` ist danach 1, nicht 0. Der Test erwartete es falsch, die Sim tat es richtig.
- Der Font hat kein `▸` — der Weiterschalt-Knopf im Routen-Editor heißt `>`.
- Die Werft holt während des Baus schon Material für den nächsten Zyklus (Verarbeiter-Logistik mit `inputBuffer`); der
  Test prüft deshalb Erhaltung (Lager + Eingang), nicht den Lagerstand allein.

## Abweichungen vom Plan

- Verkauf läuft über **Dorf-Karren**, nicht über liefernde Spieler-Karren — spart einen neuen Karrenzustand und hält
  „nichts wird geliefert" (logistics.h) aufrecht.
- Kein Anleger am Dorf, kein Schiffshandel: Handel ist ausschließlich Land (Rückfrage).
- Werft-Aufträge in `Building::residents` statt `outStock`: `outStock` hätte Hub-Karren zum Abholen am Werft-„Puffer"
  verleitet.
- Menürolle „Eingeborene" ist je Insel **exklusiv** zu Spieler/KI (Koexistenz entsteht im Spiel durch Kontor gründen).
- KI-Werft nicht gebaut (offen); Gegner kaufen nur, was sie selbst nicht herstellen können — auf den Standardkarten
  deshalb selten.

## Offen geblieben

- Mehrere Schiffe je Route (Route als Weltobjekt) — eigener Schnitt, wie PLAN.md sagt.
- KI baut keine Werft und bestellt keine Schiffe; KI-Verkaufsaufträge (Überschüsse ans Dorf) fehlen.
- Dynamische Preise bewusst nicht (Sim-Zustand je Insel × Ware).
- Textfeld für Mengen (M22): der Routen-Editor nutzt Regler in Fünferschritten.
- Straßenabriss im HUD (der `buildingAt`-Filter des Abreißen-Modus) weiterhin offen.
