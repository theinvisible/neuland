# 034 — Kartendrehung: die Ansicht dreht in 90°-Schritten, die Sim merkt nichts

**Auftrag:** Es soll möglich sein, das Spielfeld in 90°-Abständen zu drehen; dazu müssen auch die
derzeitigen Grafikobjekte/Sprites angepasst werden.

Abgestimmt vorab: Spiegel-/Identitäts-Rückfall für alle Sprites plus echte Varianten für die
asymmetrischen Gebäude (Kontor, Fischer, Mühle, Werft, Anleger); Minimap bleibt Nord-oben, nur der
Kamerarahmen dreht mit; Tasten `Q`/`E`, sekundär `Bild ↑`/`Bild ↓`.

## Die eine Naht: `gfx::ViewRot`

Die Iso-Projektion lief durch eine Handvoll Funktionen in `gfx/iso.h` (`tileToWorld`, `worldToTile`,
`footprintAnchor`, `footprintStripDepth`, `tileDepth`, `entityDepth`). Statt jede davon um eine
Drehung zu erweitern, bleiben sie **unverändert** und rechnen ab jetzt in *View-Tiles*. Davor sitzt
`ViewRot { r, size }`: eine Drehung des Tile-Gitters um die Kartenmitte,

    r=1: (x,y) -> (y, W-1-x)     r=2: (W-1-x, H-1-y)     r=3: (H-1-y, x)

kontinuierlich mit `W`/`H` statt `W-1`/`H-1`. Drei Eigenschaften machen genau diese Wahl richtig:

- **Koordinaten bleiben in `[0, viewSize)`** — der Culling-Clamp der Kachelschleife funktioniert
  weiter, bei ungerader Drehung mit vertauschter Kartengröße (`viewSize()`).
- **Ganzzahlige Ecken bleiben ganzzahlig** — die Pixelgenauigkeit über alle Zoom×DPI-Stufen
  (Regel 5) ist erhalten; der bestehende Test läuft jetzt zusätzlich über alle vier `r`.
- **Der lineare Teil ist eine Vierteldrehung** (`rotQuarter` in `core/math.h`): Straßenarme,
  Schaumkanten und Schiffs-Headings sind reine Index-Permutationen, `heading8(h) = (h - 2r) & 7`,
  im Test gegen `sim::kDir8` geprüft (`gfx` includet weiterhin nichts aus `sim`).

Die Kachelschleife iteriert View-Tiles und liest die Welt über `fromView`; Gebäude gehen durch
`toViewRect` (Footprint bei 90/270° transponiert), Karren/Schiffe durch `toViewF`, Picking durch
`fromView(floor(worldToTile(...)))`. Der Ton bekam `ListenerView::rot` — `evaluate` rechnet seine
Deltas selbst aus der Welt, Game konnte nichts vorkonvertieren; der Abstand ist drehungsinvariant,
nur das Panorama dreht.

Drehung ist **Kamerazustand** (`Camera::rot`) und wandert wie `zoomLevel` über `SaveMeta::camRot` in
den Spielstand — optional angehängt wie `name` in M22, kein Versionssprung, ältere Stände lesen 0.
`camX/camY` sind View-Welt-Pixel und nur zusammen mit `rot` sinnvoll, deshalb liegen sie im selben
`camera`-Objekt. Regel 2 und 7 sind unberührt: kein Command, kein Sim-Feld, `worldHash` identisch.

Der Pivot beim Drehen ist das Welt-Tile unter der Mitte des *freien* Viewports, nicht `cam_.center`:
`centerOn()` versetzt um die Seitenleiste, um `cam_.center` gedreht wanderte die Ansicht bei jedem
Druck ein Stück. Test: vier Schritte mit Sidebar-Versatz, Weltpunkt bleibt auf 1/16 Welt-Pixel.

## Kompass-Leiste über der Minimap

