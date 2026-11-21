# 055 — Interaktion: Kontur, Treffer auf die Form, Bodentreffer aufs Gelände

**Auftrag (2026-11-21):** „Mach weiter mit der Interaktion." Der dritte der Punkte, die nach dem Spike offen waren
(Devlog 052: „keine Auswahl-Kontur", „Treffertest gegen Quader", „Bodentreffer gegen die Ebene y = 0").

![Gewählte Mühle: weißer Ring um die Silhouette, die drehenden Flügel eingeschlossen](img/055-kontur-muehle.png)

![Abriss-Modus: das Gebäude, das der Klick träfe, rot umrandet](img/055-abriss-kontur.png)

## Was entstand

### 1. Auswahl-Kontur

Der Sprite-Renderer zeichnete die Kontur aus dem Alphakanal des Sprites. In 3D gibt es keinen — also zwei Schritte
im Bildraum (`gfx/outline_pass.*`):

1. **Maske:** die markierten Instanzen noch einmal zeichnen, in eine bildschirmgroße Textur, ohne Tiefentest
   (`MeshRenderer::drawModelsMask`, `shaders/mask.frag.hlsl`).
2. **Ring:** im Haupt-Pass, vor dem HUD, ein Dreieck über den Bildschirm (`fullscreen.vert`), das dort Farbe setzt,
   wo die Maske in der Nähe gesetzt ist, am Pixel selbst aber nicht (`outline.frag`, 18 Abtastungen auf zwei Radien).

- Die Kontur umläuft die **ganze** Form, auch hinter Bäumen. Sie soll zeigen, *was* gewählt ist, nicht was man sieht.
- **Weiß** für die Auswahl (Gebäude oder Schiff), im **Abriss-Modus rot** für das Gebäude, das der Klick träfe, grau,
  wenn es unzerstörbar ist. Die Aufhellung des gewählten Modells aus dem Spike ist weg: das Modell behält seine Farben.
- Kostet nichts, wenn nichts markiert ist: kein Pass, keine Textur.

### 2. Treffertest gegen die Form

Bisher: Strahl gegen den Quader aus Footprint und Modellhöhe. Ein Klick neben den Mühlenturm traf die Mühle, weil ihr
Quader zwei Kacheln breit ist.

Jetzt ist der Quader nur noch der Vorfilter. Entschieden wird an den **Dreiecken des Modells** (`gfx::rayRange`,
Möller–Trumbore): der Strahl wird mit der Umkehrung der Instanzmatrix in Modellkoordinaten geschickt — der Parameter
bleibt dabei der Abstand in der Welt, verschiedene Gebäude sind also direkt vergleichbar. Rotoren zählen in ihrer
aktuellen Stellung: wer auf einen Mühlenflügel klickt, trifft die Mühle, wer zwischen zwei Flügeln hindurchklickt,
das, was dahinter liegt.

**Eine Quelle für drei Dinge.** `Game::buildingInstances3d` / `shipInstances3d` liefern die Instanzen eines Gebäudes
bzw. Schiffs in ihrer aktuellen Stellung. Zeichnen, Kontur und Treffertest nehmen alle drei diese Liste — was man
sieht, ist, was man trifft, und daran ändert auch ein neuer Rotor in `models.json` nichts.

**Schiffe** sind klein. Verfehlt der Strahl den Rumpf knapp, zählt ihr großzügiger Quader weiter als Treffer, aber
mit der kleinstmöglichen „Nähe": jedes Gebäude unter demselben Pixel geht vor.

### 3. Bodentreffer gegen das Gelände

`Game::hoveredTile` schnitt den Mausstrahl mit der Ebene y = 0. Das Gelände ist aber nicht flach: die Wasserfläche
liegt bei −0,12, Berge reichen bis über 2. Bei flacher Kamera (22°) lag die Kachel unter der Maus damit über Wasser
0,3 Tiles daneben — spürbar beim Setzen eines Anlegers und beim Schicken eines Schiffs — und hinter einem Berg ganz
woanders.

`terrain3d::rayHit` läuft die Kacheln unter dem Strahl ab (Amanatides/Woo), testet je Kachel ihre vier
Fächerdreiecke und nimmt den ersten Treffer; fällt der Strahl bis zur Wasserlinie durch, trifft er die Wasserfläche.
Der Strahl fällt monoton, der erste Treffer entlang des Wegs ist also der nächste.

Die **Kamera** (Schieben, Zoomen auf den Cursor, Drehen um die Bildmitte) rechnet weiter gegen die Ebene: dort zählt,
dass sich der Bezugspunkt stetig bewegt, nicht, auf welcher Kachel er liegt.

## Dateien

| Neu | Inhalt |
|---|---|
| `gfx/outline_pass.{h,cpp}` | Maske (Textur, Pass) und Ring (Pipeline, Sampler) |
| `shaders/fullscreen.vert.hlsl`, `outline.frag.hlsl`, `mask.frag.hlsl` | Bildschirm-Dreieck, Ring, Maske |

| Geändert | Inhalt |
|---|---|
| `gfx/math3d.h` | `rayTriangle` |
| `gfx/model_mesh.*` | `inverse(Affine)`, `Affine::applyDir`, `rayRange` |
| `gfx/mesh_renderer.*` | Masken-Pipeline; `makePipeline` nimmt das Ziel (Format, Samples, Tiefe) als Parameter |
| `game/terrain3d.*` | `rayHit` |
| `game/game_render3d.cpp`, `game.cpp` | Instanz-Helfer, `pickBuilding`/`pickShip`, Kontur-Ziel, `hoveredTile` |
| `main.cpp` | `--select x,y`, `--demolish-at x,y` |

## Tests

Vier neue Fälle in `tests/test_models3d.cpp`: Strahl/Dreieck (beide Seiten, Ränder, unnormierte Richtung),
Umkehrung der Instanzmatrix (alle vier Drehungen, mit Rotor, nicht umkehrbarer Fall), **Form statt Hüllbox** (zwei
Türme mit Lücke: der Quader wird getroffen, die Form nicht — auch über eine gedrehte Instanz), und der Bodentreffer
(flach wie die Ebene, über Wasser weiter, vor dem Berg früher, außerhalb der Karte offenes Meer). 284 Fälle gesamt.

## Sichtprüfung ohne Maus

Ich kann in dieser Umgebung die Maus nicht führen, ohne den Zeiger des Nutzers zu bewegen. Für genau diesen Schritt
gibt es deshalb zwei Entwicklerschalter, die durch dieselben Wege laufen wie ein Klick:

- **`--select x,y`** wählt das Gebäude auf dem Tile aus (`Game::selectTile`) und stellt die Kamera darauf.
- **`--demolish-at x,y`** schaltet den Abriss-Modus ein und hält die Maus über dem Tile; `Game::frame` setzt dafür
  `mousePx_`, alles Weitere — `pickBuilding`, `BuildMode::hover`, Kontur — ist der normale Weg.

Die beiden Bilder oben sind so entstanden. Damit ist geprüft, dass der Treffertest im Spiel das richtige Gebäude
liefert und die Kontur der Form folgt.

## Stolpersteine

- **Die Kontur lief um den vergrabenen Sockel.** Die Maske hat keinen Tiefentest; der Sockel eines Gebäudes reicht
  0,25 unter den Boden, also hing der Ring unten sichtbar unter der Bodenlinie. `mask.frag` schneidet jetzt alles
  unter einer Höhe ab, die der Aufrufer setzt: 0 für Gebäude, die Wasserlinie für Schiffe (sonst zählte der Kiel mit).
- **Der Zähler der Draw-Calls** wurde in `MeshRenderer::begin()` genullt. Mit dem Masken-Pass *nach* der Szene hätte
  das F1-Panel nur noch dessen zwei Draws gezeigt. Genullt wird jetzt je Frame.
- **`ninja: no work to do`** nach einer Änderung hat mich zweimal stutzen lassen: der Build läuft unter diesem Preset
  in zwei Durchgängen, und nur die letzte Zeile sagt das. Gebaut war beide Male.

## Nicht geprüft

- **Klicken und Ziehen mit der echten Maus.** Geprüft sind Auswahl und Abriss-Markierung über die Schalter oben;
  Ziehen (Schieben, Drehen), Bauen per Klick und der Schiffsbefehl per Rechtsklick weiterhin nur am Code.
- **D3D12** und der **MSVC-Build**: unverändert offen. Neu dazu: drei Shader als DXIL und eine RGBA8-Textur als
  Farbziel und Sampler.

## Wie es weitergeht

Licht: Schatten (eine Kaskade reicht bei der begrenzten Neigung), eventuell Texturen fürs Gelände.
