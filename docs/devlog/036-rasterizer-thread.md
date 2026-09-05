# 036 — Rasterizer-Thread: der eine Thread im Renderpfad, und er ist gegen Ruckeln

**Auftrag:** PLAN.md M23 Punkt 2 planen und umsetzen — den SVG-Rasterizer aus dem Frame nehmen.

Abgestimmt vorab: fehlt ein Sprite einer **kalten** Zoomstufe, wird es asynchron nachgeliefert und ploppt
kurz ein — kein synchroner Rückfall, kein skaliertes Nachbar-Sprite. Vorwärmen bleibt bei **±1 Stufe**
(jede Stufe kostet 64 MB CPU + 64 MB GPU); der Thread macht es schneller, nicht breiter.

## Ausgangslage

Devlog 017 hatte den Kandidaten benannt: `svg_raster.cpp` lädt und parst die SVG-Datei bei jedem Aufruf
neu und lief synchron im Frame. Zwei Symptome:

- `SpriteLibrary::prewarmStep` (M9) rasterte **einen** Sprite je Frame für die Nachbarstufen, ~1 ms mitten
  in `prepare()` — bei 4,17 ms Budget @240 Hz sichtbarer Jitter, und eine Stufe mit 106 Sprites brauchte
  106 Frames.
- Wechselte die Kamera auf eine Stufe, die noch nicht durch war (Mausrad zwei Stufen in 60 ms, kalter
  Disk-Cache), rasterte `get()` alle sichtbaren Sprites **synchron in einem Frame**.

