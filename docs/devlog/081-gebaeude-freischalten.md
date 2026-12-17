# 081 — Gebäude freischalten nach Einwohnern

2026-12-17 · Schritt 1.2 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Ketten sind erst ab einer bestimmten Zahl Einwohner baubar. Einmal freigeschaltet, bleiben sie es für immer.

## Ergebnis

Ein Gebäude kann in `buildings.json` eine Bedingung haben, in derselben Schreibweise wie die Ausbaustufen des Kontors:

```
"requires": { "tier": "settler", "residents": 50 }
```

Bis dahin ist es im Baumenü ausgegraut, mit dem Stand auf der Kachel („23/50“). Beim Freischalten erscheint „Neues Gebäude
baubar: …“. **Noch nutzt es kein Gebäude**, im Spiel ändert sich also nichts. Die Werkzeugkette bekommt ihre Bedingung mit
ihren Gebäuden (ab 1.3), Tuch, Brot, Tabak und Alkohol folgen in Etappe 2.

## Regeln

- **Gezählt wird wie beim Kontor:** alle Inseln zusammen, höhere Stufen zählen mit. Jede Partei zählt für sich.
- **Für immer:** Die Sim merkt sich je Partei und Stufe den Höchststand (`Player::peakResidents`), nicht „freigeschaltet ja/nein“.
  Ändert sich später eine Schwelle, stimmt die Freischaltung trotzdem.
- **Geprüft wird in der Sim** (`canPlaceDef`, vor allem anderen), also für Mensch und KI gleich.
- **Die KI übergeht Gesperrtes:** kein Fehlversuch, kein Sparen darauf, die nächste Bauregel ist dran.
- **Alte Spielstände (v13):** Höchststand = Einwohner beim Laden. Wer ein Gebäude schon hat, darf es weiter bauen. Das gilt bei
  jedem Laden, damit die Bedingungen aus Etappe 2 niemandem etwas wegnehmen. Nebenwirkung: Andere Ketten mit derselben oder einer
  niedrigeren Schwelle sind dann auch frei.

## Messwerte

| | |
|---|---|
| KI gegen den Stand von 080 (648 Läufe) | in allen Spielwerten gleich |
| Tick 160² / 512² | 14,1 / 21,7 µs (080: 14,1 / 22,0) |

Die gepinnten Hashes sind neu, weil der Höchststand mitgehasht wird. Gegenprobe: ohne ihn im Hash stimmten alle alten Werte.

## Stolpersteine

- **Ausgegraute Kacheln waren fast schwarz:** Bild abgedunkelt und noch eine dunkle Fläche darüber. Bisher gab es keine
  gesperrten Kacheln, deshalb fiel es nie auf.
- **Meldungen in der Kopfzeile** wurden nach 60 Bytes abgeschnitten, auch mitten in einem Umlaut. Jetzt gekürzt nach Breite. Die
  Freischaltung bleibt 8 statt 3 Sekunden stehen.
- **Sichtprüfung** mit zwei vorübergehend gesperrten Gebäuden (Tabakfarm, Steinmetz), danach zurückgesetzt.
