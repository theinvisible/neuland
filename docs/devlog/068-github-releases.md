# 068 — GitHub-Releases: Setup-EXE, .deb und Flatpak

**Auftrag (2026-12-15):** „github releases bauen wie in /home/rene/DEV/proton-forge bitte“. Auf Rückfrage: Windows
als Setup-EXE, Linux als Flatpak und als `.deb` für Ubuntu 26.04. Die Notizen kommen aus einer `CHANGELOG.md` wie in
proton-forge, das erste Release ist v0.1.0.

## Ergebnis

Ein Tag `vX.Y.Z` startet `.github/workflows/release.yml`:

| Job | läuft auf | liefert |
|---|---|---|
| `prepare` | ubuntu-latest | prüft: Tag = `project(neuland VERSION …)`, Abschnitt `[X.Y.Z]` in `CHANGELOG.md`, `<release>` in der Metainfo |
| `windows` | windows-latest | `neuland-X.Y.Z-win64-setup.exe` (Preset `windows-msvc-release`, `ctest`, Target `setup`) |
| `deb` | Container `ubuntu:26.04` | `neuland_X.Y.Z.resolute_amd64.deb`, vorher `sim_tests` mit GCC 15 |
| `flatpak` | ubuntu-24.04 | `Neuland-X.Y.Z-x86_64.flatpak` (Runtime `org.freedesktop.Platform` 26.08) |
| `publish` | ubuntu-latest | ein Release mit allen drei Dateien; der Text ist der CHANGELOG-Abschnitt plus Installationsanleitung |

Der Aufbau folgt proton-forge: dieselbe Versionsprüfung, `packaging/changelog-section.sh` unverändert übernommen,
Pakete als Artefakte `neuland-*`, die `publish` einsammelt. Auf einem Branch von Hand gestartet, ist der Lauf ein
**Probelauf**: alle Pakete werden gebaut, `publish` wird übersprungen. Den Ablauf beschreibt [RELEASE.md](../../RELEASE.md).

![Das Flatpak läuft: Demo-Siedlung, Daten aus /app/share/neuland, das neue Icon in der Titelleiste](img/068-flatpak.png)

## Umsetzung

- **Installiertes Layout.** `paths::init` kennt einen dritten Ort: `<exe>/../share/neuland`. So liegt die Exe unter
  `/usr/bin` bzw. `/app/bin` und die Daten unter `share/neuland/{assets,shaders/compiled}`. Der Dev-Loop ändert sich
  nicht, weil es unter `build/<preset>/` kein `share/neuland` gibt. ZIP und Setup-EXE behalten das Ordner-Layout.
- **`install()` nur unter Linux, in der Komponente `neuland`.** plutovg und plutosvg haben eigene `install()`-Regeln
  (Header, `.a`, `.pc`, CMake-Config). Ein schlichtes `cmake --install` legte sie mit ins Paket. Die Pakete
  installieren deshalb nur `--component neuland`. Das Flatpak baut aus demselben Grund mit `buildsystem: simple` statt
  `cmake-ninja`.
- **Nur glibc als feste Abhängigkeit.** `-static-libstdc++ -static-libgcc` am Target `neuland`. SDL lädt X11,
  Wayland, Vulkan und Ton ohnehin per `dlopen`. `dpkg-shlibdeps` ermittelt die `Depends` (nur `libc6`). Die Laufzeit-
  bibliotheken stehen unter `Recommends`. Das Paket ist trotzdem an die glibc von 26.04 gebunden, deshalb baut der Job
  in genau diesem Container.
- **`neuland --version`** gibt `neuland X.Y.Z` aus, bevor SDL startet. Damit prüfen die Paket-Jobs ohne Display, dass
  das installierte Paket startet. Die Version kommt aus `PROJECT_VERSION`.
- **Flatpak aus dem Arbeitsstand.** proton-forge baut aus dem Tag-Archiv von GitHub. Neuland ist ein privates Repo,
  das Archiv gäbe es nur mit Token. Das Manifest nimmt deshalb `type: dir` (ohne `build/`, `.git`, `art/`). Weil CMake
  die Abhängigkeiten per FetchContent holt, darf der Build-Schritt ins Netz (`build-args: --share=network`), das
  laufende Spiel nicht. Spielstände liegen im Flatpak unter `~/.var/app/io.github.theinvisible.Neuland/data/neuland/`.
- **Neu:** App-Icon (`packaging/linux/*.svg`, Insel mit Haus und Schiff), `.desktop`, AppStream-Metainfo,
  `debian/control`, `packaging/build-deb.sh`, `packaging/build-depends.txt`, `CHANGELOG.md`, `RELEASE.md`.

## Messwerte

Lokal nachgestellt: der `deb`-Job in `docker run ubuntu:26.04`, der `flatpak`-Job in `ubuntu:24.04` (privilegiert,
flatpak-builder 1.4.2 wie auf dem Runner). Den `windows`-Job konnte ich nicht nachstellen.

| | .deb (Ubuntu 26.04) | Flatpak |
|---|---|---|
| Datei | 14,5 MB | 14 MB (plus 56 MB `.Debug`-Erweiterung im Repo, nicht im Bundle) |
| installiert | 21,9 MB, Exe gestrippt 8,0 MB | Runtime `org.freedesktop.Platform` 26.08 kommt von Flathub |
| feste Abhängigkeit | `libc6 (>= 2.43)` | – |
| Dauer im Container | 223 s, davon `sim_tests` mit GCC 15.2: 9,2 s, grün | 590 s, davon der Großteil Runtime und SDK laden |
| Rauchtest | `apt install`, `neuland --version`, Assets und SPIR-V vorhanden | `flatpak-builder --run … --version`, Bundle installierbar |

