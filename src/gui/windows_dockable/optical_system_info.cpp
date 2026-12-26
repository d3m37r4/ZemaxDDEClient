#include <format>

#include "gui/gui.h"
#include "gui/constants.h"
#include "gui/imgui_utils.h"
#include "i18n/translator.h"
#include "lib/imgui/imgui.h"

using i18n::tr;
using i18n::trFormat;

namespace gui {
    void GuiManager::renderOpticalSystemInfo() {
        if (!isDDEInitialized()) {
            ImGui::TextWrapped("%s", tr("To get data, initialize a DDE connection with Zemax server."));
            return;
        }

        const ZemaxDDE::OpticalSystemData& s = m_zemaxDDEClient->getOpticalSystemData();

        ImGui::BeginChild("##SystemInfoContent",
            ImVec2(0.0f, 0.0f),
            ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_FrameStyle | ImGuiChildFlags_Borders,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground
        );

        float cp = ImGui::GetStyle().CellPadding.x;
        float numW = ImGui::CalcTextSize("00").x + cp * 2.0f;
        float valW = ImGui::CalcTextSize("0000000000000000").x + cp * 2.0f;
        float blockW = numW + valW * 2.0f + cp * 2.0f;

        auto renderFieldTable = [&]() {
            if (ImGui::CollapsingHeader(tr("Field data"))) {
                if (ImGui::BeginTable("##FieldTable", 3,
                    ImGuiTableFlags_Borders | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit))
                {
                    ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, numW);
                    ImGui::TableSetupColumn(tr("X-Field"), ImGuiTableColumnFlags_WidthFixed, valW);
                    ImGui::TableSetupColumn(tr("Y-Field"), ImGuiTableColumnFlags_WidthFixed, valW);
                    ImGui::TableHeadersRow();
                    for (int i = ZemaxDDE::MIN_FIELDS; i <= s.numFields; i++) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted(std::to_string(i).c_str());
                        ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(std::format("{:g}", s.xField[i]).c_str());
                        ImGui::TableSetColumnIndex(2); ImGui::TextUnformatted(std::format("{:g}", s.yField[i]).c_str());
                    }
                    ImGui::EndTable();
                }
            }
        };

        auto renderWaveTable = [&]() {
            if (ImGui::CollapsingHeader(tr("Wave data"))) {
                if (ImGui::BeginTable("##WaveTable", 3,
                    ImGuiTableFlags_Borders | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit))
                {
                    ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, numW);
                    ImGui::TableSetupColumn(tr("Wavelength (μm)"), ImGuiTableColumnFlags_WidthFixed, valW);
                    ImGui::TableSetupColumn(tr("Weight"), ImGuiTableColumnFlags_WidthFixed, valW);
                    ImGui::TableHeadersRow();
                    for (int i = ZemaxDDE::MIN_WAVES; i <= s.numWaves; i++) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted(std::to_string(i).c_str());
                        ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(std::format("{:g}", s.waveData[i].value).c_str());
                        ImGui::TableSetColumnIndex(2); ImGui::TextUnformatted(std::format("{:g}", s.waveData[i].weight).c_str());
                    }
                    ImGui::EndTable();
                }
            }
        };

        const char* allLabels[] = {
            "Lens Name", "File Name", "Surfaces", "Units", "Stop Surface",
            "Global Reference Surface", "Fields", "Wavelengths", "Primary Wave",
            "Non-Axial", "Ray Aiming", "Adjust Index", "Temperature", "Pressure"
        };
        float maxLabelWidth = 0.0f;
        // Measure the translated labels: a Russian one can be wider and would
        // clip in the fixed label column.
        for (auto* l : allLabels)
            maxLabelWidth = std::max(maxLabelWidth, ImGui::CalcTextSize(tr(l)).x);
        maxLabelWidth += ImGuiUtils::DpiScale(PROPERTY_GRID_LABEL_SLACK);

        ImGuiUtils::SectionHeader(tr("File"));
        ImGuiUtils::BeginPropertyGrid("##File", maxLabelWidth);
        ImGuiUtils::PropertyGridRow(tr("Lens Name"), s.lensName.c_str());
        ImGuiUtils::PropertyGridRow(tr("File Name"), s.fileName.c_str());
        ImGuiUtils::EndPropertyGrid();
        ImGuiUtils::SpacingY(0.5f);

        ImGuiUtils::SectionHeader(tr("System"));
        ImGuiUtils::BeginPropertyGrid("##System", maxLabelWidth);
        ImGuiUtils::PropertyGridRow(tr("Surfaces"), std::to_string(s.numSurfs).c_str());
        ImGuiUtils::PropertyGridRow(tr("Units"), getUnitString(s.units));
        ImGuiUtils::PropertyGridRow(tr("Stop Surface"), std::to_string(s.stopSurf).c_str());
        ImGuiUtils::PropertyGridRow(tr("Global Reference Surface"), std::to_string(s.globalRefSurf).c_str());
        ImGuiUtils::EndPropertyGrid();
        ImGuiUtils::SpacingY(0.5f);

        ImGuiUtils::SectionHeader(tr("Fields & Waves"));
        ImGuiUtils::BeginPropertyGrid("##Fields", maxLabelWidth);
        ImGuiUtils::PropertyGridRow(tr("Fields"),
            trFormat("{} (Type {})", s.numFields, s.fieldType).c_str());
        ImGuiUtils::PropertyGridRow(tr("Wavelengths"), std::to_string(s.numWaves).c_str());
        ImGuiUtils::PropertyGridRow(tr("Primary Wave"), std::to_string(s.primWave).c_str());
        ImGuiUtils::EndPropertyGrid();
        ImGuiUtils::SpacingY(0.5f);
        ImGui::BeginChild("##FieldWaveBlock", ImVec2(blockW, 0.0f), ImGuiChildFlags_AutoResizeY,
            ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoTitleBar);
        renderFieldTable();
        renderWaveTable();
        ImGui::EndChild();
        ImGuiUtils::SpacingY(0.5f);

        ImGuiUtils::SectionHeader(tr("Settings"));
        ImGuiUtils::BeginPropertyGrid("##Settings", maxLabelWidth);
        ImGuiUtils::PropertyGridRow(tr("Non-Axial"), s.nonAxialFlag ? tr("Non-Axial") : tr("Axial"));
        ImGuiUtils::PropertyGridRow(tr("Ray Aiming"), tr(getRayAimingTypeString(s.rayAimingType)));
        ImGuiUtils::PropertyGridRow(tr("Adjust Index"), s.adjustIndex ? tr("Yes") : tr("No"));
        ImGuiUtils::EndPropertyGrid();
        ImGuiUtils::SpacingY(0.5f);

        ImGuiUtils::SectionHeader(tr("Environment"));
        ImGuiUtils::BeginPropertyGrid("##Env", maxLabelWidth);
        // Temperature/pressure values carry their units (°C, atm) untranslated.
        ImGuiUtils::PropertyGridRow(tr("Temperature"), std::format("{:.4f} °C", s.temp).c_str());
        ImGuiUtils::PropertyGridRow(tr("Pressure"), std::format("{:.4f} atm", s.pressure).c_str());
        ImGuiUtils::EndPropertyGrid();
        ImGuiUtils::SpacingY(0.5f);

        ImGui::EndChild();
    }
}
