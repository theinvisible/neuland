# 047 — Erstmals auf Linux: ThreadSanitizer und AddressSanitizer fahren

**Auftrag (2026-09-20):** „ich bin jetzt hier auf linux du kannst also mal diese tsan/asan tests oder so machen".

Der Preset `linux-gcc-tsan` lag seit M15 bereit und war nie gelaufen — PLAN.md und THREADING.md nannten das seit
Monaten „bewusst offene Flanke": die Race-Absicherung des Sim-Threads (M15), der KI-Planer-Threads (M16) und des
Raster-Pools (M23.2/046) ruhte auf Entwurf plus Jitter-Determinismustests. Ein Race, das den Hash zufällig nicht
ändert, wäre unentdeckt geblieben. Heute gab es zum ersten Mal eine Linux-Box mit GPU: Ubuntu, GCC 15.2, Kernel 7.0,
Vulkan über NVIDIA (RTX 5070 Laptop) und Intel Mesa (RPL-S), 20 Kerne.

## Was gefahren wurde

| Lauf | Preset / Ziel | Dauer | Befund |
|---|---|---|---|
| `sim_tests` unter TSan | `linux-gcc-tsan` | 8 min 55 s (normal ~1 min) | **1 Data Race** (`SimRunner::jitterState_`), 2 Zeitbudgets gerissen |
| `sim_tests` unter TSan, nach Fix | dito | 8 min 50 s | 0 Reports, nur die Zeitbudgets |
| `sim_tests` unter ASan+UBSan | GCC mit `-fsanitize=address,undefined` | 5 min 13 s | 274/274, 0 Reports, 0 Leaks |
| `sim_headless --minutes 30` unter ASan | dito | 15 s (1205 Ticks/s) | sauber, `worldHash f8302b6a78946b38` |
| **Spiel** unter ASan (`--demo --speed 4`) | dito, 100 s, 3763 Ticks, SIGINT → `Game shutdown` | — | 0 Fehler; LSan 78 KB / 928 Blöcke, **alle** aus `SDL_Init` (X11/Xkb/XRandR) |
| **Spiel** unter TSan | eigener Build, alle Deps instrumentiert, Mesa-Treiber, 150 s, 5904 Ticks | — | 0 Reports aus `src/`; 1 Lock-Inversion **in libdbus** (`SDL_Init`↔`SDL_Quit`, Main-Thread) |

Das Spiel unter TSan lief mit Main-Thread, Sim-Thread, KI-Planer-Pool, Raster-Pool (4 Threads) und Disk-Thread
gleichzeitig — genau die Konstellation, die `sim_tests` nicht abbilden kann, weil `Game`, `SpriteAtlas` und
`SimRunner`-Leases im Frame dort nicht vorkommen.

## Der eine Fund

`SimRunner::jitterSleep()` ist der Test-Jitter aus M15: vor jedem Tick und in jedem Planer-Thread schläft der Code
eine pseudo-zufällige Mikrosekundenzahl, damit die Determinismustests unter wechselndem Timing laufen. Der
LCG-Zustand dafür war ein gewöhnliches `u32 jitterState_` **am Runner** — geteilt vom Sim-Thread und allen
Planer-Threads, ohne Synchronisation. TSan meldete es sofort im ersten M16-Test mit mehreren Planern:

```
WARNING: ThreadSanitizer: data race
  Read of size 4 ... by thread T65: SimRunner::jitterSleep() sim_runner.cpp:385 ← plannerLoop
  Previous write of size 4 ... by thread T64: SimRunner::jitterSleep() sim_runner.cpp:385 ← plannerLoop
```

Folgen für die Sim: keine — der Wert steuert nur, *wie lange* geschlafen wird, nie einen Command oder einen Tick.
Aber ein Data Race ist UB, und R7 verlangt, dass **nichts** ungeschützt zwischen Threads geteilt wird. Der Fix ist
die Regel selbst: `thread_local u32 state`, gesät aus `std::hash<std::thread::id>` (R7 erlaubt `thread_local`
ausdrücklich). Der Member `jitterState_` ist weg. Danach: null Reports in 274 Fällen.

Dass es beim Jitter blieb, ist das eigentliche Ergebnis: Barriere (`collectPlans`), Snapshot-Ring
(`reserve`/`commit`/`SnapshotLease`), Command-Inbox (`inbox_`/`work_`-Swap), Planer-Pool, `RasterWorker`-Queue und
`SpriteAtlas::integrate` sind nach drei Meilensteinen Nebenläufigkeit erstmals **gemessen** racefrei, nicht nur
begründet.

## Zeitbudgets unter Sanitizer

