# 078 — Messbasis für die Warenketten

2026-12-17 · Schritt 0.1 aus [plan-warenketten.md](../plan-warenketten.md)

Bevor sich an Waren und Bedürfnissen etwas ändert, stehen hier die Zahlen von heute. Jede Etappe wird dagegen gemessen.
Im Spiel ändert dieser Schritt nichts.

## Was entstand

- **`tools/measure-ai.py`** lässt die KI auf 96 erzeugten Karten (Seeds 1000–1095) je 90 Minuten siedeln, für alle drei
  Schwierigkeiten: auf der kleinen Karte mit kalter und mit warmer Startinsel, dazu 24 Seeds auf 512². Das dauert
  insgesamt gut eine Minute.
  - `--out datei.json` misst, `--show datei.json` zeigt die Tabellen, `--compare alt.json neu.json` vergleicht zwei
    Messungen gepaart je Seed, mit Standardfehler.
- **`docs/messungen/0-basis.json`**: das Ergebnis von heute, ein Lauf je Zeile.
- **`sim_headless --walkers`**: wie viel ihrer Zeit die Einwohner unterwegs sind, je Haus über die letzten 10 Minuten.

Zwei Messungen hintereinander ergeben in allen 648 Läufen denselben `worldHash`. Unterschiede kommen also vom Code und
nicht vom Zufall.

## Messwerte

| Karte | KI | Einwohner 30 / 60 / 90 min | Pioniere / Siedler / Bürger | Gold nach 90 min | erste Siedler | erste Bürger |
|---|---|---|---|---|---|---|
| 160² | leicht | 150 / 256 / 271 (±13) | 32 / 239 / 0 | 46 767 | 18 min (93 %) | nie |
| 160² | normal | 220 / 467 / 456 (±19) | 38 / 206 / 211 | 87 448 | 20 min (93 %) | 52 min (93 %) |
| 160² | schwer | 196 / 404 / 384 (±18) | 42 / 159 / 183 | 75 929 | 22 min (89 %) | 52 min (85 %) |
| 160² warm | leicht | 181 / 222 / 220 (±11) | 220 / 0 / 0 | 33 204 | nie | nie |
| 160² warm | normal | 272 / 337 / 320 (±8) | 187 / 133 / 0 | 51 407 | 37 min (100 %) | nie |
| 160² warm | schwer | 272 / 322 / 312 (±8) | 179 / 133 / 0 | 50 962 | 36 min (100 %) | nie |
| 512² | leicht | 149 / 287 / 274 (±33) | 58 / 217 / 0 | 48 714 | 18 min (87 %) | nie |
| 512² | normal | 222 / 500 / 527 (±40) | 122 / 294 / 111 | 84 151 | 20 min (91 %) | 68 min (66 %) |
| 512² | schwer | 204 / 368 / 387 (±49) | 81 / 186 / 120 | 69 542 | 20 min (70 %) | 66 min (66 %) |

In Klammern bei Siedlern und Bürgern: Anteil der Läufe, die so weit kommen; die Minute ist der Median davon.

**Wege der Einwohner** auf 160², kalte Startinsel, Stufe normal: Pioniere sind 12 % der Zeit unterwegs, Siedler 30 %,
Bürger 33 %. Das am stärksten belastete Haus einer Stadt liegt bei Siedlern im Mittel bei 66 %, bei Bürgern bei 60 %.

**Tickzeit** (Demo plus KI, 60 Minuten): 13,9 µs auf 160², 21,6 µs auf 512². Teuerster Tick 3,1 und 10,3 ms.

## Was dabei auffiel

1. **Die Wege werden eng.** Ein volles Bürgerhaus verbraucht heute 2,0 Waren je Minute, nach Etappe 4 sind es 3,8 und mit
   Tabak und Alkohol 5,0. Rechnet man die 33 % einfach hoch, sind es 63 % und 82 % im Mittel; die entfernten Häuser kämen
   nicht mehr nach. Die Hochrechnung ist grob. Entschieden ist danach: je 10 Einwohner bekommt ein Haus
   einen Träger mehr (Schritt 2.4).
2. **„Schwer“ ist schwächer als „normal“:** 72 ± 22 Einwohner weniger nach 90 Minuten (160², gepaart). Nimmt man nur die
   Karten, auf denen beide zu Siedlern kommen, sind es noch 55 ± 21. Das war schon vor den neuen Ketten so.
3. **6 bis 10 von 96 Läufen bleiben bei Pionieren stehen** (160²; auf 512² 2 bis 7 von 24). In den drei Läufen, die ich
   angesehen habe, liegen Wolle, Holz, Werkzeug und Geld bereit, aber die KI setzt das nächste Gebäude nicht mehr: in zwei
   davon die Weberei, im dritten ein Haus. Ein Teil der Erklärung ist der Startplatz. Im Baugebiet dieser sechs Kontore
   (Stufe normal) liegen im Mittel 106 Bergkacheln und 204 offene, bei den übrigen 90 sind es 32 und 274. Das Kontor kommt
   an den Küstenpunkt, der der Inselmitte am nächsten liegt, das Bauland zählt nicht. Es ist aber nicht die ganze
   Erklärung: ein Lauf hängt trotz 287 offener Kacheln, und andere kommen mit 132 auf 620 Einwohner.
4. **Auf warmen Inseln kommt die KI nie zu Bürgern,** obwohl Tabak und Alkohol dort wachsen.

Nichts davon ist hier behoben. Die Punkte stehen bei den Schritten im Plan, die sie betreffen.
