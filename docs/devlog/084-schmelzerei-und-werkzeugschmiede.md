# 084 — Schmelzerei und Werkzeugschmiede

2026-12-17 · Schritt 1.5 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Aus Eisenerz und Kohle werden Eisenbarren, aus Eisenbarren Werkzeug. Dazu kam unterwegs: Bäume, die ein Holzfäller
nutzt, kann die Köhlerei nicht verwenden, und umgekehrt.

## Ergebnis

**Werkzeug ist jetzt herstellbar.** Bisher gab es nur die 20 Stück vom Start. Alle vier Gebäude der Kette sind ab 50 Siedlern frei
und kosten selbst kein Werkzeug.

| | Zutaten | Ergebnis | Dauer | Kosten | Unterhalt |
|---|---|---|---|---|---|
| Schmelzerei | 1 Eisenerz, 1 Kohle | 1 Eisenbarren | 30 s | 180 Gold, 6 Holz, 8 Ziegel | 8 |
| Werkzeugschmiede | 1 Eisenbarren | 1 Werkzeug | 30 s | 160 Gold, 8 Holz, 4 Ziegel | 8 |

Eine Mine, eine Köhlerei, eine Schmelzerei und eine Schmiede ergeben 2 Werkzeuge je Minute, ein Vorkommen also 100 Stück.

## Ein Baum, ein Betrieb

Eine Kachel zählte bisher je Gebäudeart einmal. Jetzt versorgt sie genau einen Betrieb, egal was er daraus macht. Wer zuerst
gebaut hat, nimmt zuerst, und jeder nur so viel, wie er braucht. Holzfäller und Köhlerei brauchen zusammen also 40 Waldkacheln.
Das Schild beim Bauen rechnet schon damit, die Bauinfo zeigt, wie viele Kacheln älteren Betrieben gehören. Für alle anderen
Gebäude ändert sich nichts, weil sie keine Kacheln gemeinsam nutzen.

## Prüfungen aus dem Plan

- **Nichts geht verloren:** Im Test wird aus 12 Erz im Berg genau 12 Werkzeug, und in jedem Tick stimmt die Summe.
- **Über zwei Inseln:** Erz und Kohle fahren per Schiff, die Werkzeuge entstehen auf der anderen Insel (Test).
- **Zu leicht reich durch Verkauf ans Dorf?** Nein. Ein Dorf nimmt erst 40 Stück, danach 1 je Minute, für je 20 Gold. Die Kette
  kostet 27 Gold Unterhalt je Minute. Es lohnt sich für den eigenen Bedarf.

## Modelle

Beide aus Blender, gemeinsame Bausteine in `tools/blender/workshopkit.py`.

- **Schmelzerei** (1760 Dreiecke): Schachtofen mit Beschickungsbühne und Blasebalg. Am Ende jedes Barrens läuft glühendes Eisen durch
  die Rinne in die Form. Zum Spaß bläst der Ofen Rauchringe.
- **Werkzeugschmiede** (1705): offene Schmiede, davor der Schmied am Amboss, Funken fliegen bei jedem Schlag. Ab und zu hüpft ein
  Nagel vom Amboss, schaut sich im Hof um und hüpft zurück.

Als Ton läuft in der Schmelzerei das Feuer der Bäckerei, in der Schmiede vorerst der Holzfäller. Ein eigener Hammerklang fehlt.

## Messwerte

| | |
|---|---|
| KI gegen den Stand von 080 (648 Läufe) | in allen Spielwerten gleich, die KI baut die Kette noch nicht (kommt in 1.6) |
| Tick 160² / 512² | 14,1 / 21,9 µs (083: 14,2 / 22,2) |

Vier gepinnte Hashes sind neu, aus demselben Grund wie in [082](082-eisenmine.md). Gegenprobe gemacht.