Die Sim ist an nichts davon beteiligt. THREADING.md §12 hatte den Thread deshalb als „jederzeit
einschiebbar" geführt — der einzige im Fahrplan, der sachlich begründet ist, und der gegen *Ruckeln*,
nicht Durchsatz (PLAN.md „Optimierung — Messstand": 0,51 von 4,17 ms, Threads für Leistung: nein).

## Der Schnitt: Bitmaps hinüber, Atlas bleibt hier

`ISvgRasterizer::rasterize(file, scale, Bitmap&)` war schon die Naht — reines CPU + Datei-I/O, kein SDL.
Genau dort sitzt jetzt `gfx::RasterWorker` (`src/gfx/raster_worker.{h,cpp}`):

```
Main-Thread                                  Raster-Worker (1 Thread)
get()/prewarm():  submit(Job) ─────────────▶ zwei Deques: dringend vor Hintergrund
                                             Cache lesen → sonst plutosvg → Cache schreiben
integrate():      drain(Results) ◀────────── {id, key, Bitmap, ok, fromCache, ms}
atlas.add() + regions[] · flush(): GPU       kein SDL, kein GPU, kein Atlas
```

- **Ein** Worker-Thread. plutosvg wird nur dort gerufen (keine Frage nach Reentranz), und mehr Durchsatz
  ist nicht das Ziel — 0,4–0,7 ms je Sprite reichen, eine Stufe ist in ~75 ms komplett.
- Der Mutex schützt ausschließlich die Queues und die Ergebnisliste (R11 sinngemäß). Atlas, `regions`,
  `SpriteRegion`-Zeiger und GPU sieht weiterhin nur der Main-Thread — `integrate()` läuft einmal je Frame
  ganz vorn in `prepare()`, damit Ankömmlinge noch im selben Frame gezeichnet werden.
- `get()` liefert für Fehlendes eine ungültige Region und reiht den Sprite **dringend** ein; der Batch
  verwirft ungültige Regionen seit jeher (`game.cpp`, Kommentar an der Kachelschleife). Ein Zustandsbyte je
  (Stufe, Sprite) — fehlt / angefordert / fehlgeschlagen — verhindert Doppelanforderungen und hat einen
  Nebeneffekt: ein kaputtes SVG wurde bisher **jeden Frame** neu gerastert, jetzt genau einmal.
- `prewarm(scale)` ersetzt `prewarmStep`: die ganze Stufe einmal als Hintergrund einreihen statt je Frame
  linear zu scannen (der Hinweis aus Devlog 034 ist damit erledigt). `warmBlocking(scale)` wärmt beim Start
  Startstufe und HUD-Skala synchron — bisher rasterte der erste Frame sie ohnehin synchron, so ploppen
  Menü und erster Frame nicht.
- Cache-Pfade bildet der Main-Thread (`platform/paths` hängt an SDL); der Worker bekommt fertige Strings.
  Deshalb ist `raster_worker.cpp` SDL-frei und liegt wie `sim_runner.cpp` mit in `sim_tests`.
- `--sync-raster` lässt `submit()` inline arbeiten — dieselbe Codebahn, die A/B-Referenz wie `--sync-sim`.
  Im F1-Panel steht eine Zeile „Raster: eigener Thread / inline, Warteschlange (davon dringend),
  fehlgeschlagen, letzter Job ms".

`Game` besitzt den Worker (`raster_`, vor `sprites_` deklariert, damit er sie überlebt) und stoppt ihn
in `shutdown()` direkt nach dem Sim-Thread; `stop()` wartet nur den laufenden Job ab und verwirft den Rest.

## Messung

Release, 1600×900, DPI 1,25, `--demo --skip 600 --nosound --zoom 3`, **kalter Disk-Cache**, F1 offen,
dann Mausrad zwei Stufen hinaus in 60 ms (Stufe 2 teilweise vorgewärmt, Stufe 1 kalt). Frame-Längen aus
den Zeitstempeln der `atlas: upload`-Zeilen im Log (je Frame mit Dirty-Rect eine Zeile), `Prepare` aus dem
F1-Panel (gleitend gemittelt).

| | vorher | nachher | `--sync-raster` |
|---|---|---|---|
| `Prepare` 0,25 s nach dem Wechsel | 1,32 ms | **0,23 ms** | 0,25 ms |
| `Prepare` 1,25 s nach dem Wechsel | 0,62 ms (Prewarm lief noch) | **0,23 ms** | 0,25 ms |
| längster Frame beim Wechsel | 23 ms | **18 ms** | 48 ms |
| Stufe komplett nach | ~106 Frames (1 Sprite/Frame) | **~75 ms** | 1 Frame (48 ms) |
| `worldHash` nach `--skip 600` | `7eb2aee0d9153b1f` | `7eb2aee0d9153b1f` | `7eb2aee0d9153b1f` |

Zwei Dinge daran sind lehrreich:

1. **Die 18 ms, die bleiben, sind kein Rastern.** Sie sitzen vor `atlas: new page #0` — also in
   `SpriteAtlas::newPage`: 64 MB Schattenkopie nullen plus eine 4096²-Textur anlegen, auf dem Main-Thread,
   einmal je neuer Stufe. Vorher war der Ausreißer 23 ms = ~5 ms Rastern der sichtbaren Sprites + dieselbe
   Seite. Der Thread hat seinen Anteil genommen; der Rest gehört zu **M18.7** (Atlas-Speicher: kleinere
   Seiten oder Schattenkopie nach dem Upload verwerfen) und ist nicht mit noch einem Thread zu holen.
2. **Der Inline-Modus ist jetzt schlechter als der alte Stand** (48 statt 23 ms): `prewarm` reiht die ganze
   Stufe auf einmal ein, und inline heißt, sie in einem Frame zu rastern. Das ist Absicht — `--sync-raster`
   ist die Referenz für „wird alles geliefert, und dasselbe?", kein Spielmodus.

Start: drei Stufen (Start ±1) und 318 Sprites nach dem ersten Frame, `Prepare` 0,20 ms, kein Einploppen im
Menü. Fenster schließen 150 ms und 600 ms nach dem Erscheinen (Worker mitten im Aufwärmen): Exit 0, Log
endet mit `Game shutdown`.

## Tests

Fünf Fälle `m23: raster-worker …` in `tests/sim_tests.cpp` mit einem `FakeRasterizer` (Bitmap
deterministisch aus Dateiname und Skala, protokolliert die Reihenfolge):

- Inline-Modus liefert das Ergebnis sofort, Bitmap bestimmt.
- Thread-Modus: sieben Jobs, dreimal wiederholt — jede `(id, key)` genau einmal und **bitgleich** zum
  Inline-Lauf (die A/B-Gleichheit, die `--sync-raster` im Spiel verspricht).
- Vor `start()` eingereiht: zwei dringende laufen vor fünf Hintergrund-Jobs, Hintergrund bleibt FIFO.
- Disk-Cache: zweiter Lauf `fromCache`, Bytes gleich; kaputte Datei wird abgelehnt.
- Fehlschlag kommt als Ergebnis zurück; `stop()` mit 200 offenen Jobs à 2 ms kehrt in < 0,2 s zurück.

Determinismus ist hier nicht die Frage — die Sim kennt den Worker nicht — aber der Gegentest-Gedanke aus
THREADING.md §9 gilt trotzdem: die Gleichheit Thread/inline wird geprüft, nicht geglaubt.

## Stolpersteine

- `waitIdle()` kehrt sofort zurück, wenn kein Thread läuft. Im Thread-Modus muss der Worker also **vor**
  `warmBlocking` gestartet sein, sonst bleiben die Start-Jobs liegen und der erste Frame ploppt. `Game::init`
  startet ihn deshalb direkt nach `init()`, nicht erst am Ende wie den Sim-Thread — bis dahin laufen nur
  Jobs ein, die er ohnehin abarbeiten soll.
- Das F1-Frame-Diagramm ist auf 33 ms geklemmt und hält 120 Frames — bei 240 Hz eine halbe Sekunde. Für
  die Frame-Längen taugen die Log-Zeitstempel der Atlas-Uploads besser: jeder Frame mit Dirty-Rect
  schreibt genau eine Zeile.
- `sim_tests` zog `gfx/atlas.h` (und damit `SDL_gpu.h`) schon vorher über `sprite_library.h` als reinen
  Header — der neue `raster_worker.h` ändert daran nichts, er braucht kein SDL.

## Geändert

`gfx/raster_worker.{h,cpp}` (neu), `gfx/sprite_library.{h,cpp}`, `game/game.{h,cpp}`, `game/game_hud.cpp`,
`ui/debug_panel.{h,cpp}`, `main.cpp` (`--sync-raster`), `CMakeLists.txt`, `tests/sim_tests.cpp`, PLAN.md
(M23.2 ✅), THREADING.md (§2 Zielbild, §12), README.md. Hash und Save-Format unverändert.
