# Release-Ablauf

Ein Tag `vX.Y.Z` baut über `.github/workflows/release.yml` drei Pakete und veröffentlicht sie als GitHub-Release
(Devlog 068, Vorbild: proton-forge):

| Datei | Für | gebaut in |
|---|---|---|
| `neuland-X.Y.Z-win64-setup.exe` | Windows 10/11, 64 Bit | `windows-latest`, Preset `windows-msvc-release` + Target `setup` (Inno Setup) |
| `neuland_X.Y.Z.resolute_amd64.deb` (Paketversion `X.Y.Z~resolute`) | Ubuntu 26.04 und neuer | Container `ubuntu:26.04`, `packaging/build-deb.sh` |
| `Neuland-X.Y.Z-x86_64.flatpak` | jede Linux-Distribution | `ubuntu-24.04`, `flatpak-builder`, Runtime `org.freedesktop.Platform` |

Der Text des Releases besteht aus dem Abschnitt dieser Version in `CHANGELOG.md` und der Installationsanleitung.
GitHub hängt die Liste der Commits bzw. PRs an.

## Schritt für Schritt

### 1. Version anheben

In `CMakeLists.txt`:

```cmake
project(neuland VERSION 0.2.0 LANGUAGES C CXX)
```

**Pflicht:** der Tag muss genau diese Version tragen. `prepare` lehnt einen Tag `vX.Y.Z` ab, dessen Commit etwas
anderes sagt. Nichts schreibt die Datei während des Releases um: was dort steht, melden Setup, Pakete
(`neuland --version`) und jeder Build aus diesem Stand. Nur nackte Tags `vX.Y.Z` lösen ein Release aus,
`v0.2.0-rc1` nicht.

### 2. Release-Notizen schreiben

An zwei Stellen. `prepare` prüft beide, bevor irgendetwas gebaut wird:

- **`CHANGELOG.md`:** `## [Unreleased]` in `## [0.2.0] - JJJJ-MM-TT` umbenennen und darüber ein neues, leeres
  `## [Unreleased]` anlegen. Geschrieben wird für Spieler, nicht für Entwickler: was man merkt, nicht wie es gebaut
  ist (dafür gibt es die Devlogs). Was ein Spieler selbst tun muss (z. B. alte Spielstände), steht oben.
  `packaging/changelog-section.sh 0.2.0` zeigt genau den Text, der veröffentlicht wird.
- **`packaging/linux/io.github.theinvisible.Neuland.metainfo.xml`:** oben in `<releases>` einen Eintrag
  `<release version="0.2.0" date="JJJJ-MM-TT">` mit einem Absatz Zusammenfassung. Den zeigen Software-Center an.

### 3. Committen und pushen

```bash
git add CMakeLists.txt CHANGELOG.md packaging/linux/io.github.theinvisible.Neuland.metainfo.xml
git commit -m "Release Neuland 0.2.0"
git push origin main
```

### 4. Taggen und pushen

```bash
git tag -a v0.2.0 -m "Neuland 0.2.0"
git push origin v0.2.0
```

### 5. Warten

Unter *Actions → release* laufen `prepare`, dann `windows`, `deb` und `flatpak` parallel (je 15–30 min, der erste
Lauf holt alle Abhängigkeiten per FetchContent), zuletzt `publish`. Danach steht das Release unter *Releases*.
Den Text kann man dort nachträglich bearbeiten, etwa um Screenshots anzuhängen.

## Probelauf ohne Release

Auf einem Branch von Hand gestartet, baut der Workflow alle drei Pakete mit der Version aus `CMakeLists.txt`,
lädt sie als Artefakte des Laufs hoch und überspringt `publish`:

```bash
gh workflow run release.yml --ref <branch>
gh run watch
```

GitHub bietet den Knopf „Run workflow" erst an, wenn die Workflow-Datei auf `main` liegt.

## Ein Release neu bauen

Schlägt ein Paket-Job fehl (Runner, Netz), reicht *Re-run failed jobs* im Lauf. Ist ein Fehler im Stand selbst, wird
kein Tag verschoben: Version anheben (`0.2.1`) und neu taggen. Von Hand für einen bestehenden Tag:
`gh workflow run release.yml --ref v0.2.0`.

## Lokal bauen

```bash
# .deb für die laufende Distribution (Abhängigkeiten: packaging/build-depends.txt)
NEULAND_RUN_TESTS=1 bash packaging/build-deb.sh . build/deb

# .deb genau wie die CI, in Docker
docker run --rm -v "$PWD":/src:ro -v "$PWD/build/deb":/out ubuntu:26.04 bash -c \
  'apt-get update && grep -vE "^\s*(#|$)" /src/packaging/build-depends.txt | xargs apt-get install -y --no-install-recommends \
   && NEULAND_VERSION_SUFFIX=~resolute bash /src/packaging/build-deb.sh /src /out'

# Flatpak (braucht flatpak-builder)
flatpak-builder --user --install-deps-from=flathub --force-clean --install \
    build/flatpak packaging/flatpak/io.github.theinvisible.Neuland.yml
flatpak run io.github.theinvisible.Neuland
```

Windows: `tools\build-win.cmd setup` (siehe README, „Setup-EXE").

## Checkliste

- [ ] `sim_tests` grün, CI auf `main` grün
- [ ] Spiel unter Windows und Linux einmal gestartet, eine Partie angespielt
- [ ] `CHANGELOG.md`: `[Unreleased]` → `[X.Y.Z] - Datum`, neues leeres `[Unreleased]`
- [ ] Metainfo: `<release version="X.Y.Z">`
- [ ] `CMakeLists.txt`: `project(neuland VERSION X.Y.Z …)`
- [ ] Commit auf `main` gepusht
- [ ] Tag `vX.Y.Z` gepusht
- [ ] Workflow `release` grün, Release mit drei Dateien
- [ ] Setup-EXE auf einem Windows-Rechner installiert **und gestartet**
- [ ] .deb auf Ubuntu 26.04 und Flatpak auf einer anderen Distribution installiert und gestartet

## Fehlersuche

- **`prepare` scheitert:** Die Meldung sagt, was fehlt: Tag ≠ CMakeLists, kein CHANGELOG-Abschnitt oder kein
  `<release>` in der Metainfo.
- **`windows`: kein Target `setup`:** Inno Setup wurde nicht gefunden. Der Schritt „Inno Setup" installiert es per
  Chocolatey; das Configure-Log nennt den gefundenen `ISCC`.
- **`deb`: Paket fehlt im Container:** Paketnamen ändern sich zwischen Ubuntu-Versionen (etwa `t64`-Umbenennungen).
  `packaging/build-depends.txt` und die `Recommends` in `debian/control` anpassen.
- **`flatpak`: Netzfehler beim Configure:** FetchContent braucht Netz. Das Manifest erlaubt es mit
  `build-args: --share=network`, das darf nicht verschwinden.
- **`flatpak`: Runtime fehlt:** `runtime-version` im Manifest auf eine Version stellen, die Flathub anbietet
  (`flatpak remote-ls flathub --runtime | grep freedesktop.Platform`).

## Sichtbarkeit

Das Repo ist privat. Releases und ihre Dateien sehen deshalb nur Personen mit Zugriff auf das Repo. Wer Tester ohne
Zugriff beliefern will, lädt die Dateien aus dem Release herunter und gibt sie selbst weiter. Actions-Minuten
zählen bei privaten Repos aufs Kontingent, Windows-Minuten doppelt.
