#include <vector>
#include <string>
#include <algorithm>
#include <format>

#include "gui/gui.h"
#include "gui/constants.h"
#include "gui/surface_profile_service.h"
#include "gui/imgui_utils.h"
#include "gui/notifications.h"
#include "gui/windows_dockable/calc_form_common.h"
#include "i18n/translator.h"
#include "assets/icons/fa/IconsFontAwesome6.h"
#include "lib/imgui/imgui.h"

using i18n::tr;
using i18n::trFormat;
using i18n::trFormatPlural;

namespace gui {
    void GuiManager::renderSurfaceProfileInspector() {
        auto& state = m_profileService->m_windowState;
        auto& nominal = m_profileService->m_nominalSurfaceData;
        auto& toleranced = m_profileService->m_tolerancedSurfaceData;
        const auto& sem = m_graphics.getThemeManager().semantic();
        const int hdrActiveIdx = m_ddeConnectionManager ? m_ddeConnectionManager->getActiveIndex() : -1;

        ImGui::BeginChild("##SurfaceProfileContent",
            ImVec2(0.0f, 0.0f),
            ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_FrameStyle | ImGuiChildFlags_Borders,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground
        );

        float cp = ImGui::GetStyle().CellPadding.x;
        const char* dataLabels[] = {
            "Optical system", "Surface", "Sampling", "Angle",
            "Type", "Semi-diameter", "Diameter"
        };
        float maxLabelWidth = 0.0f;
        // Measure the translated labels: a Russian one can be wider and would
        // clip in the fixed label column.
        for (auto* l : dataLabels)
            maxLabelWidth = std::max(maxLabelWidth, ImGui::CalcTextSize(tr(l)).x);
        maxLabelWidth += cp * 2.0f;

        ImGuiUtils::SectionHeader(tr("Nominal surface parameters"));
        forms::RenderFrozenHint(m_profileService->getNominalCalcSlot(), hdrActiveIdx);
        ImGui::BeginChild(
            "NominalSurfaceContent",
            ImVec2(0.0f, 0.0f),
            ImGuiChildFlags_AutoResizeY,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground
        );
        {
            int activeIdx = m_ddeConnectionManager ? m_ddeConnectionManager->getActiveIndex() : -1;

            if (nominal.isValid() && nominal.id == state.nominalSurfaceIndex) {
                ImGuiUtils::BeginPropertyGrid("##NominalData", maxLabelWidth);
                ImGuiUtils::PropertyGridRow(tr("Optical system"), nominal.fileName.c_str());
                ImGuiUtils::PropertyGridRow(tr("Surface"), std::to_string(nominal.id).c_str());
                ImGuiUtils::PropertyGridRow(tr("Sampling"), std::to_string(nominal.sampling).c_str());
                ImGuiUtils::PropertyGridRow(tr("Angle"), std::format("{}°", nominal.angle).c_str());
                ImGuiUtils::PropertyGridRow(tr("Type"), nominal.type.c_str());
                ImGuiUtils::PropertyGridRow(tr("Semi-diameter"), std::format("{:.3f} {}", nominal.semiDiameter, getUnitString(nominal.units)).c_str());
                ImGuiUtils::PropertyGridRow(tr("Diameter"), std::format("{:.3f} {}", nominal.diameter(), getUnitString(nominal.units)).c_str());
                ImGuiUtils::EndPropertyGrid();

                int nominalCalcSlotV = m_profileService->getNominalCalcSlot();
                bool nominalFrozenV = nominalCalcSlotV >= 0 && nominalCalcSlotV != activeIdx;

                ImGui::BeginDisabled(nominalFrozenV);
                forms::RenderCalcBanner(TaskSource::NominalSurfaceProfile, "Nominal Profile", m_uiOpMonitor, sem.warning);
                if (nominalFrozenV) {
                    const std::string frozen = trFormat(
                        "Frozen on slot {}: switch target (F6) or Cancel below.", nominalCalcSlotV);
                    ImGui::TextColored(sem.warning, "%s", frozen.c_str());
                }
                ImGui::EndDisabled();

                // After the conditional status lines, so the gap to the action
                // buttons stays the same whatever they show.
                ImGuiUtils::SpacingY(0.25f);

                const std::string exportLabel = std::string{ICON_FA_FILE_EXPORT " "} + tr("Export TXT");
                if (ImGui::Button(exportLabel.c_str())) {
                    m_profileService->saveCrossSectionToFile(nominal);
                }

                ImGui::SameLine();

                const std::string showLabel = std::string{ICON_FA_CHART_LINE " "} + tr("Show profile graphic");
                if (ImGui::Button(showLabel.c_str())) {
                    m_profileService->m_showNominalProfileWindow = true;
                }

                ImGui::SameLine();

                ImGuiUtils::PushFilledButton(sem.dangerButton, sem.dangerButtonHover, sem.dangerButtonActive, sem.onAccent);
                const std::string clearLabel = std::string{ICON_FA_TRASH " "} + tr("Clear data");
                if (ImGui::Button(clearLabel.c_str())) {
                    m_profileService->m_showNominalProfileWindow = false;
                    nominal.clear();
                }
                ImGuiUtils::PopFilledButton();
            } else {
                int nominalCalcSlot = m_profileService->getNominalCalcSlot();
                bool nominalFrozen = nominalCalcSlot >= 0 && nominalCalcSlot != activeIdx;
                bool nominalCalculating = m_uiOpMonitor.hasActiveTasks(TaskSource::NominalSurfaceProfile);
                bool nominalOnActiveSlot = nominalCalculating && nominalCalcSlot == activeIdx;

                ImGui::BeginDisabled(!isDDEInitialized() || nominalFrozen || nominalOnActiveSlot);

                forms::CalcFormContext form;
                {
                    const auto& optSys = nominalFrozen
                        ? m_profileService->m_frozenNominalOpticalSystem
                        : (m_zemaxDDEClient ? m_zemaxDDEClient->getOpticalSystemData() : m_profileService->m_frozenNominalOpticalSystem);
                    const int maxSurf = m_zemaxDDEClient
                        ? m_zemaxDDEClient->getOpticalSystemData().numSurfs : 0;

                    form.source             = TaskSource::NominalSurfaceProfile;
                    form.bannerLabel        = "Nominal Profile";
                    form.opticalSystem      = optSys.fileName;
                    form.copyId             = "##copy_optical_nominal";
                    form.surfaceId          = "##nominal_surf_num";
                    form.surfaceValue       = &state.nominalSurfaceIndex;
                    form.surfaceAdjustedAt  = &state.nominalSurfaceAdjustedAt;
                    form.samplingId         = "##nominal_sampling";
                    form.samplingValue      = &state.nominalSampling;
                    form.samplingAdjustedAt = &state.nominalSamplingAdjustedAt;
                    form.angleId            = "##nominal_angle";
                    form.angleValue         = &state.nominalAngle;
                    form.angleAdjustedAt    = &state.nominalAngleAdjustedAt;
                    form.maxSurfaces        = maxSurf;
                    form.frozen             = nominalFrozen;
                    form.onActiveSlot       = nominalOnActiveSlot;
                    form.actionLabel        = "Get nominal surface data";
                    form.actionIcon         = ICON_FA_DOWNLOAD;

                    forms::RenderCalcForm(form, sem.danger, sem.warning);
                }

                if (nominalFrozen) {
                    forms::RenderCalcBanner(form, m_uiOpMonitor, sem.warning);
                    const std::string frozen = trFormat(
                        "Frozen on slot {}: switch target (F6) or Cancel below.", nominalCalcSlot);
                    ImGui::TextColored(sem.warning, "%s", frozen.c_str());
                }

                ImGui::EndDisabled();

                if (nominalOnActiveSlot) {
                    forms::RenderCalcBanner(form, m_uiOpMonitor, sem.warning);
                }

                // After the conditional status lines, so the gap to the action
                // buttons stays the same whatever they show.
                ImGuiUtils::SpacingY(0.35f);

                ImGui::BeginDisabled(!isDDEInitialized() || nominalCalculating);
                const std::string copyLabel =
                    std::string{ICON_FA_COPY " "} + tr("Copy toleranced surface settings");
                if (ImGui::Button(copyLabel.c_str())) {
                    state.nominalSampling = state.tolerancedSampling;
                    state.nominalAngle = state.tolerancedAngle;
                }
                ImGui::EndDisabled();

                ImGui::SameLine();

                forms::RenderResultActions(
                    form, m_uiOpMonitor, sem, isDDEInitialized(), activeIdx,
                    [&]() {
                        if (isDDEInitialized()) {
                            m_profileService->m_frozenNominalOpticalSystem = m_zemaxDDEClient->getOpticalSystemData();

                            m_profileService->onNominalCalculationComplete = [this, &nominal]() {
                                const auto& result = m_profileService->getResult(TaskSource::NominalSurfaceProfile);
                                nominal.id = result.id;
                                nominal.type = result.type;
                                nominal.units = result.units;
                                nominal.semiDiameter = result.semiDiameter;
                                nominal.sampling = result.sampling;
                                nominal.angle = result.angle;
                                nominal.sagDataPoints = result.sagDataPoints;
                                const auto pointCount = static_cast<long long>(nominal.sagDataPoints.size());
                            notify::success(trFormatPlural(pointCount,
                                "Nominal profile ready: {} point",
                                "Nominal profile ready: {} points",
                                pointCount));
                            };
                            m_profileService->startCalculation(state.nominalSurfaceIndex, state.nominalSampling, state.nominalAngle, TaskSource::NominalSurfaceProfile);
                        }
                    },
                    [&]() {
                        m_profileService->cancelCalculation(TaskSource::NominalSurfaceProfile);
                        m_profileService->onNominalCalculationComplete = nullptr;
                        nominal.clear();
                    });
            }
        }
        // Air before the next section bar, as after the property grids.
        ImGuiUtils::SpacingY(0.5f);
        ImGui::EndChild();

        ImGuiUtils::SectionHeader(tr("Toleranced surface parameters"));
        forms::RenderFrozenHint(m_profileService->getTolerancedCalcSlot(), hdrActiveIdx);
        ImGui::BeginChild(
            "TolerancedSurfaceContent",
            ImVec2(0.0f, 0.0f),
            ImGuiChildFlags_AutoResizeY,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground
        );
        {
            int activeIdx = m_ddeConnectionManager ? m_ddeConnectionManager->getActiveIndex() : -1;

            if (toleranced.isValid() && toleranced.id == state.tolerancedSurfaceIndex) {
                ImGuiUtils::BeginPropertyGrid("##TolerancedData", maxLabelWidth);
                ImGuiUtils::PropertyGridRow(tr("Optical system"), toleranced.fileName.c_str());
                ImGuiUtils::PropertyGridRow(tr("Surface"), std::to_string(toleranced.id).c_str());
                ImGuiUtils::PropertyGridRow(tr("Sampling"), std::to_string(toleranced.sampling).c_str());
                ImGuiUtils::PropertyGridRow(tr("Angle"), std::format("{}°", toleranced.angle).c_str());
                ImGuiUtils::PropertyGridRow(tr("Type"), toleranced.type.c_str());
                ImGuiUtils::PropertyGridRow(tr("Semi-diameter"), std::format("{:.3f} {}", toleranced.semiDiameter, getUnitString(toleranced.units)).c_str());
                ImGuiUtils::PropertyGridRow(tr("Diameter"), std::format("{:.3f} {}", toleranced.diameter(), getUnitString(toleranced.units)).c_str());
                ImGuiUtils::EndPropertyGrid();

                int tolerancedCalcSlotV = m_profileService->getTolerancedCalcSlot();
                bool tolerancedFrozenV = tolerancedCalcSlotV >= 0 && tolerancedCalcSlotV != activeIdx;

                ImGui::BeginDisabled(tolerancedFrozenV);
                forms::RenderCalcBanner(TaskSource::TolerancedSurfaceProfile, "Toleranced Profile", m_uiOpMonitor, sem.warning);
                if (tolerancedFrozenV) {
                    const std::string frozen = trFormat(
                        "Frozen on slot {}: switch target (F6) or Cancel below.", tolerancedCalcSlotV);
                    ImGui::TextColored(sem.warning, "%s", frozen.c_str());
                }
                ImGui::EndDisabled();

                // After the conditional status lines, so the gap to the action
                // buttons stays the same whatever they show.
                ImGuiUtils::SpacingY(0.25f);

                const std::string exportLabel = std::string{ICON_FA_FILE_EXPORT " "} + tr("Export TXT");
                if (ImGui::Button(exportLabel.c_str())) {
                    m_profileService->saveCrossSectionToFile(toleranced);
                }

                ImGui::SameLine();

                const std::string showLabel = std::string{ICON_FA_CHART_LINE " "} + tr("Show profile graphic");
                if (ImGui::Button(showLabel.c_str())) {
                    m_profileService->m_showTolerancedProfileWindow = true;
                }

                ImGui::SameLine();

                ImGuiUtils::PushFilledButton(sem.dangerButton, sem.dangerButtonHover, sem.dangerButtonActive, sem.onAccent);
                const std::string clearLabel = std::string{ICON_FA_TRASH " "} + tr("Clear data");
                if (ImGui::Button(clearLabel.c_str())) {
                    m_profileService->m_showTolerancedProfileWindow = false;
                    toleranced.clear();
                }
                ImGuiUtils::PopFilledButton();
            } else {
                int tolerancedCalcSlot = m_profileService->getTolerancedCalcSlot();
                bool tolerancedFrozen = tolerancedCalcSlot >= 0 && tolerancedCalcSlot != activeIdx;
                bool tolerancedCalculating = m_uiOpMonitor.hasActiveTasks(TaskSource::TolerancedSurfaceProfile);
                bool tolerancedOnActiveSlot = tolerancedCalculating && tolerancedCalcSlot == activeIdx;

                ImGui::BeginDisabled(!isDDEInitialized() || tolerancedFrozen || tolerancedOnActiveSlot);

                forms::CalcFormContext form;
                {
                    const auto& optSys = tolerancedFrozen
                        ? m_profileService->m_frozenTolerancedOpticalSystem
                        : (m_zemaxDDEClient ? m_zemaxDDEClient->getOpticalSystemData() : m_profileService->m_frozenTolerancedOpticalSystem);
                    const int maxSurf = m_zemaxDDEClient
                        ? m_zemaxDDEClient->getOpticalSystemData().numSurfs : 0;

                    form.source             = TaskSource::TolerancedSurfaceProfile;
                    form.bannerLabel        = "Toleranced Profile";
                    form.opticalSystem      = optSys.fileName;
                    form.copyId             = "##copy_optical_toleranced";
                    form.surfaceId          = "##toleranced_surf_num";
                    form.surfaceValue       = &state.tolerancedSurfaceIndex;
                    form.surfaceAdjustedAt  = &state.tolerancedSurfaceAdjustedAt;
                    form.samplingId         = "##toleranced_sampling";
                    form.samplingValue      = &state.tolerancedSampling;
                    form.samplingAdjustedAt = &state.tolerancedSamplingAdjustedAt;
                    form.angleId            = "##toleranced_angle";
                    form.angleValue         = &state.tolerancedAngle;
                    form.angleAdjustedAt    = &state.tolerancedAngleAdjustedAt;
                    form.maxSurfaces        = maxSurf;
                    form.frozen             = tolerancedFrozen;
                    form.onActiveSlot       = tolerancedOnActiveSlot;
                    form.actionLabel        = "Get toleranced surface data";
                    form.actionIcon         = ICON_FA_DOWNLOAD;

                    forms::RenderCalcForm(form, sem.danger, sem.warning);
                }

                if (tolerancedFrozen) {
                    forms::RenderCalcBanner(form, m_uiOpMonitor, sem.warning);
                    const std::string frozen = trFormat(
                        "Frozen on slot {}: switch target (F6) or Cancel below.", tolerancedCalcSlot);
                    ImGui::TextColored(sem.warning, "%s", frozen.c_str());
                }

                ImGui::EndDisabled();

                if (tolerancedOnActiveSlot) {
                    forms::RenderCalcBanner(form, m_uiOpMonitor, sem.warning);
                }

                // After the conditional status lines, so the gap to the action
                // buttons stays the same whatever they show.
                ImGuiUtils::SpacingY(0.35f);

                ImGui::BeginDisabled(!isDDEInitialized() || tolerancedCalculating);
                const std::string copyLabel =
                    std::string{ICON_FA_COPY " "} + tr("Copy nominal surface settings");
                if (ImGui::Button(copyLabel.c_str())) {
                    state.tolerancedSampling = state.nominalSampling;
                    state.tolerancedAngle = state.nominalAngle;
                }
                ImGui::EndDisabled();

                ImGui::SameLine();

                forms::RenderResultActions(
                    form, m_uiOpMonitor, sem, isDDEInitialized(), activeIdx,
                    [&]() {
                        if (isDDEInitialized()) {
                            m_profileService->m_frozenTolerancedOpticalSystem = m_zemaxDDEClient->getOpticalSystemData();

                            m_profileService->onTolerancedCalculationComplete = [this, &toleranced]() {
                                const auto& result = m_profileService->getResult(TaskSource::TolerancedSurfaceProfile);
                                toleranced.id = result.id;
                                toleranced.type = result.type;
                                toleranced.units = result.units;
                                toleranced.semiDiameter = result.semiDiameter;
                                toleranced.sampling = result.sampling;
                                toleranced.angle = result.angle;
                                toleranced.sagDataPoints = result.sagDataPoints;
                                const auto pointCount = static_cast<long long>(toleranced.sagDataPoints.size());
                                notify::success(trFormatPlural(pointCount,
                                    "Toleranced profile ready: {} point",
                                    "Toleranced profile ready: {} points",
                                    pointCount));
                            };
                            m_profileService->startCalculation(state.tolerancedSurfaceIndex, state.tolerancedSampling, state.tolerancedAngle, TaskSource::TolerancedSurfaceProfile);
                        }
                    },
                    [&]() {
                        m_profileService->cancelCalculation(TaskSource::TolerancedSurfaceProfile);
                        m_profileService->onTolerancedCalculationComplete = nullptr;
                        toleranced.clear();
                    });
            }
        }
        // Air before the next section bar, as after the property grids.
        ImGuiUtils::SpacingY(0.5f);
        ImGui::EndChild();

        if (nominal.isValid() && toleranced.isValid()) {
            ImGuiUtils::SectionHeader(tr("Surface profile analysis results"));
            // Same air under the bar as the property grids give their rows
            // (CellPadding.y): this section opens with buttons, which would
            // otherwise sit twice as close to the bar.
            ImGui::Dummy(ImVec2(0.0f, ImGui::GetStyle().CellPadding.y));

            const std::string compareLabel =
                std::string{ICON_FA_CHART_LINE " "} + tr("Show comparison graphic");
            if (ImGui::Button(compareLabel.c_str())) {
                m_profileService->m_showComparisonProfileWindow = true;
            }

            ImGui::SameLine();

            const std::string deviationLabel =
                std::string{ICON_FA_CHART_LINE " "} + tr("Show deviation graphic");
            if (ImGui::Button(deviationLabel.c_str())) {
                m_profileService->m_showDeviationProfileWindow = true;
            }
        }

        ImGui::EndChild();
    }
}
