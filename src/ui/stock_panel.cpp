#include "ui/stock_panel.h"

#include "data/defs.h"
#include "sim/production.h"
#include "sim/world.h"

#include <imgui.h>

namespace anno::ui {

void drawStockPanel(const data::Defs& defs, const sim::World& world, sim::BuildingDefs bd, u8 island) {
    if (island == 0 || island > world.islands.size()) return;
    const sim::Island& isl = world.islands[island - 1];
    const i32 cap = sim::islandCapacity(world, bd, island);

    // Relevante Waren: Bestand > 0 oder von einem Gebaeude der Insel produziert/verbraucht
    bool relevant[sim::kMaxGoods] = {};
    for (usize g = 0; g < sim::kMaxGoods; ++g) relevant[g] = isl.stock[g] != 0;
    int working = 0, idle = 0;
    for (usize i = 1; i < world.buildings.size(); ++i) {
        const sim::Building& b = world.buildings[i];
        if (!b.alive || b.island != island || b.def >= bd.size()) continue;
        const sim::BuildingDef::Production& p = bd[b.def].production;
        if (!p.active()) continue;
        relevant[static_cast<usize>(p.outputGood)] = true;
        for (const sim::GoodAmount& in : p.inputs) relevant[static_cast<usize>(in.first)] = true;
        if (b.status == sim::WorkStatus::Working) ++working;
        else ++idle;
    }

    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 10.f, io.DisplaySize.y - 10.f), ImGuiCond_FirstUseEver, ImVec2(1.f, 1.f));
    ImGui::SetNextWindowBgAlpha(0.85f);
    if (ImGui::Begin("Lager", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::Text("%s  (Kapazitaet %d je Ware)", isl.name.c_str(), cap);
        ImGui::TextDisabled("Betriebe: %d aktiv, %d warten", working, idle);
        if (ImGui::BeginTable("stock", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Ware");
            ImGui::TableSetupColumn("Bestand", ImGuiTableColumnFlags_WidthFixed, 60.f);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 90.f);
            ImGui::TableHeadersRow();
            for (usize g = 0; g < defs.goods().size(); ++g) {
                if (!relevant[g]) continue;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(defs.goods()[g].name.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%d", isl.stock[g]);
                ImGui::TableNextColumn();
                const f32 frac = cap > 0 ? static_cast<f32>(isl.stock[g]) / static_cast<f32>(cap) : 0.f;
                ImGui::ProgressBar(frac, ImVec2(-1.f, 0.f), "");
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}

} // namespace anno::ui
