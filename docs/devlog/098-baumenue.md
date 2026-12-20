# 098 — Baumenü für viele Gebäude

2026-12-20 · Schritt 3.8 aus [plan-warenketten.md](../plan-warenketten.md)

**Auftrag:** Mit den Ketten aus Etappe 1 bis 3 hat das Baumenü 34 Einträge, mit Etappe 4 werden es 39. Bisher standen alle
untereinander, nach Kategorie. Bei kleinem Fenster und großer Schrift ansehen und ordnen.

**Befund (Demo, Minute 15):**
- **1600×1000:** Man sah Infrastruktur, Wohnen und die Hälfte der Rohstoffe. Verarbeitung, Wald pflanzen, Drehen und Abriss
  lagen unter der Kante.
- **1280×720 mit 150 % Schrift:** Man sah nur fünf Gebäude.
- **Tasten 1–9:** Sie reichten bis zum vierten Rohstoff.

**Entschieden (2026-12-20):**
- Unterreiter statt Gruppen nach Wohnstufe. Nach Wohnstufe wären es 13 Pioniere gegen 21 Siedler gewesen, und Bürgergebäude
  kommen erst mit Etappe 4.
- Felder raus aus dem Raster, sie folgen dem Hof.
- Aktionen fest unten.
- Die Minimap schrumpft im niedrigen Fenster.

![Vorher und nachher bei 1600×1000: links alles in einer Liste, rechts die Rohstoffe als eigene Gruppe, die Aktionen unten](img/098-baumenue-1600.png)

## Was sich ändert

### Drei Gruppen

Unter „Bauen“ steht eine Zeile mit drei Knöpfen: **Infrastruktur** (mit Wohnen), **Rohstoffe**, **Verarbeitung**. Sichtbar ist
immer eine Gruppe.

| Gruppe | Einträge | Reihen |
|---|---|---|
| Infrastruktur | 5 | 2 |
| Rohstoffe | 11 | 3 |
| Verarbeitung | 12 | 3 |

- **Gruppen in den Daten:** Sie stehen in `buildings.json` als `"menu": [["infrastructure", "housing"], ["raw materials"],
  ["processing"]]`.
  - Der Name einer Gruppe ist der Name ihrer ersten Kategorie, eine neue Übersetzung braucht es nicht.
  - Fehlt `"menu"`, ist jede Kategorie eine Gruppe; das gilt für die Test-Defs.
  - Eine unbekannte oder doppelt genannte Kategorie gibt eine Warnung.
- **Überschriften:** Es gibt sie nur in der Gruppe mit zwei Kategorien.
- **Tasten 1–9:** Sie wählen in der offenen Gruppe. In der ersten Gruppe bleibt `1` die Sandstraße und `5` das Haus wie bisher.
- **Gewählte Gruppe:** Sie wird nicht gespeichert.
- **Prüfschalter:** `--build-group N` öffnet die Gruppe N beim Start, für Bilder ohne Maus.

### Felder folgen dem Hof

Getreidefeld, Weide, Tabakfeld, Zuckerrohrfeld, Alpakaweide und Färberdistelfeld gehören immer zu einem Hof
(`BuildingDef::fieldFor`). Sie sind nicht mehr im Raster:
- **Nach dem Hof:** `BuildMode::leftUp` wählt das Feld, sobald ein Hof auf einen Platz gesetzt wird, den `canPlace` für gut hält.
  Ziehen legt dann mehrere Felder an.
- **Roter Platz:** Der Hof bleibt gewählt.
- **Zweiter Hof:** Man wählt ihn neu.
- **Später:** Die Info des Hofs hat den Knopf „… setzen“ schon seit langem.
- **Raster:** Die Kachel des Hofs ist auch markiert, solange sein Feld gewählt ist. Ihr Tooltip nennt das Feld.

### Aktionen fest unten

- **Aufteilung:** Der Bau-Reiter scrollt nicht mehr als Ganzes. Oben stehen die Gruppenknöpfe, in der Mitte scrollt das Raster
  in einem eigenen Bereich, unten steht ein fester Block.
- **Weniger Zeilen:** Aus fünf Knopfzeilen und drei Textzeilen wurden zwei Knopfzeilen und eine Statuszeile.
  - Wald pflanzen und Roden stehen nebeneinander.
  - Darunter folgen zwei Symbolknöpfe zum Drehen, dann Abreißen und Abbrechen.
- **Statuszeile:** Zeigt die Maus auf die Karte, steht dort die Meldung zum Bauplatz, sonst der Modus. Ohne Modus steht dort der
  Hinweis zur Maus.
- **Entfallen:** „Modus: –“ und die zweite Hinweiszeile. Sie steht im Tooltip von „Abbrechen“, die Tastenhilfe nennt dasselbe.

### Minimap im niedrigen Fenster

`computeLayout` begrenzt die Minimap auf ein Viertel der Fensterhöhe.

| Fenster | Minimap vorher | Minimap jetzt | Reiter (logische px) |
|---|---|---|---|
| 1280×720 bei 100 % | 180 | 180 | 438, unverändert |
| 1280×720 bei 150 % | 270 | 180 | 198 → 258 |
| 1600×1000 bei 125 % | 225 | 225 | unverändert |
| 1920×1080 bei 100 % | 180 | 180 | unverändert |

Bei 720 px mit 150 % zeigt das Raster damit zwei Reihen, und die Aktionen bleiben sichtbar.

![Vorher und nachher bei 1280×720 mit 150 % Schrift](img/098-baumenue-720.png)

## Tests

445 statt 441 Fälle, neu in `tests/test_build_menu.cpp`:

- **Gruppen:**
  - Jede baubare Def außer Feldern steht in genau einer Gruppe.
  - Kein Feld steht in einer Gruppe, dafür steht sein Hof in einer.
  - `1` bleibt die Sandstraße.
- **Ohne `"menu"`:** eine Gruppe je Kategorie; ein fremder Name warnt nur.
- **Hof, dann Feld:**
  - Ein roter Platz lässt den Hof gewählt.
  - Ein freier Platz wählt das Feld, und Ziehen setzt zwei Felder.
  - Der Holzfäller bleibt gewählt.
- **Minimap:** Bei 720 px mit 150 % ist sie 180 statt 270 px hoch. Bei 1080 px und bei 1000 px mit 125 % bleibt sie, wie sie war.

## Was gleich bleibt

- Die Sim, die KI, der Spielstand (v17) und alle Hashes. Der Demo-Hash nach 60 Minuten bleibt `4738ac260b6c3315`.
- Die übrigen Reiter scrollen wie bisher als Ganzes.

## Offen

- Einen Klick im Spiel auf „Hof, dann Feld“ habe ich nicht gemacht. Der Test prüft `BuildMode` direkt; Maus und Tasten im Spiel
  fasse ich nicht an.
- Mit Etappe 4 bekommen Rohstoffe und Verarbeitung je zwei Einträge mehr, also je eine Reihe. Eine vierte Gruppe braucht es
  dafür nicht.
