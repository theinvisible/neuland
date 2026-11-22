# Devlog 022 — M16: KI-Threads mit Slots und Barriere

Die Gegner planen ab jetzt auf **eigenen Threads**. `worldHash` bleibt bitgleich:
`sim_headless --minutes 30` liefert weiterhin **`36801cf12a4f7d9b`**, `neuland --demo --skip 9000`
weiterhin **`bed6175456f51221`** — mit KI-Threads, mit `--sync-ai` und mit `--sync-sim`, je dreimal.
120/120 Tests (6 neu), Debug und Release warnungsfrei.

## Der Widerspruch im eigenen Dokument

THREADING.md §7 beschrieb das Zeitmodell als **N+2**: die KI plant auf Snapshot(N) für Tick N+2. Die
Stufenplan-Tabelle in §12 versprach für M16 aber `worldHash` **„unverändert"**. Beides zusammen geht
nicht: wer auf 200 ms alten Daten entscheidet, entscheidet anders.

Also nachgerechnet, was die KI heute eigentlich sieht. `aiThink` läuft **am Anfang** des Ticks, der
`world.tick` von N auf N+1 hebt — die KI liest den Zustand am *Ende des Vorticks* und handelt im
laufenden Tick. Genau denselben Zustand trägt Snapshot(N).

```
heute:      Tick N->N+1: aiThink liest Welt@Tick==N, wirkt sofort
M16 (N+1):  Tick N->N+1 endet -> Snapshot(N) veroeffentlicht
            KI-Threads planen auf Snapshot(N)          <- dieselbe Welt@Tick==N
            Tick N+1->N+2: Barriere, merge (slot, seq), anwenden
```

**N+1 ist also nicht „eine Latenz weniger als geplant", sondern gar keine Latenz** — nur ein anderer
Rechenzeitpunkt. Das Zeitbudget ist trotzdem die ganze Lücke zwischen zwei Ticks: ~100 ms bei 1×,
25 ms bei 4×, gegen gemessene **0,03 ms** Denkzeit. N+2 hätte nur mehr Jitter-Reserve gekauft und
dafür den Hash gekostet — plus ein Problem, das N+1 gar nicht erst hat: bei N+2 liegt beim Speichern
immer ein Plan „in der Luft", der weder in der `World` steht noch in Save v5. Bei N+1 ist der Plan
eine reine Funktion des gerade veröffentlichten Snapshots und damit nach jedem Laden neu berechenbar.
§7 ist entsprechend umgeschrieben; die Latenzfrage stellt sich neu, wenn M17 echte Netzwerk-Slots
danebensetzt.

## Die Zerlegung, die die Gleichheit trägt

`aiThink` ist jetzt die Komposition von drei Bausteinen in `neuland_core` — weiterhin ohne eine einzige
Threading-Primitive (R1):

```cpp
void aiSlots(const World&, const SimDefs&, std::vector<u8>& out);      // wer plant diesen Tick
void aiPlanFor(const World&, const SimDefs&, u8 player, AiPlan& out);  // eine Partei, rein lesend
void aiApply(World&, std::span<const AiPlan>, std::vector<PlayerCommand>& out);
```

Der einthreadige Pfad (`sim_headless`, Tests, `--sync-ai`) und die KI-Threads teilen sich damit
denselben Code; **Gleichheit ist Konstruktion, nicht Zufall.** Der Runner entscheidet nur noch, auf
welchem Thread `aiPlanFor` läuft — dieselbe Arbeitsteilung wie zwischen `SimHost` und `SimRunner` in
M15, eine Ebene tiefer.

`aiSlots` filtert dabei gleich mit, wer wegen `nextThink` diesen Tick gar nicht denkt. Bei
`thinkTicks: 40` ist die Liste in **39 von 40 Ticks leer** — es wird also fast nie ein Thread geweckt.

### Eine Reihenfolge, die sich dabei ändert — und warum das gleichwertig ist

Vor M16 schrieb `aiThink` den Folgezustand jeder Partei **sofort** in die Welt; Slot 3 plante also
gegen eine Welt, in der Slot 2 sein `ai`-Feld schon aktualisiert hatte. Auf Threads planen alle Slots
auf **demselben** Snapshot. Das ist nur gleichwertig, wenn `aiCommands` fremde `ai`-Einträge nicht
liest — sie tut es nicht, ihr eigener kommt als Parameter. Darauf zu *vertrauen* wäre die Sorte
Annahme, die später teuer wird, also hält ein Test sie fest: die `ai`-Einträge der anderen Parteien
werden verbogen, und Slot 2 muss dieselben Commands und denselben Folgezustand liefern.

## `PlayerCommand` bekommt seine Sequenz

