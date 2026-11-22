# 046 — Alle Zoomstufen beim Start vorwärmen, und der Rasterizer wird ein Pool

**Auftrag (2026-09-13):** „derzeit werden die sprites für jede zoom stufe on demand gerasteret, ich will aber
das gleich bei spielstart alles durchgerastert wird für alle zoom stufen, natürlich auf einen eigenen thread
damit nichts blockiert (ist aber glaub ich eh schon so). die aktuell aktive zoom stufe bei spielstart soll
natürlich sofort gerastert werden, ist aber glaub eh schon so". Nachgereicht: „du kannst auch mehrere threads
verwenden wenn möglich, heute haben die cpus eh schon eine menge threads".

Beide Vermutungen stimmten: der Rasterizer läuft seit M23.2 auf einem eigenen Thread, und die Startstufe wird
schon blockierend gewärmt (`warmBlocking`). Gefehlt hat die **Breite** — `Game::prepare` reichte nur ±1 Stufe
vor, mit dem ausdrücklichen Kommentar „bewusst nur ±1 … der Thread macht das Aufwärmen schneller, nicht
breiter". Genau das wird hier zurückgenommen.

## Der Befund, der die Aufgabe kleiner machte, als sie aussah

Der Preis des Vorwärmens ist Speicher: jede Scale-Stufe hält einen eigenen 4096²-Atlas, und der kostet **64 MB
CPU-Schattenkopie plus 64 MB GPU-Textur**, sofort und unabhängig davon, wie voll er ist (`atlas.cpp`,
`page.pixels.assign` + `SDL_CreateGPUTexture`). Acht Stufen sind also 512 + 512 MB — der teuerste Posten des
Projekts, und PLAN.md nennt ihn seit M18.7 beim Namen.