Vier Tests prüfen `CHECK(sec < …)` als Regressionswächter (6000 Ticks < 1 s, Demo bis zum Bürger < 5 s,
Save-Round-Trip < 3 s, 512er-Demo < 20 s). Unter TSan dauerten sie 1,24 s und 5,23 s — Faktor 3–4 langsamer,
dazu lief parallel das Spiel. Die Grenze im Normalbuild zu lockern wäre falsch; stattdessen skaliert
`kTimeBudgetScale` (10 unter `__SANITIZE_THREAD__`/`__SANITIZE_ADDRESS__`, sonst 1) genau diese vier Checks. Der
fünfte Zeitcheck (`RasterWorker::stop` verwirft die Warteschlange, < 0,2 s) bleibt unskaliert: er misst Schlafzeit,
nicht Rechenzeit, und bestand auch unter TSan. Im Debug-Build laufen alle 18 betroffenen Fälle unverändert grün.

## Stolpersteine

1. **NVIDIA-Treiber und TSan vertragen sich nicht.** Beim Start stürzte das Spiel in der TSan-Laufzeit ab:
   `SEGV on unknown address 0x1048` in `SizeClassAllocator64LocalCache::Allocate (this=0x8)`, gerufen aus `calloc`
   in einem Thread, den `libnvidia-glcore` selbst gestartet hat — die Laufzeit hat für ihn keinen
   Thread-Kontext. Kein Projektfehler, ein Treiberproblem. Ausweg: `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/intel_icd.json`
   (die Datei heißt so, nicht `intel_icd.x86_64.json` wie in vielen Anleitungen). Unter ASan lief NVIDIA problemlos.
2. **`called_from_lib:libnvidia`** in den Suppressions trifft zwei Bibliotheken (`glsi`, `tls`) — TSan lehnt das ab
   und beendet den Prozess mit Code 66, ohne dass ein Report erscheint. `race:`-Einträge reichen.
3. **Stdout-Puffer.** Der erste Spiel-Lauf über `timeout -s INT … | tail` lieferte weder Log noch Leak-Report: bei
   Abbruch über die Pipe ging der Puffer verloren. Log in eine Datei, `kill -INT $PID`, `wait` — dann kommt
   `Game shutdown after N ticks` und LSan läuft am Ende. SDL reicht SIGINT als `SDL_EVENT_QUIT` weiter, das Spiel
   fährt sauber herunter.
4. **Ohne clang** (nicht installiert) lief der ASan-Preset mit GCC über Kommandozeilen-Override. Deshalb gibt es jetzt
   `linux-gcc-asan` als eigenen Preset; `linux-clang-asan` bleibt.
5. **C-Bibliotheken instrumentieren.** Der TSan-Preset setzte nur `CMAKE_CXX_FLAGS`; SDL, plutovg und plutosvg sind C.
   Ohne `CMAKE_C_FLAGS` sähe TSan deren Atomics nicht und meldete Phantom-Races im Spiel. Jetzt sind beide gesetzt.
6. **FetchContent offline:** `-DFETCHCONTENT_SOURCE_DIR_<DEP>=build/linux-gcc-debug/_deps/<dep>-src` spart je
   Preset den Klon von SDL & Co.
7. SDL wählt unter der Wayland-Sitzung **X11 (XWayland)**; alle LSan-Blöcke stammen aus `X11_InitKeyboard`,
   `X11_InitModes`/XRandR und libxkbcommon. Wayland nativ ist nicht getestet.

## Was neu im Repo liegt

- `src/game/sim_runner.{h,cpp}`: `jitterState_` → `thread_local` in `jitterSleep()`.
- `tests/sim_tests.cpp`: `kTimeBudgetScale`, vier Zeitbudgets skaliert.
- `CMakePresets.json`: `linux-gcc-asan` (configure/build/test), `linux-gcc-tsan` mit C-Flags und `sim_headless`,
  Build-Preset `linux-gcc-tsan-game` (Ziel `neuland`).
- `tools/sanitizers/lsan.supp`, `tools/sanitizers/tsan.supp`: nur fremder Code (Treiber, X11, D-Bus, Audio).
- README (Sanitizer-Absatz), THREADING.md §9 (Sanitizer, Ist-Stand), PLAN.md (M23 Punkt 4, offene Punkte).

`worldHash` und Save-Format unberührt — `neuland_core` wurde nicht angefasst.

## Offen

- TSan mit dem Spiel läuft nur auf Mesa; auf NVIDIA bräuchte es einen anderen Weg (etwa `ignore_noninstrumented_modules`
  hilft hier nicht, der Absturz liegt vor jeder Prüfung).
- Wayland nativ (`SDL_VIDEO_DRIVER=wayland`) unter ASan/TSan.
- Ein längerer TSan-Spiellauf (20 Minuten wie die MSVC-ASan-Session aus M13) mit Zoomwechseln, Bau und Speichern —
  heute waren es 150 s Demo ohne Eingaben.
