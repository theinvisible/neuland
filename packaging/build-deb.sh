#!/bin/bash
#
# Baut das Debian-Paket von Neuland (Devlog 068).
#
# Ein Bauweg fuer alle: .github/workflows/release.yml ruft dieses Skript im Container ubuntu:26.04 auf, lokal
# geht es genauso. Wer das Paket anders bauen will, aendert es hier.
#
# Nutzung: packaging/build-deb.sh [quellordner] [ausgabeordner]
#
# Beide sind per Vorgabe das aktuelle Verzeichnis. Der Quellbaum wird vor dem Bauen kopiert: der Arbeitsstand
# soll keine Build-Artefakte oder root-eigenen Dateien einsammeln.
#
# Fortschritt geht per log() nach stdout. Die LETZTE Zeile von stdout ist der Pfad des fertigen Pakets:
#
#     deb="$(bash packaging/build-deb.sh "$src" "$out" | tail -n1)"
#
# Umgebungsvariablen:
#
#     NEULAND_VERSION_SUFFIX=~x   haengt etwas an die Paketversion, z. B. ~resolute. Die Tilde sortiert vor der
#                                 nackten Version (Debian-Konvention fuer distributionsgebundene Pakete).
#     NEULAND_RUN_TESTS=1         baut und startet vor dem Packen auch sim_tests (ctest). Die CI setzt es:
#                                 so laufen die Determinismus-Tests einmal mit dem Compiler der Zieldistribution.
#
# Die Exe haengt fest nur an glibc (libstdc++ ist statisch gelinkt, CMakeLists.txt). Weil sie gegen die glibc
# des Bausystems gelinkt wird, laeuft das Paket nur auf diesem Stand oder neuer — deshalb baut die CI es in
# genau der Distribution, fuer die es gedacht ist.

set -euo pipefail

SRC="${1:-$PWD}"
OUT="${2:-$PWD}"

log() { printf '==> %s\n' "$*"; }
die() { printf 'build-deb: %s\n' "$*" >&2; exit 1; }

[[ -f "$SRC/CMakeLists.txt" ]] || die "$SRC/CMakeLists.txt fehlt — ist das der Quellordner?"
[[ -f "$SRC/debian/control" ]] || die "$SRC/debian/control fehlt"

SRC="$(cd "$SRC" && pwd)"
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"

# Version allein aus CMakeLists.txt.
VERSION="$(grep -oP 'project\(neuland VERSION \K[0-9]+\.[0-9]+\.[0-9]+' "$SRC/CMakeLists.txt" || true)"
[[ -n "$VERSION" ]] || die "keine Version in $SRC/CMakeLists.txt gefunden"
PKG_VERSION="${VERSION}${NEULAND_VERSION_SUFFIX:-}"
PACKAGE_NAME="neuland"
ARCH="$(dpkg --print-architecture)"
log "Neuland $PKG_VERSION ($ARCH)"

for tool in cmake ninja g++ dpkg-deb dpkg-shlibdeps; do
    command -v "$tool" >/dev/null 2>&1 \
        || die "$tool fehlt — Pakete aus packaging/build-depends.txt installieren"
done

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
# set -e bricht sonst ohne Meldung ab (etwa in einer Zuweisung aus $(...)).
trap 'printf "build-deb: Abbruch in Zeile %s: %s\n" "$LINENO" "$BASH_COMMAND" >&2' ERR

# ---------------------------------------------------------------- Kopie des Quellbaums
BUILD_SRC="$WORK/src"
log "kopiere den Quellbaum"
mkdir -p "$BUILD_SRC"
tar -C "$SRC" \
    --exclude='./.git' \
    --exclude='./build' \
    --exclude='./cmake-build-*' \
    --exclude='./.flatpak-builder' \
    --exclude='./art' \
    --exclude='*.deb' \
    -cf - . | tar -C "$BUILD_SRC" -xf -

# ---------------------------------------------------------------- Bauen
# Release mit Debug-Infos wie das Preset linux-gcc-release; strip spart danach den Grossteil.
BUILD="$WORK/build"
TESTS=OFF
[[ "${NEULAND_RUN_TESTS:-0}" == "1" ]] && TESTS=ON
log "baue (der erste Lauf holt SDL3 & Co. per FetchContent und dauert ein paar Minuten)"
cmake -S "$BUILD_SRC" -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DNEULAND_BUILD_TESTS="$TESTS" -DNEULAND_BUILD_TOOLS=OFF >/dev/null \
    || die "cmake configure fehlgeschlagen"
cmake --build "$BUILD" --target neuland >/dev/null || die "Build fehlgeschlagen"
if [[ "$TESTS" == ON ]]; then
    log "baue und starte sim_tests"
    cmake --build "$BUILD" --target sim_tests >/dev/null || die "Build von sim_tests fehlgeschlagen"
    # Ausgabe nach stderr: stdout gehoert dem Paketpfad in der letzten Zeile.
    ctest --test-dir "$BUILD" --output-on-failure -j "$(nproc)" >&2 || die "sim_tests fehlgeschlagen"
