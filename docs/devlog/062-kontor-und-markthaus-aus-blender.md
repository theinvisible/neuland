# 062 — Kontor und Markthaus aus Blender

**Auftrag (2026-11-22):** „Kontor und Markthaus auch mit Blender modellieren, kann ruhig detaillierter sein."

![Das Kontor der gelben Partei im Spiel](img/062-kontor.png)

## Ergebnis

Beide Gebäude sind Netze aus Blender, gebaut wie Karren, Einwohner und Schoner ([Devlog 060](060-modelle-aus-blender.md),
[061](061-schoner-aus-blender.md)) — diesmal deutlich feiner:

| | Dreiecke (vorher) | Was dazukam | Bewegt sich |
|---|---|---|---|
| **Kontor** (3×3) | 4536 (≈ 200) | Lagerhaus aus Stein mit Sockel, Gurt- und Traufgesims, Eckquadern; Walmdach in Parteifarbe mit zwei Gauben, First und Schornsteinen; Tor mit Gewände und Schlussstein, Wappenschild in Parteifarbe, Laternen; Fenster mit Sprossen, Sohlbank, Sturz und Läden auf allen Seiten; Ladeluke mit Kranbalken; Hof mit Pflaster, Mauer und Torpfosten; Schuppen mit Fässern und Säcken; Kisten, Fässer, Handkarren | Flagge (zwei Glieder), zwei Banner an den Torpfosten, **Ladekran** schwenkt, die Last pendelt nach |
| **Markthaus** (2×2) | 4082 (≈ 150) | Fachwerkhaus: Erdgeschoss mit offenem **Laubengang** auf Pfosten mit Kopfbändern, darin eine Theke mit Waren; vorkragendes Obergeschoss mit Balkenköpfen, Streben und Fenstern mit Läden; Satteldach mit Zwerchhaus, Schornstein; drei **Marktstände** (Obst, Stoffballen, Töpfe) | Wimpel, Wirtshausschild am Ausleger, Markisen in Parteifarbe |

Beide laufen mit `drive: time` (Kontor 8 s, Markthaus 6 s je Umlauf).

![Kontor in Blender](img/062-blender-kontor.png)
![Markthaus in Blender](img/062-blender-markthaus.png)

## Neu: Bauskripte im Repo

Die Modelle von Karren, Einwohner und Schoner entstanden aus Code, der nur über das MCP lief — die `.blend` ist dort
die einzige Quelle. Für die beiden Gebäude liegt der Code jetzt im Repo:

- `tools/blender/build_kontor.py`, `tools/blender/build_markthaus.py` bauen das Modell in der geöffneten `.blend` neu
  (alte Sammlung `modell` wird geleert, Maße und Materialien stehen oben in der Datei).
- `tools/blender/modelkit.py` kann dafür zusätzlich Satteldächer (`gable`) und schräge Balken (`beam`).

Ein Lauf ist `exec(open("tools/blender/build_kontor.py").read(), {"__name__": "build"})` in Blender, danach
`export_glb.py`. Wer die Gebäude von Hand in Blender weiterbearbeitet, verlässt diesen Weg — dann ist wieder die
`.blend` die Quelle.

**Gebäude-Konvention in Blender:** Footprint bei x ∈ [0, W], y ∈ [−H, 0], die Vorderseite zeigt nach −y (Blenders
Vorderansicht). Der Export macht daraus Spiel-z = −y — das Tor zeigt im Spiel nach +z wie bei allen Gebäuden.
1 Tile = 5 m: das Kontor ist 15 × 15 m, das Markthaus 10 × 10 m.

## Texturen und Farben

In `models.json` ordnet `colors` den Blender-Materialien die Texturen des Spiels zu: Mauern und Sockel `stone`,
Putz `plaster`, Dächer `shingles`, Schornsteine `brick`, Hof `terrain:road`, Tor und Holz `planks`, Markisen und
Flaggen `cloth`. Das Kontordach ist `party_dark` wie vorher.

## Stolperstein

- **Der Kran schwenkte aus dem Footprint.** Der Test „models: … deckt alle Gebäude" prüft die Hüllbox über den ganzen
  Umlauf: bei ±28° ragte die pendelnde Last 0,15 m über den Rand. Jetzt ±20°.
- **Streben als Treppe.** Der erste Versuch setzte schräge Fachwerkstreben aus kurzen Quadern zusammen — sie sahen
  aus wie Stufen. Jetzt ist jede Strebe ein schräger Balken (Loft zwischen zwei Querschnitten in der Wandebene).

## Geprüft

- 311 Testfälle grün (keine neuen: die bestehenden prüfen Footprint, Höhe, Textur und dass die Datei ohne Warnung lädt).
- Im Spiel gesehen: Kontor und Markthaus der gelben Partei in der Demo, mit Schatten und Parteifarben.

![Das Markthaus mit seinen drei Ständen](img/062-markthaus.png)

## Offen

- **Dreiecke:** die beiden sind jetzt die teuersten Modelle (Kontor 4536, Markthaus 4082 Dreiecke). Gezeichnet wird
  instanziert; für eine große Stadt mit vielen Markthäusern ist es nicht gemessen. Eine gröbere Stufe für die Ferne
  gibt es nicht.
- Die Bewegung habe ich nur in den Probebildern aus Blender (drei Bilder des Umlaufs) gesehen, im Spiel als Standbild.
- Das Hof-Tor des Kontors zeigt nach +z — wohin die Straße führt, weiß das Modell nicht.
- Windows/MSVC weiter nicht gebaut (an C++ hat sich in diesem Schritt nichts geändert).
