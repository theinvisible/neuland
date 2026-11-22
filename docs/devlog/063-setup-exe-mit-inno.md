# 063 — Setup-EXE mit Inno Setup

**Auftrag (2026-11-22):** „Es soll eine Setup-EXE mit Inno gebaut werden." Nachgeschoben: „Nach der Installation soll
auch gleich gefragt werden, ob das Spiel gestartet werden soll."

## Ergebnis

```
tools\build-win.cmd setup                   # release bauen + ctest, dann die Setup-EXE
cmake --build --preset windows-msvc-setup   # nur die Setup-EXE (Release-Build muss stehen)
```

Das liefert `build/windows-msvc-release/dist/neuland-0.1.0-win64-setup.exe`, **16,2 MB**. Das ZIP aus demselben
Stage-Ordner hat 15,6 MB, ausgepackt sind es 24 MB.

Am Spiel selbst hat sich nichts geändert. Die Exe ist seit dem ZIP-Paket ohnehin vollständig statisch (auch die CRT),
`paths::init` findet `assets/` neben der Exe, und geschrieben wird nur nach `%APPDATA%\neuland\` (`SDL_GetPrefPath`).
Ein schreibgeschützter Programmordner stört deshalb nicht.

Was das Setup tut (`installer/neuland.iss`):

- Es installiert **ohne Admin** pro Benutzer (`PrivilegesRequired=lowest`, `{autopf}` = `%LOCALAPPDATA%\Programs`).
  Ein Dialog bietet „für alle Benutzer“ an, das braucht dann UAC.
- Sprache Deutsch oder Englisch. Startmenü: neuland, LIESMICH, Deinstallieren. Eine Desktop-Verknüpfung ist
  optional und standardmäßig aus.
- **Abschlussseite:** „neuland starten“ ist angehakt, „LIESMICH anzeigen“ nicht. „Fertigstellen“ startet das Spiel
  sofort. Das Spiel startet mit `runasoriginaluser`: Auch nach einer erhöhten Installation läuft es unter dem
  angemeldeten Benutzer, sonst lägen Spielstände im `%APPDATA%` des Admin-Kontos.
- Beim **Update** schließt das Setup ein laufendes Spiel über den Restart Manager (`CloseApplications=yes`).
  Neu gestartet wird es dabei nicht (`RestartApplications=no`), das übernimmt die Checkbox. Dieselbe `AppId`
  sorgt dafür, dass das Setup die vorhandene Installation erkennt und die Verzeichnisseite überspringt.
- Die **Deinstallation** entfernt Programmordner, Verknüpfungen, den Uninstall-Eintrag und den Grafik-Cache
  `%APPDATA%\neuland\atlas`. Spielstände und `settings.json` bleiben liegen.

## Aufbau

- `cmake/Dist.cmake`: Das bisherige `dist` ist geteilt. **`dist-stage`** füllt den Stage-Ordner (Exe, LIESMICH,
  assets, shaders/compiled), **`dist`** packt das ZIP, **`setup`** ruft ISCC auf. Version, Stage- und Ausgabeordner
  kommen per `/D`. Das `.iss` hat für die Inno-IDE `#ifndef`-Defaults und keine eingetragene Version.
- ISCC liegt nicht im PATH. Der Inno-Installer legt es bei einer Benutzerinstallation unter
  `%LOCALAPPDATA%\Programs\Inno Setup 6` ab. CMake sucht dort, in `Program Files (x86)` und in `%NEULAND_INNO_DIR%`.
  Findet es nichts, gibt es kein Target `setup`, nur eine Statuszeile. Das ist dasselbe Muster wie beim
  `shaders`-Target ohne dxc.
- `LIESMICH.txt` beschreibt jetzt beide Wege (Setup und ZIP). Der Hinweis zu SmartScreen und Smart App Control gilt
  ausdrücklich schon für die Setup-EXE, denn auch sie ist nicht signiert.

## Geprüft

- `tools\build-win.cmd setup`: Build grün, ctest grün (Release, 8 s), Setup gebaut. `windows-msvc-dist` liefert das
  ZIP weiter wie vorher.
- `setup.exe /VERYSILENT /CURRENTUSER /DIR=…`: Installiert sind `neuland.exe`, `LIESMICH.txt`, 84 Asset-Dateien und
  `shaders/compiled`, dazu drei Startmenü-Einträge. Das installierte Spiel meldet `paths: root=<Installationsordner>`
  und rendert die Demo-Siedlung.
- Der Assistent wurde einmal interaktiv durchlaufen: Abschlussseite wie oben, „Fertigstellen“ startet
  `<Installationsordner>\neuland.exe`.
- `unins000.exe /VERYSILENT`: Ordner, Startmenü, Uninstall-Schlüssel und `atlas/` sind weg, `saves/` (drei
  Spielstände) und `settings.json` bleiben.

## Stolpersteine

- Das Fenster des Assistenten gehört nicht zur gestarteten `…-setup.exe`. Es gehört einem zweiten Prozess
  `…-setup.tmp`, den der Stub entpackt. Wer den Assistenten skriptet, sucht das Fenster über `MainWindowTitle`
  („Setup - neuland 0.1.0“), nicht über die PID oder `FindWindow(null, "neuland")`. Letzteres traf auch noch ein
  Spiel aus dem vorigen Lauf.
- Beim Update fehlt die Verzeichnisseite. Ein fest abgezähltes „Enter, Enter, Enter, Enter“ landet deshalb schon auf
  „Fertigstellen“.

## Offen

- Kein Icon. Das Repo hat kein `.ico`, die Exe keine Ressource, also zeigen Setup und Verknüpfungen das
  Standard-Icon. Ein eigenes Icon wäre ein `.rc` an `neuland` plus `SetupIconFile`.
- Kein CI-Schritt. Der Windows-Runner hat kein Inno, nachrüsten ließe es sich mit `choco install innosetup`.
- Nicht signiert. SmartScreen warnt beim Setup genauso wie vorher bei der Exe.
