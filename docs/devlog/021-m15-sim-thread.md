# Devlog 021 — M15: Sim-Thread mit eigener Uhr

Die Sim läuft ab jetzt auf einem eigenen Thread und taktet sich selbst. `worldHash` bleibt unverändert:
`sim_headless --minutes 30` liefert weiterhin **`36801cf12a4f7d9b`**, `neuland --demo --skip 9000`
weiterhin **`bed6175456f51221`** — bitgleich mit `sim_headless --minutes 15`, mit *und* ohne Thread.
114/114 Tests (8 neu), Debug und Release warnungsfrei.

## Warum jetzt, und warum nicht wegen Geschwindigkeit

Ein Tick kostet ~3,4 µs von 100 ms (Devlog 017). Ein Sim-Thread bringt heute **null** Performance, und
die Messung unten bestätigt das. Gebaut wird er, weil M16 (KI-Threads mit Barriere) und M17
(Netzwerk-Lockstep) einen **sim-eigenen Takt** brauchen: eine Barriere lässt sich nicht an einem
Akkumulator aufhängen, der im Render-Loop mitläuft.

Die Reihenfolge aus THREADING.md §12 ist damit eingehalten — erst das Datenmodell (M12), dann die
Naht (M13), dann das Verhalten (M14), und **erst jetzt** der erste Thread. Tritt ab hier ein
Determinismusbruch auf, kann er nur aus der Nebenläufigkeit kommen.

## Die Naht wird zweigeteilt

`SimHost` beantwortet, *was* ein Tick ist. Er bleibt bewusst **ohne eine einzige Threading-Primitive**
und damit synchron testbar. Neu ist `SimRunner`: er besitzt den Host, den Puffer-Ring, den Thread und
die Warteschlangen — er entscheidet, *wann* und *auf welchem Thread*.

```
Game  ──post(cmds)──►  SimRunner  ──►  SimHost  ──►  sim::step()   (die Welt, privat)
      ◄──acquire()──   (3 Puffer)   ◄─ publish(out)
```

Der Host hat dabei seinen Snapshot-Puffer **abgegeben**: jede mutierende Methode veröffentlicht in
einen Puffer, den der Aufrufer stellt. Der Ring lebt vollständig im Runner, und „wer schreibt die
Welt" bleibt eine Compiler-Zusage statt einer Disziplinfrage.

## Was mitwandern musste — sonst wäre die Tick-Treue weg

Drei Dinge liefen bisher in `Game::tick()` und hätten den Main-Thread zum Mitentscheider gemacht:

- **Die Szenario-Zeitleiste.** `timelineCommands` hing am Main-Thread. Wäre sie dort geblieben, hinge
  die Zuordnung Command → Tick an der Render-Schleife, und `neuland --demo --skip 9000` wäre nicht mehr
  bitgleich zu `sim_headless`. Sie erzeugt ihre Commands jetzt im `SimHost::step`, in derselben
  Reihenfolge wie vorher (eingereihte Siedlung → Spieler-Commands → Zeitleiste). Ein Test baut die
  alte Schleife von Hand nach und vergleicht den Hash.
- **Die Aufstiegserkennung.** `tierSeen_` war ein Vortick-Delta und verlangt **lückenlose**
  Tick-Sicht. Der Main-Thread sieht künftig nur noch den jeweils neuesten Snapshot — bei 4× und
  einem Frame-Einbruch überspringt er Ticks. Der Vergleich liegt jetzt sim-seitig und meldet ein
  Ereignis. Nebeneffekt: nach dem Laden eicht der Host das Vortick-Bild neu, der Schein-Aufstieg
  direkt nach F9 ist damit weg (bisher hielt ihn nur ein 6-Sekunden-Cooldown zurück).
- **Die Autosave-Schwelle.** `tick % intervall == 0` bricht, sobald ein Tick übersprungen wird.

## Der Puffer-Ring und das Lease

Drei Snapshots, dazu ein Mutex, der **ausschließlich** die Übergabe-Buchhaltung schützt — welcher
Slot ist veröffentlicht, wer hält ihn. Das ist kein Mutex um die Welt (R11): `sim::publish` selbst
läuft außerhalb, in einen Slot, den außer dem Sim-Thread niemand sehen kann.

`Game` pachtet in `beginFrame()` genau **ein** Lease, das `event()`, `frame()`, `gui()` und
`prepare()` gemeinsam sehen. Das ist Pflicht, nicht Kosmetik: `prepare()` eicht mit `overlay_` einen
kartengroßen Cache auf diesen einen Snapshot, und das HUD hält Referenzen hinein über ganze
Funktionen (`hudShipInfo` etwa über ~200 Zeilen). Ein Test hält ein Lease über 50 Ticks fest und
prüft, dass Tick, Hash und `tiles.data()` stillstehen, während die Sim weiterläuft.

