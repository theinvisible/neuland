# 069 — Übersetzung: Textkatalog mit englischen Schlüsseln

**Auftrag (2026-12-15):** „es soll ein feature hinzugefügt werden das eine translation für das ganze spiel möglich ist.
bevorzugt wird eine eigenbau high performance methode, standardmäßig wird die sprache des OS genommen“. Danach: Englisch
und Deutsch zum Start, Rückfall Englisch, **die Schlüssel sind englisch**, und Externe sollen leicht weitere Sprachen
hinzufügen können.

## Ergebnis

- Das ganze Spiel gibt es auf Englisch und Deutsch (512 Texte). Beim ersten Start gilt die Sprache des Betriebssystems,
  umstellen lässt sie sich unter Einstellungen → Allgemein, auch im laufenden Spiel.
- Eine neue Sprache ist **eine JSON-Datei** im Benutzerordner `lang`, ohne Neubau und ohne Schreibrecht im
  Installationsordner. `neuland --new-lang fr` legt die Vorlage an, `--check-lang fr` prüft sie. Anleitung für
  Übersetzer: [assets/lang/README.md](../../assets/lang/README.md).
- Die deutsche Oberfläche sieht aus wie vorher: in sechs Vergleichsbildern ist die Seitenleiste pixelgleich zu v0.1.0.

## Umsetzung

- **`core/i18n.h`:** Der englische Text im Code ist der Schlüssel. `TextKey` hat einen `consteval`-Konstruktor, der Hash
  (FNV-1a, 64 Bit) steht also schon in der Exe. `tr("Demolish")` ist ein Griff in eine flache Tabelle (Zweierpotenz,
  höchstens halb voll), alle Texte liegen in einem Block. Auf Englisch ist die Tabelle leer, dann kommt das Literal
  zurück. `tr` nimmt nur Literale, für Namen aus Defs und Sim gibt es `trName` (Hash zur Laufzeit).
- **`core/text_format.h`:** eigener Formatierer mit printf-Schreibweise statt dreier `vsnprintf`-Kopien. Jedes Argument
  bringt seinen Typ mit. Eine Sprachdatei von Fremden ist damit nie eine Format-String-Lücke, höchstens ein hässlicher
  Text. `%2$s` erlaubt eine andere Wortstellung, die Grenze von 255 Zeichen ist weg.
- **`data/lang.h`:** sucht Sprachdateien in `assets/lang` und im Benutzerordner (der gewinnt), wählt die Sprache
  (`de_AT` → `de` → `en`) und prüft beim Laden die Platzhalter. Leere Texte gelten als „noch nicht übersetzt“.
- **Mehrzahl:** `trn(n, "%d cart", "%d carts")`. Sprachen mit mehr Formen nennen ihre Regel (`"plural": "polish"`) und
  geben dem Mehrzahl-Schlüssel eine Liste.
- **Sim und Defs sind englisch** (`placeErrorName`, `name` in `assets/defs/*.json`), übersetzt wird erst im HUD. Die
  IDs sind gleich geblieben, Spielstände lesbar, der worldHash der Demo nach 15 Minuten ist derselbe
  (`e5546846861baa8b`).
- **Tastennamen** stehen auch in `settings.json`. Geschrieben werden jetzt englische („Space“), gelesen auch die alten
  deutschen („Leertaste“), sonst hätte das Update jede eigene Belegung verworfen.
- **Sprachwechsel** wirkt am Anfang des nächsten Frames. Vorher könnten im HUD noch Zeiger in den alten Katalog leben.

## Messwerte

Release, MSVC, 20 Mio. Aufrufe (`sim_tests -ns -tc="i18n: cost*"`):

| | je Aufruf |
|---|---|
| `tr`, Englisch (leerer Katalog) | 1,1 ns |
| `tr`, Deutsch | 1,5 ns |
| `trName`, Deutsch (15 Zeichen) | 8,3 ns |
| `fmt` mit zwei Zahlen | 79 ns |
| `snprintf` + `std::string`, wie bisher | 245 ns |

`de.json` lädt in 0,6 ms. Das F1-Panel zeigt für das HUD (Kontor ausgewählt) 0,08 ms statt 0,11 ms bei v0.1.0. Das ist
je eine Ablesung, belegt also nur: langsamer ist es nicht geworden.

## Damit nichts vergessen wird

- Der Test „lang: assets/lang covers every text of the game“ sammelt alle `tr`/`trn`/`TextKey`-Literale aus `src/` und
  alle Namen aus Defs, Sim und Tastentabelle. Er verlangt für jeden einen Eintrag in `de.json` und meldet überzählige.
  Beigesteuerte Sprachen dürfen unvollständig sein, aber nicht fehlerhaft.
- `--lang pseudo` zeigt jeden übersetzbaren Text in `[Klammern]`. Was ohne Klammern erscheint, läuft nicht über `tr`.

## Stolpersteine

- **Zusammengeklebte Sätze.** `"Modus: " + name + " setzen"` lässt sich nicht übersetzen. Solche Stellen sind jetzt je
  ein Format (`"Mode: place %s"`).
- **`static` mit fertigem Text** (Schattenstufen, Kantenglättung, Videotreiber) wäre nach dem Wechsel stehen geblieben.
  Diese Listen entstehen jetzt je Frame, solange das Fenster offen ist.
- **Ein lokales `tr`.** In `info_model.cpp` hieß die Handels-Def `tr` und verdeckte die Funktion; sie heißt jetzt `trade`.
- **Git-Update und CMake-Cache.** Git für Windows liegt nicht mehr unter `mingw64`, sondern unter `ucrt64`. Der Cache
  zeigte auf den alten Pfad, und FetchContent brach ab. Abhilfe: `GIT_EXECUTABLE` im Cache korrigieren.

## Offen

- Schrift: Inter kann Lateinisch, Kyrillisch und Griechisch. Chinesisch, Japanisch, Koreanisch, Arabisch und Hebräisch
  brauchen eine weitere Schriftdatei, die letzten beiden auch Schreibrichtung von rechts.
- Nicht übersetzt sind Log, Kommandozeile, die festen Beschriftungen des F1-Panels, `LIESMICH.txt` und Inselnamen.
- Alte Spielstände zeigen den Kartennamen, den sie gespeichert haben („Kleine See“), auch auf Englisch.
- Unter Linux/GCC ist dieser Stand noch nicht gebaut; das übernimmt die CI nach dem Push.
