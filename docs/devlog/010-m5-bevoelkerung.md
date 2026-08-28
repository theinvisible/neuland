# Devlog 010 — M5: Bevölkerung, Bedürfnisse, Geld, Aufstieg

**Datum:** 2026-08-28 · **Stand:** Einwohner ziehen in Häuser, holen ihre Waren sichtbar beim Kontor/Markthaus,
zahlen Steuern je Stufe, steigen zu Siedlern auf (Sprite-Wechsel); Baukosten und Unterhalt aktiv; 45/45 Tests grün

## Anlass

M5 aus PLAN.md: die Sim brauchte eine Senke fürs Lager und einen Geldkreislauf. Entscheidungen des Users:
Einwohner holen **selbst und sichtbar** ab (keine Karren-Belieferung, keine abstrakte Regel), Geld darf negativ
werden, Material muss vorhanden sein, **ein Steuersatz je Stufe**.

## Was entstand

- **`population.json`**: `economy` (Startgeld 5000, Zuzug alle 100 Ticks, Abwanderung alle 200, Aufstieg nach 900,
  Abstieg nach 1200, Hausvorrat 4, Einwohner 1 Tile/s mit 2 Einheiten, Zuzug bis 120 % Steuer, Abwanderung ab
  161 %) und drei Stufen Pioniere/Siedler/Bürger mit `needs` (Alternativlisten: Bürger brauchen Alkohol **oder**
  Tabak — beides gibt es nur auf Insel B ⇒ Handelszwang M7), Raten je Einwohner und Minute, `forAdvance`-Flag,
  Steuer je Einwohner, Sprite je Stufe. Alles Integer: Raten/Steuern in Hundertsteln, Akkumulatoren in
  `kNeedScale` (60 000) und `kMoneyScale` (6 000 000 je Gold) — kein Float in der Sim.
- **Der Einwohner ist ein Karren.** Ein Haus (`residence: true`) hat einen Karren (`units/walker.svg`), dessen
  Dispatch die Bedürfnisse der Stufe als Slots nimmt (niedrigster Vorrat zuerst) und **nur** bei einem aktiven Hub im
  Radius abholt (`fromStock`). Damit war Logistik, Laufzeit, Rendering und Tick-Interpolation schon da —
  `pickForResident` sind 20 Zeilen. Hausvorrat = `Building::inStock[k]`, Slot-Reihenfolge über die Stufen stabil
  (Nahrung, Stoff, Alkohol/Tabak), damit der Vorrat den Aufstieg überlebt.
- **`sim/population.cpp`**: pro Haus Anbindung (aktiver Hub im Radius + Straße, sonst `NotConnected`/`NoRoad`),
  Verbrauch (`needAcc += residents·rateH`, gedeckelt — keine Schulden), Zufriedenheit aus Grundbedürfnissen +
  Steuersatz, Zuzug/Abwanderung (Timer in `Building::progress`), Aufstieg bei vollem Haus mit allen Bedürfnissen,
  Abstieg nach `declineTicks` ohne Grundbedarf (Einwohner auf das Maximum der Stufe gekappt). Status:
  `Working`/`MissingInput` (gelbes Icon).
- **`sim/economy.cpp`**: Steuern `residents·taxH·taxRate[tier]`, Unterhalt `upkeepH·100` je Gebäude, Übertrag nach
  `World::money`; `taxPerMinuteH/upkeepPerMinuteH` fürs HUD. Baukosten im `PlaceBuilding`-Command (`payCost`),
  `canPlace` meldet `NoMaterials` („Material fehlt") — direktes `placeBuilding` bleibt kostenlos (Tests,
  Startkontor); `buildSettlement` zahlt auf der Scratch-Welt, damit die Vorabprüfung stimmt. Neuer Command
  `SetTax{tier, percent}`.
- **`SimDefs`** bündelt `BuildingDefs` + `PopulationDef*`; `step(World&, const SimDefs&, cmds)` ist der neue
  Einstieg, `step(World&, BuildingDefs, cmds)` bleibt als Wrapper ohne Bevölkerung — die ~50 bestehenden
  Test-Aufrufe blieben unangetastet. Tick: Commands → produce → runCarts → updatePopulation → updateEconomy.