`commands.h` kündigte es seit M12 an. Aus der impliziten Reihenfolge („so wie eingefügt") ist eine
explizite geworden: `seq` zählt innerhalb eines Slots, `lockstepBefore`/`lockstepSort` machen
`(tick, slot, seq)` (R4) zu etwas, das man **prüfen** kann.

Der Slot ist dabei bewusst die Partei — ein Netzwerk-Peer in M17 ist genau das. Ein eigenes Feld
kommt hinzu, wenn ein Slot einmal *nicht* mit einer Partei zusammenfällt, und keinen Tag früher.
`PlayerCommand` ist kein Weltzustand und wird nicht gehasht.

`sim::step` sortiert **nicht** selbst: dort ist die Liste Eingabe, und Tests bauen sie absichtlich
verdreht, um zu zeigen, dass die Reihenfolge zählt. Sortiert wird beim Zusammenführen im `SimHost` —
dort ist es heute ein No-op und steht als Zusicherung, nicht als Umsortierung.

## Der Treiber: kein Lease, kein vierter Puffer

Der ursprüngliche Entwurf sah vor, dass die Planer ein Snapshot-Lease halten und der Ring deshalb von
3 auf 4 Puffer wächst. Beim Bauen stellte sich heraus: nicht nötig. Zwischen „publish + anstoßen" und
„einsammeln + nächster Tick" schreibt der Sim-Thread **keinen** Snapshot-Puffer — die Planer lesen
also eine Welt, die garantiert stillsteht. Die Invariante ersetzt den Puffer:

```
tickOnce():  collectPlans()          <- Barriere
             stepWithPlans(...)      <- anwenden
             commit(...)             <- veroeffentlichen
             dispatchPlanning(...)   <- fuer den naechsten Tick anstossen
```

`Publish uebersprungen` steht im F1-Panel weiter auf 0, und `kSlots` bleibt bei 3.

## Die Barriere

Wer nicht fertig ist, hält den Sim-Thread auf. Das ist die einzige deterministische Möglichkeit:
„wer nicht fertig ist, wird übersprungen" hinge an der Uhr (R5) und ließe denselben Spielstand
zweimal verschieden laufen. Damit man es sähe, wenn es je passiert, steht die Wartezeit im Panel:

![F1-Panel: KI 1 Planer, Denken 0,03 ms, Barriere 0,00 ms](img/022-panel-barriere.png)

`KI: 1 Planer | Denken 0.03 ms | Barriere 0.00 ms` — gegen ein Tickbudget von 25 ms bei 4×.

## Verifikation

Die Abnahme ist **Bitgleichheit**, nicht Statistik:

- KI-Threads gegen `--sync-ai` gegen den vollständig einthreadigen Lauf, 1200 Ticks, **fünf
  Wiederholungen**, zusätzlich dreimal mit Jitter-Injektion — die sitzt jetzt im Planer-Thread und
  trifft damit die Barriere.
- **1 / 2 / 4 / 7 Planer-Threads** (R10 wörtlich: variierende Threadzahl). Die Welten kommen über
  einen Spielstand in den Runner, weil `ai.json` nur einen Gegner aufsetzt; ein `CHECK` auf
  `stats().aiThreads` stellt sicher, dass wirklich so viele Threads liefen.
- **Der Gegentest:** Pläne in verdrehter Slot-Reihenfolge zusammengeführt ⇒ **anderer** Hash, und
  `lockstepSort` stellt ihn wieder her. Ohne diesen Fall zeigen die anderen nur, dass der Test nichts
  bemerkt hat.
- `aiThink` gegen die drei Bausteine von Hand: gleiche Commands, gleiche `seq`, gleicher `worldHash`.
- Die Äquivalenz-Eigenschaft (fremde `ai`-Einträge sind irrelevant), siehe oben.

Der schönste Beleg kommt aber aus dem laufenden Spiel. Der Replay-Prüfer aus M15 fährt die Sitzung
mit einem zweiten `SimHost` nach — und der rechnet die KI **im Tick**, während der Live-Lauf sie auf
Threads gerechnet hat:

![F1-Panel: Replay pruefen meldet live == replay](img/022-replay-mit-ki-threads.png)

`Tick 3518: live 482f90541c98a06f / replay 482f90541c98a06f OK` — eine frei laufende Sitzung mit
KI-Threads, aus dem Ursprung mit der KI im Tick nachgefahren, bitgleich.

## Kosten: keine, auch beim Speicher nicht

240 fps und 4,05 ms mit KI-Threads gegen 4,16 ms inline — Rauschen, beide im VSync-Deckel.
Durchsatz `sim_headless` unverändert 186 k Ticks/s (der Weg dort ist weiterhin die KI im Tick).

Interessanter ist der Speicher: **295,7 MB Working Set mit KI-Thread gegen 296,3 MB ohne**, bei einem
zusätzlichen Thread. Der `AiScratch` (eine Weltkopie plus ~17 B/Tile Suchpuffer) ist nicht
dazugekommen, er ist nur **umgezogen** — vom Sim-Thread auf den Planer-Thread, weil beide ihn
`thread_local` halten. Erst der zweite Gegner kostet wirklich: ~0,6 MB je Partei bei 160×160,
hochgerechnet ~26 MB bei 1024². Damit ist auch die in THREADING.md §14 offen gelassene Entscheidung
beantwortet: **die KI plant, sie simuliert keine Varianten durch** — sie füllt `applyCommands`/
`routeNav` gar nicht und liegt deshalb in der billigen Kategorie.

## Stand danach

Die Ordnung `(tick, slot, seq)` ist nicht mehr implizit, sondern ein prüfbarer Vergleich; die
Barriere steht; die KI rechnet nebenläufig und ändert am Ergebnis kein Bit. M17 setzt Netzwerk-Peers
als weitere Slots daneben — und muss dort die Latenzfrage neu stellen, denn über die Leitung ist sie
nicht wegzurechnen.

Offen und unverändert: der `linux-gcc-tsan`-Preset steht seit M15 bereit und ist nie gelaufen — es
gibt keine Linux-Box. Und ein Gegner, der Threads für 0,03 ms Arbeit bekommt, ist Overhead; M16 baut
die Form, die M17 braucht, nicht eine Beschleunigung.
