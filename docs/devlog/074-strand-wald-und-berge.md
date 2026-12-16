# 074 — Strand, Wald und Berge

**Auftrag (2026-12-16):** „mach strand, waldboden und berge auch gleich schärfer und füge nette details hinzu“.

## Ergebnis

- **Strand:** Sand mit Windrippeln und einzelnen Körnern. Darauf liegen Jakobsmuscheln, Seesterne, Schneckenhäuser,
  Treibholz und Steine, stellenweise wächst Dünengras.
- **Wald:** Boden aus Laub und Moos im Wechsel, dazu Farn, umgestürzte Stämme (auch bemoost), Baumstümpfe und die Pilze aus
  Devlog 073.
- **Berge:** gebrochener Fels mit Rissen, Felszacken und Geröll an den Hängen. Die Gipfel tragen eine Schneekappe mit
  scharfer, gezackter Kante statt eines Verlaufs.

## Umsetzung

- **Texturen:** neue Muster `sand` und `rock`. Der Waldboden nimmt `meadow` mit kurzen, breiten Halmen, die wie Laub wirken.
- **Aus Blender:** `tools/blender/build_nature.py` baut 13 Modelle mit 10 bis 44 Dreiecken. Das Dünengras sind die
  Grasbüschel vom Wegrand in Strohfarben.
- **Verteilung:** `addMeadow` ist jetzt `addNature` und kennt alle vier Böden. Jede Art hat ihren eigenen Bereich von
  Zufallszahlen. Wer eine Dichte ändert, verschiebt damit nicht den Rest.
- **Schneekante:** Die vier Flächen eines Gipfels werden an der Schneegrenze zerschnitten. Sie liegt über allen Kachelecken,
  schneidet also nur Kanten im Inneren der Kachel, und kein Nachbar muss davon wissen. Die Form des Bergs bleibt gleich.
  Bergkacheln direkt an der Küste haben das feine Netz und behalten den Verlauf.

## Messwerte

Linux, GCC Release, dieselbe KI-Stadt wie in Devlog 072 und 073:

| | Devlog 073 | jetzt |
|---|---|---|
| Dreiecke aller Chunks | 470.985 | 497.578 |
| Chunk bauen, Mittel / teuerster | 1,12 / 7,0 ms | 1,17 / 7,3 ms |
| Texturen beim Start erzeugen | 138 ms | 174 ms |
