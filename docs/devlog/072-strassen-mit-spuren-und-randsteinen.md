# 072 — Straßen mit Fahrspuren und Randsteinen

**Auftrag (2026-12-16):** „der feldweg sieht irgendwie grafisch sehr blurry aus, könnte man das nicht schöner machen zb mit
blender bzw dann den steinweg auch gleich ansehen“.

## Ursache

Der Feldweg aus Devlog 071 bestand nur aus weichen Übergängen: eine Rausch-Textur ohne scharfe Details und ein Saum, der
über 0,13 Tile (65 cm) in die Wiese verlief. Neben den kantigen Modellen sah das unscharf aus.

## Ergebnis

- **Feldweg:** feste Kante, Erde mit Kieseln, zwei eingedrückte Fahrspuren und dazwischen ein bewachsener Streifen, der
  kommt und geht. Am Rand stehen Grasbüschel und Feldsteine; auf Sand gibt es kaum Gras, dafür mehr Steine.
- **Steinweg:** gewölbte Pflastersteine und eine Reihe behauener Randsteine.
- Die Vorschaubilder im Baumenü zeigen beides.

## Umsetzung

- **Aus Blender:** `tools/blender/build_roadside.py` baut Grasbüschel, Feldstein und Randstein in je drei Varianten (6 bis 16
  Dreiecke). Sie heißen in `models.json` `roadside:*` und werden wie die Bäume in den Chunk gebacken.
- **Randsteine:** `RoadDresser` fügt die Schnittkanten einer Kachel zu Linien zusammen und verteilt darauf eine ganze Zahl
  Steine. So geht die Reihe in der Nachbarkachel ohne Lücke weiter.
- **Fahrspuren:** Das Abstandsfeld kennt jetzt auch den Abstand zur Mittellinie. Dort wird die Fahrbahn noch einmal
  geschnitten: an beiden Rändern der Spur und an ihrem tiefsten Punkt. Der Abstand (0,69 m von der Mitte) ist der der
  Karrenräder, der Karren fährt also in seiner Spur.
- **Texturen:** neues Muster `gravel` und der Wert `relief`. Er gibt Steinen eine helle und eine dunkle Seite, passend zur
  Sonne. Das geht nur bei Flächen, die am Boden liegen.

## Messwerte

Linux, GCC Release, KI-Stadt nach 90 Minuten mit 355 Straßen-Tiles und Baum-Modellen:

| | ohne Straßen | jetzt |
|---|---|---|
| Dreiecke aller Chunks | 275.120 | 421.240 |
| Chunk bauen, Mittel / teuerster | 0,32 / 0,9 ms | 0,98 / 6,6 ms |

Der teuerste Chunk kostet knapp das Doppelte von Devlog 071 (3,5 ms, dort ohne Baum-Modelle gemessen). Er fällt nur an,
wenn in einem dicht bebauten Chunk gebaut oder abgerissen wird. Der Aufwand verteilt sich, einen einzelnen Brocken gibt es nicht.

## Stolpersteine

- **Randsteine unsichtbar:** Sie standen auf dem Boden, die Fahrbahn liegt aber 0,03 Tile darüber. Jetzt stehen sie auf
  Fahrbahnhöhe und haben einen tiefen Fuß.
- **Eckige Spuren an Abzweigungen:** Das scharfe Minimum zweier Mittellinien gibt einen rechten Winkel. Für die Spuren wird
  mit großem Radius verschmolzen, dann biegen sie ab, wie Räder es tun.
- **Texturen in 512² statt 256²** hätten den Start um 0,33 s verlängert. Stattdessen wiederholen sich Kies und Pflaster
  schon nach 0,75 Tile.
