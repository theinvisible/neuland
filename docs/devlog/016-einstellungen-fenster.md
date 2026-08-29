# Devlog 016 — M11: Einstellungen-Fenster

**Datum:** 2026-08-29 · **Stand:** Optionen haben einen eigenen Ort. Schraubenschlüssel in der Top-Bar oder
Taste `O` öffnen ein zentriertes Fenster mit zwei Spalten — links die Gruppen, rechts deren Werte. „Allgemein"
bringt Autosave-Intervall, Rand-Scrollen, Scrolltempo und HUD-Größe, „Sound" die vier Lautstärkeregler aus M10.
Alles überlebt den Neustart. **Kein einziges neues HUD-Widget** dafür nötig. 81/81 Tests, `worldHash` unverändert.

## Anlass

Wunsch des Users: „wir räumen das Options-Menü auf. Es soll oben in der Leiste einen eigenen Button für
Einstellungen geben, wo alle möglichen Optionen zusammengefasst sind. 2-Pane-Layout, links die Optionsgruppe,
bei Klick erscheinen rechts die Einstellungen."

Der Anlass war hausgemacht: M10 brauchte einen Platz für die Lautstärkeregler und hängte sie unten an das
Spielstand-Panel. Das Panel summiert seine Höhe von Hand auf (`game_hud.cpp:302`) und heißt „Spielstände" —
für eine zweite Option wäre dort weder Platz noch Berechtigung gewesen. Gleichzeitig lagen drei Werte fest im
Code, die offensichtlich Geschmackssache sind: Autosave alle 5 Spielminuten, Edge-Scrolling immer an,
Kamera-Tempo 800 px/s. Die HUD-Größe gab es nur als Startargument `--uiscale`.

Vier Entscheidungen vorab beim User abgeholt: zentriertes großes Fenster · Hotkey `O` · Autosave als feste
Stufen statt freiem Regler · zusätzlich Scrolltempo und HUD-Größe mit hinein.

## Was entstand

### Zwei Spalten ohne neues Widget

Der lehrreichste Teil der Recherche: das HUD kann das alles schon.

- **Gruppenspalte** — `ui::Hud::selectableRow(id, r, label, selected)` (`hud.h:128`) ist wörtlich dafür da:
  flache Zeile ohne Rahmen, Highlight bei Auswahl. War bis dahin nur im Routen-Editor im Einsatz.
- **An/Aus-Schalter** — es gibt bewusst keine Checkbox im HUD. Der Hausstil ist der Knopf mit Zustand
  (`button(..., toggled)`), den Tabs, Tempo und Pause alle nutzen. Ein Knopf, der „An" bzw. „Aus" zeigt und
  dabei in `col::selected` leuchtet, fügt sich besser ein als ein Fremdkörper mit Häkchen — und spart Code.
- **Werte** — `sliderInt` liefert `true` nur beim Loslassen mit Änderung und passt damit exakt auf das
  `settingsDirty_`-Protokoll aus M10: die Datei wird einmal je Zug geschrieben, nicht je Mausbewegung.
- **Die Spalten selbst** — `beginContent(Rect)` darf mehrfach pro Panel aufgerufen werden und setzt Content-Rect
  und Cursor neu. `beginContent(links)` → Zeilen → `beginContent(rechts)` → Zeilen, fertig.

Neu ist damit nur die Aufteilungsrechnung, und die gehört nach `ui_layout.h` — die SDL-freie, in `sim_tests`
geprüfte Layout-Mathe:

```cpp
struct Panes { Rect left, right; };
inline Panes splitPanes(Rect area, f32 leftW, f32 gap);
```

Das Fenster hat eine **feste** Größe (620×380 lp, auf den Viewport geklemmt) statt einer aufsummierten Höhe wie
das Spielstand-Panel — der rechte Inhalt wechselt ja je Gruppe, da gibt es nichts zu summieren.

### Autosave über den Stufenindex

Ein freier Regler von 0 bis 30 Minuten hätte krumme Werte wie 13 produziert. Stattdessen führt der Regler über
den **Index** einer festen Stufenliste, und angezeigt wird der Wert dahinter:

```cpp
inline constexpr int kAutosaveSteps[] = {0, 1, 2, 5, 10, 15, 30};
```

`autosaveIndex(minutes)` sucht die nächstliegende Stufe — damit landet auch ein von Hand in `settings.json`
editiertes `7` sauber im Regler, statt ihn auf Anschlag zu schieben. Beide Funktionen sind `inline`, SDL-frei
und werden in `sim_tests` geprüft (Round-Trip, Zwischenwerte, Klemmen).

Die Beschriftung des Autosave-Slots war eine feste Zeichenkette in einem `constexpr`-Array
(`"Autosave (alle 5 min)"`, `game.h:89`). Sie wird jetzt beim Zeichnen aus dem eingestellten Intervall gebaut;
bei „aus" steht dort „Autosave (aus)".

### Einstellungen wirksam machen

