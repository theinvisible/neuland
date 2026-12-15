# 066 — Alle Modelle aus Blender, mit verspielten Animationen

**Auftrag (2026-12-15):** „modelliere alle restlichen modelle mit blender", dann: „füge auch zu jedem gebäude eine
verspielte animation hinzu".

![Die Demo-Siedlung nach 15 Minuten](img/066-siedlung.png)

## Ergebnis

Alle Modelle, die noch aus einfachen Körpern (`parts`) bestanden, sind jetzt Netze aus Blender (Weg wie in
[Devlog 060](060-modelle-aus-blender.md)–[062](062-kontor-und-markthaus-aus-blender.md)). Das sind 22 Modelle:
die drei Wohnstufen, alle Betriebe, Felder, Weide, Werft, Steg, das Dorf und die drei Bäume. Nur die **Straße** behält
`parts`, denn sie ist Gelände und ihr Modell nur das Bild im Bau-Menü.

Jedes **Gebäude** hat außerdem etwas Verspieltes, das nach der Uhr läuft (Clip `spiel`, `drive: time`, je Gebäude
zeitversetzt). Kontor und Markthaus bekamen das auf allen Ausbaustufen nachgerüstet.

| Modell | Dreiecke | bewegte Teile | Clips | Das Verspielte |
|---|---|---|---|---|
| Wohnhaus Pioniere | 1212 | 3 | spiel | ein Huhn schaut sich um, trippelt, pickt, flattert |
| Wohnhaus Siedler | 1472 | 2 | spiel | zwei Fensterläden klappern im Wind |
| Wohnhaus Bürger | 1420 | 3 | spiel | Rauchwölkchen aus dem Schornstein |
| Holzfäller | 2292 | 3 | saegen (work), spiel | Eichhörnchen hüpft auf dem Stamm, macht Männchen |
| Fischer | 2368 | 3 | wehen, spiel | Fisch springt aus dem Fass, zappelt, springt zurück |
| Steinmetz | 1852 | 4 | schleifen (work), spiel | Rauchwölkchen |
| Getreidefarm | 2044 | 5 | wehen, spiel | zwei Hühner picken und hüpfen flatternd |
| Schaffarm | 1280 | 3 | grasen, spiel | ein Lamm macht Bocksprünge |
| Tabakplantage | 1952 | 4 | wehen, spiel | Katze auf dem Pfosten tatzt nach den Blättern |
| Zuckerrohrplantage | 1804 | 3 | pressen (work), spiel | Papagei auf dem Saftfass tanzt |
| Mühle | 1764 | 5 | drehen (work), spiel | Huhn pickt, stolziert, flattert |
| Bäckerei | 1656 | 4 | schwingen, spiel | drei Rauchwölkchen aus dem Ofen |
| Weberei | 1868 | 6 | wehen, spiel | Katze spielt mit einem Wollknäuel |
| Brennerei | 2380 | 4 | spiel | der Deckel der Brennblase klappert, springt, Dampf pufft |
| Werft (3×2) | 2944 | 5 | wehen, spiel | Werfthund jagt seinen Schwanz, springt bellend |
| Steg (1×1) | 388 | 3 | spiel | Möwe ruft, kreist über dem Steg, landet |
| Getreidefeld (1×1) | 444 | 2 | spiel | Krähe auf der Vogelscheuche fliegt eine Runde |
| Tabakfeld | 420 | 2 | spiel | zwei Schmetterlinge |
| Zuckerrohrfeld | 396 | 3 | spiel | eine Windböe läuft durch die Reihen |
| Weide | 380 | 2 | spiel | ein Schaf grast, eins macht Bocksprünge |
| Dorf (3×3) | 3002 | 6 | wehen, spiel | Hund jagt seinen Schwanz |
| Kontor I–IV | 4632–5364 | 7 | wehen | + eine Möwe kreist ums Dach |
| Markthaus I–III | 4214–4722 | 8 | wehen | + eine Katze auf dem Fassstapel |
| Bäume 1–3 | 64–68 | – | – | (still: sie werden ins Gelände gebacken) |

![Alle Modelle auf dem Modellbogen](img/066-modellbogen.png)

Grundaufteilung, Ausrichtung und Farbwelt jedes alten parts-Modells sind geblieben: Tür nach +z, Fischernetz und
Werft-Tor nach +x. Wer das Spiel kennt, erkennt jedes Gebäude wieder. Alle Teile, auch die bewegten über den ganzen
Umlauf, bleiben im Footprint (Abdeckungstest).

## Neu in der Engine

