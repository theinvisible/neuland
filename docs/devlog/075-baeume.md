# 075 — Neue Bäume

**Auftrag (2026-12-16):** „modelliere auch die bäume neu mit blender, auch mit netten details“.

## Ergebnis

| Schlüssel | Arten |
|---|---|
| `tree` (Nadelbäume) | Tanne mit Zapfen, schlanke Fichte, Kiefer mit rötlichem Stamm und totem Ast, junge Tanne |
| `tree:leaf` (Laubbäume) | Eiche mit Wurzeln und Ästen, Birke mit dunklen Flecken am Stamm, Apfelbaum mit Äpfeln (auch am Boden), Linde |
| `tree:rare` (etwa jeder siebzigste) | Blutbuche, toter Baum mit Höhlung und Baumpilzen |

Arten stehen in Beständen zusammen, dazwischen einzelne Ausreißer. Der Baum, den der Holzfäller fällt, ist jetzt auch eine
Tanne der neuen Form.

## Umsetzung

- **`tools/blender/treekit.py`:** Bausteine für beide Bauskripte. Eine Stufe eines Nadelbaums ist ein Stern aus hängenden
  Ästen, jeder Ast ein Grat aus einer hellen und einer dunklen Fläche. Eine Laubkrone besteht aus mehreren Ballen mit
  dunkler Unter- und heller Oberseite. Innenseiten fehlen, das Spiel zeichnet Flächen von beiden Seiten.
- **Bestände:** Zwei Rauschfelder entscheiden über Nadel- oder Laubwald und über die Art darin. Dazu kommt je Baum etwas
  Zufall aus dem Hash der Kachel.
- **Abstand:** Jeder Baum einer Kachel bekommt einen eigenen Sektor um die Mitte. Vorher konnten zwei Bäume ineinander
  stehen.

## Messwerte

Linux, GCC Release:

| | Devlog 074 | jetzt |
|---|---|---|
| Dreiecke je Baum | höchstens 70 | 46 bis 158 |
| Dreiecke aller Chunks, KI-Stadt auf 160² | 497.578 | 641.346 |
| Chunk bauen, Mittel / teuerster | 1,17 / 7,3 ms | 1,27 / 7,7 ms |

Auf der 512er-Karte sind es 2,36 Millionen Dreiecke in allen Chunks zusammen, gezeichnet wird davon nur der sichtbare Teil.
Das Spiel läuft auf einer RTX 5070 Laptop bei 1600×900 ohne VSync mit rund 1290 fps. Schwächere Grafik ist nicht gemessen.
