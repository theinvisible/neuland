# Neuland

A city builder for Windows, Linux and the browser, inspired by Anno 1602: settle islands, build production chains, satisfy your residents
and trade across the sea.

![A town with farms, houses and a mill on the coast](docs/images/town.jpg)

- **Islands** with mountain ranges, rivers, forests and coral reefs, on a map with three islands or a large one with six.
- **Production chains** for fish, bread, cloth, kites, cigars, alcohol, bricks and tools. Carts fetch every good over your roads; on stone
  roads they are faster than on dirt roads.
- **Residents** advance from pioneers to settlers to citizens, want more at each step and pay more taxes.
- **Computer opponents** in three strengths that build and trade by the same rules as you, plus native villages to trade with.
- **Ships** found new settlements and run trade routes between your islands.
- **A 3D world** you can rotate, tilt and zoom freely, with animated buildings and workers.
- **English and German**; [more languages](assets/lang/README.md) need no programming.

![An island with a mountain range, a river and a coral reef along its coast](docs/images/island.jpg)

There is no campaign, tutorial or ending yet. What changed between versions is in the [changelog](CHANGELOG.md).

## Download

The [releases](https://github.com/theinvisible/neuland/releases) have a setup for Windows 10/11, a package for Ubuntu 26.04 and
newer, and a Flatpak for any other Linux distribution. The release text explains how to install each of them. You need a
graphics card with Vulkan, or on Windows with Direct3D 12.

## About the project

Neuland has its own engine: C++20, SDL3 + SDL_GPU (Vulkan/D3D12, WebGPU in the browser), models from `assets/defs/models.json`, a HUD made of SVG
sprites, a single binary. The rest of this file is for developers and for those who want to tune the game.

Where PLAN, the devlogs and the defs speak of the **Vorbild** (the model), they mean Anno 1602 (for food consumption, for
example, devlog 042). Neuland takes only game ideas and ratios from it, no names, graphics or data. PLAN.md, THREADING.md and
the devlogs are written in German; the debug panel and the output of `sim_headless` are partly German too.

## Build

All dependencies come through CMake FetchContent (SDL3, Dear ImGui, plutosvg, nlohmann/json, doctest, stb).
The first build downloads about 150 MB and takes a few minutes.

```
# Windows (MSVC 2022, CMake/Ninja from CLion)
tools\build-win.cmd            # debug
tools\build-win.cmd release
tools\build-win.cmd setup      # release + setup EXE (Inno Setup), see "Distribution"

# Linux
sudo apt install build-essential ninja-build libx11-dev libxext-dev libwayland-dev libxkbcommon-dev \
     libegl-dev libdrm-dev libgbm-dev libasound2-dev libpulse-dev libvulkan-dev
cmake --preset linux-gcc-debug && cmake --build --preset linux-gcc-debug && ctest --preset linux-gcc-debug
```

The binaries end up in `build/<preset>/bin/`.

`ctest` runs `sim_tests` once per test file (`sim_tests.test_ai`, `sim_tests.test_roads` …), four at a time; single
cases that take as long as a whole file have an entry of their own (`sim_tests.slow1`, list `NEULAND_SLOW_TESTS` in
`CMakeLists.txt`). `ctest --preset linux-gcc-debug -R 'test_ai$'` runs one file; `sim_tests` on its own still runs
everything in one process.

Sanitizers (Linux, devlog 047): `linux-gcc-asan` (ASan+UBSan, the whole game), `linux-clang-asan` (the same with
clang), `linux-gcc-tsan` (ThreadSanitizer, `sim_tests` + `sim_headless`) and `linux-gcc-tsan-game` (the game under
TSan — this runs **only** on the Mesa driver, `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/intel_icd.json`; the NVIDIA
driver crashes the TSan runtime). Suppressions for third-party code are in `tools/sanitizers/`:
`LSAN_OPTIONS=suppressions=tools/sanitizers/lsan.supp`, `TSAN_OPTIONS=suppressions=tools/sanitizers/tsan.supp`.
Time budgets in `sim_tests` are relaxed by a factor of 10 under a sanitizer (`kTimeBudgetScale`).

### Distribution

Everything is linked statically — SDL3, Dear ImGui, plutosvg **and** the Visual C++ runtime
(`CMAKE_MSVC_RUNTIME_LIBRARY` = `/MT` or `/MTd`, set in the `if(MSVC)` block of `CMakeLists.txt`, which has to come
**before** `include(cmake/Deps.cmake)`; otherwise the FetchContent targets get a different runtime than `neuland` →
`LNK2038`). There is not a single DLL next to `neuland.exe`, and the target machine needs no VC++ redistributable.

The EXE still does not stand alone: `paths::init` (`src/platform/paths.cpp`) looks for `assets/` next to the EXE, then
under `<exe>/../share/neuland` (installed on Linux, see below), and otherwise falls back to the compiled-in
`NEULAND_SOURCE_DIR` — on someone else's machine it finds nothing there. The `dist` target packs both together:

```
cmake --build --preset windows-msvc-dist   # -> build/windows-msvc-release/dist/neuland-0.3.0-win64.zip
cmake --build --preset linux-gcc-dist      # -> .../neuland-0.3.0-linux64.zip
```

The ZIP contains `neuland.exe`, `assets/`, `shaders/compiled/` and a `LIESMICH.txt` for the player (in German, template
`cmake/LIESMICH.txt.in` — controls, `%APPDATA%\neuland\`, and the note about **Smart App Control**, which hard-blocks
unsigned EXEs on Windows 11). The PDB is left out on purpose (61 MB against an 8 MB EXE).

The assets are **not** copied to `bin/`: as soon as there is an `assets/` there, it wins over the source tree, and
changes to SVGs or defs only take effect after the next build. That is why `dist` stages in `build/<preset>/dist/` and
is not part of ALL.

#### Setup EXE (Windows, Inno Setup 6)

```
tools\build-win.cmd setup                   # build + test release, then:
cmake --build --preset windows-msvc-setup   # -> build/windows-msvc-release/dist/neuland-0.3.0-win64-setup.exe
```

The `setup` target (`cmake/Dist.cmake`) uses the same stage folder as the ZIP (`dist-stage`) and passes it to
`installer/neuland.iss` with `/D`, along with the version and the output location. CMake looks for `ISCC.exe` in
`%NEULAND_INNO_DIR%`, under `%LOCALAPPDATA%\Programs\Inno Setup 6` (Inno installed per user) and in
`Program Files (x86)/Inno Setup 6`. If it finds nothing, there is no `setup` target. The configure log says which case
applies.

The setup EXE installs for the current user without admin rights; "for all users" can be chosen in the dialog. Its
language is German or English. It adds a start menu entry and, if wanted, a desktop shortcut. On the final page
**"Launch Neuland"** is ticked, so "Finish" starts the game right away. Uninstalling removes the program folder and
`%APPDATA%\neuland\atlas`, the graphics cache of versions up to 0.1.0. Savegames and `settings.json` stay.

#### Linux packages (.deb, Flatpak)

`neuland --version` prints the version from `project(neuland VERSION …)` without starting SDL (the smoke test of the
package jobs). On Linux, CMake installs the component `neuland` in the usual layout: `bin/neuland`,
`share/neuland/{assets,shaders/compiled}` (SPIR-V only), plus the `.desktop` file, AppStream metainfo and icon from
`packaging/linux/` (app ID `io.github.theinvisible.Neuland`). Other components do not go into the package:
plutovg/plutosvg bring `install()` rules of their own. libstdc++ is linked statically, so the binary's only hard
dependency is glibc; SDL loads X11, Wayland, Vulkan and audio at run time.

```
bash packaging/build-deb.sh . build/deb      # package for the running distribution (dependencies: packaging/build-depends.txt)
flatpak-builder --user --install-deps-from=flathub --force-clean --install \
    build/flatpak packaging/flatpak/io.github.theinvisible.Neuland.yml
```

The .deb only runs on the glibc it was built against or a newer one, which is why the release builds it in
`ubuntu:26.04`. The Flatpak is built from the working tree and may use the network while building (FetchContent). Savegames are in `~/.local/share/neuland/`, for the Flatpak in
`~/.var/app/io.github.theinvisible.Neuland/data/neuland/`.

#### GitHub release

A tag `vX.Y.Z` makes `.github/workflows/release.yml` build the setup EXE, the .deb (Ubuntu 26.04) and the Flatpak and
publish them as a release. The tag has to match `project(neuland VERSION …)`, `CHANGELOG.md` needs a section `[X.Y.Z]`
and the metainfo a `<release>`. Process and checklist: [RELEASE.md](RELEASE.md).

### Browser version

The same game as WebAssembly with WebGPU (devlog 110). It needs [Emscripten](https://github.com/emscripten-core/emsdk) (tested with
7.0.5) in `EMSDK` or `H:\DEV\tools\emsdk`, and Node.js for the tools.

```
tools\build-web.cmd [debug|release]       # -> build/web-release/web
tools\build-web.cmd release test          # sim_tests as WebAssembly in Node.js
node tools/serve.mjs                      # then open http://localhost:8418/
node tools/web-check.mjs                  # checks it in Chrome without a window (about half a minute)
node tools/web-shot.mjs out.png -- --demo --skip 600
```

On Linux: `cmake --preset web-release && cmake --build --preset web-release` with `EMSDK` set. The local server is necessary because
threads in the browser need two HTTP headers. Everything in the address goes to the game: `?demo&skip=600&lang=en` is
`--demo --skip 600 --lang en`.

- **Browsers:** it needs WebGPU, threads and JSPI (`WebAssembly.Suspending`); if something is missing, the page says so. Tested on
  Windows with Firefox 162 and current versions of Chrome and Edge. Not made for phones and tablets.
- **Savegames** and settings are in the storage of the browser, separate for every address. The files are the same as on the desktop.
- **Music** is loaded after the start, so that the first download stays at about 12 MB (6 MB compressed).
- **SDL:** the WebGPU backend comes with SDL 3.6. Until then the browser version uses a fixed commit of the main branch and
  `cmake/patches/sdl-webgpu.patch`; `imgui-wgsl.patch` adds the shaders for Dear ImGui. Windows and Linux stay with the release.

**Putting it online:** `packaging/web/` has a Docker Compose project (nginx behind Traefik) that sends the headers; the host name goes
into `.env`. `NEULAND_WEB_TARGET=user@host:/path/to/html node tools/deploy-web.mjs` copies a build there. Every build gets a folder of its
own and `index.html` comes last, so nobody gets a mix of old and new files. `--stage FOLDER` only prepares the files.

### sim_headless (balancing CLI, without SDL)

```
bin\sim_headless [--minutes 10 | --ticks N] [--scenario assets/scenarios/demo.json | --no-scenario]
                 [--map assets/defs/islands_512.json] [--map-size WxH]
                 [--csv out.csv] [--every 100] [--defs <dir>] [--list] [--report] [--fill-roads] [--sail X,Y] [--save f.sav] [--load f.sav] [--quiet]
                 [--human-island N] [--opponent N[:easy|normal|hard]]... [--ai-profile <id>] [--report-all] [--csv-all out.csv] [--ai-timing]
                 [--village N[:profile]]... [--no-villages] [--no-rivers]
```

Since M21, `--village N[:profile]` places native villages instead of the map's own (`islands*.json` `village`), and
`--no-villages` leaves them out (control map without trade). The final table shows each village's stock and connected
parties, "Handel gesamt" (total trade), and for each ship its route with all stops.
`--no-rivers` (devlog 029) leaves out the map's rivers as a control map; the report counts river tiles and bridges per island.

Since M20, `--human-island`/`--opponent` set up the match (starting island, opponents per island with a preset;
replaces `ai.json` `opponents`), and `--ai-profile` gives one to every opponent without a preset of its own.
`--report-all` prints one line per game minute for each economically active party (column `P`), `--csv-all` one line per
(island, party with a Kontor) with a `player` column (the old `--csv` stays unchanged for comparisons), and
`--ai-timing` lets the parties plan separately as in the game and measures each party's thinking time (bit-identical to
the normal run). The final table shows each AI's profile, sea phase and counters.

Since M18, every run ends with a block of counters (`sim/stats.h`: `roadReach`/`roadPath` calls, water A* nodes,
candidate scans of the logistics), the most expensive single tick, the peak working set and, since M19, the occupied
`Building` slots, road tiles, `sizeof(Tile)`/`sizeof(Building)` and, with `--save`, the file size. After tick 1,
`--fill-roads` turns every free land tile of the starting island into a road of your own (a stress map for the road
passes; the behaviour changes on purpose, so compare before/after with the same switch). `--map` loads a different
island definition (other defs unchanged), `--map-size` only overrides the map size (island centres are relative).
The 768² map has no demo scenario; run it with `--map assets/defs/islands_768.json --no-scenario --opponent N…`.
Measure the 512² map with `--map assets/defs/islands_512.json --scenario assets/scenarios/demo_512.json`.

It loads defs + map, places the starting Kontor + starting ship and the scenario (a list of commands), simulates N
ticks (600 ticks = 1 game minute) and prints, per island, the storage table, a status histogram of the producers,
ticks/s and the `worldHash` (two runs must give the same hash). `--csv` writes a line
`tick,island,capacity,money,residents,houses,working,idle,<goods...>` every `--every` ticks — for tuning
`buildings.json`/`population.json`; `--report` prints gold, balance, residents per tier, houses and active producers
per game minute. Scenarios: `demo.json` (complete loop with a colony, a trade route from tick 16400 and the kite chain), `start.json` (starting
layout without a timeline), `bis_buerger.json` (the demo without sea trade — no safflower, no kites, so it stays at settlers).
`--sail X,Y` sends the starting ship there at tick 1 (land → nearest water); the final output shows each ship's state,
position, heading, remaining waypoints and hold, plus "erster Buerger bei Tick N" (first citizen at tick N) and the
storage of all settled islands. The scenario's timeline (see below) is played back tick by tick. `--list` lists all
buildings with handle, origin, efficiency, buffers (`in`/`out`; houses `T<tier> <residents>E <stock>`) and status, and
the carts by state; the header shows gold, taxes/upkeep per minute and the population per tier.

## Structure

| Directory | Contents |
|---|---|
| `src/core` | Types, math, log; `i18n.*` translation, `text_format.*` type-safe printf (devlog 069) |
| `src/sim` | Simulation — headless, no SDL, deterministic; `snapshot.*` = what the readers see (M13), `ai.*` = opponent AI, `layout.*` = search for building sites and roads (M14) |
| `src/platform` | App loop (pure rendering, without a sim accumulator since M15), window, input, ImGui integration |
| `src/gfx` | SDL_GPU device with scene pass (depth + MSAA); 3D: `math3d.h`, `camera3d.h`, `mesh_builder.h`, `model_mesh.*`, `mesh_renderer.*` (meshes, instancing), `icon_atlas.*` (preview images of the models); HUD: sprite batcher (with clip stack), atlas, SVG rasterizer, TTF font (stb_truetype) |
| `src/audio` | Sound — SDL audio voices, OGG decoder (stb_vorbis), music playlist, `soundscape.*` (SDL-free, tested) |
| `src/game` | Game logic on top of the sim (BuildMode, picking, cart/ship renderer, HUD construction `game_hud.cpp`, quick save/load); `sim_host.*` is the **only** owner of the live world and answers *what* a tick is, `sim_runner.*` *when* and *on which thread* (sim thread, buffer ring, AI planner threads, command journal). Everyone else reads a `sim::Snapshot` |
| `src/ui` | Sprite HUD (`hud.*` immediate-mode widgets, `ui_layout.h` layout math, `info_model.*` text model), an ImGui debug panel behind F1 |
| `src/data` | JSON defs → structs, `save.*` savegame (binary container + CBOR), `lang.*` language files |
| `src/tools` | `sim_headless` (balancing CLI) |
| `assets/scenarios` | Settlement scenarios (JSON) for `--demo` / `sim_headless` |
| `assets/lang` | Languages: one JSON file each; [how to translate](assets/lang/README.md) |
| `assets/svg` | HUD sprites and goods icons (SVG) — the world comes from `assets/defs/models.json` |
| `assets/defs` | Buildings, goods, population, sound, **3D models** (`models.json`) (JSON) |
| `assets/models` | Meshes from Blender as `.glb` — since devlog 066 all models except the road (buildings, house tiers, fields, trees, carts, residents, schooner), named by `models.json` through `"mesh"` (upgrade levels under `<id>@<level>`) |
| `art/models`, `tools/blender` | Blender sources of the meshes; building blocks and export script |
| `assets/audio` | Music, ambient loops, one-shots (OGG) |
| `src/platform/settings.*` | Player settings (`settings.json` in the pref path), settings window |
| `tools/gen-audio` | Prompts and seeds of every sound (`clips.json`) and the post-processing into `assets/audio` |
| `shaders` | HLSL + compiled SPIR-V/DXIL/WGSL files: `mesh`/`model`/`water3d` for the 3D scene (shared: `scene.hlsli`, `shadow.hlsli`), `depth` for the shadow map, `fullscreen`/`mask`/`outline` for the selection outline, `sprite` for the HUD |
| `packaging`, `debian`, `installer` | Linux packages (.deb, Flatpak), Windows setup, web server for the browser version |
| `web` | The page of the browser version; `platform/web.*` is its counterpart in the game |
| `tests` | doctest sim tests |

### Shaders

HLSL in `shaders/` is compiled with **dxc** to SPIR-V (Vulkan) and DXIL (D3D12); the blobs in `shaders/compiled/` are
checked in, so the build also works without dxc. If dxc is found (`tools/dxc/bin/x64`, on Linux `tools/dxc/bin`,
`H:\DEV\tools\dxc\bin\x64`, `$VULKAN_SDK/bin` or `NEULAND_DXC_DIR`), CMake recompiles automatically on changes — into
the build directory (`<build>/shaders`). A blob only goes to `shaders/compiled/` if its code has changed
(`cmake/ShaderSync.cmake`: SPIR-V byte by byte, DXIL through `dxc -dumpbin` without the compiler ident and the hash).
A different dxc version on another machine therefore no longer changes the checked-in files. **Careful:** the dxc from
the Windows SDK cannot produce SPIR-V — use the release from
[DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler/releases).
CMake filters out `Windows Kits` paths and does a trial compile (`-spirv`); an unsuitable dxc is ignored and the
checked-in blobs are used. **New PC:** unpack the release ZIP into `tools/dxc/` (gitignored) so that
`tools/dxc/bin/x64/dxc.exe` exists.

For the browser version `tools/make-wgsl.mjs` turns the SPIR-V into WGSL. CMake does that along with the rest if Node.js and **tint** are
there (`bin/tint` from a [Dawn release](https://github.com/google/dawn/releases), its folder in `NEULAND_TINT_DIR` or `tools/dawn`).
Without tint the `.wgsl` files stay behind, and the browser build stops until somebody has run `node tools/make-wgsl.mjs`.

**Windows 11 Smart App Control** blocks freshly built, unsigned EXEs (`neuland.exe`, `sim_tests.exe`: German message
"Eine Anwendungssteuerungsrichtlinie hat diese Datei blockiert", CodeIntegrity event 3077). SAC has to be off for
development (Windows Security → App & browser control → Smart App Control).

### 3D models

Buildings, house tiers, ships, carts, walkers and trees are in **`assets/defs/models.json`**
([devlog 053](docs/devlog/053-modelle-und-instancing.md)). The head of the file explains the format; in short:

- **Building blocks:** `box`, `gable`, `hip`, `cone`, `quad`, `decal` (door/window on a wall), `blade`, `disc`.
  Units: 1 = 1 tile, y up, buildings in their unrotated footprint.
- **Colours:** `#rrggbb`, a name from `palette`, or `party` / `party_dark` (party colour).
- **Rotors** turn a part of the mesh around an axis: `work` follows the production progress (mill), `distance` the
  distance travelled (cart wheels), `time` runs freely. No state — pause and speed come out right by themselves.
- **Keys:** def ID of the building, `tier:<tier>`, `ship:<id>`, `unit:cart`, `unit:walker`, `tree`, `tree:leaf`, `tree:rare`
  (on warm islands `tree:palm`, `tree:beachpalm`, `tree:dry`, `tree:dryrare`); variants as
  `<id>#2`, `<id>#3`, … Roads are terrain; their models `road` and `road_stone` are only the pictures in the build menu.
- **Materials** ([devlog 056](docs/devlog/056-licht-schatten-texturen.md)): `materials` describes textures as numbers —
  `pattern` (`noise`, `bricks`, `shingles`, `planks`, `cobble`, `rows`, `gravel`, `meadow`, `sand`, `rock`), `size` (tiles per repetition), `count` (cells),
  `strength`. On loading, this becomes a seamless greyscale tile that only modulates the colour of the surface; there
  are no image files. A part names its material with `"tex"` (as `["a", "b"]` also that of the second colour), or the
  palette colour brings it along. No texture coordinates are needed: masonry lies level, shingles run up the roof.
- **Meshes from Blender** ([devlog 060](docs/devlog/060-modelle-aus-blender.md)): instead of (or next to) `parts`, a
  model names `"mesh": "cart.glb"` — a glTF binary from `assets/models`. `scale` is tiles per metre (0.2: 1 tile = 5 m),
  `clip { name, drive, period }` picks the file's animation and its drive (as for the rotors; one cycle per `period`),
  `colors { material name: colour }` recolours; a material named `party` carries the party colour.
  `clip` may also be a list (devlog 066): every moving node belongs to the clip that moves it — so the work
  (`drive: work`) runs separately from the playful part (`spiel`, `drive: time`) that every building has.
  **Workers** (devlog 067): while the producer is working, `worker:<id>` walks to one of its resource tiles and back —
  out until `trip[0]` of the cycle, back from `trip[1]`, at the house again at phase 1, exactly when the buffer counts
  up; `reach` = how many tiles short of the target it stops. `workspot:<id>` stands at the target (the tree being
  felled). Walking/rowing clip with `drive: distance` (whole steps per trip), work with `drive: work, cycles: 1`.
  Since devlog 066 all models except the road are such meshes; buildings, fields and trees come from build scripts
  (`tools/blender/build_<id>.py`, variants through `LEVEL`/`TIER`/`KIND`/`VARIANT`). Trees are baked into the terrain
  with their static parts; ten kinds stand in groups ([devlog 075](docs/devlog/075-baeume.md)). Rigid parts are animated (one per Blender object), there are no bones.
  **Fields and pastures** (devlog 105) grow together with neighbours of the same kind: in `build_field.py` the name of a node says
  when it is there — `join:-n+e` (open to the north, the field goes on in the east), `yard:s` (its farm lies to the south),
  `rare:<name>` (only here and there). `"turn": true` turns the animals differently from tile to tile, `"sweep": [x, z]` in a clip
  lets a gust run on over the next tiles.
  The sources are in `art/models/*.blend` (metres, z up, +x forward, collection `modell`); export with
  `blender -b art/models/cart.blend --python tools/blender/export_glb.py -- assets/models/cart.glb`.
- **Light:** `light` sets the sun's direction, sun, sky and ground light, and the strength of the shadows.
- **Build menu:** the tiles show the model itself — preview images are drawn from the models at start-up and after
  "Modelle neu laden" (`gfx/icon_atlas.h`).

A new building needs an entry there — otherwise a purple placeholder box appears and `sim_tests` complains.
For tuning: `neuland --model-sheet` shows all models, and **F1 → "Modelle neu laden"** (reload models) applies changes
without a restart — to materials and light as well.

### Terrain

The sim knows seven terrain types and no heights. The scene's terrain is derived from that (`game/terrain3d.*`): land
lies at 0, water tiles form the sea floor below a translucent water plane; rivers are channels, bridges a deck above
them, mountains rise with the distance to their own rim. It is built in 32×32 chunks as soon as they come into view; a chunk
is rebuilt when its terrain, its roads or the buildings they lead to change.

**The coast does not follow the tile edges** ([devlog 058](docs/devlog/058-wasser-und-kueste.md)). "Land or water" is
read as a field — 1 or 0 at each tile centre, interpolated in between — and the shoreline is its 0.5 line: straight
coasts lie on the edge, corners become round, staircases become diagonals. This is display only; for the sim a tile
remains all land or all water. Coastal tiles have a finer mesh for this, and `terrain3d::tileSurface` is the one source
for the mesh, the driving height and the mouse ray.

`shaders/mesh.frag.hlsl` computes the depth gradient, the foam edge and the surf on the sea floor,
`shaders/water3d.frag.hlsl` the waves — curved, and faded out in the distance so that they do not show up as stripes.

**The shallows are alive** ([devlog 077](docs/devlog/077-leben-im-kuestenwasser.md)): coral reefs, meadows of seagrass and sand with
shells and giant clams by turns, kelp where the ground falls off to the deep sea (`addReef` in `terrain3d.cpp`, models `reef:*`,
built by `tools/blender/build_reef.py`). Nothing reaches the surface. Water plants carry their height in the material
(`gfx::matSway`), and `mesh.vert` bends them in the current. `mesh.frag` draws the moving net of light on the ground and
lets the water swallow red first, so the shallows are clear and turquoise.

**Every kind of ground carries small things** ([devlog 073](docs/devlog/073-wiese-mit-blumen.md),
[074](docs/devlog/074-strand-wald-und-berge.md)): tufts, drifts of flowers, bushes and stones on meadows; ferns, logs and
mushrooms in the forest; shells, driftwood and dune grass on the beach; crags on the mountains (`meadow:*`, `forest:*`,
`beach:*`, `mountain:*`, `roadside:tuft`, `roadside:stone` in `models.json`). Their place comes from a hash
of the tile, they are baked into the chunk and only stand where nothing is built. Sunny and lush patches many tiles wide tint the grass and hide that its texture repeats.

**Warm islands look southern** ([devlog 104](docs/devlog/104-suedliche-inseln.md)): an island is warm if it has a fertility marked
`"warm": true` in `goods.json` (tobacco, sugar cane, safflower). Its ground is parched except along rivers, palms (`tree:palm`) stand
towards the sea and `tree:dry` inland, `tree:beachpalm` leans over the beach as mere scenery, the mountains are sandstone without snow, and
small things come from `dry:*`. `workspot:<id>:warm` replaces `workspot:<id>` there, and lawns in the yards of buildings (material
`terrain:grass`) turn dry. All of this is presentation: the sim knows
no climate, and savegames need none.

**Every island has one mountain range** ([devlog 076](docs/devlog/076-gebirgsketten.md)): a winding ridge with spurs, set
to one side so that a large plain remains. `"mountains"` in `islands*.json` sets `length`, `width` (mean half width) and
`aside` (distance of the ridge from the middle), all as shares of the island radius; length or width 0 = none. Meadow, rock and
snow meet in hard lines because the triangles are cut there. The land at the foot stays level.

**Iron ore** ([devlog 080](docs/devlog/080-eisenvorkommen.md)) lies at the foot of that range. `"deposits"` in `islands*.json`
is a list of `good`, `amount` (per deposit), `count` per island, and `countLarge` for islands with at least `largeFrom` tiles of
land. `sim/deposits.cpp` picks mountain tiles with room for a 2×2 mine beside them; the amount left is part of the world state
(`World::deposits`, savegame v12). A map without the field has no ore.

The ground carries four textures — `terrain:grass`, `terrain:sand`, `terrain:rock`, `terrain:forest` from
`models.json` — weighted at each corner by the four tiles that share it: they blend into each other as the colours do.
Dirt roads take `terrain:dirt`, stone roads `terrain:cobble`, wooden bridges `terrain:bridge`.

**Roads are cut out of a distance field** ([devlog 071](docs/devlog/071-strassen-organisch-und-steinweg.md)): turns are
quarter circles and crossings are rounded. A road runs right up to the
buildings it serves — at its end with its own width, along a building flush with the wall. It only connects to buildings
of the same owner (no fields, no piers), so what looks connected is connected. Display only; for the sim a road is a tile.
Along its edge stand small models from Blender ([devlog 072](docs/devlog/072-strassen-mit-spuren-und-randsteinen.md)),
baked into the chunk like the trees: `roadside:kerb` on stone roads, `roadside:tuft` and `roadside:stone` on dirt roads,
each with variants. A dirt road also has wheel ruts in the gauge of `unit:cart` and an overgrown strip between them.

### Light and shadow

The sun casts shadows through a depth map that is drawn anew from its point of view every frame
([devlog 056](docs/devlog/056-licht-schatten-texturen.md)). It covers exactly the visible section (`gfx/shadow_fit.h`)
and fades out in the distance. Shadows, anti-aliasing and textures are set in the game under **Settings → Graphics**
(settings → graphics, [devlog 057](docs/devlog/057-grafik-einstellungen.md)); `--shadows N` and `--msaa N` override
that for one start.

### HUD graphics & font

The HUD is a sprite layer above the scene. Its graphics are SVGs under `assets/svg/<category>/<name>.svg`; at run time
plutosvg rasterizes them at the pixel size needed (HUD scaling) and they are packed into a 1024² atlas (4 MB). That
happens at start and whenever the HUD size changes, takes about 4 ms for all of them and replaces the previous atlas
([devlog 070](docs/devlog/070-hud-grafik-verkleinert.md)).

`assets/svg/ui/`: 9-slice frames `panel` (48×48, border 12), `panel_inset` (24×24, border 6), `button` (32×32, border
8), `pixel` (4×4 white, fills through tint), `slider_knob`, icons 24×24 (`icon_coin`, `icon_people`, `icon_clock`,
`icon_pause`, `icon_play`, `icon_save`, `icon_load`, `icon_close`, `icon_tab_*`). `assets/svg/goods/<id>.svg` (32×32) is
the goods icon (without it, only the name is shown). UI SVGs are drawn in logical pixels and rasterized with the HUD
scaling. Font: `assets/fonts/Inter-Regular.ttf` (SIL Open Font License, `OFL-Inter.txt`), rasterized with stb_truetype
into a 1024² glyph atlas of its own (12/14/18 logical px × scaling).

### Languages (`assets/lang`)

The English text in the code and in the defs is the key, a language file maps it to the translation
([devlog 069](docs/devlog/069-uebersetzung.md)). **Adding a language needs no build**: put `<code>.json` into
`<pref path>/lang` (`%APPDATA%\neuland\lang`) and choose it in the settings. The guide for translators is
[assets/lang/README.md](assets/lang/README.md).

In the code: `tr("Demolish")` for literals, `trn(n, "%d cart", "%d carts")` for plurals, `trName(def.name)` for names
from the defs and the sim, `fmt(tr("Capacity %d per good"), cap)` for numbers. The compiler hashes the key, so a lookup
is one probe into a flat table (about 1.5 ns). A new text needs an entry in `de.json`; `sim_tests` finds missing and
unused ones. The operating system decides the language unless the player chose one; the fallback is English.

### Sound (`assets/audio`, `assets/defs/audio.json`)

All sounds are **OGG Vorbis**, decoded with `stb_vorbis` (comes with the `stb` target, no new dependency). We do not
mix ourselves: every voice is its own `SDL_AudioStream` on a logical device — SDL mixes, converts the sample rate and
controls the level per voice. Refills happen once per frame from the main thread, no callback, no thread.

| Folder | Contents | Format |
|---|---|---|
| `music/` | Playlist tracks, **streamed** (fully decoded they would take ~50 MB each) | 48 kHz stereo |
| `amb/` | Ambient loops (terrain beds and point sources for buildings) | 44.1 kHz, beds stereo, point sources mono |
| `sfx/` | One-shots (build, demolish, error, advancement), entirely in memory | 44.1 kHz mono, fanfare 48 kHz stereo |

**Loops have to be seamless.** `tools/gen-audio/post.py` takes care of that with a *loop fold*: a clip of length `T`
with crossfade `X` becomes `concat(acrossfade(tail[T-X..T], head[0..X]), body[X..T-X])` — the result is `T-X` long and
fades its end into its own beginning. Point sources stay **mono** because they are panned at run time (stereo files
can no longer be panned).

`assets/defs/audio.json` holds everything that can be tuned: the playlist with crossfade time and pause length, default
volumes and the ambient layers. Each layer becomes exactly one loop voice and takes its level from one of four sources:

| `source` | Raw value | Example |
|---|---|---|
| `terrain` | Share of visible tiles with the named terrains | `sea`, `coast`, `forest`, `grass` |
| `residents` | Sum of the residents of visible houses | `town` |
| `buildings` | Visible buildings of the named types, weighted by distance | `woodcutter`, `mill`, `weaver` … |
| `ships` | Visible ships **under way** | `ship` |

The raw value runs through `curve` (`min` = audible from here, `max` = full from here, `exp` < 1 lets the layer open up
earlier) and is scaled with `gain` — so `gain` is also the layer's maximum level. The area beds (`sea`, `coast`,
`forest`, `grass`, `town`, `harbor`) are deliberately quieter than the working noises and clearly quieter than the
music: they should carry, not stand out. Point sources also have a `radius` (distance falloff in tiles) and are panned
across the viewing direction (in quarters: the panorama follows the camera's nearest quarter turn).
`requireWorking: false` switches off the condition "the building is currently producing" (needed for the Kontor, which
has no production).

A building only makes a sound when it is actually working (`sim::WorkStatus::Working`) — a woodcutter without forest or
without a road connection falls silent, which is free acoustic feedback. Below `buildingMinZoom` all building layers
are silent, the terrain beds remain. All levels glide towards their target with `slewPerSecond`, so that scrolling
fades instead of clicking.

**The zoom sets the overall level of the ambience** (`zoomVolume`): zoomed all the way out the world is quiet, zooming
in fills it up. `minVolume` applies at `minZoom` and below, full level from `maxZoom`; in between it follows the same
curve shape as the layers (`exp`). "Zoom" here is the camera's default distance divided by the current one (1 =
starting view, larger = closer). With the defaults (20 % at 0.5×, full from 2×) this gives 20 / 33 / 47 / 60 / 73 /
100 % at 0.5 / 0.75 / 1 / 1.25 / 1.5 / 2×. **Only the ambience** is affected — music and the feedback sounds under
`sfx` (build, demolish, error, advancement) always stay equally loud, otherwise the feedback would become inaudible in
the overview of all places. Since the levels run through `slew()` anyway, a zoom change fades rather than jumps. The
debug panel (`F1`) shows the current factor as "Zoom-Pegel".

`src/audio/soundscape.*` (view → target levels) contains **no SDL** and, like `src/ui/info_model.cpp`, is also compiled
into `sim_tests` and checked headless. It only reads the sim — the `worldHash` does not change.

#### Generating the assets (`tools/gen-audio`)

The sounds are generated locally through the **gamesound** MCP server (devlog 100), which drives two models — the field
`backend` in `clips.json` chooses per clip:

| `backend` | MCP tool | Model | Used for |
|---|---|---|---|
| `acemusic` | `generate_music` | ACE-Music-V1-Flash | the 6 orchestral tracks and the advancement fanfare |
| `sa3m` | `generate_sfx` | Stable Audio 3 Medium | the 15 ambient loops and the 3 feedback sounds |

Each clip is generated with the values from `clips.json` (prompt, duration, seed; for music also `bpm`, `key` and
`exact_prompt`), in WAV, into `tools/gen-audio/raw/`. Usually there are several takes (two seeds per track, three
variations per sound); the one that is kept is saved as `raw/<id>.wav` and its seed goes into `clips.json`. Then
`post.py` builds the game files; it only needs the Python standard library plus `ffmpeg` with `libvorbis`:

```
python3 tools/gen-audio/post.py --force             # raw/<id>.wav -> assets/audio/**/*.ogg
python3 tools/gen-audio/post.py --only wrk_mill --force
python3 tools/gen-audio/post.py --clips other.json  # e.g. every take into a preview folder, to listen before choosing
```

`tools/gen-audio/clips.json` describes every clip (prompt, duration, fixed seed, backend, sample rate, channels,
crossfade, OGG quality) — that makes the whole soundtrack reproducible. `raw/` is gitignored, only the finished OGGs are
in the repo.

After encoding, `post.py` measures the peak of the finished file and, if necessary, pulls it below −1 dBFS once. That is
not cosmetic: with transient mono material libvorbis overshoots the input level by up to 3.4 dB, and in the game the
loops and one-shots go through `stb_vorbis_decode_filename()`, that is through int16 — anything above full scale would be
clipped hard there.

**Licences.** ACE-Music-V1-Flash: code under Apache 2.0, weights under the ACE Music v1 Flash Community License,
which allows commercial use of the generated music. Stable Audio 3 Medium is under the
[Stability AI Community License](https://stability.ai/community-license-agreement): the outputs belong to whoever
generates them, commercial use is free up to USD 1 million of annual revenue, and distribution requires a notice —
**Powered by Stability AI**. Details in [`assets/audio/LICENSE-audio.md`](assets/audio/LICENSE-audio.md).

### Building definitions (`assets/defs/buildings.json`)

Terms used below: the **Kontor** is the trading post, the main building of a settlement; the **Markthaus** is the market
house that extends its reach. Both are *hubs*.

| Field | Meaning |
|---|---|
| `footprint [w,h]`, `category`, `name` | Floor area, build menu category, display name (the look is under the def ID in `models.json`) |
| `terrain [...]` | Terrain it can be built on (default `grass`, `beach`; names `deep_water`, `water`, `beach`, `grass`, `forest`, `mountain`, `river`) · `coast: true` = needs a water neighbour (a river does not count). Forest counts as grass and is cleared on placement (devlog 027) |
| `roadLevel`, `speed` | Only on a road (devlog 071): surface (`0` = dirt, `1` = stone; a higher one may be built over your own lower one at full cost) and speed of carts and residents on it in percent of their `cartSpeed` |
| `bridge { money, <good>: n }` | Only on a road (`road`): the road may go on `river`, where it costs this bridge price instead of `cost` (devlog 029); bank rule `hasBank` |
| `fertility "grain"` | The island must have this fertility |
| `hub: true`, `radius`, `storage` | Kontor/Markthaus: `radius` is the **building and connection radius** (Chebyshev, footprint to footprint) — you can only build within the radius of a hub on the same island, roads and market houses included (so the building radius only grows through further market houses); `storage` adds storage capacity per good |
| `resource { terrain [...], buildings [...], radius, tiles }` | Efficiency: number of matching tiles in the radius ÷ `tiles` (clamped to 1–100 %; 0 tiles = "No resource"); what counts is terrain (woodcutter: 20 forest tiles in r3, fisher: 12 water tiles in r3) **or** living buildings of the named defs (grain farm: 12 `field_grain` in r3, sheep farm: 12 `pasture`). A tile counts for one building only, the one built first, whatever it makes of it (woodcutter and charcoal burner share no tree, devlog 084). Recomputed every tick |
| `field: true`, `for: "<farm>"` | Field/pasture: a flat 1×1 tile without production, only buildable within the `resource` radius of a living farm of the def `for` ("no matching workshop in range"); in a scenario without spacing/road |
| `production { input {good: n}, output "good", outputAmount, cycleTicks }` | One cycle = `cycleTicks` ticks (0.1 s); inputs are taken from the building's own input buffer at the start of the cycle (max. 2 inputs), output goes to its own output buffer at the end (full ⇒ "Storage full") |
| `upgrades` | Upgrade levels of a hub (devlog 065): list `{ name, cost, requires { tier, residents }, storage, carts, upkeep }` — level II, III, …; each replaces the storage/carts/upkeep of the level before (missing values are inherited). `requires`: this many residents of the party in houses of this tier or a higher one. Upgrading happens in the info panel ("Upgrade to …", command `UpgradeBuilding`); the building radius stays the same |
| `deposit "iron_ore"` | Mine (devlog 082): only beside a deposit of this good, along one of its edges. Each unit produced is taken out of the deposit; once it is empty the mine stays "Exhausted". A deposit belongs to the first mine beside it. The building turns its back to the deposit by itself |
| `requires { tier, residents }` | Locked until the party has had this many residents at once in houses of this tier or a higher one, all islands together; then it stays available for good (devlog 081, `sim/buildings.h: unlocked`). The build menu shows locked buildings greyed out with the count |
| `carts`, `buffer`, `inputBuffer`, `fetchRadius` | Logistics per def: carts (Kontor 2, Markthaus 2, processors default 1), output buffer, input buffer per input, pick-up radius of the processor. Global defaults in the top-level block `logistics { cartSpeed (tiles/s), cartCapacity, outputBuffer, inputBuffer, fetchRadius, retryTicks }` |
| `cost { money, <good>: n }` | Building cost: money is deducted on placement (may go negative), goods have to be in the island's storage ("materials missing") |
| `residence: true`, `upkeep` | House (tiers from `population.json`, residents' cart) · upkeep in gold/min |
| `kontor`, `pier`, `indestructible`, `buildable`, `road` | Flags (`pier`: landing stage — ships dock at a distance ≤ 1; `road`: road — since M19 not a building instance but `Tile::roadOwner`; the def only carries cost, terrain, sprite, category, and everything else — footprint ≠ 1×1, production, carts, upkeep, hub … — is dropped with a warning on loading) |

### Ships (`assets/defs/ships.json`)

| Field | Meaning |
|---|---|
| `nav { coastPenalty }` | Cost factor for water tiles next to land/the map edge in path finding (3 = ships keep to open water, narrow channels remain navigable) |
| `nav { maxNodes, waterSearchRadius }` | M18: node limit per A\* search (then "kein Seeweg", no sea route, instead of a full search across the ocean; 160² needs at most ~1,500, 512² ~7,300, 768² up to ~136,000 between two islands) and rings of the search for the nearest water tile around a target on land |
| `ships[] { id, name, speed, turnTicks, holdSlots, slotCapacity }` | Ship type (model `ship:<id>` in `models.json`): speed in tiles/s, ticks per 45° turning step, hold (from M7) |

The starting ship (first type) lies at the Kontor's landing stage (`Docked`). `MoveShip` plans a waypoint path with A\*
(8 directions, no corner cutting); target on land ⇒ nearest water tile, own tile ⇒ stop. The position is fixed-point
(1/1000 tile), rendering interpolates between the ticks; at a target next to a landing stage ⇒ `Docked`.

**Sea trade (M7):** At the landing stage of an island with a Kontor, `Transfer{ship, good, ±amount}` moves goods between
the island's storage and the hold (`holdSlots` slots × `slotCapacity`; one good may occupy several slots; limited by
stock, space and storage capacity, the rest is dropped). **Founding a Kontor** (`FoundKontor{ship, origin}`): the ship
lies within `nav.foundRadius` of an unsettled island and the Kontor's `cost` (`buildings.json`: 500 gold, 20 wood, 5
tools) is on board ⇒ Kontor + landing stage appear and the island gets a storage of its own (empty — building material
comes by ship). Island B (Suedgold) has the fertilities tobacco/sugar cane/safflower: `farm_tobacco`/`field_tobacco`,
`farm_sugar`/`field_sugar`, `distillery`. Since devlog 095 the distillery burns coal (2 sugar cane + 1 coal → 2 alcohol, enough
for 250 residents). The tobacco farm grows the raw leaf (1 tobacco in 19 s); since devlog 096 the cigar maker (`cigar_maker`, on
any island) rolls 2 tobacco and 1 paper into 2 cigars a minute, enough for 200 residents, so the tobacco usually travels by ship
to the island with the paper mill. Alcohol and cigars are **extras**: settlers and citizens take them for 2 more residents
each, but they count neither for advancing nor for declining. Settlers advance to citizens with **kites**. Safflower (`farm_safflower`/`field_safflower`, devlog 091) grows only on the warm islands and goes into the dye works (below).
The paper mill (`paper_mill`, devlog 092) turns wood into paper; it must touch a river
(`"river": true`, otherwise `NoRiver`), counts river tiles as its resource and turns towards the river by itself
(`sim::siteRot`, like a mine towards its deposit). The dye works (`dye_works`, devlog 093) turns cloth and safflower
into dyed cloth on any island; one of its inputs always comes by ship. The kite maker (`kite_maker`, devlog 094) builds
kites from paper and dyed cloth, the end of that chain; since devlog 095 kites are what lets settlers advance and what citizens
live on (+10 residents until sorbet and mushrooms come). Since devlog 086 every tier eats fish (a fisher brings 2 a trip, enough for 125 residents), and settlers and
citizens also want bread (grain farm, mill, bakery; one bakery feeds 250). Island C (Ostwacht) has grain/wool like Nordland and has been the home of the AI opponent in the default match
since M14 (`assets/defs/ai.json`, field `opponents`). Since M20 the AI has a starting ship and a sea automaton: if the
highest inhabited tier lacks a good for advancing that cannot be made on any of its own islands, it loads wood and
tools, founds a Kontor on an island with new fertilities (Suedgold), builds there through the `where: colony` rules and
sets up a trade route. Since devlog 097 it sails for raw materials: it builds the kite chain at home as soon as it is unlocked
(a rule with `forGood` applies while the party can make that good, counting the islands it could still settle), fetches the
safflower from the colony and tobacco for its cigar maker, and works out the route anew every round (home what the houses
lack, down to the raw material; out the tools, bricks and wood the colony's next buildings cost). An AI on a warm island gets
cloth and bread from a colony where grain and wool grow; the easy AI does so later (from `seaHouses` houses on, devlog 109) and founds only one. Its **profile** (economy/expansion/combat, levels 1..3) comes from the main
menu or `--opponent N:preset`; the numbers per level are in `ai.json` (`economy[]`, `expansion[]`, `presets`);
`build` rules know `belowStock`, `aboveStock`, `minEconomy`, `where` (home/colony), `needsInputOnIsland`, and for the tool chain
`with` (only with an own building of that kind) and `forMine` (only while such a mine could be built), and for bread
`fromTier` (only once the party has or had residents of that tier, devlog 086); since devlog 097 also `forGood`, `perOwn`
(one more per own building of another kind), `minEfficiency` (no site with less of its terrain) and for the market house
`minFree` (expand while free land is short). Where building areas
overlap, the area has belonged since M20 to whoever was there first (oldest hub). Forest has been **clearable** since
devlog 027: with the tool "Clear forest" or simply by building on it (the tile becomes grass) — only in your own building area,
free of charge. The site search of scenario and AI only takes forest when there is no room without it; normal/hard spare
their woodcutters' forest in doing so (`ai.json economy[].keepForest`), easy clears it away and replants later.
**Production chains (devlog 037):** normal and hard first place chain buildings (farm ↔ mill, mill ↔ bakery, sheep farm ↔
weaver, sugar farm ↔ distillery) in windows around the chain partner (`economy[].chainRadii`, normal `[10]` = cart
radius, hard `[5, 10]`) and rate the site by the **transport route** (new road plus road distance to the partner, as the
cart drives it) instead of closeness to the Kontor; easy (`chainRadii` empty) chooses as before. `sim_headless --list`
shows for each AI party under "Ketten:" how many processors reach their producer directly. **Resource fields (devlog
041):** farms get their fields in bundles instead of one per thinking round — `economy[].fieldsPerRound` (easy 2, normal
6, hard 12) is a round budget **of its own** next to `maxCommands`, and `fieldTarget` still says *how far* to fill up
(easy 60 %). A newly built farm brings its fields along in the same round; they are laid in rings around the farm, but
never on the eight tiles that touch it directly — this road collar stays free for the road and the carts. With
`economy[].fieldRoom` (from normal) the free field area beats every other criterion in the site search for a **farm**.

**Rivers and bridges (devlog 029):** Every island has rivers (`islands*.json`: `twoRiversRadius` 25 — large islands two,
small ones one; can be overridden per island with `rivers`). They rise from a mountain, run 1–2 tiles wide to the coast
and flow into the sea; they are not navigable, do not count as coast and can only be built on as a **bridge**: dragging a
road across the river places bridges on the river tiles (`buildings.json` `bridge`: dirt road 40 gold + 3 wood, stone road 60 gold + 4 bricks; status line
"Bridge possible · …"). Bridges need a bank within reach and can be demolished like roads, and the path search of scenario
and AI only bridges when there is no way without a river. Kontore keep away from river mouths within 5 tiles.

**Trade & prices (M21):** On Suedgold there is a **native village** (`assets/defs/trade.json`, profile `village_south`;
on the 512 and 768 maps also the hill village on Westkap). It belongs to a neutral party and sells and buys fixed goods (limit,
replenishment/consumption per minute) at **static prices** (`goods.json` `price`, buying `sellPercent` 50 %). Trade runs
**over land only**: a Kontor of your own on the village's island (coexistence is allowed, the village area only blocks
its own building area) and a road of your own up to one of the village's four road arms. In the village panel you set an
order per good (buy up to a stock level, or sell but keep N; command `SetTrade`); your own hub carts fetch the goods at the village and pay when loading (no credit), the village's carts
collect sales at the Kontor. The AI (normal/hard, `ai.json expansion[].trade`) builds the connecting road and buys what
none of its own islands makes — through the same commands. The **small shipyard** (`shipyard`, coast) builds
a schooner from 12 wood + 8 cloth in 300 s (200 gold per order, command `BuildShip`); its carts fetch the material, and
the ship is launched at the neighbouring water tile.

**Upgrades & bricks (devlog 065):** Kontor (I–IV) and Markthaus (I–III) can be upgraded in the info panel ("Upgrade to
Trading post II", command `UpgradeBuilding`). Every level adds carts, and the Kontor also storage per good for the whole island
(100/170/250/330); unlocked by population (30 settlers, 100 or 250 citizens, all islands, higher tiers count as well),
paid with gold, wood and, from Kontor III/Markthaus II, with **bricks**. The Kontor costs 15 gold of upkeep per minute at
every level; every party starts with 20 wood, 20 tools and 30 fish (`population.json`, all maps). Bricks are made by the
**stonemason** (`stonemason`, 2.9/min) from the mountain tiles in its radius — so bricks are only available on
islands with mountains. The production rates follow the building ratios of the Vorbild (4 farms : 2 mills : 1 bakery, 2
sheep farms : 1 weaver, a good 2 sugar farms : 1 distillery), conversion always 1:1.

**Dirt and stone roads (devlog 071):** the dirt road costs 5 gold per tile, the stone road 10 gold and a brick. Carts and
residents are 50 % faster on stone and choose the **fastest** way, not the shortest. Build the stone road straight over
your dirt road to upgrade it. The AI (normal/hard) paves the tiles most of its carts are using right now, but only with
what is left above a reserve (`ai.json` `pave`, `economy[].pavePerRound`).

**Scenario timeline** (`assets/scenarios/*.json`, optional `timeline`): steps at fixed sim ticks for ship 1 —
`{ "tick": N, "sail": { "island": 2 } | { "tile": [x, y] } }`, `"found": { "island": 2 }`, `"load"`/`"unload": { "wood": 40 }`,
`"build": { "island": 2, "roads": true, "ensure": false, "buildings": [ ... ] }`. Island targets are only resolved on
execution (the island's landing stage; unsettled: the prospective landing stage next to the best Kontor site). With
`"ensure": true` (devlog 089) the counts are totals on the island: from its tick on, the step looks every 60 ticks and
places what is missing, as far as it is unlocked and affordable — a step at a fixed tick lost a building for good when it
was still locked. `--demo`, `sim_headless` and the acceptance test play the same timeline; `demo.json` reaches its first
citizen after ~35 game minutes. Every party starts with 20 wood (devlog 065), so the demo grows its settlement on island 1
in `ensure` steps as the chains open, and founds the colony at minute 22. Since devlog 095 it builds the whole kite chain: safflower
in the colony, paper mill, dye works and kite maker at home. `demo_512.json` is the same on the 512 map, with two more market
houses towards mountain and river.

**Site window** (M18): `"window": { "x": -10, "y": -8, "w": 21, "h": 19 }` (default = the old fixed window) sets where
`buildSettlement` looks for sites relative to the Kontor — large islands with a coastal Kontor need more, and a `build`
step may have a `window` of its own (Kontor B often lies on a different coast). If an item cannot be placed completely,
the sim warns (`szenario: 'markthaus' nur 0/1 gesetzt …`) instead of keeping quiet. `demo_512.json` is the demo for
`islands_512.json` (timeline stretched to the longer crossing).

### Population & money (`assets/defs/population.json`)

| Field | Meaning |
|---|---|
| `economy { startMoney, moveInTicks, moveOutTicks, advanceTicks, declineTicks, houseBuffer, houseReorder, houseShareStep, walkerSpeed, walkerCapacity, residentsPerWalker, growthMaxTax, stayMaxTax }` | Starting money; intervals for moving in/out; ticks until advancing/declining; house stock per need; reorder threshold (0 = houseBuffer) and step plan per island (0 = off, see Logistics); speed/capacity of the residents; one more walker per `residentsPerWalker` residents (0 = always one); tax thresholds in % (moving in up to `growthMaxTax`, moving out from `stayMaxTax`+1) |
| `tiers[] { id, name, maxResidents, taxPerResidentPerMinute }` | Tiers (pioneers → settlers → citizens; model `tier:<id>` in `models.json`), tax per resident. `maxResidents` has to be the sum of the basic goods of the tier (checked when loading) |
| `needs[] { goods [...], residents, perResidentPerMinute, fromTier \| advanceFrom, optional }` | **One** list for all tiers (devlog 089); the index is the slot in the house stock, so new goods go to the end. `goods` may list alternatives (no need uses that since devlog 095); how far the good in stock raises the limit of the house; consumption per resident and minute in steps of **one thousandth**; wanted from `fromTier` on, or the advance good of `advanceFrom` and an ordinary good from the next tier on; `optional` = an extra good on top of `maxResidents` that counts neither for advancing nor for declining |

Houses (`residence: true` in `buildings.json`) have a **residents' cart** that fetches goods from the island's storage at
the active Kontor/Markthaus within the radius (road required; `walkerSpeed`, `walkerCapacity`) and puts them into the
house stock (`needStock`, max `houseBuffer`) — it only loads what still fits there, so `houseBuffer` is threshold and upper
limit at once (the same goes for the processors' `inputBuffer`). A bigger house has more walkers (`residentsPerWalker`);
they never fetch the same need twice, and one that is no longer needed leaves only when it stands empty at home.
Consumption is taken from the stock every tick. **Every good in stock raises the limit of the house** by its `residents`
(devlog 089): residents move in up to the limit (tax ≤ `growthMaxTax`) and out down to it, one per `moveInTicks` or
`moveOutTicks` — a missing good costs only its share, and a short gap costs nobody. A full house with all basic goods and
its advance good in stock for `advanceTicks` ⇒ next tier (the model changes, the residents stay). A house whose limit
without extras stays below the most the tier before can hold for `declineTicks` ⇒ one tier back. A tax above `stayMaxTax`
empties the house. Taxes: `residents × taxPerResidentPerMinute × Island::taxRate[tier]` — the rate
applies **per city/island** (command `SetTax{island, tier, percent}`, one HUD slider per tier); upkeep: `upkeep`
(gold/min) per building in `buildings.json`; building cost on placement (`cost.money` — money may go negative;
`cost.<good>` has to be in the island's storage, otherwise "materials missing").

### Logistics (pull model)

Nothing is delivered, everything is **fetched** (`sim/logistics.h`, carts are sim state and part of the `worldHash`):

- **Hub carts** (Kontor/Markthaus) collect from producers with road access within the hub radius — preferably the one
  with the largest buffer, on a tie the **nearest** one ([devlog 059](docs/devlog/059-abholreihenfolge-und-auslastung.md);
  full buffers are all the same size, and before that the oldest producer always won) — and bring the goods to the
  island's storage as long as there is room. The sim also measures, per hub, what share of its carts is under way; the
  info panel of Kontor and Markthaus shows this **utilisation** ("Cart load") and how many producers are waiting with a
  full buffer. **Processors have priority:** if a processor of this good can reach the producer directly by road, the hub
  only collects there once the producer's buffer is full. The amount is reserved on departure (no double pick-up). What
  no longer fits when unloading is dropped.
  If there is **no road** to the chosen producer, the cart moves on to the next best one (devlog 044) — before, it gave
  up and, because the choice is deterministic, made the same one on the next attempt: a single unreachable producer
  brought a hub's entire collection to a halt. "Connected" does not protect against that, because `roadReach` chains
  across hub footprints and `roadPath` does not.
- **Processor carts** (mill, bakery, weaver) fetch their inputs directly from the producer within `fetchRadius`, or
  failing that from the island's storage at an active hub whose radius they are in — also when a producer is within the
  radius but there is **no road** to it (devlog 033).
- Carts travel along the road path at `cartSpeed`; distance costs time. Only a **direct** road connection counts — if a
  Kontor/Markthaus separates two road branches, the hub collects and the processor helps itself from the storage. Free
  carts look for a target every `retryTicks` ticks.
- A producer that nobody collects from fills its buffer (`buffer`) and stops ("Storage full"). Demolition deletes buffers
  and the building's own carts; carts on their way to a demolished target return empty.

**The island's storage is shared and scarce** — all of a city's own hubs depend on it equally. Three rules distribute it
fairly among the houses instead of turning it into a race (before, one house had 6/6 while the one next to it declined at
0):

- **Claim:** Whoever sets off books the amount it will take; the choice checks the *free* stock instead of "is there
  anything at all". Without that, several carts set off for the same unit and all but one come back empty — measured 218
  empty trips in 30 game minutes, 0 afterwards.
- **Rationing:** If the stock is not enough for all claims, it is divided when loading (at least 1 per cart) instead of
  "first come, takes all".
- **Step plan per island** (`houseShareStep` in `population.json`): No house gets more than one step ahead of the poorest
  *serviceable* house of the same city. The value also limits the load per trip and is therefore a throughput limit — 1
  would literally mean "nobody gets a second before everyone has a first", but it starves distant houses. The advance
  good of a house's tier is exempt (smoked fish for pioneers, not for settlers): spreading them evenly would mean that **no** house ever holds enough for long
  enough to advance. `houseReorder` is the hysteresis for it — reordering only starts below this level, otherwise the cart
  keeps driving for single units.

A house can lie within a hub's radius and still have no cart route to it (`roadReach` chains across Markthaus footprints,
`roadPath` does not). The cart therefore moves on to the next hub and finally to any hub of its own it can reach by road —
the radius decides where you may build, the route decides where the goods come from. `sim_headless --list` reports houses
that reach no hub at all as "ohne Karrenweg zum Hub".

Building rule: every buildable def needs a living **active** hub on the same island whose `radius` contains the footprint
(`PlaceError::OutOfReach`, "outside the build radius"); Kontor and landing stage (`buildable: false`) are exempt. The
Kontor is always active; a **Markthaus only if a road connects it to the Kontor** (also through other connected market
houses, `sim/roads.h: roadReach -> hubActive`). A Markthaus without a road connection is inactive: no building radius, no
connection, no storage capacity, status "No road" (red icon, panel line "Road to the trading post: no").
A production building only works if there is an active hub within the radius **and** a road (4-neighbour of the footprint)
leads to the Kontor through the road network — otherwise status "No road". Efficiency scales the progress per tick
(`progress += efficiency`, cycle complete at `cycleTicks × 100`). The island's storage is an integer per good
(`Island::stock`), capacity = sum of the `storage` of all active hubs on the island; only carts fill it (see Logistics).
Each party's starting package (wood, tools, fish) has been in `assets/defs/population.json` (`economy.startStock`) since
M20 and goes into the storage of the starting island along with the starting Kontor — every island is an equal start; a
map file may override it for the whole map (no shipped map does), `startStock` per island no longer exists.
`assets/scenarios/*.json` describes settlements for `--demo` and `sim_headless`. Since M18 a map file carries a `"name"`;
every `assets/defs/islands*.json` appears in the **main menu** under "New game" (M20): the map on the left,
and on the right the role per island — "Player" (exactly one), "free" or "AI
Easy/Normal/Hard" (click to change), with the three axes of the focused AI below. The menu is open at start-up (the world
of the standard map is paused behind it), and Esc in the game opens it again (continue/new game/load/options/quit);
`--demo`, `--load`, `--map`, `--skip`, `--human-island` and `--opponent` skip it. `settings.json` remembers the last setup
(`newGame`). Today: `islands.json` ("Small Sea", 160², 3 islands, standard), `islands_512.json` ("Neuland", 512², 6 islands) and
`islands_768.json` ("Wide Sea", 768², 10 islands, devlog 106). A match has room for eight parties: you, all native villages together as
one, and up to six opponents (seven without villages); the menu offers no more than that, the other islands start empty.

## Keys & arguments

The table is the **default assignment**; everything except `Esc`, `F1` and `F2` can be changed under `O` → "Keys"
(keys; stored in `settings.json`).

| Input | Action |
|---|---|
| `WASD` / arrows (+`Shift`) | Pan the camera |
| Mouse wheel / `+` `-` | Zoom continuously; the wheel keeps the ground point under the cursor in place |
| `Q` / `E` | Turn the view smoothly by 90° left/right around the point below the viewport centre (display only — sim, `worldHash` and savegame format stay the same) |
| Right mouse button + drag | Move the camera — the ground point you grabbed stays under the mouse |
| Middle mouse button + drag (or `Ctrl` + right) | **Rotate and tilt** the camera freely (tilt 22°–85°) |
| Build menu (tab "Build", grid) / `1`–`9` | Three groups on top (Infrastructure with housing, Raw materials, Processing); `1`–`9` choose from the open group (devlog 098). Choose a building, the ghost follows the mouse (green = buildable, red = not); tooltip = data sheet. Fields and pastures are not in the grid: a farm placed on a good spot is followed by its field (drag = several), later the farm's *Info* tab offers it. The buttons below the grid stay in view: "Plant forest" (grass → forest within a woodcutter's radius), "Clear forest" (forest → grass in your own building area, free of charge; building on forest clears it by itself), rotate, "Demolish", "Cancel" |
| Left mouse button | In build mode: place the building (roads: drag = L-shaped line; fields/pastures/planting/clearing: drag = all tiles passed over); otherwise: select a ship or building → tab "Info" + radius display (a click on a road/free ground clears the selection). What is hit is the model itself, not its box; the selection has a white ring around its silhouette (devlog 055) |
| `,` / `.` | In build mode: turn the **building** left/right (devlog 035) — four steps, shown by the ghost at once; buildings that are not square (shipyard 3×2) cover a different area when turned. Roads and fields have no direction and do not turn. |
| `X` | Demolition mode (click on a building; Kontor/landing stage are indestructible) |
| Right click (without dragging) | Build mode active: cancel · ship selected: sail there (land → nearest coast, own tile = stop) · otherwise clear the selection · on the HUD: nothing |
| `Tab` / `N` | Select the next ship **of your own** and centre the camera on it / camera to the Kontor of the next settled island. You can click and inspect other parties' ships (pennant in party colour), but not command them (M20) |
| `Space` / `PgDn` `PgUp` | Pause on/off / speed slower/faster (1×, 2×, 4× — also as buttons in the top bar). Until devlog 035 the speed was on `,`/`.`; an older `settings.json` is converted once on loading |
| `F5` / `F9` / `F3` | Quick save / quick load (`%APPDATA%\neuland\saves\quick.sav`) / savegame panel (also the save/load buttons at the top right). It holds the two fixed saves (quick, autosave) and below them **freely named** ones — type a name, `Enter` or "Save"; load and delete per row (M22) |
| `O` | Settings (wrench at the top right) — groups "General" (language, autosave, scrolling, HUD size), "Display" (window size, fullscreen, VSync, frame rate limit, graphics card, on Linux also the video driver), "Graphics" (shadows, anti-aliasing, textures — takes effect at once), "Keys" (change keys) and "Sound" |
| `H` / `?` | Key overview on/off (generated from the assignment, so it always shows your own keys) |
| `Tab` / `Shift+Tab` (in a window) | Focus the next/previous widget; `Space`/`Enter` triggers it, the arrows ← → move a slider, `Home`/`End` to its ends (M22) |
| Right click on Kontor/landing stage | Ship selected: sails to that island's landing stage and docks |
| Minimap (bottom of the side bar) | Click or drag moves the camera there |
| Compass bar (above the minimap) | The arrow buttons turn the view left/right, the rose shows the free camera's nearest quarter turn (named in the tooltip); a click on the rose turns back to north |
| Mouse at the edge of the playing field | Camera scrolls (edge scrolling), not during a drag; can be switched off in the settings |
| `Esc` | Close the open window → otherwise leave build mode → otherwise clear the selection → otherwise **main menu** (pause; you can only quit from there, M20) |
| `F1` | Debug panel (ImGui) on/off — off by default |
| `F2` | Dump atlas page 0 and the glyph atlas as PNG to the cache folder |

`neuland.exe --size 1920x1080 --overview --demo --skip N --load <file.sav> --map <islands.json> --scenario <scenario.json> --human-island N --opponent N[:easy|normal|hard] --uiscale X --speed X --pause --no-ai --sync-sim --sync-ai --nosound --novsync --lowpower --debug --msaa N --shadows N --cam3d yaw,pitch,distance[,x,z] --model-sheet --select x,y --demolish-at x,y --place-at id,x,y --settings <group> --gfx-cycle --lang <code> --new-lang <code> --check-lang <code|file> --version` —
`--map` starts on a different map (instead of through the main menu), `--human-island`/`--opponent` (repeatable) set up the match without the menu (M20), `--village N[:profile]`/`--no-villages` the native villages (M21), `--no-rivers` leaves out the rivers (devlog 029), `--scenario` chooses the scenario file for `--demo` (e.g. `demo_512.json`);
**`--version`** prints the version and exits before SDL starts (devlog 068);
**`--lang de`** chooses the language for this start, `--lang pseudo` shows every translatable text in [brackets];
`--new-lang`/`--check-lang` are the tools for translators (see "Languages" above);
**`--msaa 1|2|4|8`** sets the scene's anti-aliasing, **`--shadows 0|2048|4096|…`** the edge length of the shadow map
(0 = no shadows) — both for this start, instead of the values from Settings → Graphics;
**`--settings grafik`** opens the settings window in a group at start-up, **`--gfx-cycle`** steps to the next graphics
combination every two seconds (both for visual checks without a mouse, devlog 057); **`--cam3d 125,27,60`** sets the
starting view (yaw and tilt in degrees, distance in tiles) for visual checks without a mouse; **`--novsync`** switches off
VSync and the frame rate limit for this start (measuring); with `,x,z` after `--cam3d`, the
camera looks at that tile (`sim_headless --list` tells you where carts are driving). `--render3d` is still accepted and
no longer does anything — since [devlog 054](docs/devlog/054-sprite-pfad-entfernt.md) the 3D scene is the only renderer.
**`--model-sheet`** shows all models from `assets/defs/models.json` in a grid instead of the world (devlog 053).
**`--select x,y`** selects the building on that tile at start-up, **`--demolish-at x,y`** switches on demolition mode and
holds the mouse over the tile — both for visual checks without a mouse (outline, hit test; devlog 055).
**`--place-at id,x,y`** chooses the def `id` in build mode and holds the mouse over the tile (efficiency sign, devlog 067).
`--demo` places the settlement from `assets/scenarios/demo.json` around the Kontor through commands and plays its timeline
(ship, Kontor B, trade); `--skip N` fast-forwards N sim ticks at start-up (e.g. `--demo --skip 2600` shows Kontor B under
construction); `--load` starts from a savegame; `--uiscale 2` forces the HUD scaling (4K visual check on a 1080p monitor)
and so takes precedence over the setting "HUD size", otherwise that setting or the window's display scaling
applies. **`--lowpower`** renders on the integrated GPU (see "Graphics card" below) and takes precedence over the setting.
**`--sync-sim`** (M15) runs the sim inline in the main thread instead of on its own — the A/B reference whenever
determinism is in doubt: if `--sync-sim` gives the same `worldHash` and the normal run does not, concurrency is to blame.
**`--sync-ai`** (M16) does the same one level down: the opponents then plan inline on the sim thread instead of each on a
thread of its own. Together the two switches narrow down any doubt about determinism in two runs.

**HUD** (M8, a sprite UI of our own, no ImGui): a bar at the top with gold (±gold/min), residents in total and per tier,
game clock, pause/speed buttons, save/load and a message line (toast, 3 s). On the right the side bar with four tabs:
**Build** (three group buttons, the grid of the open group with hotkey badges 1–9 and tooltip data sheet in a scroll area of
its own, below it always in view the actions and one status line: placement feedback for the tile under the mouse, otherwise
the mode, devlog 098; for woodcutter, fisher and stonemason the efficiency is also shown on a sign above the
ghost, devlog 067), **Storage** (island choice once two islands are settled, capacity, producers active/waiting,
icon/stock/fill bar per good), **City** (island choice as in the storage tab, preselected is the island below the
camera; gold and a total line across all islands, below that for the chosen city residents, taxes per minute, and per tier
houses/supplied/residents and a tax slider 0–200 % in steps of ten — takes effect on release), **Info** (selection:
building with footprint, building radius/storage for hubs, production, status, efficiency, progress bar, buffers, inputs,
for houses tier/needs/advancement bar, cart list and the buttons "Plant forest"/"Place <field>"/"Demolish"/"Close"; village with supply/demand/prices, connection status and buy/sell sliders; shipyard
with orders and "Build Schooner"; ship with state, hold slots, the table "Transfer" at the
Kontor's landing stage with +10/+50 (storage → ship) and −10/all (ship → storage), the block "Unsettled island"
with a material list and "Found trading post" → ghost on the coast, buttons stop / to the
landing stage / close; without a selection, the island under the mouse). A selection switches to "Info", clearing it
switches back; the hotkeys 1–9/X switch to "Build". The contents of every tab scroll with the mouse wheel. In a low window the
minimap takes at most a quarter of the height. The camera
centres (Tab/N/start) on the middle of the free viewport to the left of the bar. Behind `F1` there is a single ImGui debug
panel (FPS/frame time, render/atlas/font statistics, tick/speed, `worldHash`, camera, tile/island/building under the mouse,
placement text). Since M15 it also shows the state of the sim thread (own thread or `--sync-sim`, how far the sim clock
lags behind, skipped publications, size of the command journal), since M16 the AI planners (number of threads, thinking
time, waiting time at the barrier) and the button **"Replay pruefen"** (verify replay): it re-runs the
current session from its origin and compares the hashes — so a match played by hand is reproducible too, not only a
scripted run.

**Loading a scenario (F1).** Under "Szenario laden" there is a button for every file in `assets/scenarios`, plus a field
"Spielminuten vorspulen" (fast-forward game minutes). A click discards the running world, rebuilds it from the scenario and
fast-forwards — the same chain as `--demo --skip`, only at run time. It is meant for manual testing, so that a developed
settlement does not have to be built by hand every time. The path is deterministic: the `worldHash` in the panel matches
`sim_headless --minutes N` (`demo` + 15 minutes: `5559730d85678045` since devlog 076; `sim_tests` pins this value), with
and without the sim thread; `neuland --demo --skip N` logs the value at start-up as well). An icon appears above buildings
with a problem: red = not connected / no road / no raw material, yellow = input good missing / buffer full. The carts
drawn are the sim's carts (position from path and progress).

**Settings** (`O` or the wrench at the top right): a centred window with two columns — the groups on the left, their values
on the right. **General**: language (automatic = operating system), autosave interval (fixed steps off / 1 / 2 / 5 / 10 / 15 / 30 game minutes; the
label of the autosave slot in the savegame panel follows), edge scrolling on/off, scroll speed (400–1600 px/s, Shift still
doubles it), HUD size (automatic = display scaling, otherwise 100–200 %, takes effect at once). **Display**:
window size (dropdown; locked in fullscreen, a free size appears in it as a placeholder), fullscreen and VSync, and
**Graphics card** — "Prefer the integrated GPU" plus the line saying which GPU
is in use. On Linux only, also **Video driver** (automatic / Wayland / X11) with the line saying which one is
in use: under KWin/Wayland, fullscreen performance collapses on notebooks with hybrid graphics, under XWayland it does not.
Window size and fullscreen take effect at once, VSync too (under Vulkan, that is on Linux — under Direct3D 12 only after a
restart). With VSync off, a slider limits the frame rate: 60 fps by default, from 30 up to the refresh rate of the
display the window is on; it takes effect at once. The graphics card changes only after a
restart (the window says so in each case); the video driver is fixed with `SDL_Init`, so the window offers a button
"Restart now" there (the second click executes it — unsaved progress is lost). `SDL_VIDEO_DRIVER=x11` in the environment takes precedence over the setting.
**Sound**: the four volume sliders. Everything goes to `%APPDATA%\neuland\settings.json` (belongs to the machine, not to
the savegame) and is only written when a slider is released. `--uiscale` on the command line overrides the HUD size that
was set — the window shows a note about it.

**Sound** (M10): The volumes are in the settings under "Sound" — overall, music, ambience, effects (0–100 %, take effect at
once). `--nosound` starts without an output device; if there is none, the game carries on silently and says so in that
group. Under "Ton", the debug panel (`F1`) shows the levels of all ambient layers including the panorama — use it to tune
the curves in `audio.json`. Music runs as a playlist with crossfades and pauses in between, the ambience follows the camera
(sea, coast, forest, meadow, town, harbour), and working producers can be heard as point sources.

**Savegame** (`data/save.*`): file = header `NEULANDS` + version + size + FNV-1a checksum, followed by the complete
`sim::World` state as CBOR (no plain text). Def references as string IDs (buildings/goods/ships/tiers), terrain as RLE over
names (since devlog 029 also `river`, without a version bump), building handles including the free list, carts and ships
(even in the middle of their path) 1:1. On loading, the `worldHash` is checked against the stored one — any change to the
file shows up as "file checksum does not match" / "state hash does not match". The camera, the storage
island shown, the speed and whether the demo timeline is running are saved as well. Saving happens at the tick boundary
(commands of the current frame that have not been applied yet are not included). `sim_headless --save a.sav` / `--load a.sav`
check the round trip headless (same `worldHash`). The save version is **17** (devlog 096: cigars; tobacco farms lose the cart and the paper they had for one version, and older
games get a message after loading. What each version added is listed in `data/save.h`);
versions 5 (M14–M17) to 16 are read through the
migration chain (`kMinReadableVersion`, `migrate5to6` → … → `migrate16to17`: road buildings become dead slots before the free list,
`builtTick` 0, profile normal, empty orders, no wait condition, all roads of dirt, food becomes fish, warm islands get safflower,
the sugar cane of a distillery moves to its new input slot); the `worldHash` stored there counts as not comparable and is only logged; older files are refused with
"savegame version does not match". Since v6 the map's name and size are in the savegame
(the slot list shows them, a v5 save is called "unbekannt", unknown), and the slot list is only re-read on opening and after
saving.

**Trade route** (M9, `sim/route.*`; M21: 2..8 stops): in a ship's info tab, section "Trade route" — list of stops (the row
selects the stop, `>` switches to the next island, `×` removes it, "+ Stop" up to eight; consecutive stops on different
islands), for each good of the selected stop "–/Load/Unload" with an amount slider (steps of five: fill
up or unload to that amount) and "Wait until on board" (good + amount: the ship stays put and keeps
loading), "Start route"/"Stop route", "Clear". The ship shuttles on its own (2 s at each stop,
retry after 5 s without a sea route); a manual sailing order or "Found trading post" stops the route, the configuration stays.
Active routes appear as a dotted loop on the minimap. Scenarios can set a route with a timeline step
`{ "tick": 12600, "route": { "stops": [ { "island": 2, "load": {...}, "wait": { "tobacco": 20 } }, { "island": 1, "unload": {...} } ] } }` —
`demo.json` uses that instead of single trips.

