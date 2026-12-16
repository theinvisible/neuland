# 073 — Wiese mit Blumen

**Auftrag (2026-12-16):** „mach die wiese auch gleich schärfer bzw füge kleinere nette Details hinzu“.

## Ergebnis

- Die Wiese besteht aus einzelnen, scharfen Halmen statt aus weichem Rauschen.
- Über viele Kacheln hinweg wechselt die Farbe zwischen sonnigen und satten Flecken.
- Darauf wachsen Grasbüschel, Gänseblümchen, Butterblumen und Mohn, ab und zu steht ein Busch oder ein Stein. Im Wald gibt
  es Fliegenpilze und Steinpilze.

## Umsetzung

- **Textur:** neues Muster `meadow`, zwei Lagen Halme in alle Richtungen mit Schattenkante, 1,3 Tiles je Wiederholung. Die
  Farbflecken liegen in den Ecken des Geländenetzes (`baseColor`) und verdecken, dass sich die Textur wiederholt.
- **Aus Blender:** `tools/blender/build_meadow.py` baut Blumen, Büsche und Pilze (25 bis 34 Dreiecke). Grasbüschel und Steine
  sind die vom Wegrand (Devlog 072).
- **Verteilung:** `addMeadow` in `terrain3d.cpp` würfelt aus dem Hash der Kachel. Blumen stehen in Gruppen, und benachbarte
  Gruppen sind von derselben Art. Derselbe Ort sieht nach jedem Neubau gleich aus.
- **Nur auf freien Kacheln:** Sonst wüchse Gras durch Böden und Felder. Die Prüfsumme des Chunks sieht deshalb jetzt auch
  Gebäude auf Wiese und Wald. Bauen und Abreißen baut den Chunk neu, auch ohne Straße daneben.

## Messwerte

Linux, GCC Release, dieselbe KI-Stadt wie in Devlog 072:

| | Devlog 072 | jetzt |
|---|---|---|
| Dreiecke aller Chunks | 421.240 | 470.985 |
| Chunk bauen, Mittel / teuerster | 0,98 / 6,6 ms | 1,12 / 7,0 ms |
| Texturen beim Start erzeugen | 113 ms | 138 ms |

## Stolperstein

Aus der Ferne waren die Grasbüschel dunkle Punkte: Aufrechte Halme bekommen wenig Licht, und der Shader dunkelt alles in
Bodennähe ab. Sie werden beim Einbacken um ein Drittel aufgehellt.
