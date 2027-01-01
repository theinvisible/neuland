# neuland — Hinweise für Claude

Neuland: Aufbauspiel mit eigener Engine: C++20, SDL3 + SDL_GPU, Win + Linux + Browser (WebAssembly, Devlog 110). Die Welt ist eine **3D-Szene**
(freie Kamera, Modelle aus `assets/defs/models.json`), das HUD eine Schicht aus SVG-Sprites darüber. Den
Iso-Sprite-Renderer gibt es seit Devlog 054 nicht mehr.

## Pflichtlektüre vor Änderungen

- **[PLAN.md](PLAN.md)** — Meilensteine M0–M16, M18–M22 und M24 (fertig), M17 (Netzwerk, **zurückgestellt**),
  M23 (offen; Abschnitt „Weiterer Fahrplan", dazu fertige Zwischenschritte) mit Status (✅/⬜/⏸),
  Architektur-Grundsätze, Abnahmekriterien. Beim Abschluss eines Meilensteins: Häkchen setzen und
  Ist-Stand eintragen.
- **[docs/devlog/](docs/devlog/)** — ein Eintrag pro Schritt (nummeriert, deutsch). Nach jedem
  abgeschlossenen Meilenstein einen neuen Eintrag anlegen: was entstand, Messwerte, Stolpersteine.
- **[THREADING.md](THREADING.md)** — Regelwerk und Stufenplan für Nebenläufigkeit (Sim-Thread,
  Gegner-KI je eigener Thread, Netzwerk). **Pflicht, bevor irgendetwas nebenläufig wird.**
- [README.md](README.md) — Build-Anleitung, Tasten, Asset-/Shader-Konventionen.

## Eiserne Regeln

1. `src/sim`, `src/data`, `src/core` (= `neuland_core`) includen **kein SDL** und nichts aus
   `gfx/platform/ui` — die Sim läuft headless in `sim_tests`.
2. Sim ist **deterministisch**: eigener RNG (`core/rng.h`), fixed 10-Hz-Tick, Spieler-Input nur
   über Commands. Determinismus-Tests (`terrainHash`/World-Hash) dürfen nie wackeln.
3. **Lager pro (Insel, Spieler)** (`World::city(island, player)`), nie global. Besitz ist 1-basiert:
   `Building::owner` / `Ship::owner` / `PlayerCommand::player`, 0 = niemand.
   Die KI (M14, `sim/ai.h`) ist am Sim-Rand ein Spieler wie jeder andere: sie liest `const` und erzeugt
   Commands, die durch dieselben Pruefungen laufen. Sie schreibt an der Welt **nur** ihr eigenes
   `World::ai[]` — wer ihr eine Abkuerzung einbaut, bricht das Anti-Cheat.
4. Balancing-Werte gehören in `assets/defs/*.json`, nicht in C++.
5. Aussehen gehört in `assets/defs/models.json`, nicht in C++: `game_render3d.cpp` sammelt nur Instanzen. Ein neues
   Gebäude braucht dort einen Eintrag unter seiner Def-ID (Test „models: assets/defs/models.json deckt alle …").
   Dort stehen auch die Materialien (Texturen entstehen beim Laden aus Zahlen, es gibt keine Bilddateien) und das
   Licht. Netze aus Blender (Devlog 060–062, seit 066 alle Modelle außer der Straße) nennt ein Modell dort mit `"mesh"`: Quelle
   `art/models/*.blend`, Export **nur** mit `tools/blender/export_glb.py` nach `assets/models/*.glb`; +x ist vorn,
   1 Tile = 5 m, animiert werden starre Teile (kein Skinning). Gibt es ein Bauskript (`tools/blender/build_*.py`),
   ist das Skript die Quelle. Ausbaustufen (Devlog 065) haben je ein Modell `<id>@<stufe>` (z. B. `kontor@3`); die
   Bauskripte von Kontor und Markthaus bauen sie mit `LEVEL` (`kontor_3.blend` → `kontor_3.glb`). Jedes Gebäude hat eine
   verspielte Animation (Clip `spiel`, `drive: time`, Test); Arbeits-Animationen laufen in einem eigenen `work`-Clip
   (`"clip"` als Liste, Devlog 066). Bäume (Devlog 075: `tree` = Nadelbäume, `tree:leaf`,
   `tree:rare`, aus `build_tree.py` mit `KIND`) sind Netze ohne Animation (≤ 160 Dreiecke, sie werden ins Gelände gebacken).
   Arbeiter (Devlog 067): `worker:<id>`/`workspot:<id>`, Weg und Ziel zustandslos aus dem Snapshot (`game/workers.h`).
   `shaders/scene.hlsli` und `FragUniforms` in `gfx/mesh_renderer.cpp` müssen Feld für Feld übereinstimmen.
   Straßen (Devlog 071) sind Gelände: Form in `terrain3d.cpp` (`RoadShape`), Art und Tempo über `roadLevel`/`speed` der
   Straßen-Defs; `Tile::roadType` ist ohne Straße immer 0. Was am Rand steht (Devlog 072), sind `roadside:*`-Modelle aus
   `build_roadside.py` (≤ 16 Dreiecke), Kleinteile der Landschaft (Devlog 073/074) `meadow:*`, `forest:*`, `beach:*`,
   `mountain:*` aus `build_meadow.py`/`build_nature.py` (≤ 44). Alles wird ins Gelände gebacken, nur auf unbebauten Kacheln.
   Unter Wasser (Devlog 077) wachsen `reef:*`-Modelle aus `build_reef.py` (≤ 62 Dreiecke, `addReef`), nie bis an die
   Oberfläche; was sich in der Strömung wiegt, trägt seine Höhe im Material (`gfx::matSway`, gebogen in `mesh.vert`).
   Warme Inseln (Devlog 104): Fruchtbarkeit mit `"warm"` in `goods.json` (`Defs::warmGoods`), reine Darstellung. Klima je Chunk aus
   `Climate`, Pflanzen aus dem zweiten Satz `ChunkLook::warm` (`tree:palm`, `tree:beachpalm`, `tree:dry`, `tree:dryrare`, `dry:*`,
   `workspot:<id>:warm`). Rasen in Gebäudemodellen braucht das Material `terrain:grass`, sonst bleibt er im Süden grün
   (`model.vert.hlsl`, `ModelInstance::tint` mit Stärke 0). Kalte Inseln müssen dabei bitgleich bleiben (Test).
   Felder und Weiden (Devlog 105) wachsen mit Nachbarn derselben Def und Partei zusammen (`game/fields3d.h`, nur Darstellung). In
   `build_field.py` sagt der Knotenname, wann ein Stück da ist: `join:<+|-><Himmelsrichtung>…`, `yard:<Seite>`, `rare:<Name>`. Was eine
   Kachelgrenze kreuzt, wiederholt sich alle 5 m; ≤ 450 Dreiecke in jeder der 47 Formen (Test).
   Berge (Devlog 076): eine Kette je Insel aus `sim/mapgen.cpp` (`MountainRange`, `"mountains"` in `islands*.json`), Höhe,
   Fels- und Schneelinie in `terrain3d.cpp` (`mountainRelief`). Wer Größe oder Lage ändert, misst die KI über viele Seeds.
   Eisenvorkommen (Devlog 080): `World::deposits`, gesetzt von `sim/deposits.cpp` nach `"deposits"` in `islands*.json`;
   Aussehen `mountain:iron` (≤ 60 Dreiecke, `addOre`), weniger Brocken, je mehr abgebaut ist.
   Minen (Devlog 082, `"deposit"` in `buildings.json`) verbrauchen sie und drehen sich selbst zum Berg (`mineRot`).
   Die KI hält neben jedem Vorkommen einen Minenplatz frei (Devlog 085, `LayoutScratch::keepFree`). Wer an KI-Regeln oder Baukosten
   dreht, misst mit `tools/measure-ai.py` gegen `docs/messungen/` und achtet auf Läufe ohne Siedler und auf Abstiege (Devlog 086).
   Koordinaten und Matrizen der Szene legt **`gfx/math3d.h`** fest (rechtshändig, x = Tile-x, z = Tile-y, y oben).
6. **Sichtbarer Text läuft über `core/i18n.h`** (Devlog 069): `tr("…")` für Literale, `trn` für Mehrzahl, `trName` für Namen aus
   Defs und Sim, Zahlen über `fmt(tr("…"), …)`. Schlüssel ist der **englische** Text; jeder neue braucht einen Eintrag in
   `assets/lang/de.json` (Test „lang: assets/lang covers every text of the game“). Ganze Sätze als ein Format, nichts
   zusammenkleben. Kein `static` mit übersetztem Text: die Sprache wechselt im Betrieb. Sim und KI rufen `tr` nie auf.
   Keine Nicht-ASCII-Zeichen in ImGui-Strings (Default-Font) — betrifft nur noch das Debug-Panel (`ui/debug_panel.cpp`,
   Texte aus dem Textmodell laufen durch `asciiFold`). Das Sprite-HUD (Inter-Font) darf Umlaute.
7. Nebenläufigkeit **nur nach [THREADING.md](THREADING.md)**: keine Threading-Primitive
   (`<thread>`/`<mutex>`/`<atomic>`) in `neuland_core`, Command-Reihenfolge `(tick, slot, seq)` — nie
   nach Ankunftszeit. `thread_local` bleibt erlaubt.
   Genau **ein** schreibender Welt-Besitzer: `game::SimHost` (die `sim::World` liegt dort privat).
   Seit M15 läuft er auf dem **Sim-Thread**, den `game::SimRunner` besitzt — der Host beantwortet,
   *was* ein Tick ist (und bleibt dafür frei von Threading-Code), der Runner *wann* und *auf welchem
   Thread*. Alle anderen lesen `const sim::Snapshot&` aus einem `SnapshotLease` — Renderer, HUD,
   Panels, Textmodell, Ton; `Game` pachtet genau eines je Frame.
   Wer die lebende Welt braucht, baut eine Methode am `SimHost` und eine Anfrage am `SimRunner`; alles,
   was pro Tick passieren muss (Zeitleiste, Ereignisse, Schwellen), gehört sim-seitig — sonst
   entscheidet der Main-Thread mit und der Determinismus ist weg.
   Die KI-Parteien planen seit M16 auf **je einem eigenen Thread** (`SimRunner`-Planer-Pool) auf dem
   Snapshot des Vorticks; der Sim wartet vor jedem Tick an einer **Barriere** und mischt nach
   `(tick, slot, seq)`. `aiThink` ist dafür die Komposition von `aiSlots`/`aiPlanFor`/`aiApply` —
   einthreadiger Pfad und Threads teilen sich denselben Code, sonst wäre Gleichheit Glückssache.
   `--sync-sim` schaltet den Sim-Thread ab, `--sync-ai` die KI-Threads: die A/B-Referenzen für jeden
   Determinismusverdacht.
8. Commits nur, wenn der User es sagt. Dasselbe gilt für Tags: ein Tag `vX.Y.Z` veröffentlicht ein GitHub-Release
   ([RELEASE.md](RELEASE.md)). Er muss zu `project(neuland VERSION …)` passen, und `CHANGELOG.md` sowie die Metainfo
   (`packaging/linux/*.metainfo.xml`) brauchen einen Eintrag für die Version. Neues für Spieler kommt unter
   `[Unreleased]` in `CHANGELOG.md`.
9. **Sprache:** README.md, RELEASE.md, CHANGELOG.md, der Text der GitHub-Releases und Code-Kommentare sind **englisch**
   (auch in Skripten, CMake und Workflows). Der Bestand an deutschen Kommentaren wird nicht auf einen Schlag übersetzt,
   sondern Datei für Datei, wenn sie ohnehin geändert wird. Auch **Spieltexte** in Code und Defs sind englisch,
   Deutsch steht in `assets/lang/de.json` (Regel 6). PLAN, THREADING und Devlogs bleiben deutsch.
10. **Browser-Fassung** (Devlog 110): derselbe Code, Unterschiede nur über `platform/web.h` (`web::kWeb`) bzw. `__EMSCRIPTEN__`. SDL kommt
   dort aus dem Main-Branch mit Patch (`cmake/patches/`); Windows und Linux bleiben beim Release. Patch geändert: `_deps/sdl3-*` im
   Build-Ordner löschen. Wer einen **Shader** ändert, braucht auch tint (`NEULAND_TINT_DIR`), sonst bricht der Web-Build ab. Neuer Thread
   oder höheres `kMaxPlayers`: Pool in `cmake/Web.cmake` anpassen (THREADING.md §13). Compute-Shader gibt es nicht. Uploads wirken
   dort **sofort**, nicht erst mit dem Command-Buffer: ein Clear davor braucht einen eigenen, früher abgeschickten. Ausgeliefert
   (`tools/deploy-web.mjs`) wird wie getaggt nur auf Zuruf.

## Build & Test (Windows)

```
tools\build-win.cmd [debug|release]   # configure + build + ctest (vcvars + CLion-CMake/Ninja)
tools\build-win.cmd setup             # wie release, danach Setup-EXE (Inno, installer/neuland.iss) nach build\windows-msvc-release\dist\
tools\build-web.cmd [debug|release] [test]   # Browser-Fassung nach build\web-release\web; test = sim_tests unter Node
node tools\serve.mjs                  # http://localhost:8418/?demo&skip=600 (Optionen wie auf der Kommandozeile)
node tools\web-check.mjs              # prueft sie in Chrome ohne Fenster; Bilder: tools\web-shot.mjs bild.png -- --demo
build\windows-msvc-debug\bin\neuland.exe [--overview] [--size WxH] [--novsync] [--cam3d yaw,pitch,abstand[,x,z]] [--model-sheet] [--shadows N]
```

Shader neu kompilieren: macht CMake automatisch, wenn dxc gefunden wird — **nicht** den
Windows-SDK-dxc (kein SPIR-V), sondern den GitHub-Release (liegt in `tools\dxc`, anderswo: `NEULAND_DXC_DIR`).

`tools\build-win.cmd` nimmt CMake/Ninja aus dem PATH, sonst aus der neuesten CLion-Installation
(`NEULAND_CLION_BIN` überschreibt). CI: `.github/workflows/ci.yml` (MSVC mit `/WX`, Linux-GCC, TSan);
lokal `-DNEULAND_WERROR=ON` für denselben Warnungs-Maßstab.

Aus Git-Bash heraus `cmd.exe` nur mit `MSYS_NO_PATHCONV=1` und absoluten Windows-Pfaden aufrufen.

Screenshots vom laufenden Spiel: nur das Spielfenster capturen (Client-Rect), nie den Desktop.