Danach habe ich beide Pakete gestartet:
- den per `cmake --install` installierten Baum (wie im .deb) mit leerem `XDG_DATA_HOME`
- das Flatpak-Bundle auf dem Entwicklungsrechner (`--user`, danach mit `--delete-data` wieder entfernt)

Beide zeigen die Demo-Siedlung. Das Log nennt `root=…/share/neuland` bzw. `root=/app/share/neuland` und
`cache=~/.var/app/io.github.theinvisible.Neuland/data/neuland/`.

### Probelauf in GitHub Actions

Run 49580466197, von Hand auf `main` gestartet (`fc3ba9b`): alle Paket-Jobs grün, `publish` übersprungen.

| Job | Dauer | Artefakt |
|---|---|---|
| `prepare` | < 1 min | – |
| `windows` | 12 min | 15 MB |
| `deb` | 21 min (über 7 min davon laden die Build-Pakete) | 13 MB |
| `flatpak` | 7 min | 13 MB |

Auf demselben Commit sitzt der Tag `v0.1.0`. Sein Lauf (49585852408) hat das erste Release mit allen drei Dateien
veröffentlicht.

## Stolpersteine

- **Fremde `install()`-Regeln.** Das erste `cmake --install` legte `include/plutovg`, `lib/libplutosvg.a`,
  `lib/pkgconfig` und `lib/cmake` neben das Spiel. Die Lösung ist die Komponente `neuland` (siehe oben), nicht das
  Abschalten fremder Regeln.
- **`dpkg-shlibdeps` brach still ab.** Es verlangt im Hilfs-`debian/control` ein Feld `Architecture`. Ohne es schlug
  die Zuweisung `DEPENDS="$(…)"` fehl, und `set -e` beendete das Skript ohne Meldung. Die CI hätte dann den letzten
  Log-Satz als Paketpfad gelesen. `build-deb.sh` meldet jetzt per `trap … ERR` Zeile und Befehl.
- **`flatpak run` ohne D-Bus.** Im Container (der Runner hat ebenfalls keine Desktop-Sitzung) endet `flatpak run` mit „Could not
  connect: No such file or directory“, auch unter `dbus-run-session`. Das Installieren des Bundles geht. Der Rauchtest
  startet die Exe deshalb mit `flatpak-builder --run` in derselben Sandbox.
- **Scheinbar leeres Bild.** Die erste Aufnahme des Flatpaks zeigte nur Meer. Der Mauszeiger stand am Fensterrand, und
  das Rand-Scrollen hatte die Kamera in 20 s an die Kartenecke gefahren. Eine Aufnahme nach 8 s zeigt dieselbe
  Siedlung wie der native Build.
- **glibc 2.43.** Ubuntu 26.04 bringt glibc 2.43 mit, also startet das .deb nicht auf 24.04. Das ist so gewollt (ein
  Paket pro Distribution wie in proton-forge). Für alle anderen gibt es das Flatpak.
- **Drei, nicht vier Bevölkerungsstufen.** Der erste Entwurf von CHANGELOG und Metainfo zählte falsch; geprüft gegen
  `population.json`.
- **Rote CI auf `main` übersehen.** Seit Devlog 067 brach `windows-msvc` ab: `workerCycle(w.tick, b)` in
  `game/workers.cpp` kürzte `u64` stillschweigend auf `u32` (C4244, mit `/WX` ein Fehler). GCC meldet das mit unseren
  Schaltern nicht, und der Release-Build läuft ohne `/WX`, also blieb der Probelauf grün. Jetzt steht dort ein Cast; das
  Ergebnis ist dasselbe (nur Ansicht). Vor einem Tag gehört der Blick auf die CI dazu, wie es die Checkliste sagt.
- **GitHub macht aus `~` einen Punkt.** Aus `neuland_0.1.0~resolute_amd64.deb` wurde beim Hochladen
  `neuland_0.1.0.resolute_amd64.deb`; der Befehl im Release-Text lief ins Leere. Der Probelauf konnte das nicht zeigen,
  weil er `publish` überspringt. Der Text von v0.1.0 ist von Hand korrigiert, `build-deb.sh` schreibt den Punkt jetzt
  selbst. Die Paketversion bleibt `0.1.0~resolute`.

## Offen

- `gfx/math3d.h(104)`: MSVC warnt nur im optimierten Build vor einer möglichen Division durch 0 (C4723). Die CI baut
  Debug und sieht das nicht.
- ~~Die Setup-EXE hat kein eigenes Icon.~~ Nachgetragen nach v0.1.0: `packaging/windows/neuland.rc` bettet `neuland.ico`
  in die Exe ein (Explorer, Startmenü, Taskleiste; SDL nimmt es auch fürs Fenster), `SetupIconFile` in die Setup-EXE.
  Quelle bleibt das SVG unter `packaging/linux`, nach einer Änderung `py -3 tools/make_ico.py` laufen lassen.
- Lizenz: Es gibt keine LICENSE-Datei; Metainfo und Paket sagen „proprietär“.
- Das Repo ist privat. Releases sehen nur Personen mit Zugriff.