Nachgeschoben: Drehen soll auch mit der Maus gehen, und man will mit einem Klick zurück auf Norden.
Über der Minimap sitzt jetzt eine Leiste (`HudMetrics::compassH`, `HudLayout::compass`; der Tab-Inhalt
endet ein Pad darüber): links ein Knopf „Ansicht links drehen", rechts „rechts drehen" (Tooltips nennen die
belegte Taste), in der Mitte die **Kompassrose** `ui/compass_0..3.svg`. Die Nadel zeigt nach Welt-Nord (−y) —
im Iso-Bild bei Ausrichtung 0 nach rechts-oben, je Viertel um 90° weiter — und ein Klick auf die Rose dreht
auf dem kürzesten Weg zurück auf Ausrichtung 0. Alles läuft über `rotateView()`, also mit demselben Pivot wie
die Tasten. Ohne Minimap gibt es auch keine Leiste; `compassH = 0` schaltet sie ab. Der Minimap-Inhalt selbst
bleibt Nord-oben — der gedrehte Kamerarahmen und die Rose zusammen sagen, wo man hinschaut.

## Sprites: Spiegeln reicht öfter, als man denkt

Sprite-Konvention: viewBox `(w+h)*32` breit, untere Rauten-Ecke bei `x = w*32`. Horizontal
gespiegelt liegt die Ecke bei `(w+h)*32 - w*32 = h*32` — **genau die Konvention des transponierten
Footprints `h×w`**. Ein 90°-gedrehtes Gebäude ist also der gespiegelte Basis-Sprite auf dem
transponierten Footprint, ohne Anker-Sonderfall. Der Shader lerpt `uv.xy → uv.zw`, ein Tausch von
`u0/u1` spiegelt kostenlos; `drawFootprint(…, mirror)` liest die Streifen rückwärts (Ziel-Streifen k
= Quell-Streifen n-1-k, Ziel-x `w - px1`, Tiefe mit dem *Ziel*-Index).

Was der Spiegel richtig macht: bei 90° zeigt die rechte Wand die Welt-Fläche +y — das *ist* die
ehemalige linke Wand, gespiegelt. Was er falsch macht: die linke Wand müsste die Rückseite −x
zeigen, er zeigt die gespiegelte Vorderseite +x; bei 180° zeigt der Basis-Sprite beide Vorderseiten
statt der Rückseiten. Für Kisten mit Fenstern fällt das nicht auf, für Steg, Slip und Tor schon.

`SpriteLibrary::findRotated(name)` liefert deshalb `RotatedSprite { id[4], mirror[4] }`: `<name>_r1/_r2/
_r3.svg` gewinnt, wenn die Datei da ist, sonst der Rückfall. Gewählt wird `(b.rot + cam.rot) & 3` —
`Building::rot` ist heute 0, die Gebäude-Rotation aus M23.5 braucht damit nur noch den Sim-Teil.

### Fünf Gebäude in vier Ansichten — aus einer 3D-Beschreibung

Die Varianten von Hand zu setzen hätte vier Zeichnungen ergeben, die zueinander nicht passen.
`tools/gen-sprites/gen_rot.py` (nur Standardbibliothek) beschreibt jedes Gebäude als kleine Szene in
Footprint-Koordinaten — Quader, Zweiton-Dach, Satteldach mit Giebeln, Wandmerkmale mit
*Welt*-Flächennormale, Pfosten, Bodenflächen — und projiziert sie für `r = 0..3`. Tür, Tor, Netz,
Slip und Poller sind an eine Weltfläche gebunden und werden nur gezeichnet, wenn diese in der
Ansicht sichtbar ist; so wandert das Kontortor bei 90° auf die rechte Wand, statt gespiegelt links
zu bleiben. Die Beleuchtung bleibt an der Ansicht (links hell, rechts dunkel), wie bei allen anderen
Sprites. Das Mühlenkreuz ist ein Billboard: es steht in jeder Ansicht frontal, wie die Bäume.

Der Generator schreibt auch die `r0`-Dateien neu — die Farben und Proportionen der bisherigen
Handzeichnungen wurden übernommen, damit die fünf Gebäude zwischen den Ansichten nicht springen.

## Stolpersteine

- **`shipyard.svg` war transponiert.** Die Raute hatte Oberecke 96 / Unterecke 64, die Konvention für
  3×2 verlangt Unterecke `w*32 = 96`. Die Werft stand seit M21 einen halben Tile versetzt; niemandem
  aufgefallen, weil sie selten gebaut wird. Die Neuerzeugung behebt das nebenbei.