Die M13-Zusage „publish alloziert nicht" gilt weiter — jetzt **je Slot**, weil jeder Slot recycelt
wird. Ein Test sammelt die `tiles`-Zeiger über 40 Ticks: es rotieren genau die drei Puffer des Rings,
es kommt keiner dazu.

Findet der Sim-Thread keinen freien Slot (bei einem Leser praktisch nie), tickt die Welt in einen
Notpuffer weiter, statt einem Leser den Boden wegzuziehen; das F1-Panel zählt solche Fälle mit.

## Die Uhr

```cpp
const auto period = duration<f64>(kTickSeconds / timeScale);
if (now < next) sleep_for(next - now);
stepOnce();
next += period;
if (next < now() - 8 * period) next = now();   // Nachhol-Bremse (Ersatz des 8-Tick-Caps)
```

Kein `chrono` entscheidet, *was* die Sim tut — nur, *wann* sie tickt. R5 verbietet die Uhr in
Sim-*Entscheidungen*, nicht im Taktgeber.

Damit fällt der Akkumulator aus `App::run` ersatzlos weg, ebenso `IGame::tick`. `alpha` kommt jetzt
aus dem **Alter des gehaltenen Snapshots** statt aus dem Akkumulator. Bei Pause liefert der Runner
−1 und `Game` hält den letzten Wert: zöge man alpha auf 0, sprängen Karren und Schiffe im Moment des
Pausierens zurück.

## Drei synchrone Weltwechsel wurden Anfragen

THREADING.md §10 nannte `loadFrom` aus dem F9-Event. Beim Umbau kamen zwei weitere heraus, die dort
nicht standen: `loadFrom` aus dem Spielstand-Panel (läuft **mitten in `prepare()`**, nach Kacheln,
Karren, Minimap und Ton) und `startScenario` aus dem F1-Panel, das aus `gui()` heraus `sim_.reset()`
plus eine synchrone Tick-Schleife fuhr. Alle drei sind jetzt Anfragen, ausgeführt an einer
Tick-Grenze; die Antwort (`LoadError` + `SaveMeta`) kommt in `frame()` an und tauscht dort das Lease.

`--load` und `--skip` beim Start bleiben synchron — der Thread startet erst am Ende von `Game::init`.

## Das Journal: eine gespielte Sitzung wird nachfahrbar

Der Runner merkt sich beim letzten Weltwechsel eine Ursprungskopie und danach je Tick die
Spieler-Commands. Zeitleiste und KI stehen **nicht** darin: beide sind aus Ursprung und Szenario
reproduzierbar — der KI-Zustand liegt seit M14 in `World::ai`.

`verifyReplay()` setzt einen zweiten Host auf den Ursprung und fährt nach. Damit ist „der Thread hat
nichts verändert" nicht nur für Skript-Läufe belegbar, sondern für eine **von Hand gespielte
Sitzung**. Im F1-Panel steckt der Knopf dafür:

![F1-Panel: Replay pruefen meldet live == replay](img/021-replay-pruefen.png)

`Tick 3519: live a11ea6fdb6fdabfd / replay a11ea6fdb6fdabfd OK` — eine frei laufende Sitzung auf dem
Sim-Thread, aus dem Ursprung nachgefahren, bitgleich.

## Zwei Fehler, die erst die eigene Uhr sichtbar gemacht hat

**`waitIdle()` wartete nicht auf einen laufenden Tick.** Es prüfte nur die Anfrage-Queue. Wer das
Tempo auf 0 setzte und dann `waitIdle()` rief, bekam die Kontrolle zurück, während ein Tick, den die
Pause nicht mehr verhindern konnte, noch lief — die Welt bewegte sich danach noch einmal. Der
Testfall zur freilaufenden Uhr fiel darüber, und zwar zu Recht: der Mangel lag im Runner, nicht im
Test. Jetzt trägt der Runner eine `busy_`-Marke, und das Tempo wird **unter demselben Schloss** noch
einmal geprüft, unter dem sie gesetzt wird — sonst bliebe ein Fenster zwischen „Tempo gelesen" und
„Tick begonnen", in dem eine Pause verlorengeht.

**Der Szenario-Start im F1-Panel meldete einen Hash aus der Zukunft.** `startScenario` spult
`skipTicks` vor und loggt den `worldHash`, damit er mit `sim_headless --minutes N` vergleichbar ist
(so steht es im README). Vor M15 war die Schleife synchron, der Wert also exakt. Mit eigener Uhr
tickte die Sim einfach weiter, während der Main-Thread noch aufräumte — bei Tempo 4× kamen ein paar
Ticks obendrauf und der Hash stimmte nicht mehr. Bei **Pause** stimmte er, was den Fehler beim ersten
Hinsehen wie einen Determinismusbruch aussehen ließ; `--sync-sim` hat ihn in einem Lauf als
Messfehler entlarvt — genau wofür der Schalter da ist. `startScenario` hält die Sim jetzt für das
Vorspulen an und stellt das Tempo danach wieder her.

