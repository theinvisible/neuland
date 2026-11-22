# 064 — Umbenennung in Neuland

**Auftrag (2026-11-22):** Der alte Arbeitsname soll nirgends im Projekt mehr vorkommen, nur noch „Neuland“.
Erlaubt ist höchstens ein Hinweis, wovon das Spiel inspiriert ist.

## Ergebnis

`git grep -i` auf den alten Namen findet genau zwei Zeilen: den Inspirations-Hinweis im README und seine Kopie im
LIESMICH. Daneben gibt es Treffer, die nicht das Wort sind, sondern Teil längerer englischer Wörter: einer in
der OFL-Lizenz, Compiler-Metadaten in zwei DXIL-Blobs und Blender-interne Feldnamen in den (zstd-komprimierten)
`.blend`-Dateien.

| Was | Neu |
|---|---|
| Spiel-Target / Exe | `neuland` / `neuland.exe` |
| Kern-Bibliothek | `neuland_core` |
| C++-Namespace | `neuland` (`neuland::sim`, `neuland::gfx`, …) |
| CMake-Optionen, Env-Vars, Compile-Defs | `NEULAND_*`: `NEULAND_WERROR`, `NEULAND_DXC_DIR`, `NEULAND_CLION_BIN`, `NEULAND_INNO_DIR`, `NEULAND_ROOT` (Blender-Bauskripte), `NEULAND_SOURCE_DIR` |
| Fenstertitel, Anzeige | `Neuland` |
| Pref-Pfad (Saves, Cache, Einstellungen) | `%APPDATA%\neuland\` |
| Weitergabe | `neuland-0.1.0-win64.zip`, `neuland-0.1.0-win64-setup.exe`, `installer/neuland.iss` (AppName `Neuland`, AppId unverändert) |
| Spielstand | Header `NEULANDS`, Kennung in der Payload `neuland-save` |

Wo Plan, Devlogs, Defs und Kommentare sich auf das Vorbild beziehen (Balancing in Devlog 042, Mechaniken), heißt es
jetzt **„das Vorbild“**. Was damit gemeint ist, erklärt der eine Absatz im README. Die Quellenlinks in Devlog 042
standen auf Fan-Seiten mit dem Namen in der URL. Sie sind jetzt Textangaben ohne Link.

## Spielstände: harter Schnitt

Alte Dateien laden nicht mehr. Sie scheitern sauber mit `BadMagic` („kein Neuland-Spielstand“). Es gibt keinen
Kompatibilitätspfad, denn der hätte den alten Namen im Code gebraucht. Die Save-Version (9) bleibt.

Die vier Fixtures `tests/fixtures/v5–v8_demo.sav` habe ich einmalig mit einem Skript außerhalb des Repos
konvertiert. Es tauscht die Header-Magic und in der CBOR-Payload den Kennungs-String (13 → 12 Zeichen). CBOR-Maps
zählen Einträge statt Bytes, deshalb darf sich die Länge ändern. Danach schreibt es `payloadSize` und FNV-1a neu.
Vorher wird die alte Prüfsumme kontrolliert. Die Fixtures sind dadurch je 1 Byte kürzer, der Inhalt ist sonst
bytegleich. Dieselbe Konvertierung lief über die drei Spielstände in `%APPDATA%\neuland\saves\`. Dorthin habe ich
`saves/` und `settings.json` aus dem alten Ordner kopiert. Der alte Ordner liegt noch da und kann gelöscht werden.

## Geprüft

- `tools\build-win.cmd setup`: Release-Build, ctest grün (inklusive der konvertierten Fixtures und der
  Determinismus-Hashes, die sich durch die Umbenennung nicht ändern können), dazu
  `neuland-0.1.0-win64-setup.exe` (16,2 MB).
- Debug mit `-DNEULAND_WERROR=ON` (CI-Maßstab): grün.
- `neuland.exe --load %APPDATA%\neuland\saves\rene22.sav`: Fenster „Neuland“, `cache=…\Roaming\neuland\`, der
  Spielstand lädt (Tick 12880, Karte 'Neuland' 512²).

## Was außerhalb des Repos bleibt

- **Lokaler Ordner:** Der Checkout trägt lokal noch den alten Ordnernamen. Nach dem Umbenennen `build/` und `cmake-build-*`
  löschen, denn CMake-Cache und `NEULAND_SOURCE_DIR` tragen absolute Pfade. CLion öffnet das Projekt dann neu.
- **Env-Vars:** Wer `…_DXC_DIR`, `…_CLION_BIN` oder `…_INNO_DIR` mit dem alten Präfix gesetzt hatte, muss sie auf
  `NEULAND_*` umstellen.
- **Git-History:** Ältere Commit-Messages tragen den alten Namen. Sie umzuschreiben bräuchte einen Force-Push und
  ist nicht passiert.
- **Karte „Neuland“:** `assets/defs/islands_512.json` hieß schon vorher so. Dass Spiel und große Karte jetzt
  denselben Namen tragen, ist Absicht und kein Konflikt.
