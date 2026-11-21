#include "ui/debug_panel.h"

#include "core/utf8.h"
#include "platform/app.h"
#include "sim/world.h"

#include <SDL3/SDL_video.h>
#include <imgui.h>

#include <algorithm>
#include <array>

namespace anno::ui {

DebugAction drawDebugPanel(const DebugInfo& info) {
    DebugAction act;
    static std::array<float, 120> history{};
    static int head = 0;
    const App::Stats& s = info.app->stats();
    history[static_cast<size_t>(head)] = static_cast<float>(s.frameMs);
    head = (head + 1) % static_cast<int>(history.size());

    ImGui::SetNextWindowPos(ImVec2(10, 50), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.8f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNavInputs;
    if (ImGui::Begin("Debug (F1)", nullptr, flags)) {
        ImGui::Text("%.0f fps  %.2f ms   Frames %llu", s.fps, s.frameMs, static_cast<unsigned long long>(s.frames));
        ImGui::PlotLines("##ft", history.data(), static_cast<int>(history.size()), head, nullptr, 0.f, 33.3f, ImVec2(240, 40));
        const gfx::GpuDevice& gpu = info.app->gpu();
        // Zwei verschiedene Dinge in der Klammer: womit gerendert wird (SDL_GPU-Backend) und worauf
        // ausgegeben wird (SDL-Videotreiber, unter Linux wayland oder x11 — das macht im Vollbild auf
        // Notebooks mit Hybrid-Grafik einen grossen Unterschied, siehe Videotreiber-Einstellung).
        // Der Adaptername kommt vom Systemtreiber und ist nicht garantiert ASCII -> falten (eiserne Regel 6).
        const char* video = SDL_GetCurrentVideoDriver(); // nullptr nur ohne initialisiertes Video
        ImGui::Text("GPU %s (%s / %s, %s)", asciiFold(gpu.deviceName()).c_str(), gpu.driver(), video ? video : "?",
                    gpu.presentModeName());
        ImGui::Text("%u x %u px  DPI %.2f  Density %.2f  UI %.2f", s.pixelWidth, s.pixelHeight, s.displayScale,
                    s.pixelDensity, info.uiScale);
        ImGui::Separator();
        ImGui::Text("Sim-Tick %llu (%.1f s)  Tempo x%.0f%s", static_cast<unsigned long long>(info.tick), static_cast<double>(info.tick) * sim::kTickSeconds,
                    info.timeScale, info.timeScale == 0.f ? " (Pause)" : "");
        ImGui::Text("worldHash %016llx", static_cast<unsigned long long>(info.worldHash)); // Abgleich mit sim_headless
        ImGui::Text("Kamera: Ziel %.1f / %.1f  Yaw %.0f  Pitch %.0f  Abstand %.0f  |  %u Chunks (%.1f MB)  |  dynamisch %u Vertices, %u Dreiecke",
                    info.cam3dTarget.x, info.cam3dTarget.y, info.cam3dYaw, info.cam3dPitch, info.cam3dDist, info.chunks3d, info.meshStaticMb,
                    info.meshVerts3d, info.meshTris3d);
        ImGui::Text("Szene: %u Modelle, %u Instanzen, %u Draw-Calls", info.models3d, info.instances3d, info.drawCalls3d);
        ImGui::SameLine();
        if (ImGui::SmallButton("Modelle neu laden")) act.reloadModels = true; // models.json geaendert: ohne Neustart ansehen
        {
            bool shadows = info.shadowsOn, textures = info.texturesOn;
            if (ImGui::Checkbox("Schatten", &shadows)) act.toggleShadows = true;
            ImGui::SameLine();
            if (ImGui::Checkbox("Texturen", &textures)) act.toggleTextures = true;
            ImGui::SameLine();
            if (info.shadowSize == 0) ImGui::Text("|  Schattenkarte aus (--shadows 0)  |  %u Texturschichten", info.texLayers);
            else
                ImGui::Text("|  Schattenkarte %u px, %.0f Texel je Tile, %u Chunks + %u Instanzen neben dem Bild  |  %u Texturschichten", info.shadowSize,
                            info.shadowTexelsPerTile, info.shadowChunks, info.shadowCasters, info.texLayers);
        }
        ImGui::Text("Sichtbar: %u Tiles in Chunks, %u Gebaeude  |  Karren %u  Schiffe %u", info.visibleTiles, info.visibleBuildings, info.carts,
                    info.ships);
        ImGui::Text("Batch: %u Sprites, %u Draw-Calls, %u dropped  |  HUD-Widgets %u  |  Prepare %.2f ms", info.batchSprites, info.drawCalls, info.dropped,
                    info.hudWidgets, info.prepareMs);
        ImGui::Text("CPU ms: Tick %.2f (Publish %.2f)  Overlay %.2f  Tiles %.2f  HUD %.2f  Ton %.2f  Sort %.2f  Upload %.2f", info.tickMs,
                    info.publishMs, info.overlayMs, info.tilesMs, info.hudMs, info.audioMs, info.sortMs, info.uploadMs);
        // M15: Tick und Publish laufen auf dem Sim-Thread, alles andere im Main-Thread.
        ImGui::Text("Sim: %s  |  Uhr-Rueckstand %.1f ms  |  Publish uebersprungen %llu  |  Journal %llu Ticks / %llu Commands",
                    info.simThreaded ? "eigener Thread" : "inline (--sync-sim)", info.simLagMs,
                    static_cast<unsigned long long>(info.simSkippedPublishes), static_cast<unsigned long long>(info.journalTicks),
                    static_cast<unsigned long long>(info.journalCommands));
        // M16: die KI plant auf eigenen Threads, der Sim wartet vor jedem Tick an der Barriere.
        if (info.aiThreads > 0)
            ImGui::Text("KI: %u Planer  |  Denken %.2f ms  |  Barriere %.2f ms", info.aiThreads, info.aiThinkMs,
                        info.barrierMs);
        else
            ImGui::Text("KI: inline (--sync-ai)  |  Denken %.2f ms", info.aiThinkMs);
        // M20: eine Zeile je Partei
        for (const DebugInfo::AiParty& a : info.aiParties)
            ImGui::Text("KI P%u: Denken %.2f ms  |  Ziel %s  |  See %s  |  Inseln %d  |  Profil %s (W%u E%u K%u)", a.player, a.thinkMs, a.goal,
                        a.sea, a.islands, a.preset.empty() ? "frei" : asciiFold(a.preset).c_str(), a.profile.economy, a.profile.expansion,
                        a.profile.combat);
        // Der Beweis, dass der Thread nichts veraendert hat: dieselben Commands zu denselben Ticks in eine
        // frische Welt, Hashes vergleichen. Gilt auch fuer eine von Hand gespielte Sitzung.
        if (ImGui::Button("Replay pruefen")) act.verifyReplay = true;
        if (!info.replayText.empty()) {
            ImGui::SameLine();
            ImGui::TextUnformatted(asciiFold(info.replayText).c_str());
        }
        ImGui::Text("SpriteLib: %u Sprites, %u Stufen, %u gerastert, %u Cache-Hits  |  Font: %u Glyphen, %u Seiten", info.libSprites,
                    info.libLevels, info.libRasterized, info.libCacheHits, info.fontGlyphs, info.fontPages);
        // Je 4096er-Seite 64 MB GPU-Textur. Seit Devlog 054 gibt es nur noch die Stufe des HUD — die acht Zoomstufen
        // der Welt-Sprites und die Alpha-Kopien auf der CPU sind mit dem Sprite-Renderer entfallen.
        ImGui::Text("Atlas: %u Seiten gesamt (%u davon in dieser Stufe)  |  %u MB GPU  |  Vorwaermen %s", info.atlasPagesTotal,
                    info.atlasPages, info.atlasGpuMb, info.prewarmDone ? "fertig" : "laeuft");
        // M23.2: SVGs rastert ein eigener Worker-Thread; der Main-Thread packt nur noch fertige Bitmaps in den Atlas.
        char rasterMode[64];
        if (info.rasterThreaded) std::snprintf(rasterMode, sizeof rasterMode, "%u Threads", info.rasterThreads);
        else std::snprintf(rasterMode, sizeof rasterMode, "inline (--sync-raster)");
        ImGui::Text("Raster: %s  |  %u fertig, Warteschlange %u (%u dringend)  |  %u fehlgeschlagen  |  letzter Job %.2f ms",
                    rasterMode, info.rasterDone, info.rasterQueued, info.rasterUrgent, info.rasterFailed, info.rasterLastMs);
        ImGui::Separator();
        if (info.hoverTile.x >= 0) {
            ImGui::Text("Maus: Tile %d/%d", info.hoverTile.x, info.hoverTile.y);
            for (const InfoLine& l : info.hoverLines) {
                const std::string t = asciiFold(l.text);
                switch (l.tone) {
                case Tone::Title: ImGui::SeparatorText(t.c_str()); break;
                case Tone::Dim: ImGui::TextDisabled("%s", t.c_str()); break;
                case Tone::Ok: ImGui::TextColored(ImVec4(0.7f, 1.f, 0.7f, 1.f), "%s", t.c_str()); break;
                case Tone::Warn: ImGui::TextColored(ImVec4(1.f, 0.6f, 0.5f, 1.f), "%s", t.c_str()); break;
                default: ImGui::TextUnformatted(t.c_str()); break;
                }
                if (l.progress >= 0.f) ImGui::ProgressBar(l.progress, ImVec2(200.f, 0.f));
            }
        } else {
            ImGui::TextDisabled("Maus ausserhalb der Karte");
        }
        if (!info.modeText.empty()) ImGui::Text("Modus: %s", asciiFold(info.modeText).c_str());
        if (!info.placeText.empty()) ImGui::Text("%s", asciiFold(info.placeText).c_str());

        // Ton (M10): Pegel der Ambiente-Layer, zum Abstimmen der Kurven in audio.json.
        // Der Zoom-Pegel steckt bereits in den Layer-Werten darunter.
        ImGui::SeparatorText("Ton");
        if (info.audioReady) ImGui::Text("Zoom-Pegel %3.0f %% (nur Ambiente)", static_cast<double>(info.audioZoomVolume) * 100.0);
        if (!info.audioReady) {
            ImGui::TextDisabled("kein Ausgabegeraet oder --nosound");
        } else if (info.audioLayers.empty()) {
            ImGui::TextDisabled("keine Ambiente-Layer");
        } else {
            for (const DebugInfo::AudioLayer& l : info.audioLayers) {
                ImGui::Text("%-11s %4.2f pan %+.2f", l.id, static_cast<double>(l.gain), static_cast<double>(l.pan));
                ImGui::SameLine();
                ImGui::ProgressBar(l.gain, ImVec2(110.f, 0.f), "");
            }
        }

        // Szenario laden (Debug): baut die Welt neu auf und spult vor — spart beim manuellen Testen das
        // Nachbauen einer Siedlung von Hand. `skipMinutes` gehoert dem Panel (nur Debug, nur Main-Thread).
        ImGui::SeparatorText("Szenario laden");
        if (info.scenarios.empty()) {
            ImGui::TextDisabled("keine Dateien in assets/scenarios");
        } else {
            static int skipMinutes = 15;
            ImGui::SetNextItemWidth(90.f);
            ImGui::InputInt("Spielminuten vorspulen", &skipMinutes, 1, 5);
            skipMinutes = std::clamp(skipMinutes, 0, 240);
            for (usize i = 0; i < info.scenarios.size(); ++i) {
                if (i) ImGui::SameLine();
                if (ImGui::Button(asciiFold(info.scenarios[i]).c_str())) {
                    act.scenario = static_cast<int>(i);
                    act.skipMinutes = skipMinutes;
                }
            }
            ImGui::TextDisabled("Verwirft die laufende Welt. Deterministisch, wie --demo --skip.");
        }

        ImGui::Separator();
        ImGui::TextDisabled("WASD/Pfeile Pan  Rad/+/- Zoom  MMB/RMB Drag  Space Pause  , . Tempo  F5/F9 Save/Load  F2 Atlas-Dump");
        ImGui::TextDisabled("LMB bauen/waehlen  1-9 Gebaeude  X Abriss  Esc abbrechen  Tab Schiff  N Insel");
    }
    ImGui::End();
    return act;
}

} // namespace anno::ui