| Wert | vorher | jetzt |
|---|---|---|
| Autosave | `world_.tick % (5 * kTicksPerMinute)` | Intervall aus den Einstellungen, 0 schaltet ab (Modulo vorher abfangen) |
| Rand-Scrollen | immer an | Schalter; zusätzlich aus, solange ein Fenster offen ist |
| Scrolltempo | fest 800 / 1600 px/s | 400–1600, Shift verdoppelt weiterhin |
| HUD-Größe | nur `--uiscale` beim Start | Automatik oder 100–200 %, wirkt sofort; `--uiscale` geht weiterhin vor |

`settings::Gameplay` kommt als `"gameplay"`-Block in `settings.json`. `load()` merged wie gehabt in die
übergebenen Vorgaben hinein — alte Dateien ohne den Block bleiben gültig.

### Aufgeräumt

Das Spielstand-Panel ist wieder ausschließlich Spielstände: der `hudAudioPanel()`-Aufruf ist raus, die
Höhenformel entsprechend zurückgerechnet. `hudAudioPanel()` selbst hat seine Überschrift „Ton" verloren — die
Gruppe links heißt schon „Sound" — und benutzt jetzt dieselben Spaltenmaße wie „Allgemein", damit beide fluchten.

## Sichtprüfung

![Einstellungen, Gruppe Allgemein: Autosave alle 5 min, Rand-Scrollen An, Scrolltempo 800 px/s, HUD-Größe Automatik](img/016-einstellungen-allgemein.png)

![Einstellungen, Gruppe Sound: Gesamt 85 %, Musik 60 %, Ambiente 45 %, Effekte 80 %](img/016-einstellungen-sound.png)

![Spielstand-Panel ohne Ton-Regler, der Autosave-Slot beschriftet sich mit „Autosave (aus)"](img/016-spielstaende-autosave.png)

Durchgespielt: Knopf und `O` schalten um, `Esc` schließt, Gruppenwechsel tauscht die rechte Spalte, alle vier
Werte landen in `settings.json` und stehen nach dem Neustart wieder da. Autosave auf „aus" schreibt keine Datei
mehr; auf „alle 2 min" gestellt lag `autosave.sav` nach zwei Spielminuten (bei 4× rund 30 s echt) wieder da.

## Messwerte

| | |
|---|---|
| Neuer Code | `splitPanes` 6 Zeilen · `settings::Gameplay` + Stufen 20 Zeilen · Fenster ~90 Zeilen |
| Neue Widgets im HUD | **0** — `selectableRow`, `button(toggled)`, `sliderInt` reichten |
| Tests | **81/81** (2 neu: `splitPanes`, Autosave-Stufen) |
| Determinismus | `sim_headless --minutes 30` → `worldHash 32ee50c23f28b79a`, unverändert |
| Assets | ein SVG (`ui/icon_settings.svg`, 24×24, 3 Zeilen) |

## Stolpersteine

- **Esc schloss das Spielstand-Panel nie.** Beim Einbauen der Esc-Kette fiel auf, dass dort nur `showHelp_`
  stand — das Spielstand-Panel war seit M8 ausschließlich über seinen Knopf zu schließen. Jetzt schließt `Esc`
  jedes offene Fenster, und die drei Fenster schließen sich gegenseitig aus (vorher konnten Hilfe und
  Spielstände übereinanderliegen).
- **HUD-Größe zur Laufzeit deckt eine Enge in der Top-Bar auf.** Bei 150 % auf 1280 px Breite lief die Uhr in
  die Knopfleiste. Der Fehler war älter als M11 — über `--uiscale 1.5` genauso zu sehen — aber vorher brauchte
  es dafür ein Startargument, jetzt reicht ein Klick. Die Top-Bar rechnet nun den Platzbedarf der Knopfleiste
  vor und lässt bei Enge zuerst die Aufschlüsselung je Bevölkerungsstufe weg, notfalls auch die Uhr, statt
  darüber zu zeichnen.
- **Tastentest schlug zunächst fehl**, weil das Fenster beim ersten `SendKeys` noch keinen Fokus hatte — nicht
  der Code. Beim Sichtprüfen per Skript muss das Fenster erst sicher nach vorn (`BringWindowToTop` +
  `SetWindowPos`, `SetForegroundWindow` allein blockt Windows gern), und der PowerShell-Prozess muss DPI-aware
  sein, sonst liefert `GetClientRect` durch die Skalierung geteilte Koordinaten.
- **Ohne Ausgabegerät zeichnet die Sound-Gruppe keine Regler-Schienen**, nur Beschriftung und Prozentwert —
  `sliderInt` wird dann gar nicht aufgerufen. Sieht etwas leer aus; der Hinweis „kein Ausgabegerät oder
  --nosound" darüber erklärt es. Für einen so seltenen Zustand keinen Extra-Zeichenpfad gebaut.

## Abweichungen vom Plan

- Kein neues Checkbox-Widget in `ui::Hud` (war im Plan noch als Option offen): der Knopf mit Zustand ist die
  bestehende Haussprache und sah im Fenster besser aus als ein Fremdkörper.
- Die Top-Bar-Verdrängung stand nicht im Plan, wurde aber durch die neue Einstellung erst auffällig — und
  gehört damit zum Umfang.