- **Mehrere Clips je Modell.** `"clip"` in `models.json` darf jetzt eine Liste sein:
  `[{"name": "drehen", "drive": "work", "cycles": 5}, {"name": "spiel", "drive": "time", "period": 7}]`.
  Jeder bewegte Knoten gehört dem ersten Clip, der ihn bewegt (`data::ModelMeshPart::clip`,
  `gfx::CompiledClipPart::clip`), jeder Clip hat seinen eigenen Antrieb. So dreht die Mühle nur, wenn sie mahlt, das
  Huhn davor pickt aber auch dann, wenn das Getreide fehlt.
  - Beim Abtasten eines Clips stehen die Knoten der anderen Clips in ihrer Ruhelage. Ein Knoten, der in zwei Clips
    vorkommt, gibt eine Warnung.
  - In Blender ist das je Clip eine Action, angelegt mit einem eigenen `animate(...)` über disjunkte Objekte. Der
    glTF-Export schreibt daraus zwei Animationen (geprüft).
  - Ein bewegtes Objekt darf nicht Kind eines Objekts sein, das ein anderer Clip bewegt.
- **Bäume aus Netzen.** Bäume werden ins Gelände gebacken, nicht instanziert. Dafür nimmt `gfx::buildStatic(def, out)`
  jetzt die stillen Teile eines Modells, also parts **und** Netz-Teile ohne Umlauf. Vorher waren es nur parts.

## Arbeitsweise

Die 22 Modelle entstanden in vier parallelen Teilaufträgen über das Blender-MCP im Hintergrund
(`execute_blender_code_for_cli`). Alle hatten dieselbe Arbeitsanweisung: Konventionen, Dreiecksbudgets, Probebilder
aus der Spielkamera. `models.json`, die Tests und die Sichtprüfung im Spiel blieben hier.

- Je Modell ein Bauskript `tools/blender/build_<id>.py`. Varianten über Parameter wie `LEVEL` beim Kontor:
  - `build_house.py` mit `TIER` → `house_pioneer|settler|citizen`
  - `build_field.py` mit `KIND` → `field_grain|tobacco|sugar`, `pasture`
  - `build_tree.py` mit `VARIANT` → `tree`, `tree_2`, `tree_3`
- Die Skripte sind die Quelle; `art/models/*.blend` und `assets/models/*.glb` entstehen daraus.
- **Neue Datei anlegen** im Hintergrund-Blender: eine vorhandene `.blend` öffnen (nie speichern),
  `bpy.ops.wm.read_homefile(use_empty=True)`, Skript ausführen, `orphans_purge`, `save_as_mainfile`, dann `export_glb.py`.
  Die Vorschau-Sammlung erst nach dem Speichern anlegen, sonst landet sie in der `.blend`.

**Dreiecksbudgets**, weil es von manchen Modellen sehr viele gibt:

| Modelltyp | Budget |
|---|---|
| Wohnhaus | ≤ 1500 |
| Betrieb 2×2 | ≤ 2500 |
| Werft/Dorf | ≤ 3500 |
| Feld/Weide/Steg | ≤ 400 (mit Tier 450) |
| Baum | ≤ 70 |

Der Modellsatz hat jetzt ~69 000 Dreiecke (ohne Bäume, die im Gelände stecken). Ein Gebäude kostet je bewegtem Teil eine Instanz mehr.

## Tests

- `models: … deckt alle …`:
  - Jedes Gebäude, jede Wohnstufe und jede Ausbaustufe hat einen `time`-Clip. Das hält den Wunsch fest.
  - Die Mühle hat zwei Clips, und beide bewegen Teile.
  - Der alte Rotor-Check der Mühle entfällt.
- Neu: `models: clip darf eine Liste sein …`. Ein fehlender Clip entfällt mit Warnung, die anderen bleiben.
- 317/317 grün (Debug); der Werror-Build baut alle Ziele bis auf die bekannte Altlast `ui/hud.cpp:611` (format-truncation).
- Determinismus unberührt: Modelle sind reine Ansicht, die Sim liest `models.json` nie.

## Stolpersteine

- **Verdeckte Tiere.** Aus der Spielkamera verschwand vieles hinter Dächern und Markisen. Mehrere Akteure mussten
  deshalb umziehen und wurden absichtlich übergroß gebaut (1,3–1,6-fach):
  - der Fisch vom Fass hinter dem Netz an ein offenes Fass vorn
  - der Werfthund vom Hof auf den Bohlenstapel
  - die Markthaus-Katze vom Stand auf den Fassstapel
- **48 Stützstellen je Umlauf** begrenzen schnelle Bewegungen. Ein Flügelschlag braucht ~3 Bilder, Schmetterlinge
  wechseln Bild für Bild. Bei längerer `period` wirkt das langsamer, nicht ruckiger.
- **Skalierung auf 0** gibt eine entartete Matrix. Rauch und Dampf ruhen deshalb mit Skalierung 0,01–0,05 im Schornstein.
- **Mühle:** Der Drehpunkt der Flügel blieb bei 5,15 m, damit die Mühle im Footprint bleibt. Der Turm ist darum nur
  4,45 m hoch, und die Haube wirkt wuchtig.

## Offen

- **Leistung:** in einer großen Stadt nicht gemessen. Viele Häuser und Felder tragen jetzt mehr Dreiecke und je 2–3
  bewegte Instanzen. Eine gröbere Stufe für die Ferne gibt es nicht.
- Kontor und Markthaus liegen mit 4200–5400 Dreiecken weiter über den Budgets der anderen Gebäude (wie seit Devlog 062).
