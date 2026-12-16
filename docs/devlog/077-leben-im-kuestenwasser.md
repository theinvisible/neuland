# 077 — Leben im Küstenwasser

**Auftrag (2026-12-16):** „als nächstes soll das küstenwasser etwas verschönert werden, also korallen, wasserpfalnzen, muscheln usw“.

## Ergebnis

- **Klares Flachwasser:** Es ist türkis statt graublau, und man sieht bis auf den Grund. Dort wandern Lichtnetze der Sonne.
- **Riffe und Wiesen wechseln sich ab,** jeweils viele Kacheln breit. Dazwischen liegt Sand.

| Ort | Was dort steht |
|---|---|
| Riff | Geweih-, Hirn-, Tisch- und Fächerkorallen, Röhrenschwämme, bewachsene Steine, Seeigel |
| Wiese | Seegras in zwei Grüntönen |
| Sand | Muscheln, Seesterne, Riesenmuscheln mit blauem oder violettem Mantel |
| Abhang zur Tiefsee | Tang und Rotalgen |
| Fluss | wenig Seegras, ein paar Steine |

- **Bewegung:** Tang und Seegras wiegen sich in der Strömung.

## Umsetzung

- **`tools/blender/build_reef.py`** baut zwölf Netze. Die neun Korallen im Spiel sind fünf Formen in mehreren Farben
  (`reef:coral` in `models.json`). Ihre Reihenfolge zählt: Nachbarn in der Liste wachsen nebeneinander.
- **`addReef` in `terrain3d.cpp`:** Zwei Rauschfelder entscheiden über Riff, Wiese oder Sand. Korallen stehen je Kachel als
  Gruppe um einen Punkt. Was an die Oberfläche stoßen würde, wird verkleinert.
- **Strömung:** `gfx::matSway` legt die Höhe über dem Fuß in ein freies Byte des Materials. `mesh.vert` verschiebt den Punkt
  danach, der Fuß bleibt stehen. Der Shader bekommt dafür die Zeit, auch für die Schattenkarte.
- **`mesh.frag`:** Wasser schluckt zuerst Rot. Die Kurve zur Tiefenfarbe beginnt flach und wird dann steil, deshalb ist das
  Flache klar und die Tiefsee so dunkel wie vorher.

## Stolpersteine

- Im alten Wasser hätte man keine Koralle gesehen: Bei 1,5 m Tiefe blieb nur ein Viertel der Farbe des Grundes.
- Unter Wasser kippte der Shader jede Normale nach oben, damit der Meeresboden ruhig aussieht. Modelle verloren dadurch ihre
  Form. Das gilt jetzt nur noch für den Boden selbst.
- Korallen wirkten zuerst braun und dunkel. Unter Wasser bekommen Modelle mehr Streulicht und behalten mehr Rot als der Sand.

## Messwerte

Linux, GCC Release, frisch erzeugte Karte ohne Bebauung:

| | ohne Riff | mit Riff |
|---|---|---|
| Dreiecke aller Chunks, 160² / 512² | 723.029 / 2.773.103 | 857.175 / 3.221.727 |
| Chunk bauen, Mittel 160² / 512² | 1,19 / 0,48 ms | 1,25 / 0,51 ms |
| teuerster Chunk 160² / 512² | 7,0 / 8,8 ms | 7,0 / 8,8 ms |

Bildrate und schwächere Grafik sind nicht gemessen. Die Simulation ist unverändert.
