#include "ui/city_panel.h"

#include "data/defs.h"
#include "sim/economy.h"
#include "sim/population.h"
#include "sim/world.h"

#include <imgui.h>

#include <array>
#include <cstdio>

namespace anno::ui {

CityPanelAction drawCityPanel(const data::Defs& defs, const sim::World& world) {
    CityPanelAction a;
    const sim::SimDefs sd = defs.simDefs();
    const sim::PopulationDef& pop = defs.population();
    const ImGuiIO& io = ImGui::GetIO();
    (void)io;
    ImGui::SetNextWindowPos(ImVec2(10.f, 10.f), ImGuiCond_Always); // oben links; Debug-Panels (F1) beginnen darunter
    ImGui::SetNextWindowBgAlpha(0.85f);
    if (ImGui::Begin("Stadt", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove)) {
        const i64 taxH = sim::taxPerMinuteH(world, sd);
        const i64 upkeepH = sim::upkeepPerMinuteH(world, sd.buildings);
        const ImVec4 gold = world.money < 0 ? ImVec4(1.f, 0.4f, 0.4f, 1.f) : ImVec4(1.f, 0.85f, 0.3f, 1.f);
        ImGui::TextColored(gold, "Gold %lld", static_cast<long long>(world.money));
        ImGui::SameLine();
        const f64 net = static_cast<f64>(taxH - upkeepH) / 100.0;
        ImGui::TextDisabled("(%+.1f je Minute: Steuern +%.1f, Unterhalt -%.1f)", net, static_cast<f64>(taxH) / 100.0, static_cast<f64>(upkeepH) / 100.0);

        std::array<sim::TierStats, sim::kMaxTiers> stats;
        sim::tierStats(world, sd, stats);
        i32 total = 0;
        for (const sim::TierStats& ts : stats) total += ts.residents;
        ImGui::Text("Einwohner: %d", total);
        if (ImGui::BeginTable("tiers", 4, ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn("Stufe");
            ImGui::TableSetupColumn("Haeuser", ImGuiTableColumnFlags_WidthFixed, 60.f);
            ImGui::TableSetupColumn("Einwohner", ImGuiTableColumnFlags_WidthFixed, 70.f);
            ImGui::TableSetupColumn("Steuer", ImGuiTableColumnFlags_WidthFixed, 170.f);
            ImGui::TableHeadersRow();
            for (usize t = 0; t < pop.tiers.size() && t < sim::kMaxTiers; ++t) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(pop.tiers[t].name.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%d (%d ok)", stats[t].houses, stats[t].satisfied);
                ImGui::TableNextColumn();
                ImGui::Text("%d", stats[t].residents);
                ImGui::TableNextColumn();
                int v = world.taxRate[t];
                char id[32];
                std::snprintf(id, sizeof id, "##tax%zu", t);
                ImGui::SetNextItemWidth(160.f);
                ImGui::SliderInt(id, &v, 0, 200, "%d %%");
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    a.taxTier = static_cast<int>(t);
                    a.taxPercent = (v + 5) / 10 * 10; // Schritt 10
                }
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled("Zuzug bis %d %% Steuer, Abwanderung ab %d %%", pop.growthMaxTax, pop.stayMaxTax + 1);
    }
    ImGui::End();
    return a;
}

} // namespace anno::ui
