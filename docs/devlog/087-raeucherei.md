# 087 — Räucherei

2026-12-19 · Schritt 2.2 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Fisch und Holz werden zu Räucherfisch. Ab der neuen Einwohnerregel (2.4) ist Räucherfisch die Aufstiegsware
der Pioniere. Bis dahin braucht ihn niemand: Er wird hergestellt und gelagert.

**Entschieden (2026-12-19):** Die Häuser haben **keinen Vorrang** vor der Räucherei. Wer Fisch für beides will, fängt genug
Überschuss. Eine Reserve im Lager oder eine Sperre für Verarbeiter gibt es nicht.

## Was entstand

| | |
|---|---|
| Gebäude | `smokehouse` „Räucherei“, 2×2, Verarbeitung, steht frei (nicht an der Küste) |
| Rezept | 1 Fisch + 1 Holz → 2 Räucherfisch je 480 Takte (48 s), also 2,5 je Minute: genug für 125 Einwohner nach der Tabelle im Bauplan |
| Kosten | 100 Gold, 6 Holz, Unterhalt 6. Kein Werkzeug, keine Ziegel: Bei 50 Einwohnern hat man selten einen Steinmetz |
| Freischaltung | ab 50 Einwohnern der Stufe 1 (`requires` aus 081) |
| Ware | `smoked_fish` „Räucherfisch“, 24 Gold, am Ende von `goods.json`; Symbol: ein goldbrauner Fisch an der Stange |
| Ton | knisterndes Feuer, dieselbe Gruppe wie Bäckerei, Köhlerei und Schmelzerei |

**Modell** (`tools/blender/build_smokehouse.py`, rund 3000 Dreiecke):
- dunkles Blockhaus mit Schindeldach
- Räucherkammer aus Lehm mit glühender Luke und rußigem Schornstein
- Gestell mit zwei Stangen voll goldener Fische
- Buchenholzstapel mit Hackklotz, Körbe mit frischem Fisch an der Tür
- der Räucherer mit einer Stange Fisch

Die Clips:
- `raeuchern` (Arbeit, 8 je Zyklus): Rauch steigt aus dem Schornstein und quillt aus den Dachschlitzen, der Räucherer hebt
  seine Stange zur Luke.
- `spiel`: Eine Möwe gleitet über dem Hof herein, landet auf dem Gestell, zerrt an einem Fisch und fliegt mit ihm über das
  Dach davon. Später hängt der Fisch wieder da.

## Fisch für Häuser und Räucherei

Verarbeiter holen ihre Zutaten direkt beim Erzeuger. Kontorkarren lassen einen Erzeuger in Ruhe, solange ein Verarbeiter
ihn erreicht, **außer sein Puffer ist voll** (`consumerReachable`). Bei der Fischerei sind das 8 Fische. Was die Räucherei
nicht braucht, kommt so trotzdem ins Lager.

Im Test mit vier Pionierhäusern (8 Fisch je Minute), einer Räucherei (1,25) und Fischereien zu je 5:
- **drei Fischereien (15):** Die Häuser bleiben satt, kurze Lücken summieren sich auf gut 1 % der Zeit. Die Räucherei
  schafft 17 von 18 möglichen Zyklen.
- **zwei Fischereien (10):** Rechnerisch reicht es, aber den Häusern fehlt ein Drittel der Zeit kurz Fisch. Der Überschuss
  muss also deutlich sein. Das gilt auch für die KI (2.6).

## Stolpersteine

- **Die Möwe flog über den Bauplatz hinaus.** Ein Modell darf über seine ganze Animation nicht über den Footprint ragen,
  sonst schneidet das Gelände es ab (Test). Jetzt taucht sie hoch über dem Hof auf und verschwindet über dem Hausdach.
- **Die Testwelt war zu eng für den Test:** Ihre Kontorkarren trugen 2 statt 4, ihr Holzfäller schlug 10 Holz je Minute.
  Die zwei Karren fuhren nur noch Holz, und die Häuser hungerten aus Logistikgründen. Der Test nimmt jetzt die echten Werte.
- Ein Haus am Rand des Kontorradius galt als nicht angebunden und zog aus. Das hatte mit dem Fisch nichts zu tun.

## Messwerte

| | |
|---|---|
| KI (648 Läufe gegen 2.1) | Einwohner, Gold und Abstiege bitgleich. Nur die Hashes sind neu, weil die Dörfer ihre Def-Nummern verschieben |
| Tickzeit | heute nicht vergleichbar: Das Notebook lief auf Akku und drosselt (dasselbe Binary mit den Defs von 2.1 war genauso langsam) |
| Tests | 376, davon 4 neu in `tests/test_smokehouse.cpp`; Release, Debug, `NEULAND_WERROR=ON` |
| Spielstand | unverändert **v14** |

## Offen

- Räucherfisch hat bis 2.4 keinen Abnehmer.
- Die KI baut die Räucherei erst ab 2.6.
