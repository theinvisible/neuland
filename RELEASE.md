# Release process

A tag `vX.Y.Z` makes `.github/workflows/release.yml` build three packages and publish them as a GitHub release
(devlog 068, modelled on proton-forge):

| File | For | Built in |
|---|---|---|
| `neuland-X.Y.Z-win64-setup.exe` | Windows 10/11, 64-bit | `windows-latest`, preset `windows-msvc-release` + target `setup` (Inno Setup) |
| `neuland_X.Y.Z.resolute_amd64.deb` (package version `X.Y.Z~resolute`) | Ubuntu 26.04 and newer | container `ubuntu:26.04`, `packaging/build-deb.sh` |
| `Neuland-X.Y.Z-x86_64.flatpak` | any Linux distribution | `ubuntu-24.04`, `flatpak-builder`, runtime `org.freedesktop.Platform` |

The release text is this version's section of `CHANGELOG.md` plus the installation instructions. GitHub appends the
list of commits or PRs.

## Step by step

### 1. Bump the version

In `CMakeLists.txt`:

```cmake
project(neuland VERSION 0.2.0 LANGUAGES C CXX)
```

**Required:** the tag has to carry exactly this version. `prepare` refuses a tag `vX.Y.Z` whose commit says anything
else. Nothing rewrites the file during the release: what it says is what the setup, the packages
(`neuland --version`) and every build of that commit report. Only plain `vX.Y.Z` tags trigger a release;
`v0.2.0-rc1` does not.

### 2. Write the release notes

In two places. `prepare` checks both before anything is built:

- **`CHANGELOG.md`:** rename `## [Unreleased]` to `## [0.2.0] - YYYY-MM-DD` and start a new, empty
  `## [Unreleased]` above it. Write it in English and for players, not for developers: what they notice, not how it
  was built (that is what the devlogs are for). Anything players must do themselves (e.g. about old savegames) goes at
  the top. `packaging/changelog-section.sh 0.2.0` prints exactly the text that will be published.
- **`packaging/linux/io.github.theinvisible.Neuland.metainfo.xml`:** add a
  `<release version="0.2.0" date="YYYY-MM-DD">` entry at the top of `<releases>`, with a one-paragraph summary.
  Software centres show it.

### 3. Commit and push

```bash
git add CMakeLists.txt CHANGELOG.md packaging/linux/io.github.theinvisible.Neuland.metainfo.xml
git commit -m "Release Neuland 0.2.0"
git push origin main
```

Then wait for the `ci` workflow to turn green on that commit. It treats warnings as errors and the release build does
not, so a green release run says nothing about it.

### 4. Tag and push

```bash
git tag -a v0.2.0 -m "Neuland 0.2.0"
git push origin v0.2.0
```

### 5. Wait

Under *Actions → release*, `prepare` runs first, then `windows`, `deb` and `flatpak` in parallel, and finally
`publish`. The whole run takes a good 20 minutes; `deb` is the slowest job. The release then appears under *Releases*.
You can still edit its text there, for example to add screenshots.

## Dry run without a release

Started by hand on a branch, the workflow builds all three packages with the version from `CMakeLists.txt`, uploads
them as artifacts of the run and skips `publish`:

```bash
gh workflow run release.yml --ref <branch>
gh run watch
```

GitHub only offers the "Run workflow" button once the workflow file is on `main`.

## Rebuilding a release

If a package job fails because of the runner or the network, *Re-run failed jobs* in the run is enough. If the commit
itself is broken, do not move the tag: bump the version (`0.2.1`) and tag again. To start the workflow by hand for an
existing tag: `gh workflow run release.yml --ref v0.2.0`.

## Building locally

```bash
# .deb for the distribution you are running (dependencies: packaging/build-depends.txt)
NEULAND_RUN_TESTS=1 bash packaging/build-deb.sh . build/deb

# .deb exactly as the release builds it, in Docker
docker run --rm -v "$PWD":/src:ro -v "$PWD/build/deb":/out ubuntu:26.04 bash -c \
  'apt-get update && grep -vE "^\s*(#|$)" /src/packaging/build-depends.txt | xargs apt-get install -y --no-install-recommends \
   && NEULAND_VERSION_SUFFIX=~resolute bash /src/packaging/build-deb.sh /src /out'

# Flatpak (needs flatpak-builder)
flatpak-builder --user --install-deps-from=flathub --force-clean --install \
    build/flatpak packaging/flatpak/io.github.theinvisible.Neuland.yml
flatpak run io.github.theinvisible.Neuland
```

Windows: `tools\build-win.cmd setup` (see "Setup EXE" in the README).

## Checklist

- [ ] `sim_tests` pass, CI on `main` is green
- [ ] Game started once on Windows and on Linux, one match played for a while
- [ ] `CHANGELOG.md`: `[Unreleased]` → `[X.Y.Z] - date`, new empty `[Unreleased]`
- [ ] Metainfo: `<release version="X.Y.Z">`
- [ ] `CMakeLists.txt`: `project(neuland VERSION X.Y.Z …)`
- [ ] Commit pushed to `main`
- [ ] Tag `vX.Y.Z` pushed
- [ ] `release` workflow green, release has three files
- [ ] Setup EXE installed **and started** on a Windows machine
- [ ] .deb installed and started on Ubuntu 26.04, Flatpak on another distribution

## Troubleshooting

- **`prepare` fails:** the message says what is missing: tag ≠ CMakeLists, no CHANGELOG section, or no `<release>` in
  the metainfo.
- **`windows`: no target `setup`:** Inno Setup was not found. The "Inno Setup" step installs it through Chocolatey;
  the configure log names the `ISCC` it found.
- **`deb`: package not found in the container:** package names change between Ubuntu releases (the `t64` renames, for
  example). Adjust `packaging/build-depends.txt` and the `Recommends` in `debian/control`.
- **`flatpak`: network error during configure:** FetchContent needs the network. The manifest allows it with
  `build-args: --share=network`, which must stay.
- **`flatpak`: runtime missing:** set `runtime-version` in the manifest to a version Flathub offers
  (`flatpak remote-ls flathub --runtime | grep freedesktop.Platform`).

## Visibility

The repository is private, so only people with access to it can see releases and their files. To supply testers
without access, download the files from the release and pass them on yourself. Actions minutes of private repositories
count against the quota, Windows minutes twice.
