#include "ui/debug_panels.h"

#include "platform/app.h"
#include "sim/world.h"

#include <imgui.h>

#include <array>

namespace anno::ui {

void drawDebugOverlay(const App& app, const sim::World& world) {
    static std::array<float, 120> history{};
    static int head = 0;
    const App::Stats& s = app.stats();
    history[static_cast<size_t>(head)] = static_cast<float>(s.frameMs);
    head = (head + 1) % static_cast<int>(history.size());

    ImGui::SetNextWindowPos(ImVec2(10, 240), ImGuiCond_FirstUseEver); // unter dem HUD "Stadt"
    ImGui::SetNextWindowBgAlpha(0.75f);
    if (ImGui::Begin("Debug", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::Text("%.0f fps  %.2f ms", s.fps, s.frameMs);
        ImGui::PlotLines("##ft", history.data(), static_cast<int>(history.size()), head, nullptr, 0.f, 33.3f,
                         ImVec2(240, 40));
        ImGui::Separator();
        ImGui::Text("GPU: %s", app.gpu().driver());
        ImGui::Text("Framebuffer: %u x %u px", s.pixelWidth, s.pixelHeight);
        ImGui::Text("Display scale: %.2f  Pixel density: %.2f", s.displayScale, s.pixelDensity);
        ImGui::Separator();
        ImGui::Text("Sim tick: %llu  (%.1f s)", static_cast<unsigned long long>(world.tick),
                    static_cast<double>(world.tick) * sim::kTickSeconds);
        ImGui::Text("Frames: %llu", static_cast<unsigned long long>(s.frames));
    }
    ImGui::End();
}

} // namespace anno::ui
