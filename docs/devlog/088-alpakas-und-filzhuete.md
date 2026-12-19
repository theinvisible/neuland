# 088 — Alpakafarm und Hutmacher

2026-12-19 · Schritt 2.3 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Filzhüte als Ware der Siedler. Ab der neuen Einwohnerregel (2.4) heben sie die Grenze eines Siedlerhauses um 2.
Bis dahin braucht sie niemand: Sie werden hergestellt und gelagert.

**Entschieden (2026-12-19):** Filzhüte werden aus **Alpakawolle** gemacht. Die Alpakafarm ist ein eigener Hof mit eigenen
Weiden und geht auf jeder Insel, ohne Fruchtbarkeit.

Geplant war Schafwolle, die sich Weber und Hutmacher teilen. Beim Planen zeigte sich ein Haken in der Logistik. An derselben
Schaffarm lädt der Karren, dessen Prüftakt zuerst kommt: Leerlaufende Karren suchen alle 10 Takte, je Karren versetzt. Die
Farm liefert in festem Takt (185), also kann das jedes Mal derselbe Karren sein. Bei knapper Wolle wäre ein Betrieb ganz leer
ausgegangen. Steht der Hutmacher außer Reichweite der Farm, wäre es noch schlimmer: Der Kontorkarren lässt die Farm in Ruhe,
solange der Weber sie erreicht. So wäre nichts ins Lager gekommen. Mit eigener Wolle stellt sich die Frage nicht. Als
Stolperstelle 13 steht sie im Bauplan, denn mehrere Mühlen an denselben Getreidefarmen haben dasselbe Muster.

## Was entstand

| | |
|---|---|
| Alpakafarm | `farm_alpaca`, 2×2, Rohstoff, 1 Alpakawolle je 185 Takte (3,2 je Minute) bei 12 Weiden im Radius 3; 100 Gold, 4 Holz, Unterhalt 5 |
| Alpakaweide | `alpaca_pasture`, 1×1, Feld nur für die Alpakafarm (`for`), 5 Gold |
| Hutmacher | `hatter`, 2×2, Verarbeitung, 1 Alpakawolle → 1 Filzhut je 185 Takte; eine Farm reicht für einen Hutmacher, er für 270 Einwohner. 130 Gold, 6 Holz, 4 Ziegel, Unterhalt 7, kein Werkzeug |
| Freischaltung | alle drei ab 50 Einwohnern der Stufe 2. Die Weide ist mitgesperrt, damit das Baumenü sie nicht vor der Farm anbietet |
| Waren | `alpaca_wool` „Alpakawolle“ (14 Gold) und `felt_hat` „Filzhüte“ (30 Gold), am Ende von `goods.json` |
| Ton | Farm in der Gruppe der Schaffarm, Hutmacher in der des Webers |

Die Ziegel stehen in den Kosten, weil bei 50 Siedlern auch die Werkzeugkette frei wird, und die kostet schon Ziegel.

**Modelle:**
- **Alpakafarm** (`build_farm_alpaca.py`, 1254 Dreiecke): Steinhütte mit Strohdach, Pferch mit drei Alpakas, Futterraufe,
  Trog, Wollsäcke, ein Scherbock mit Vlies, Heu. Dahinter der Hirte im Poncho in Parteifarbe, mit Filzhut und Stab.
  - `grasen`: das braune Alpaka und das Junge senken abwechselnd den Hals.
  - `spiel`: das helle Alpaka legt den Kopf zurück und spuckt den Hirten an. Der duckt sich, die Spucke fliegt über ihn
    hinweg, er schüttelt den Kopf.
- **Alpakaweide** (`build_field.py`, `KIND=alpaca`, 412 Dreiecke): Zaun, zwei Alpakas. Im `spiel` grast eines, das andere
  kniet sich hin, wälzt sich und steht wieder auf.
- **Hutmacher** (`build_hatter.py`, 1525 Dreiecke): Fachwerkwerkstatt, ein großer Hut am Eisenarm aus dem Giebel als
  Ladenschild, ein Brett mit fertigen Hüten neben der Tür, eine Werkbank mit Hutstöcken, ein Kupferkessel über dem Feuer und
  ein Korb mit Vlies.
  - `filzen` (Arbeit, 3 je Zyklus): Der Hutmacher drückt und walkt den Filz über den Hutstock, aus dem Kessel steigt Dampf.
  - `spiel`: Eine Böe hebt einen Hut vom Brett, er dreht eine Runde über dem Hof und fällt an seinen Platz zurück.

Die Funktion `alpaca()` steht wie `sheep()` gleich in Hof- und Feldskript.

## Stolpersteine

- **Ein Knoten darf sich nur in einem Clip bewegen.** Der Hutmacher sah im `spiel` dem Hut nach. Seine Arme hängen an ihm
  und bewegen sich in `filzen`. Der Lader meldete: „Knoten 'arme' bewegt sich in mehreren Clips — es gilt der erste“. Er
  arbeitet jetzt einfach weiter.
- **Das Ladenschild** hing zuerst über dem Brett mit den Hüten, und die Strebe stach oben aus dem großen Hut heraus. Jetzt
  hängt es am Giebel.
- **`wool` ist in `models.json` eine Farbe, keine Textur.** Die Vliese nehmen `cloth`.
- Der Test der Räucherei verlangte, dass nach ihr nur noch Dörfer kommen und Räucherfisch die letzte Ware ist. Jetzt prüft
  er, dass sie nach der Werkzeugkette und vor den Dörfern steht.

## Messwerte

| | |
|---|---|
| KI (648 Läufe gegen 2.1) | Einwohner, Gold und Abstiege bitgleich; die KI baut die neuen Gebäude nicht. Nur die Hashes sind neu, weil die Dörfer ihre Def-Nummern verschieben |
| Kette im Test | 15 Minuten: 48 Alpakawolle, 47 Filzhüte, 46 davon im Lager; keine Ware geht verloren |
| Tickzeit | wie in 087 nicht vergleichbar (Notebook im Akkubetrieb) |
| Tests | 380, davon 4 neu in `tests/test_felt_hats.cpp`; Release, Debug, `NEULAND_WERROR=ON` |
| Spielstand | unverändert **v14** |

Im Spiel: Bis 50 Siedler zeigt das Baumenü die drei gesperrt mit „0/50“, danach steht die Alpakafarm grün im Bauplatz.

## Offen

- Filzhüte haben bis 2.4 keinen Abnehmer.
- Die KI baut Alpakafarm, Weiden und Hutmacher erst ab 2.6.