Nur: **Stufen werden nie freigegeben.** `levels_` wächst ausschließlich über `emplace_back`, es gibt keine
LRU, kein Eviction; `integrate` sagt es im Kommentar selbst („Stufen werden nie entfernt"). Wer vorher einmal
durch alle acht Zoomstufen zoomte, hielt dieses Gigabyte **auch schon** — bis zum Programmende. Vorwärmen
verschiebt also nicht die Obergrenze, nur den Zeitpunkt, zu dem sie erreicht wird. Das war die Grundlage für
die Zusage „voller Atlas" statt „nur in den Disk-Cache".

Der zweite Befund kam aus Devlog 036 selbst: die dort verbliebenen **18 ms je neuer Stufe sind kein Rastern**,
sondern `SpriteAtlas::newPage` — 64 MB nullen plus eine 4096²-Textur anlegen, auf dem Main-Thread, per
Konstruktion unverlagerbar (das GPU-Device gehört ihm). Der einzige Ort, an dem man das bezahlen kann, ohne
dass es ruckelt, ist `Game::init`: dort läuft noch kein Frame.

## Der Umbau

`Game::init` legt nach den beiden vorhandenen `warmBlocking`-Aufrufen alle übrigen Stufen an und reiht sie als
Hintergrundjobs ein — **von der Startstufe nach außen**, damit die Nachbarstufen zuerst fertig sind:

```cpp
for (int d = 1; d < gfx::kZoomLevels; ++d)
    for (const int lvl : {cam_.zoomLevel - d, cam_.zoomLevel + d})
        if (lvl >= 0 && lvl < gfx::kZoomLevels) sprites_.prewarm(gfx::kZoomScales[lvl] * cam_.dpiScale);
```

`prewarm` konnte das längst; es fehlte nur der Aufruf. In `Game::prepare` wird aus der ±1-Schleife eine über
alle Stufen — dort ist sie nach dem Start fast wirkungslos (idempotent) und existiert für den einen Fall, der
sie noch braucht: den **DPI-Wechsel zur Laufzeit**, wenn das Fenster auf einen anderen Monitor wandert und
`cam_.dpiScale` eine komplett neue Familie von Scales erzeugt. Genau dort dürfen nicht acht `newPage` in einem
Frame passieren, deshalb höchstens **eine neue Stufe je Frame**.

## Die Packreihenfolge, die eine ganze Atlas-Seite wert war

Damit nicht hunderte fertige Bitmaps in einem Frame in die Atlanten kopiert werden (und `flush` danach je Seite
die Hüllbox aller Blits hochlädt), bekam `integrate` ein Byte-Budget: 8 MB je Frame, der Rest wartet.

Das kostete prompt eine Atlas-Seite — **9 statt 8, 576 statt 512 MB**. `SpriteAtlas::packInto` ist ein
Shelf-First-Fit: die Regalhöhe legt das *erste* Sprite fest, und wer weniger als zwei Drittel davon misst, wird
abgelehnt und eröffnet ein neues Regal. Die klassische Gegenmaßnahme ist, absteigend nach Höhe zu packen
(FFDH) — aber das wirkt nur, wenn die Sortierung die **ganze** Stufe ordnet. Stapelweise sortiert ist sie
wertlos.

Die Auflösung war die Einsicht, dass beides gar nicht in Konkurrenz steht: die Packdichte hängt an der
*Reihenfolge* der `add()`-Aufrufe, nicht daran, wie viele davon in einem Frame passieren. Also:

- eine Stufe wird **erst gepackt, wenn sie vollständig ist** — dann liegt sie als Ganzes sortiert vor;
- das Byte-Budget verteilt diese fertige Reihenfolge über so viele Frames, wie es braucht;
- Ausnahme: Ergebnisse der gerade *gezeigten* Stufe werden sofort gepackt. Zoomt jemand auf eine Stufe, die
  noch nicht durch ist, zählt Sichtbarkeit mehr als Packdichte.

Ergebnis: 8 Seiten **mit** Budget. Der Nebengewinn ist, dass die Sortierung das Packergebnis zugleich
reihenfolgefest macht — sonst hätte der Thread-Pool den Atlas bei jedem Lauf anders aussehen lassen.

## Der Pool

Devlog 036 hatte sich bewusst für genau einen Worker entschieden, unter anderem wegen „keine Frage nach
Reentranz" bei plutosvg. Das war Vorsicht, kein Hindernis: **plutosvg v0.0.8 und plutovg v1.3.3 haben im
Renderpfad keinen globalen veränderlichen Zustand.** Alle `static`-Variablen sind `const`-Nachschlagetabellen;
der FreeType-Grays-Rasterizer legt seinen kompletten Zustand auf den Stack (`plutovg-ft-raster.c`, `TWorker
worker;` als lokale Variable); Referenzzähler sind `InterlockedIncrement`; der einzige veränderliche globale
Kram steckt in den stb-Headern, wird von plutovg nie gesetzt, ist beim Dekodieren `STBI_THREAD_LOCAL` — und der
Pfad wird ohnehin nur für `<image>`-Elemente betreten, die keines unserer 145 SVGs hat. Jeder Job lädt sein
eigenes Dokument, rendert in sein eigenes Surface.

Der Umbau ist entsprechend klein. Der einzige harte Einthread-Punkt war `bool busy_`, auf dem `waitIdle`
ruhte — es wird ein Zähler `u32 inFlight_`. Dazu ein Thread-Vektor, und statt einer geteilten
Rasterizer-Instanz eine **Fabrik**: jeder Thread bekommt seinen eigenen (THREADING.md R7; der zustandslose
`PlutoSvgRasterizer` bräuchte das nicht, die Testdoubles schon). Der Inline-Pfad (`--sync-raster`) bleibt
unberührt — er ist die A/B-Referenz. Neu `--raster-threads N` (0 = automatisch), damit Messungen und Tests die
Zahl festnageln können.

## Zahlen

Zeit von der Logzeile „Game init" bis „alle 8 Stufen vorgewärmt" (Release, 16 logische Kerne, DPI 1,25):

| | kalter Cache (1160 gerastert) | warmer Cache (1160 aus dem Cache) |
|---|---|---|
| `--sync-raster` (inline) | 0,814 s | 0,253 s |
| 1 Thread | 0,723 s | 0,179 s |
| 2 Threads | **0,542 s** | — |
| 4 Threads | **0,529 s** | 0,153 s |
| 8 Threads | 0,548 s | — |

**Ehrlich gesagt: der Pool holt weniger, als „16 Kerne" vermuten lässt** — Faktor 1,37 gegenüber einem Thread,
und oberhalb von vier wird es wieder langsamer. Der Rest hängt nicht an der Rasterisierung, sondern am
Schreiben von 118 MB Disk-Cache und am Einpacken in die Atlanten, und das läuft auf dem Main-Thread. Deshalb
ist die Voreinstellung `min(Kerne − 1, 4)` und nicht „so viele wie möglich". Bei warmem Cache — dem Normalfall
— redet man ohnehin über 0,15 s gegen 0,18 s; das merkt niemand. Der Pool ist für den kalten Start da, also
für den ersten Lauf nach einer Asset-Änderung.

| | vorher | nachher |
|---|---|---|
| Atlas-Stufen beim Start | 1 | **8** |
| Atlas-Seiten beim Start | 1 | **8** (512 MB CPU + 512 MB GPU) |
| Working Set (Release, `--demo`, 160²) | 319 MB¹ | **631 MB** |
| Private Bytes | 600 MB¹ | **1234 MB** |
| Startzeit bis zum ersten Frame | — | **+~126 ms** (7 × `newPage`) |
| größte Frame-Lücke beim Vorwärmen | — | **18 ms** (keine über 20 ms) |
| doctest-Fälle | 273 | **274** |
| `worldHash` 15 min (`demo`) | `88a0da3e33ea6b87` | **`88a0da3e33ea6b87`** |

¹ die Referenzmessung aus PLAN.md „Offene Punkte", damals mit drei aktiven Stufen.

Das Gigabyte ist der Preis, und er war abgestimmt. Wer ihn drücken will, zieht **M18.7 Hebel 1**: die
CPU-Schattenkopie wird nur noch für Dirty-Rect-Uploads, `blit` und `alphaAt` gebraucht — 448 der 512 MB wären
zu holen. Dieser Umbau macht den Hebel dringlicher, nicht unnötig.

## Stolpersteine

**Das Byte-Budget kostete eine Atlas-Seite**, bis das Packen an „Stufe vollständig" gekoppelt war — oben
ausführlich, weil es die eine Stelle ist, an der eine harmlos aussehende Drosselung 64 MB kostet.

**Temp-Datei plus Rename war ein Fehlschlag und ist wieder draußen.** Der Gedanke: mehrere Schreiber, also
lieber atomar. Gemessen kostete es einen kalten Start **0,3 s (+30 %)** — 1160 zusätzliche Dateianlagen und
Umbenennungen — und der Schutz wäre umsonst gewesen. Eine abgebrochene Datei hat die falsche Länge, und
`loadCachedBitmap` prüft die Länge exakt, lehnt ab und lässt neu rastern: selbstheilend. Und zwei Schreiber
treffen denselben Pfad nur bei *inhaltsgleichen* SVGs (der Schlüssel ist der Hash des Dateiinhalts plus die
Stufe) — dann schreiben beide dieselben Bytes. Die Begründung steht jetzt im Code, damit sie niemand aus
gutem Willen wieder „repariert".

**Der Reihenfolgetest brach, und das war richtig so.** `m23: dringende jobs laufen vor dem hintergrund`
protokollierte die Reihenfolge *innerhalb* von `rasterize()` — mit mehreren Threads ist das ein Rennen um einen
Vektor, nicht die Zusage, die geprüft werden sollte. `RasterResult` bekam eine **Entnahme-Nummer**, die
`next()` unter dem Mutex vergibt; damit ist „dringend vor Hintergrund, sonst FIFO" direkt prüfbar und vom
Scheduling unabhängig. Der A/B-Test gegen den Inline-Pfad hielt dagegen unverändert — er war schon immer
reihenfolgefrei gebaut (sortiert nach `id`) und läuft jetzt über 1/2/4/7 Threads (R10).

**Die Härtung hätte fast einen Pufferüberlauf gebaut.** Schlägt `SpriteAtlas::init` fehl (VRAM aus — mit acht
Stufen wahrscheinlicher als mit dreien), soll keine weitere Stufe mehr angelegt werden. Der erste Wurf kehrte
dafür früh aus `level()` zurück — *vor* `regions.resize()`. `get()` indiziert aber blind in `regions`. Jetzt
werden Listen immer angelegt; eine Stufe ohne Atlas zeichnet eben nichts, und der Batch verwirft ungültige
Regionen ohnehin.

**`paths::cache` hat einen `static fs::path lastDir`** und wäre aus mehreren Threads ein Datenrennen. Es geht
gut, weil `SpriteLibrary::cacheFile` beim **Einreihen** läuft — der Worker bekommt einen fertigen String und
fasst `platform/paths` nie an. Das ist eine Eigenschaft, die man beim nächsten Umbau leicht verliert; sie steht
jetzt als Kommentar an der Funktion.

## Determinismus und Format

Kein `neuland_core`-Quelltext berührt; `worldHash` 15 min `demo` unverändert `88a0da3e33ea6b87`, Save-Format
unverändert. Der Rasterizer erzeugt keine Commands und liest keinen Snapshot — THREADING.md §12 beschreibt ihn
als „berührt die Sim nicht", und daran ändert die Zahl der Threads nichts. `hardware_concurrency()` steckt
ausschließlich in der Voreinstellung der Poolgröße und entscheidet damit über Durchsatz, nicht darüber, *was*
gerechnet wird — R5 („Messen ja, entscheiden nein") ist nicht berührt.

## Tests

- **`m23: budgetCount deckelt, was ein frame in die atlanten kopiert`** (neu) — Budget 0 = alles, exakte
  Grenze, und immer mindestens eines: ein Bild, das für sich schon größer als das Budget ist, bliebe sonst für
  immer liegen und wäre nie zu sehen.
- **`m23: raster-worker — jede threadzahl liefert jeden job genau einmal und bitgleich zum inline-lauf`** —
  der A/B-Test, jetzt über **1/2/4/7 Threads × 3 Wiederholungen** (R10 plus §9 „mehrfach ist Pflicht").
  Zusätzlich: die Entnahme-Nummern sind lückenlos 0..n−1, also hat kein Job zwei Konsumenten gesehen.
- **`m23: raster-worker — dringende jobs laufen vor dem hintergrund`** — umgebaut auf die Entnahme-Nummer,
  läuft über 1 und 4 Threads.
- Disk-Cache- und Stop-Test auf die Rasterizer-Fabrik gehoben (der Fake protokolliert über alle Instanzen in
  denselben Vektor, er sperrt das selbst).

Abnahme im laufenden Spiel: starten, vier Sekunden warten, dann mit `-`/`+` durch **alle acht** Zoomstufen und
zurück. Danach steht im Log **keine** weitere Zeile `sprites: neue Scale-Stufe` und **keine**
`atlas: new page` — gemessen: 0 und 0, bei 8 Stufen und 8 Seiten insgesamt.

## Geändert

- `src/gfx/raster_worker.{h,cpp}` — Thread-Pool (`inFlight_` statt `busy_`, Thread-Vektor, Rasterizer-Fabrik),
  `RasterResult::seq`, `Stats::threads`, `defaultThreads()`, `budgetCount()`
- `src/gfx/sprite_library.{h,cpp}` — `integrate(urgentScale, maxBytes)` mit „Stufe erst vollständig packen"
  und Höhensortierung, `pending_` über Frames, `hasLevel`, `pageCountTotal`, `atlasBytesTotal`, `prewarmDone`,
  Härtung bei gescheiterter Seitenanlage, Warnung an `level()`
- `src/game/game.{h,cpp}` — Vorwärmen aller Stufen in `init`, „eine neue Stufe je Frame" in `prepare`,
  Byte-Budget, einmalige Log-Zeile „alle N Stufen vorgewärmt", `--raster-threads`
- `src/main.cpp` — `--raster-threads N`
- `src/ui/debug_panel.{h,cpp}`, `src/game/game_hud.cpp` — F1 zeigt Seiten **gesamt**, MB, Threadzahl,
  fertige Jobs und ob das Vorwärmen durch ist
- `tests/sim_tests.cpp` — `budgetCount`-Fall, A/B-Test parametrisiert, Prioritätstest über `seq`
- `PLAN.md`, `THREADING.md`, `README.md`

## Offen

- **M18.7 Hebel 1** (CPU-Schattenkopie sparen) ist jetzt der lohnendste offene Posten: 448 der 512 MB. Er ist
  seit Devlog 038 nicht mehr rein mechanisch — `alphaAt` liest die Kopie für den Silhouetten-Treffertest —,
  aber Treffertests laufen immer nur auf der Kamerastufe, was den Weg vorzeichnet.
- **M18.7 Hebel 2** (ungenutzte Stufen freigeben) bleibt vertagt: `SpriteRegion` trägt einen rohen
  `SDL_GPUTexture*`, den HUD und Batch innerhalb eines Frames halten.
- Ab DPI 1,5 braucht die oberste Zoomstufe eine zweite Seite (9 Seiten statt 8). Gemessen wurde auf DPI 1,25;
  auf einem 4K-Schirm mit 150 % ist das Budget entsprechend höher.
- Der Disk-Cache wird nie aufgeräumt. Nach dieser Änderung liegen dort 1160 Dateien / ~118 MB, und jede
  Asset-Änderung legt neue an, ohne die alten zu entfernen.
- Ein Ladebild gibt es weiterhin nicht; bei warmem Cache sind es ~126 ms mehr Startzeit, die niemand sieht.
