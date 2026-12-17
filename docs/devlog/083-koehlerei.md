# 083 — Köhlerei

2026-12-17 · Schritt 1.4 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Eine Köhlerei macht Kohle und braucht dafür Wald in der Nähe.

## Ergebnis

Die Köhlerei ist ab 50 Siedlern baubar, kostet 120 Gold und 6 Holz (kein Werkzeug) und liefert alle 24 Sekunden eine Kohle,
wenn mindestens 20 Waldkacheln im Umkreis von 3 liegen. Weniger Wald heißt weniger Tempo. Gebraucht wird die Kohle ab der
Schmelzerei (1.5), später auch in der Brennerei.

## Regeln

- **Nur Daten, kein neuer Code in der Sim:** Wald zählen, Wald pflanzen im Umkreis und das Effizienz-Schild galten schon für jedes
  Gebäude mit Wald als Rohstoff.
- **Geteilter Wald** (gilt nicht mehr, siehe Nachtrag)**:** Holzfäller und Köhlerei leben von denselben Bäumen, ohne sich etwas wegzunehmen. Zwei Köhlereien
  konkurrieren dagegen, die ältere nimmt zuerst.
- **Kein Holz als Zutat.** Der Wald bleibt stehen wie beim Holzfäller.

## Modell

Aus Blender (`build_charcoal_burner.py`, 2640 Dreiecke): ein Erdmeiler mit Grasflicken, glimmenden Luftlöchern und offener
Vorderseite, dazu die kegelförmige Köhlerhütte, Holzstapel, Kohlehaufen, Körbe und Säcke. Beim Arbeiten stochert der Köhler im
Meiler und dünner Rauch steigt auf. Ab und zu holt der Meiler Luft und hustet dreimal dicke Wolken, der Deckel hüpft dabei.
Der Ton ist das Holzfeuer der Bäckerei.

## Messwerte

| | |
|---|---|
| KI gegen den Stand von 080 (648 Läufe) | in allen Spielwerten gleich, die KI baut noch keine Köhlerei (kommt in 1.6) |
| Tick 160² / 512² | 14,2 / 22,2 µs (082: 14,3 / 22,2) |

## Stolpersteine

- **Stehender Rauch:** Die Arbeits-Animation hält an, sobald nicht gearbeitet wird. Bei vollem Puffer steht sie immer am Anfang des
  Umlaufs, deshalb ist dort kein Rauch in der Luft. Bei einer unterbrochenen Straße kann ein Wölkchen hängen bleiben.
- **Vier gepinnte Hashes** sind wieder neu, aus demselben Grund wie in [082](082-eisenmine.md). Gegenprobe gemacht.

## Nachtrag

Noch am selben Tag geändert: Ein Baum versorgt nur noch einen Betrieb, Holzfäller und Köhlerei konkurrieren um den Wald.
Siehe [Devlog 084](084-schmelzerei-und-werkzeugschmiede.md).