- **UI**: HUD „Stadt" oben links (Gold rot bei Minus, ±/Minute, Tabelle Stufen mit Häusern/versorgt/Einwohnern und
  Steuer-Slider 0–200 % in Zehnerschritten → `SetTax` beim Loslassen); Haus-Panel (Stufe, Einwohner/max, Bedürfnisse
  mit Vorrat und [ok]/[!!], Aufstiegsbalken, Einwohner-Zeile); Tooltips mit Unterhalt; Sprites
  `house_settler.svg` (Fachwerk) / `house_citizen.svg` (Ziegel, Erker) je Stufe; Debug-Panels rücken unter das HUD.
  `sim_headless`: Gold/Steuern/Unterhalt, Stufen-Tabelle, `--list` mit `T<Stufe> <Einwohner>E <Vorrat>`,
  `--csv` mit `money,residents`.
- Daten: Haus `residence`, Betriebe `upkeep` (Rohstoffe 5, Verarbeiter 8, Markthaus 10 Gold/min), Nordland
  `startStock wood 100` (Demo-Bau kostet 53 Holz, 4 Werkzeug, ~1300 Gold).

## Sichtprüfung

![HUD „Stadt" und Haus-Panel nach 30 s: Pioniere ziehen ein, Einwohner unterwegs zum Kontor](img/010-hud-haus.png)

![Nach ~4 Minuten: zwei Häuser sind Siedler (Fachwerk-Sprite), Panel „Siedler 14/15", Alkohol/Tabak fehlt für den Aufstieg zu Bürgern, Bilanz +44 Gold/min](img/010-aufstieg.png)

## Balancing (`sim_headless --minutes 30 --list`)

Erster Lauf mit Nahrung 0,20/0,25/0,30 je Einwohner und Minute: 38 Einwohner verbrauchten ~8,4 Nahrung/min, die
Demo-Kette liefert ~6 (Fischer 2 + Bäckerei 4) ⇒ Lager 0, zwei Häuser „Rohstoff fehlt", Einwohner kamen und gingen.
Nach Senkung auf **0,12/0,15/0,20**: 43 Einwohner (1 Pionier-, 3 Siedlerhäuser), Nahrung knapp aber positiv
(Lager 2 — der Spieler soll eine zweite Farm/Fischer bauen wollen), Stoff 87, Gold **6076** (Start 5000, Baukosten
~1300, danach +128 Steuern − 54 Unterhalt = **+74 Gold/min**). `worldHash e51025b48482d00e` bei zwei Läufen,
18 000 Ticks in 0,6 s (~29 k Ticks/s).

## Tests (45 Fälle)

Neu: `defs: population laden` · `population: einwohner holt beim kontor ab` (Laufzeit exakt 1/11/21/42, Zuzug 1 → 8
bei 100 → 800) · `verbrauch exakt` (1 Ware je 300 Ticks bei 8 Einwohnern, `MissingInput` bei 0, Abwanderung nach
200 Ticks, Akkumulator gedeckelt) · `steuern bremsen/treiben` (130 % Stagnation, 170 % Abwanderung, `SetTax`
geclampt) · `aufstieg/abstieg` (Stoff ab Tick 42 ⇒ Siedler bei 941, Wachstum bis 12, ohne Nahrung nach 1200 Ticks
zurück) · `economy: steuern und unterhalt exakt` (+16, +10, +18, −6 Gold je 600 Ticks, negativ möglich) ·
`baukosten` (Geld + Holz, „Material fehlt", Straße nur Geld) · `demo 30 minuten` (Hash gleich, 4 Häuser bewohnt,
≥ 20 Einwohner, Geld > 3000, laufende Bilanz positiv, Lager ≤ Kapazität, < 5 s).
Angepasst: der Replay-Test läuft ohne Unterhalt (wer früher baut, zahlt sonst mehr — die Hashes wären zu Recht
verschieden), Defs-Test (Haus hat 1 Karren, Startholz 100).

## Stolpersteine

- 200 % Steuer im Wirtschaftstest vertrieb die Einwohner (> stayMaxTax) — die „exakte" Steuerrechnung stimmte nur
  scheinbar nicht. Test auf 150 % (Stagnation, niemand geht).
- Reihenfolge im Tick: Verbrauch läuft vor dem Abzug eines Einwohners — der Akkumulator zählt in dem Tick noch
  mit 8 statt 7 Einwohnern; die Testerwartung musste das nachvollziehen.
- Bash-Heredocs > ~150 Zeilen scheitern in diesem Tool (bekannt) — Testblock per Datei angehängt.

## Abweichungen zum Plan

Einwohner als Karren statt eigener Entity; Steuer je Stufe (Rückfrage); Zuzugs-Timer in `Building::progress`
(Häuser produzieren nichts); kein „Zufriedenheits-Icon" — der Status (`MissingInput`) nutzt das bestehende
gelbe Icon; Nahrungsraten nach dem ersten Balancing-Lauf gesenkt.
