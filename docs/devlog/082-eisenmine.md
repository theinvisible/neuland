# 082 — Eisenmine

2026-12-17 · Schritt 1.3 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Eine Mine baut ein Eisenvorkommen am Berg ab, bis es leer ist.

## Ergebnis

Die Eisenmine ist ab 50 Siedlern baubar, kostet 200 Gold und 8 Holz (kein Werkzeug) und fördert alle 30 Sekunden ein Erz. Ein
Vorkommen mit 100 Erz reicht 50 Minuten. Das Erz kommt ins Lager, gebraucht wird es erst ab der Schmelzerei (1.5).

## Regeln

- **Bauplatz:** Die Mine muss das Vorkommen mit einer Kante berühren, eine Ecke reicht nicht. Im Baumodus leuchten die
  Vorkommen, und ein Schild zeigt, wie viel noch da ist.
- **Verbrauch:** Jedes geförderte Erz fehlt danach im Boden. Abriss und Neubau ändern daran nichts. Beim Abriss geht nur
  verloren, was noch im Puffer der Mine liegt.
- **Eine Mine je Vorkommen:** eine zweite daneben lässt sich nicht bauen. Stehen trotzdem zwei da, gehört es der älteren.
- **Erschöpft** ist ein eigener Zustand, dazu erscheint einmal eine Meldung. Die Bauinfo rät zum Abriss, sonst kostet die Mine
  weiter Unterhalt.
- **Ausrichtung:** Die Mine dreht sich selbst mit dem Rücken zum Berg, die Drehknöpfe sind dabei aus. Das legt die Sim beim
  Setzen fest (`mineRot`), gilt also auch für die KI.

In den Defs ist das ein Feld: `"deposit": "iron_ore"`. Weitere Minen brauchen keinen Code.

## Modell

Aus Blender (`build_iron_mine.py`, 2042 Dreiecke): zerklüfteter Fels mit Holzstollen, Gleis, Erzhaufen, Grubenholz und
Blockhütte. Je gefördertem Erz rollt die Lore voll heraus, kippt auf den Haufen und rollt leer zurück. Ab und zu
flattert eine Fledermaus aus dem Stollen, dreht eine Runde und verschwindet wieder. Der Ton kommt vorerst vom Holzfäller.

## Messwerte

| | |
|---|---|
| KI gegen den Stand von 080 (648 Läufe) | in allen Spielwerten gleich, die KI baut noch keine Mine (kommt in 1.6) |
| Tick 160² / 512² | 14,3 / 22,2 µs (081: 14,1 / 21,7) |
| Probelauf mit zwei Minen, 3 Minuten | 10 Erz im Lager, 10 weniger im Boden |

## Stolpersteine

- **Vier gepinnte Hashes sind neu**, obwohl keine Mine steht: Die Dörfer hängen hinter den Gebäuden in der Def-Liste und rücken
  mit jedem neuen Gebäude um eine Nummer weiter. Gegenprobe: ohne die Verschiebung stimmten alle alten Werte. Das passiert bei
  jedem weiteren Gebäude wieder. Spielstände sind nicht betroffen, sie speichern Namen.
- **Schwarzes Loch im Fels:** Von hinten sah man durch eine Lücke auf die dunkle Auskleidung des Stollens. In Blender fiel das
  nicht auf, weil die Probebilder nur die Vorderseite zeigten. Im Spiel sieht man Minen oft von hinten.