- **`Q` war in zwei Tests die „freie" Taste** (`actionFor(km, SDLK_Q) == Count`,
  `conflicts(defaults(), SDLK_Q, Help).empty()`). Jetzt `Z`; dazu Prüfungen, dass `Q`/`E`/`Bild ↑` auf
  die Drehung zeigen.
- **Panorama bei 90°:** Ich hatte erwartet, dass eine Quelle bei Welt +x nach der Vierteldrehung
  mittig liegt. Falsch — Welt +x zeigt bei `r=1` nach rechts-*oben*, also weiter rechts; erst 180°
  wechselt die Seite. Der Test prüft jetzt beide Achsen (auch die Diagonale, die bei 0/180° mittig
  und bei 90/270° seitlich liegt).
- **Picking-Test mit 40×25-Karte:** bei Zoom 0,5 lagen die Sondenpunkte außerhalb der Karten-Raute.
  200×125 reicht für alle Stufen.
- **Malreihenfolge im Generator:** Fahnenmast auf dem Dach und Slip-Pfosten neben der Halle
  hatten eine kleinere Tiefe als der Quader und verschwanden hinter ihm; Primitive, die *vor* einem
  Quader stehen, bekommen die Tiefe explizit.

## Determinismus und Format

`worldHash` 30 Spielminuten Standardkarte **`f53c7f5f2484c130`** — identisch zu Devlog 033; im Spiel
mit Drehen während der Partie ebenso (die Drehung erzeugt keinen Command). `kSaveVersion` bleibt 9,
`meta.camera.rot` ist optional angehängt; Quick-Save nach Drehung, zweimal weiterdrehen, Quick-Load
stellt Ausrichtung und Kamera wieder her.

## Tests

225 (vorher 215), 10 neue mit `drehung:`-Präfix:

- Kompass-Leiste: liegt zwischen Inhalt und Minimap, skaliert mit `uiScale`, verschwindet mit der
  Minimap oder bei `compassH = 0`, wird bei niedrigem Fenster geklemmt (`m8`-Layouttest mit angepasst).

- `toView/fromView` Bijektion auf einer 7×4-Karte für alle `r`, Bild in `viewSize()`, zweimal 90° =
  180°, Tile-Mitten bleiben Mitten, `rotDir` passt zur Punktabbildung.
- `toViewRect` erhält die Tile-Menge (Footprint transponiert), `fromViewRect` ist die Umkehrung.
- `heading8` gegen `kDir8` für alle `h`, `r`; die vier Nachbarn permutieren bijektiv, 180° tauscht
  `px↔nx`, `py↔ny`.
- Pixel-Ganzzahligkeit der gedrehten Positionen über alle Zoom×DPI.
- Picking-Rundlauf Bildschirm → Welt-Tile → Bildschirm bei allen `r` und Zoomstufen.
- Drehen hält den Weltpunkt unter der Viewport-Mitte fest (mit Sidebar-Versatz), vier Schritte =
  Ausgangslage.
- `SaveMeta::camRot` Rundlauf, fehlender Schlüssel → 0, verbogener Wert wird auf 0..3 gefaltet.
- Panorama folgt der Drehung, Pegel nicht.
- Gespiegelte Streifen lesen rückwärts und pflastern das Rechteck lückenlos; Restbreite am
  ersten Ziel-Streifen; `sliceX` + `u`-Tausch; transponierter Footprint hat dieselbe Streifenzahl.

Angepasst: `m22: keymap` (zweimal `Q` → `Z`). Bestehende `iso:`-Tests unverändert grün.

## Offen

- Die Straßen-Zieh-L (`updateDragLine`) läuft in Weltachsen und erscheint gedreht — wie im Vorbild,
  aber ungewohnt.
- Die übrigen 23 Gebäude leben vom Spiegel-Rückfall; wer eines davon in den Generator aufnimmt,
  bekommt alle vier Ansichten aus einer Beschreibung.
- `prewarmStep` scannt linear über alle Sprite-Namen; mit den 15 neuen Dateien sind es 100, noch
  unkritisch.
