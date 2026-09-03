# 032 — M22: Bedienung, die fehlenden Widgets

**Stand:** 2026-09-03 · **Vorher:** [031 — Arbeitsradius](031-arbeitsradius.md)

Das Sprite-HUD aus M8 kannte genau eine Eingabequelle: Maus. Position, drei Tasten, ein Rad — das
war der ganze `in_`-Zustand. Alles, was M22 auflistet, folgt daraus: An/Aus war ein Knopf mit
Textwechsel, der Scrollbalken war gemalte Deko, Regler nur per Maus, Spielstände feste Slots, und
Tastenbelegung gab es nicht, weil es überhaupt keine Tabelle Aktion→Taste gab. Fünf Teilschritte
später ist all das da, in einem Meilenstein ohne Hash- und ohne Save-Bruch:
`worldHash 8c9e4b56a5662e4f` vor und nach M22, `kSaveVersion` bleibt 9.

## M22.1 — Checkbox, ziehbarer Balken, Gruppenspalte

Die reine Mathe zuerst, nach dem Muster von `sliderValue`/`sliderKnobX`: `scrollThumb`,
`scrollOffsetFromThumb` und `checkBoxRect` liegen in `ui/ui_layout.h`, sind header-only und SDL-frei
und darum in `sim_tests` prüfbar. `Hud::endScroll` rechnet die Daumen-Geometrie nicht mehr inline,
sondern ruft sie auf — und legt endlich ein `behave()` darauf. Der Greifpunkt liegt in
`scrollGrab_`; ein Klick in die freie Spur springt eine Seite, ein Klick auf den Daumen zieht ihn.

Der Rundlauf Offset → Daumen → Offset ist **nicht** exakt, und das ist kein Fehler: der Daumen sitzt
auf ganzen Pixeln, also quantisiert der Rückweg auf `maxOff / (area.h - thumbH)` Einheiten (im Test
4). Der erste Testentwurf verlangte Gleichheit und fiel prompt um; jetzt prüft er Enden exakt,
dazwischen Monotonie und Fehler ≤ ein Pixelschritt.

Mitgenommen, weil man beim Anfassen darüber stolpert: `endScroll` stellte den Clip hart auf die
Seitenleiste zurück (falsch, sobald ein Overlay-Panel scrollt — genau das kam in M22.5 dazu),
`sliderInt` hielt seinen Druck-Wert in einem funktionslokalen `static` (per Prozess, nicht per
`Hud`), und `tooltipAnchor_` wurde geschrieben und nie gelesen.

Neues Sprite: `assets/svg/ui/icon_check.svg`. Fehlt es, füllt `checkbox` ein Kästchen — dieselbe
Fallback-Disziplin wie beim Slider-Knopf.