fi

# ---------------------------------------------------------------- Stage
PACKAGE_DIR="$WORK/${PACKAGE_NAME}_${PKG_VERSION}_${ARCH}"
log "installiere nach $PACKAGE_DIR"
DESTDIR="$PACKAGE_DIR" cmake --install "$BUILD" --component neuland --strip >/dev/null || die "cmake --install fehlgeschlagen"
[[ -x "$PACKAGE_DIR/usr/bin/neuland" ]] || die "keine Exe unter usr/bin/neuland"
[[ -f "$PACKAGE_DIR/usr/share/neuland/assets/defs/buildings.json" ]] || die "Assets fehlen unter usr/share/neuland"

DOC="$PACKAGE_DIR/usr/share/doc/${PACKAGE_NAME}"
mkdir -p "$DOC"
cat >"$DOC/copyright" <<'EOF'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: neuland
Source: https://github.com/theinvisible/neuland

Files: *
Copyright: 2026 Rene Hadler
License: proprietary
 Alle Rechte vorbehalten. Testversion zur Weitergabe an Tester.

Files: SDL3, Dear ImGui, plutovg, plutosvg, nlohmann/json, stb (statisch gelinkt)
License: Zlib / MIT / Public-Domain
 Die Lizenztexte stehen in den jeweiligen Projekten.
EOF
# Der Abschnitt dieser Version aus CHANGELOG.md, im Debian-Format.
{
    printf '%s (%s) stable; urgency=medium\n\n' "$PACKAGE_NAME" "$PKG_VERSION"
    if notes="$(bash "$BUILD_SRC/packaging/changelog-section.sh" "$VERSION" "$BUILD_SRC/CHANGELOG.md" 2>/dev/null)"; then
        printf '%s\n' "$notes" | sed -e 's/^/  /'
    else
        printf '  * Neuland %s\n' "$VERSION"
    fi
    printf '\n -- Rene Hadler <noreply@users.noreply.github.com>  %s\n' "$(date -R)"
} | gzip -9n >"$DOC/changelog.gz"
find "$PACKAGE_DIR/usr" -type d -exec chmod 755 {} +
find "$PACKAGE_DIR/usr" -type f -exec chmod 644 {} +
chmod 755 "$PACKAGE_DIR/usr/bin/neuland"

# ---------------------------------------------------------------- control
# Depends aus den tatsaechlich gelinkten Bibliotheken (glibc in der Version des Bausystems).
mkdir -p "$WORK/shlibs/debian" "$PACKAGE_DIR/DEBIAN"
printf 'Source: neuland\n\nPackage: neuland\nArchitecture: any\n' >"$WORK/shlibs/debian/control"
SHLIBS="$(cd "$WORK/shlibs" && dpkg-shlibdeps -O "$PACKAGE_DIR/usr/bin/neuland")" \
    || die "dpkg-shlibdeps fehlgeschlagen"
DEPENDS="$(printf '%s\n' "$SHLIBS" | sed -n 's/^shlibs:Depends=//p')"
[[ -n "$DEPENDS" ]] || die "dpkg-shlibdeps hat keine Abhaengigkeiten ermittelt"
log "Depends: $DEPENDS"

INSTALLED_SIZE="$(du -sk "$PACKAGE_DIR/usr" | cut -f1)"
sed -e "s/@VERSION@/${PKG_VERSION}/" \
    -e "s/@DEPENDS@/${DEPENDS}/" \
    -e "s/^Architecture: .*/Architecture: ${ARCH}/" \
    -e "s|^Homepage:|Installed-Size: ${INSTALLED_SIZE}\nHomepage:|" \
    "$BUILD_SRC/debian/control" >"$PACKAGE_DIR/DEBIAN/control"
chmod 644 "$PACKAGE_DIR/DEBIAN/control"
grep -q '^Installed-Size:' "$PACKAGE_DIR/DEBIAN/control" \
    || die "Installed-Size fehlt — hat debian/control sein Homepage-Feld verloren?"

# ---------------------------------------------------------------- Paket
log "baue das Paket"
dpkg-deb --build --root-owner-group "$PACKAGE_DIR" >/dev/null
# Im Dateinamen Punkt statt Tilde: GitHub benennt ~ in Release-Dateien beim Hochladen selbst in . um, und die
# Installationsanleitung nennte dann eine Datei, die es nicht gibt (v0.1.0). Die Paketversion behaelt die Tilde.
DEB="$OUT/${PACKAGE_NAME}_${PKG_VERSION//\~/.}_${ARCH}.deb"
mv -f "${PACKAGE_DIR}.deb" "$DEB"

log "$DEB"
log "installieren: sudo apt-get install ./$(basename "$DEB")"

# Der Pfad, den der Aufrufer braucht — muss die letzte Zeile auf stdout bleiben.
printf '%s\n' "$DEB"