**Feedback** (M9): building/demolishing is acknowledged by a short flash on the footprint, a wrong click by a toast with the
reason; status icons hover gently above the buildings.

Radius display (ground overlay): selected hub → building radius in blue; selected producer with `resource` → resource
radius in yellow, counted tiles (forest/water/fields/pastures) tinted green. In build mode the building radius of all hubs
is shown in blue, plus the ghost's radius (Markthaus: future building radius, woodcutter: forest radius); when placing
fields the radii of all matching farms, when planting and clearing forest those of all woodcutters.

## Milestones

Detailed plan with status: **[PLAN.md](PLAN.md)** — M0 scaffolding ✅ · M1 iso renderer ✅ ·
M2 islands ✅ · M3 building ✅ · M4 production ✅ · M5 population ✅ · M6 ship ✅ · M7 sea trade ✅ ·
M8 HUD+save ✅ · M9 polish ✅ · M10 sound ✅ · M11 settings ✅ · M12 player/ownership model ✅ ·
M13 snapshot layer ✅ · M14 opponent AI ✅ · M15 sim thread ✅ · M16 AI threads ✅ · M18 large map ✅ ·
M19 roads in the tile ✅ · M20 AI with depth ✅ · clearing forest ✅ (intermediate step, devlog 027) · M21 trade & prices ✅ ·
rivers and bridges ✅ (intermediate step, devlog 029) · AI pace ✅ (devlog 030) · working radius ✅ (devlog 031) ·
M22 controls ✅ · AI market houses ✅ (devlog 033) · map rotation ✅ (intermediate step, devlog 034) ·
building rotation ✅ (M23.5, devlog 035) · rasterizer thread ✅ (M23.2, devlog 036, removed in devlog 070) ·
AI production chains ✅ (intermediate step, devlog 037) · 3D scene ✅ (devlog 052) · 3D models ✅ (devlog 053) ·
sprite renderer removed, 3D is the renderer ✅ (devlog 054) · interaction: outline, hits on the shape,
ground hits ✅ (devlog 055) · animated models from Blender: carts, residents ✅ (devlog 060), schooner ✅ (devlog 061),
Kontor and Markthaus ✅ (devlog 062), all other models with playful animations ✅ (devlog 066) ·
upgrade levels and bricks ✅ (devlog 065) · visible workers and efficiency sign ✅ (devlog 067) ·
GitHub releases ✅ (devlog 068) · translation ✅ (devlog 069) · curved roads and stone roads ✅ (devlog 071, 072) ·
landscape: meadows, beach, forest, trees, mountain ranges, coastal water ✅ (devlog 073–077) ·
browser version ✅ (M24, devlog 110). Open: M23 polish; M17 network play
is on hold.

Development diary: **[docs/devlog/](docs/devlog/)** — one entry per step (decisions, measurements, pitfalls), in German.