`game_menu.cpp:268` („Spieler") ist **nicht** auf `checkbox` umgestellt: das ist eine
Radio-Auswahl (welche Insel der Mensch nimmt), kein Schalter. Ein Knopf mit Zustand ist dort richtig.

## M22.2 — Fokus und Tastatur

`focused_` neben `active_`, dazu eine Tasten-Warteschlange, die genau wie die Maus-Flanken doppelt
gepuffert ist. Jedes bedienbare Widget meldet sich per `focusable()` in Aufrufreihenfolge an; diese
Liste **ist** die Tab-Ordnung.

Der Fokuswechsel passiert dabei nicht in `endFrame`, sondern in `onKey` — also zur Event-Zeit. Der
Grund war ein Fehlschlag im Test: `Game::event` läuft vor dem HUD-Aufbau, und eine Taste, die im
selben Frame nach dem Tab kommt (Tab, Tab, Tab, →, → aus einem Skript), fand den neuen Fokus noch
nicht und verfiel. Zur Event-Zeit steht `focusables_` noch mit der Liste des zuletzt gezeichneten
Frames — dasselbe „Liste des Vorframes"-Prinzip wie `scrollContent_` und `blockersPrev_`. Damit
wirkt Tab sofort.

Zwei Kollisionen mussten geregelt werden:

- **Tab ist im Spiel „nächstes Schiff".** Das HUD beansprucht Tab nur, wenn ein schwebendes Fenster
  offen ist oder schon ein Fokus steht. Ist ein Overlay offen, endet die Tab-Runde in ihm
  (Overlay-Widgets kommen im Frame zuletzt, also genügt der Index des ersten).
- **Pfeiltasten sind Kamera.** Die Kamera wird *gehalten* abgefragt (`SDL_GetKeyboardState`), das HUD
  sieht *Events* — beides würde gleichzeitig laufen. Deshalb weicht die Kamera zurück, solange
  `hud_.wantsKeyboard()` gilt, und ein Klick in die Welt gibt den Fokus wieder frei.

**Stolperstein Zehnerblock.** Der Test schickte `{RIGHT}` per `SendKeys` — und im Spiel kam
Scancode 94 an, `SDL_SCANCODE_KP_6`. Windows liefert für `VK_RIGHT` die Zehnerblock-Taste, auch mit
`KEYEVENTF_EXTENDEDKEY`; SDL meldet dann Keycode `SDLK_KP_6`, weil NumLock an ist. Zwei Konsequenzen:
`navScancode()` normiert die Pfeil-*Keycodes* auf die Haupttastatur-Scancodes (ohne NumLock ist der
Keycode `SDLK_RIGHT`, der Scancode aber KP), und die KP-Scancodes gelten zusätzlich als
Zweitbelegung der Navigation. Ziffern tippen bleibt davon unberührt — das läuft über
`SDL_EVENT_TEXT_INPUT`.

**Stolperstein Logpuffer.** Die Suche danach dauerte länger als nötig, weil die Konsole des Spiels
bei umgeleitetem stdout blockweise puffert und `Stop-Process` das Ende verschluckt. Die letzten
Sekunden fehlten im Log, also schienen Tasten „nicht anzukommen", die sehr wohl ankamen. Danach lief
die Fehlersuche über eine Debug-Zeile **im HUD** statt über das Log — im Screenshot steht sie sicher.

## M22.3 — Texteingabe

Der Kern liegt in `ui/text_edit.h` (header-only, SDL-frei, in `sim_tests` geprüft): Text, Caret und
Auswahlanker als Byte-Positionen, dazu Einfügen, Löschen, Wort- und Zeilensprünge. Alles rechnet mit
`utf8Next` und dem neuen `utf8Prev` in `core/utf8.h`, damit der Caret nie mitten in einer Folge
landet — „Bäckerei" darf sich nicht zerschneiden lassen.

`utf8Prev` fiel im ersten Entwurf durch: bei verirrten Fortsetzungsbytes lief es über ein gültiges
Zeichen hinweg (`"a\x80\x80"` → landete auf dem `a`). Jetzt prüft es, ob die Folge ab der gefundenen
Startposition genau da endet, wo man losgelaufen ist, und geht sonst exakt ein Byte zurück.

Das Widget `Hud::textField` steuert nur bei, was die Schrift braucht: Caret-x aus
`font_->measure(prefix)`, Byte-Position aus der Klick-x, waagrechtes Rollen, Blinken.
Zwischenablage über `SDL_GetClipboardText`/`SDL_SetClipboardText` (in `ui/hud.cpp` erlaubt — Regel 1
verbietet SDL nur in `sim`/`data`/`core`). `SDL_StartTextInput` schaltet `Game` je nach
`hud_.wantsTextInput()`, und ein fokussiertes Textfeld schluckt alle Tasten außer den F-Tasten:
sonst würde „Bäckerei" tippen das halbe Spiel bedienen.

## M22.4 — Freie Spielstandsnamen

Unterhalb der UI war fast alles schon da — `saveGame`/`loadGame`/`saveInfo`/`requestSave` nehmen
längst jeden Pfad. Es fehlten drei Dinge: ein Verzeichnis-Scan (`Game::scanSaves()`, Muster
`scanMaps()`), das Textfeld und ein Platz für den Namen.

Der Name wohnt **im Spielstand** (`SaveMeta::name`, angehängtes optionales Feld — v5…v9 lesen ihn als
leer, kein Versionssprung), die Datei heißt `data::saveSlug(Name) + ".sav"`. Der Grund für die
Trennung ist Windows: MSVC deutet einen engen `std::string` in `std::filesystem::path` als ANSI, also
wäre „Bäckerei.sav" je nach Codepage kaputt. `saveSlug` faltet über `asciiFold`, ersetzt alles außer
`[A-Za-z0-9-_ ]` durch `_`, kappt auf 48 Byte und liefert nie `quick` oder `autosave`. Aus
„Bäckerei-Test" wird `Baeckerei-Test.sav`, angezeigt wird weiter „Bäckerei-Test".

Die Slot-Tabelle schrumpft auf die zwei festen Stände; die Dateinamen `quick.sav`/`autosave.sav`
standen vorher dreifach im Code (`game.h`, `quickSavePath()`, Autosave-Zweig) und stehen jetzt an
einer Stelle.

## M22.5 — Tastenbelegung, Fenster, VSync

`platform/keymap.h/.cpp`: 27 Aktionen, je zwei Belegungen, dazu `actionFor`, `bind` (räumt die Taste
aus jeder anderen Aktion), `conflicts`, `keyName`/`keyFromName` und JSON. Die Datei includet nur
`<SDL3/SDL_keycode.h>` — ein Enum-Header, keine SDL-Funktion — und kommt darum wie
`sim_host`/`sim_runner` direkt in `sim_tests`.

**Keycodes, nicht Scancodes.** Auf einer deutschen Tastatur liegt „+" physisch dort, wo US „]" hat;
mit Scancodes wäre Zoom auf QWERTZ falsch belegt. Der Preis: die gehalten abgefragten Kameratasten
brauchen `SDL_GetScancodeFromKey` — die einzige Stelle im Spiel, die zwischen beidem umrechnet.

Nicht belegbar bleiben `Esc` (mehrschichtig: Fenster → Baumodus → Auswahl → Hauptmenü) und `F1`/`F2`
(Entwicklerwerkzeuge). Neu belegt ist `F3` für das Spielstand-Panel. Die Hilfe-Übersicht (`H`) und die
Tooltips der Top-Bar werden aus der Keymap erzeugt statt getippt: wer Pause auf `P` legt, liest das
sofort in der Übersicht. `BuildMode::menuOrder(defs_)` wird nicht mehr bei *jedem* Tastendruck neu
gebaut, sondern nur im Gebäude-Zweig.

**Fenstergröße und Vollbild** wirken sofort (`SDL_SetWindowSize`, `SDL_SetWindowFullscreen`) und
werden beim Start angewandt, *bevor* das Fenster entsteht: `main.cpp` macht jetzt `SDL_Init` +
`paths::init()` + `settings::load()` vor `app.init(cfg)` und gibt die geladenen Einstellungen an
`Game` weiter, statt sie dort ein zweites Mal zu lesen. `--size`/`--novsync` behalten Vorrang.

Dabei fiel ein alter Fehler auf: `settings::load` hing an `--nosound`. Ohne Ton wurden auch Autosave,
Rand-Scrollen, Scrolltempo und HUD-Größe nie gelesen — alle Sichtprüfungen mit `--nosound` liefen
also auf Struktur-Vorgaben. Jetzt lädt `main.cpp` immer, und `audio.json` liefert die Lautstärke-
Vorgaben nur noch, wenn `settings.json` keinen `volumes`-Block hatte (`volumesFromFile`).

**VSync bleibt eine Start-Einstellung** — das ist die eine Abweichung vom Plan („wirkt sofort"), und
sie ist nicht freiwillig. Der D3D12-Backend lehnt für ein Fenster, das schon gezeichnet hat, jede
neue Swapchain ab: `SDL_SetGPUSwapchainParameters` scheitert mit „Could not create swapchain! Error
Code: Zugriff verweigert (0x80070005)", und danach hat das Fenster **keine** Swapchain mehr — der
Prozess stirbt im nächsten Frame. Zwei Versuche, das zu retten, gingen beide unter:
`SDL_WaitForGPUIdle` davor ändert nichts, und `SDL_ReleaseWindowFromGPUDevice` + neuer
`SDL_ClaimWindowForGPUDevice` scheitert mit demselben Fehler. `--novsync` funktioniert dagegen beim
Start einwandfrei (`vsync=0` im Log). Also: `GpuDevice::setVsync` ist jetzt ausdrücklich init-only
(`if (initialized_) return false;`), das Häkchen speichert den Wunsch, `main.cpp` wendet ihn beim
nächsten Start an, und die Gruppe „Anzeige" sagt genau das in einer Warnzeile. Ohne diesen Riegel
wäre ein Klick auf VSync ein Absturz.

## Zahlen

- **209 Tests** (vorher 199), davon 10 neue mit `m22:`-Präfix: Scrollbalken-Mathe, Checkbox-Rechteck,
  `utf8Prev`, zwei zu `text_edit`, `saveSlug`, `SaveMeta::name`, drei zur Keymap.
- **`worldHash 8c9e4b56a5662e4f`** vor und nach M22 (30 Spielminuten, Standardkarte) — M22 fasst die
  Sim nicht an, deshalb ist Gleichheit hier ein hartes Kriterium, kein Bruch.
- **Kein Save-Bump.** `tests/fixtures/v5_demo.sav` lädt, ein v7-Stand migriert auf v9, neu
  geschriebene Stände tragen `meta.name`.
- Sichtprüfung bei HUD-Skalierung 1,25 (Anzeige-Vorgabe dieser Maschine) und 2,0: Kästchen,
  Häkchen, Fokusrahmen, Caret und Balken bleiben ganzzahlig.

## Gegentests

Nach der Regel aus PLAN.md gehört zu jeder Zusage ein Test, der beim absichtlichen Verdrehen
*anders* ausgeht: zwei verschiedene Anzeigenamen dürfen nicht auf denselben Dateistamm fallen
(`saveSlug`), eine umbelegte Keymap muss sich von der Vorgabe unterscheiden, ein von Hand verdrehter
`keys`-Block mit unbekanntem Namen darf die Vorgabe **nicht** überschreiben, und `conflicts()` muss
eine doppelt belegte Taste finden.

## Offen

- **Sprache/Textkatalog** bleibt draußen (der Schnitt durch alle Literale in `game_hud.cpp`,
  `game_menu.cpp`, `hudHelp`). Die Schriftseite trägt ihn schon: `gfx::Font` rastert je
  (Pixelgröße, Codepoint) lazy, beliebiges Unicode wäre kein Problem.
- **VSync zur Laufzeit** — bräuchte einen anderen Backend-Pfad (Vulkan statt D3D12) oder einen
  SDL-Fix. Auf der Linux-Box (→ M23) sollte Vulkan das können; dann ist es eine Zeile.
- **`beginScroll` ist nicht verschachtelbar** (ein `inScroll_`, ein `scrollCur_`). Die Gruppe
  „Tasten" scrollt neben der Gruppenspalte, aber nacheinander, nicht ineinander. Fiel bisher nicht auf.
- **Der Fokusrahmen kennt keine Maus-Ordnung**: Tab läuft in Zeichenreihenfolge, nicht räumlich. Bei
  zwei Spalten (Aktion / zwei Tasten) springt er darum nach rechts, bevor er nach unten geht — das
  ist hier richtig, wäre bei einem Raster aber diskutabel.
