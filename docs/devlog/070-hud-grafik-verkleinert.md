# 070 — HUD-Grafik verkleinert: SpriteLib und Atlas auf das, was das HUD braucht

**Auftrag (2026-12-15):** „wird spritelib, atlas usw überhaupt noch benötigt in der 3d darstellung? weil ich es im debug
noch gesehen habe“. Danach: voll vereinfachen.

## Ergebnis

- **Gebraucht werden sie noch, aber nur fürs HUD:** Rahmen, Knöpfe, Waren-Icons und die Warnsymbole über Gebäuden, zusammen
  38 SVGs. `SpriteAtlas` tragen außerdem Schrift und Minimap. Die 3D-Welt nutzt nichts davon.
- **Bemessen waren sie noch für die Iso-Welt** (145 Sprites in acht Zoomstufen). Jetzt gibt es eine 1024²-Seite mit 4 MB
  statt einer 4096²-Seite mit 64 MB **je HUD-Größe**. Das HUD sieht gleich aus.
- Rund 900 Zeilen weniger, ein Thread-Pool weniger, kein Disk-Cache mehr.

## Umsetzung

- **`SpriteLibrary`** kennt genau eine Skala. `setScale` gibt den alten Atlas frei, rastert alle SVGs im Main-Thread und
  packt sie neu; `get(id)` ist nur noch ein Feldzugriff. Gewechselt wird ausschließlich am Anfang von `Game::prepare`, vor
  `SpriteBatch::begin`. Danach zeigen die Sprites des Frames auf Texturen des aktuellen Atlas.
- **Entfallen:** `gfx/raster_worker.*` (Pool aus Devlog 036/046), Disk-Cache, Vorwärmen, Byte-Budget, `--sync-raster`,
  `--raster-threads` und sechs Tests, die genau das prüften. `ISvgRasterizer` ist eine Funktion geworden (`rasterizeSvg`), das
  Interface brauchten nur der Pool und die Tests.
- **F1-Panel:** eine Zeile „HUD-Grafik“ statt der drei Zeilen SpriteLib, Atlas und Raster.
- **Regler „HUD size“** wirkt jetzt beim Loslassen. Vorher galt jeder Zwischenwert sofort. Die neue Größe verschob den Regler
  unter der Maus, der sprang zurück, und das HUD flackerte je Frame zwischen zwei Größen.

## Messwerte

Release, D3D12, RTX 4090, Fenster 1600×1000 (dedizierter GPU-Speicher des Prozesses):

| | vorher | jetzt |
|---|---|---|
| GPU-Speicher nach dem Start | 316 MB | **256 MB** |
| nachdem der Regler „HUD size“ durch alle Stufen lief | 572 MB (bleibt so) | **256 MB** |
| 38 SVGs rastern und packen, 100 / 125 / 200 / 400 % | – | 3,6 / 3,9 / 4,0 / 6,3 ms |

Beim Start brauchte der alte Weg trotz Pool und Cache rund 17 ms, fast alles davon für die große Seite. Ein Wechsel im
laufenden Spiel kostete einmal 9,6 ms, also ein bis zwei Frames.

**Bildvergleich** alt gegen neu bei 100, 125 und 200 %: in Seitenleiste und Kopfzeile weichen höchstens 0,5 % der Pixel ab,
und zwar um 1 von 255 (gerundete Texturkoordinaten). `worldHash` nach 15 Minuten unverändert `e5546846861baa8b`.

## Nebenbei gefunden: verlorenes Aufwecken beim Beenden der KI-Planer

`sim_tests` blieb beim Prüfen einmal hängen. Die Stacks zeigten `SimRunner::stopPlanners` in `join()` und einen Planer, der in
`aiWork_.wait` schlief. `aiStop_` wurde **ohne** `aiMx_` gesetzt: hat ein Planer die Bedingung schon geprüft und schläft noch
nicht, geht das `notify_all` verloren. Für `SimRunner::stop` war genau das seit dem Review (Devlog 051) behoben, hier
fehlte es. Im Spiel hätte es beim Beenden hängen können. Seit der Korrektur liefen die Thread-Tests 150-mal hintereinander durch.

Merksatz: Ein Abbruch-Flag, auf das eine `condition_variable` wartet, wird **unter ihrem Mutex** gesetzt, auch wenn es atomar
ist.

## Offen

- `%APPDATA%\neuland\atlas` aus älteren Versionen bleibt liegen (hier 354 KB), bis der Uninstaller es wegräumt.
- Linux mit GCC baut erst die CI.