## Determinismus: der Gegentest ist der Punkt

Alle Testfälle steuern den Takt von Hand (`timeScale 0` + `runTicks`) — keine Zusicherung hängt an
einer Wanduhr, sonst täten die Tests genau das, was R5 der Sim verbietet.

- Threaded gegen `--sync-sim`, 1200 Ticks, **fünf Wiederholungen** ⇒ jedes Mal derselbe Hash.
  Mehrfach ist Pflicht: ein Race kann zweimal hintereinander gleich ausgehen.
- Dasselbe mit **Jitter-Injektion** (zufällige Verzögerungen im Sim-Thread, eigener Zufallsstrom,
  nie `core/rng.h`) ⇒ unverändert.
- **Der Gegentest:** derselbe Command **einen Tick später** eingespeist ⇒ **anderer** Hash. Ohne ihn
  zeigen die beiden Punkte darüber nur, dass der Test nichts bemerkt hat — nicht, dass es nichts zu
  bemerken gab.
- Journal-Replay stimmt überein; derselbe Ursprung **ohne** die Commands ergibt einen anderen Hash
  (sonst wäre das Journal wirkungslos und der Vergleich nichtssagend).
- Laden mitten im Lauf: die Welt springt exakt auf den gespeicherten Tick, Hash identisch, kein
  zerrissener Zustand — und läuft danach reproduzierbar weiter.
- Die frei laufende Uhr tickt ohne Zutun des Aufrufers, läuft nicht davon, und Pause hält die Welt
  wirklich an statt nur nicht zu veröffentlichen.

## Kosten: keine, wie vorhergesagt

Gleiche Kameraposition, 987 sichtbare Tiles, Tempo 4×, `--novsync`:

| | fps | Frametime | Tick | Publish | Prepare |
|---|---|---|---|---|---|
| eigener Thread | 240 | 4,13 ms | 0,03 ms | 0,01 ms | 0,16 ms |
| `--sync-sim` | 240 | 4,24 ms | 0,03 ms | 0,01 ms | 0,21 ms |

Der Unterschied ist Rauschen — beide hängen im VSync-Deckel bei 240 fps. Genau das war die Erwartung:
M15 ist Vorsorge, kein Performance-Fix. Speicher: 295,5 gegen 294,8 MB Working Set, also **+0,7 MB**
für die zwei zusätzlichen Snapshot-Puffer bei 160×160. Bei 1024² wären es ~+17 MB; dann lohnt der
Copy-on-Write-Hebel aus THREADING.md §14, heute nicht.

![F1-Panel mit Sim-Thread: Uhr-Rueckstand 1,0 ms, 0 uebersprungene Publishes](img/021-panel-thread.png)

Der Uhr-Rückstand liegt bei 0,3–1,9 ms — die Schlafgenauigkeit von Windows, gemessen gegen ein
Tickbudget von 25 ms bei 4×. Übersprungene Publishes: 0.

## `--sync-sim` ist kein Luxus

Der Schalter lässt den Runner inline im Main-Thread laufen. Er ist die A/B-Referenz für jeden
Determinismusvergleich und der erste Griff, wenn etwas wackelt: liefert `--sync-sim` denselben Hash
und der Thread-Lauf nicht, liegt es an der Nebenläufigkeit und nirgends sonst.

## Was M15 nicht tut

Die KI denkt weiter **im Tick**, auf dem Sim-Thread (M16 hebt sie auf eigene Threads samt Barriere).
Kein Copy-on-Write für die Tiles — der Hebel ist gemessen und notiert, gebaut wird er, wenn die
Messung ihn fordert. Kein Journal auf Platte und kein Netzwerk (M17). Kein TSan-Lauf: der Preset
`linux-gcc-tsan` liegt bereit, aber ThreadSanitizer gibt es unter MSVC nicht — gefahren wird er,
sobald es eine Linux-Box oder WSL2 gibt.

## Eine Folge, die ich nicht glattbügele

`buildFeedback` prüft ein gerade eingereihtes Command sofort gegen den aktuellen Snapshot und zeigt
Toast und Blitz. Das war schon immer eine **Vorhersage** — angewendet wird erst im nächsten Tick —,
und mit der Übergabe-Queue kann sie in seltenen Fällen häufiger danebenliegen. Bewusst unverändert:
die Alternative wäre eine Rückmeldung aus der Sim, und die wäre Sim-Zustand und damit hash-relevant
(THREADING.md §6, „Kein Rückkanal").

## Stand danach

Die Sim hat ihre eigene Uhr, ihren eigenen Thread und einen Leser, unter dem sich nichts bewegt. Der
nächste Schritt ist M16: die KI-Parteien auf eigene Threads, mit fester Slot-Ordnung und Barriere —
die Ordnung `(tick, slot, seq)` steht seit M14 schon, gehoben wird nur die Erzeugung.
