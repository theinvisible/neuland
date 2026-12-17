# 079 — Größerer Hausvorrat

2026-12-17 · Schritt 0.2 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Häuser sollen mehr als drei Waren führen können, „gleich modular, dass er immer leicht erhöht werden kann“.

## Ergebnis

Ein Haus hat jetzt **12 Plätze** für Waren statt 3. Im Spiel ändert sich nichts, es gibt ja noch nicht mehr Waren. Damit ist
Etappe 0 fertig.

**Mehr Plätze:** `kMaxNeeds` in `src/sim/world.h` erhöhen, sonst nichts. Ausprobiert mit 20: derselbe `worldHash`, und ein
Spielstand mit 12 Plätzen lädt und läuft bitgleich weiter.

## Umsetzung

- **Getrennt:** Bisher lagen der Vorrat eines Hauses und die Zutaten eines Betriebs im selben Feld (`Building::inStock`, drei
  Plätze). Häuser haben jetzt `needStock`, Betriebe behalten `inStock`. Nur so kann ein Haus mehr Plätze bekommen, ohne dass
  jeder Betrieb mehr Zutaten erlaubt.
- **Feste Größe statt Liste je Haus:** Die Welt wird bei jedem Tick für die Anzeige kopiert. Eine Liste je Haus hieße dabei
  hunderte Speicheranforderungen.
- **Spielstand v11** schreibt nur die Plätze bis zum letzten benutzten. Deshalb braucht eine größere Zahl kein neues Format.
  Ein Stand mit mehr benutzten Plätzen, als das Programm kennt, wird abgelehnt.
- **`worldHash`** zählt die ersten drei Plätze wie früher und jeden weiteren nur, wenn er benutzt ist. Deshalb blieben alle
  Referenzwerte der Tests gleich, und ein v10-Stand hat nach dem Umzug denselben Hash.

## Messwerte

| | vorher | nachher |
|---|---|---|
| KI-Läufe mit gleichem `worldHash` | – | 648 von 648 |
| Tick, 160² / 512² | 13,9 / 21,6 µs | 14,1 / 22,0 µs |
| `sizeof(Building)` | 72 Byte | 132 Byte |

Die Weltkopie für die Anzeige kostet auf 512² mit 606 Gebäuden rund 118 µs, egal ob mit 3, 12 oder 24 Plätzen.

Geladen wurden echte Stände der Formate v5 bis v10, darunter einer aus dem Release 0.1.0.

## Stolperstein

Fünf Tests bauen alte Spielstände aus dem heutigen Dokument nach und änderten dafür nur die Versionsnummer. Mit v11 reichte das
nicht mehr. `buildingsAsV10` in `test_common.h` stellt jetzt die alte Form der Gebäude her.
