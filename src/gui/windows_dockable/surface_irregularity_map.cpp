#include <algorithm>
#include <cmath>
#include <format>
#include <initializer_list>
#include <vector>

#include "app/compute/surface_map.h"
#include "gui/gui.h"
#include "gui/clipboard_table.h"
#include "gui/constants.h"
#include "gui/imgui_utils.h"
#include "gui/notifications.h"
#include "gui/windows_dockable/calc_form_common.h"
#include "i18n/translator.h"
#include "assets/icons/fa/IconsFontAwesome6.h"
#include "logger/logger.h"
#include "lib/imgui/imgui.h"
#include "lib/implot/implot.h"
#include "lib/implot3d/implot3d.h"

using i18n::tr;
using i18n::trFormat;
using i18n::trFormatPlural;

namespace gui {
    namespace {
        std::string formatResultNumber(double valueMm, app::services::DisplayUnit unit, int decimals) {
            const double scale = unitScaleFactor(unit);
            return std::format("{:.{}f}", valueMm * scale, decimals);
        }

        constexpr const char* kRmsHelpText =
            "RMS is the root-mean-square of the deviations d = sag - sag_nominal.\n"
            "Relative to nominal: RMS = sqrt(Σ w·d² / Σ w) — includes the constant offset (piston).\n"
            "Relative to mean deviation: the mean deviation (Σ w·d / Σ w) is subtracted from every d: "
            "RMS = sqrt(Σ w·(d - mean)² / Σ w) — removes only piston; tilt, defocus and best-fit sphere "
            "are not removed (analog of TEZI / RMS irregularity).\n"
            "Weights: w = 1 for the section profile; w = r = sqrt(x² + y²) for the surface map, so the surface values "
            "are averaged over the aperture area (the centre has zero weight).";

        constexpr const char* kRaHelpText =
            "Ra is the mean absolute deviation of the section profile (mean of |d| over the section points).\n"
            "Relative to nominal: Ra = Σ|d| / N — includes the constant offset (piston).\n"
            "Relative to mean deviation: the mean deviation (Σd / N) is subtracted: "
            "Ra = Σ|d - mean| / N — removes only piston; tilt, defocus and best-fit sphere are not removed.\n"
            "Analog of ISO 4287 Ra for a profile.";

        constexpr const char* kSaHelpText =
            "Sa is the mean absolute deviation of the surface (area-weighted mean of |d|).\n"
            "Relative to nominal: Sa = Σ w·|d| / Σ w — includes the constant offset (piston).\n"
            "Relative to mean deviation: the mean deviation (Σ w·d / Σ w) is subtracted: "
            "Σ w·|d - mean| / Σ w — removes only piston; tilt, defocus and best-fit sphere are not removed.\n"
            "Weights: w = r = sqrt(x² + y²), so values are averaged over the aperture area (the centre has zero weight).\n"
            "Analog of ISO 25178 Sa for a surface.";
    }

    void GuiManager::renderSurfaceIrregularityMap() {
        auto& state = m_irregularityMapService->m_windowState;
        const auto& sem = m_graphics.getThemeManager().semantic();
        const int hdrActiveIdx = m_ddeConnectionManager ? m_ddeConnectionManager->getActiveIndex() : -1;

        ImGui::BeginChild("##SurfaceIrregularityMapContent",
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
        forms::RenderFrozenHint(m_irregularityMapService->getNominalCalcSlot(), hdrActiveIdx);

        ImGui::BeginChild(
            "NominalSurfaceContent",
            ImVec2(0.0f, 0.0f),
            ImGuiChildFlags_AutoResizeY,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground
        );

        {
            const auto& nominal = m_irregularityMapService->m_nominalSurfaceData;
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

                int nominalCalcSlotV = m_irregularityMapService->getNominalCalcSlot();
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

                ImGuiUtils::PushFilledButton(sem.dangerButton, sem.dangerButtonHover, sem.dangerButtonActive, sem.onAccent);
                const std::string clearLabel = std::string{ICON_FA_TRASH " "} + tr("Clear data");
                if (ImGui::Button(clearLabel.c_str())) {
                    m_irregularityMapService->m_nominalSurfaceData.clear();
                }
                ImGuiUtils::PopFilledButton();
            } else {
                int nominalCalcSlot = m_irregularityMapService->getNominalCalcSlot();
                bool nominalFrozen = nominalCalcSlot >= 0 && nominalCalcSlot != activeIdx;
                bool nominalCalculating = m_uiOpMonitor.hasActiveTasks(TaskSource::NominalSurfaceProfile);
                bool nominalOnActiveSlot = nominalCalculating && nominalCalcSlot == activeIdx;

                ImGui::BeginDisabled(!isDDEInitialized() || nominalFrozen || nominalOnActiveSlot);

                forms::CalcFormContext form;
                {
                    const auto& optSys = nominalFrozen
                        ? m_irregularityMapService->m_frozenNominalOpticalSystem
                        : (m_zemaxDDEClient ? m_zemaxDDEClient->getOpticalSystemData() : m_irregularityMapService->m_frozenNominalOpticalSystem);
                    // Without a DDE client the surface count is unknown, so
                    // the clamp does not run at all (in the inspector it goes
                    // to 0).
                    const int maxSurf = m_zemaxDDEClient
                        ? m_zemaxDDEClient->getOpticalSystemData().numSurfs : -1;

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

                forms::RenderResultActions(
                    form, m_uiOpMonitor, sem, isDDEInitialized(), activeIdx,
                    [&]() {
                        if (isDDEInitialized()) {
                            m_irregularityMapService->m_frozenNominalOpticalSystem = m_zemaxDDEClient->getOpticalSystemData();
                            auto units = m_zemaxDDEClient->getOpticalSystemData().units;
                            auto fileName = m_zemaxDDEClient->getOpticalSystemData().fileName;

                            m_irregularityMapService->onNominalCalculationComplete = [this, units, fileName]() {
                                m_irregularityMapService->m_nominalSurfaceData.units = units;
                                m_irregularityMapService->m_nominalSurfaceData.fileName = fileName;
                                notify::success(tr("Nominal surface data ready"));
                            };
                            m_irregularityMapService->startCalculation(state.nominalSurfaceIndex, state.nominalSampling, state.nominalAngle, TaskSource::NominalSurfaceProfile);
                        }
                    },
                    [&]() {
                        m_irregularityMapService->cancelCalculation();
                        m_irregularityMapService->onNominalCalculationComplete = nullptr;
                        m_irregularityMapService->m_nominalSurfaceData.clear();
                    });
            }
        }

        // Air before the next section bar, as after the property grids.
        ImGuiUtils::SpacingY(0.5f);
        ImGui::EndChild();

        ImGuiUtils::SectionHeader(tr("Toleranced surface parameters"));
        forms::RenderFrozenHint(m_irregularityMapService->getMapCalcSlot(), hdrActiveIdx);

        ImGui::BeginChild(
            "TolerancedSurfaceContent",
            ImVec2(0.0f, 0.0f),
            ImGuiChildFlags_AutoResizeY,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground
        );

        {
            int activeIdx = m_ddeConnectionManager ? m_ddeConnectionManager->getActiveIndex() : -1;
            int mapCalcSlot = m_irregularityMapService->getMapCalcSlot();
            bool mapFrozen = mapCalcSlot >= 0 && mapCalcSlot != activeIdx;
            bool mapCalculating = m_uiOpMonitor.hasActiveTasks(TaskSource::SurfaceIrregularityMap);
            bool mapOnActiveSlot = mapCalculating && mapCalcSlot == activeIdx;

            if (m_irregularityMapService->hasData()) {
                const auto& optSys = m_irregularityMapService->m_frozenMapOpticalSystem;
                const app::compute::MapPlan plan = app::compute::planSurfaceMap(
                    state.tolerancedAngleStep, state.tolerancedSampling);

                ImGuiUtils::BeginPropertyGrid("##TolerancedData", maxLabelWidth);
                ImGuiUtils::PropertyGridRow(tr("Optical system"), optSys.fileName.c_str());
                ImGuiUtils::PropertyGridRow(tr("Surface"), std::to_string(state.tolerancedSurfaceIndex).c_str());
                ImGuiUtils::PropertyGridRow(tr("Sampling"), std::to_string(state.tolerancedSampling).c_str());
                ImGuiUtils::PropertyGridRow(tr("Angle step"), std::format("{}°", state.tolerancedAngleStep).c_str());
                ImGuiUtils::PropertyGridRow(tr("Sections"), std::to_string(plan.sections).c_str());
                const auto& profiles = m_irregularityMapService->getProfiles();
                const double semiDiameter = profiles.front().semiDiameter;
                const int units = profiles.front().units;
                ImGuiUtils::PropertyGridRow(tr("Semi-diameter"),
                    std::format("{:.3f} {}", semiDiameter, getUnitString(units)).c_str());
                ImGuiUtils::PropertyGridRow(tr("Diameter"),
                    std::format("{:.3f} {}", 2.0 * semiDiameter, getUnitString(units)).c_str());
                ImGuiUtils::EndPropertyGrid();
                ImGuiUtils::SpacingY(0.25f);

                const std::string showMapLabel =
                    std::string{ICON_FA_CHART_LINE " "} + tr("Show 3D surface map");
                if (ImGui::Button(showMapLabel.c_str())) {
                    m_irregularityMapService->m_showTolerancedSurfaceMap = true;
                }

                ImGui::SameLine();

                ImGuiUtils::PushFilledButton(sem.dangerButton, sem.dangerButtonHover, sem.dangerButtonActive, sem.onAccent);
                const std::string clearMapLabel = std::string{ICON_FA_TRASH " "} + tr("Clear data");
                if (ImGui::Button(clearMapLabel.c_str())) {
                    m_irregularityMapService->clearData();
                    m_irregularityMapService->m_showTolerancedSurfaceMap = false;
                    m_irregularityMapService->m_showDeviationSurfaceMap = false;
                    m_irregularityMapService->m_showWorstSectionProfile = false;
                    m_irregularityMapService->m_showWorstSectionDeviation = false;
                    m_irregularityMapService->m_worstProfileData.clear();
                }
                ImGuiUtils::PopFilledButton();
            } else {
                ImGui::BeginDisabled(!isDDEInitialized() || mapFrozen || mapOnActiveSlot);

                forms::CalcFormContext form;
                {
                    const auto& optSys = mapFrozen
                        ? m_irregularityMapService->m_frozenMapOpticalSystem
                        : (m_zemaxDDEClient ? m_zemaxDDEClient->getOpticalSystemData() : m_irregularityMapService->m_frozenMapOpticalSystem);
                    // Without a DDE client the surface count is unknown, so
                    // the clamp does not run at all (in the inspector it goes
                    // to 0).
                    const int maxSurf = m_zemaxDDEClient
                        ? m_zemaxDDEClient->getOpticalSystemData().numSurfs : -1;

                    form.source             = TaskSource::SurfaceIrregularityMap;
                    form.bannerLabel        = "Surface Map";
                    form.opticalSystem      = optSys.fileName;
                    form.copyId             = "##copy_optical_map";
                    form.surfaceId          = "##toleranced_surf_num";
                    form.surfaceValue       = &state.tolerancedSurfaceIndex;
                    form.surfaceAdjustedAt  = &state.tolerancedSurfaceAdjustedAt;
                    form.samplingId         = "##toleranced_sampling";
                    form.samplingValue      = &state.tolerancedSampling;
                    form.samplingAdjustedAt = &state.tolerancedSamplingAdjustedAt;
                    form.angleId            = "##toleranced_angle_step";
                    form.angleValue         = &state.tolerancedAngleStep;
                    form.angleAdjustedAt    = &state.tolerancedAngleStepAdjustedAt;
                    form.angleIsStep        = true;
                    form.maxSurfaces        = maxSurf;
                    form.frozen             = mapFrozen;
                    form.onActiveSlot       = mapOnActiveSlot;
                    form.actionLabel        = "Calculate Surface Map";
                    form.actionIcon         = ICON_FA_CALCULATOR;

                    forms::RenderCalcForm(form, sem.danger, sem.warning);
                }

                const app::compute::MapPlan plan = app::compute::planSurfaceMap(
                    state.tolerancedAngleStep, state.tolerancedSampling);
                ImGui::TextUnformatted(tr("Number of sections:"));
                ImGui::SameLine();
                ImGui::TextUnformatted(std::to_string(plan.sections).c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("·");
                ImGui::SameLine();
                ImGui::TextUnformatted(tr("Estimated DDE requests:"));
                ImGui::SameLine();
                ImGui::TextUnformatted(gui::formatCount(plan.estimatedRequests).c_str());
                if (plan.adjusted) {
                    ImGui::TextColored(sem.warning, "%s",
                        trFormat("Angle step raised to {:.3f}° to stay within the request budget",
                            plan.stepDeg).c_str());
                }

                if (mapFrozen) {
                    forms::RenderCalcBanner(form, m_uiOpMonitor, sem.warning);
                    const std::string frozen = trFormat(
                        "Frozen on slot {}: switch target (F6) or Cancel below.", mapCalcSlot);
                    ImGui::TextColored(sem.warning, "%s", frozen.c_str());
                }

                ImGui::EndDisabled();

                if (mapOnActiveSlot) {
                    forms::RenderCalcBanner(form, m_uiOpMonitor, sem.warning);
                }

                // After the conditional status lines, so the gap to the action
                // buttons stays the same whatever they show.
                ImGuiUtils::SpacingY(0.35f);

                forms::RenderResultActions(
                    form, m_uiOpMonitor, sem, isDDEInitialized(), activeIdx,
                    [&]() {
                        if (m_zemaxDDEClient) {
                            m_irregularityMapService->m_frozenMapOpticalSystem = m_zemaxDDEClient->getOpticalSystemData();
                        }
                        m_irregularityMapService->onMapCalculationComplete = [this]() {
                            const auto sectionCount = static_cast<long long>(
                                m_irregularityMapService->getProfiles().size());
                            notify::success(trFormatPlural(sectionCount,
                                "Surface map ready: {} section",
                                "Surface map ready: {} sections",
                                sectionCount));
                        };
                        m_irregularityMapService->startMapCalculation(state.tolerancedSurfaceIndex, state.tolerancedSampling, state.tolerancedAngleStep);
                    },
                    [&]() {
                        m_irregularityMapService->cancelMapCalculation();
                        m_irregularityMapService->onMapCalculationComplete = nullptr;
                        notify::info(tr("Surface map calculation cancelled"));
                    });
            }
        }

        // Air before the next section bar, as after the property grids.
        ImGuiUtils::SpacingY(0.5f);
        ImGui::EndChild();

        const bool hasMapData = m_irregularityMapService->hasData();
        ImGuiUtils::SectionHeader(tr("Analysis"));
        // Same air under the bar as the property grids give their rows
        // (CellPadding.y): this section opens with plain text, which would
        // otherwise stick to the bar.
        ImGui::Dummy(ImVec2(0.0f, ImGui::GetStyle().CellPadding.y));

        ImGui::BeginDisabled(!hasMapData);
        if (!hasMapData) {
            ImGuiUtils::HintText(tr("Build the surface map first to run the analysis."));
            ImGui::Spacing();
        }
        // The run is pinned to its start slot: check that slot, not the one
        // that happens to be active now (F6 mid-run).
        bool calculating = hasMapData && m_uiOpMonitor.hasActiveTasksOnSlot(
            m_irregularityMapService->getMapCalcSlot(),
            TaskSource::SurfaceIrregularityMap);
        const auto& profiles = m_irregularityMapService->getProfiles();
        const auto& mapRms = m_irregularityMapService->getMapRms();
        auto& maxPV = m_irregularityMapService->getMaxPVResult();

        ImGui::BeginDisabled(calculating);

        const auto sectionCount = static_cast<long long>(profiles.size());
        ImGui::Text("%s", trFormatPlural(sectionCount,
            "The surface map is ready for analysis: {} section, {:.1f}° apart, {} points each.",
            "The surface map is ready for analysis: {} sections, {:.1f}° apart, {} points each.",
            profiles.size(), state.tolerancedAngleStep, state.tolerancedSampling).c_str());

        const bool hasPv = maxPV.has_value() && m_irregularityMapService->m_nominalSurfaceData.isValid();
        const bool hasMapRms = mapRms.has_value() && m_irregularityMapService->m_nominalSurfaceData.isValid();
        std::vector<gui::clipboard::TableRow> surfaceCopyRows;

        if (!maxPV.has_value()) {
            bool canCalculate = m_irregularityMapService->m_nominalSurfaceData.isValid();
            ImGui::BeginDisabled(!canCalculate);
            const std::string findLabel =
                std::string{ICON_FA_MAGNIFYING_GLASS " "} + tr("Find MaxPV");
            if (ImGui::Button(findLabel.c_str())) {
                m_irregularityMapService->calculateDeviations();
            }
            ImGui::EndDisabled();
        }

        auto renderUnitRows = [&](app::services::DisplayUnit& units, int& decimals,
                                  const char* scope, const char* unitsHelp) {
            ImGui::PushID(scope);
            ImGuiUtils::PropertyGridControlRow(tr("Result units"), tr(unitsHelp),
                [&]() {
                    int unitIndex = static_cast<int>(units);
                    const char* unitNames[] = { "mm", "μm" };
                    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
                    if (ImGui::Combo("##ResultUnits", &unitIndex, unitNames, IM_ARRAYSIZE(unitNames))) {
                        units = static_cast<app::services::DisplayUnit>(unitIndex);
                    }
                });
            ImGuiUtils::PropertyGridControlRow(tr("Decimals"), nullptr, [&]() {
                const char* decimalNames[] = { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9" };
                int value = std::clamp(decimals, 0, 9);
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 3.0f);
                if (ImGui::Combo("##ResultDecimals", &value, decimalNames,
                                 IM_ARRAYSIZE(decimalNames))) {
                    decimals = value;
                }
            });
            ImGui::PopID();
        };

        auto copyTableButton = [&](const char* id, const std::string& title,
                                   const std::vector<gui::clipboard::TableRow>& rows) {
            const std::string label = std::string{ICON_FA_COPY " "} + tr("Copy table") + id;
            if (ImGui::Button(label.c_str())) {
                const std::string labelHeader = tr("Parameter");
                const std::string valueHeader = tr("Value");
                const std::string unitHeader = tr("Units");
                const std::string text = gui::clipboard::buildTsv(
                    title, labelHeader, valueHeader, unitHeader, rows);
                const std::string html = gui::clipboard::buildHtmlTable(
                    title, labelHeader, valueHeader, unitHeader, rows);
                if (gui::clipboard::copyTableToClipboard(nullptr, html, text)) {
                    notify::info(tr("Copied to clipboard"));
                } else {
                    notify::error(tr("Copy failed"));
                }
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", tr("Copy table to clipboard"));
            }
        };

        if (hasPv) {
            ImGui::Spacing();
            ImGuiUtils::SubSectionHeader(tr("Worst-section metrics (P-V, RMS, Ra)"));
            const float helpWidth = ImGui::CalcTextSize(ICON_FA_CIRCLE_QUESTION).x
                                    + ImGui::GetStyle().ItemInnerSpacing.x;
            const float sectionLabelWidth = [&]() {
                const char* labels[] = {
                    "Result units", "Decimals",
                    "Angle", "Peak (P)", "Valley (V)",
                    "Section RMS (relative to nominal)",
                    "Section RMS (relative to mean deviation)",
                    "Ra (relative to nominal)",
                    "Ra (relative to mean deviation)",
                };
                float w = ImGui::CalcTextSize("P-V").x;
                for (const char* label : labels) {
                    w = std::max(w, ImGui::CalcTextSize(tr(label)).x);
                }
                return w + cp * 2.0f + helpWidth;
            }();
            std::vector<gui::clipboard::TableRow> pvCopyRows;
            auto addPvRow = [&](const std::string& label, const std::string& value,
                                const std::string& unit, const char* tooltip = nullptr) {
                pvCopyRows.push_back({label, value, unit});
                const std::string shown = unit == "°" ? value + unit : value + " " + unit;
                ImGuiUtils::PropertyGridRow(label.c_str(), shown.c_str(), tooltip);
            };
            ImGuiUtils::BeginPropertyGrid("##WorstSection", sectionLabelWidth);
            renderUnitRows(state.pvSectionUnits, state.pvSectionDecimals, "PV",
                "Units used to display P, V, P-V, RMS and Ra values of the section; calculations stay in lens units (mm).");
            const int decimals = std::clamp(state.pvSectionDecimals, 0, 9);
            const std::string pvUnit = displayUnitName(state.pvSectionUnits);
            addPvRow(tr("Angle"), std::format("{:.2f}", maxPV->angle), "°");
            addPvRow(tr("Peak (P)"), formatResultNumber(maxPV->peak, state.pvSectionUnits, decimals), pvUnit);
            addPvRow(tr("Valley (V)"), formatResultNumber(maxPV->valley, state.pvSectionUnits, decimals), pvUnit);
            addPvRow("P-V", formatResultNumber(maxPV->pv, state.pvSectionUnits, decimals), pvUnit);
            addPvRow(tr("Section RMS (relative to nominal)"),
                formatResultNumber(maxPV->rmsNominal, state.pvSectionUnits, decimals), pvUnit, tr(kRmsHelpText));
            addPvRow(tr("Section RMS (relative to mean deviation)"),
                formatResultNumber(maxPV->rmsMean, state.pvSectionUnits, decimals), pvUnit);
            addPvRow(tr("Ra (relative to nominal)"),
                formatResultNumber(maxPV->maeNominal, state.pvSectionUnits, decimals), pvUnit, tr(kRaHelpText));
            addPvRow(tr("Ra (relative to mean deviation)"),
                formatResultNumber(maxPV->maeMean, state.pvSectionUnits, decimals), pvUnit);
            ImGuiUtils::EndPropertyGrid();
            ImGuiUtils::SpacingY(0.25f);

            const std::string worstLabel =
                std::string{ICON_FA_CHART_LINE " "} + tr("Show worst profile");
            if (ImGui::Button(worstLabel.c_str())) {
                for (const auto& p : profiles) {
                    if (std::abs(p.angle - maxPV->angle) < 0.01) {
                        m_irregularityMapService->m_worstProfileData = p;
                        m_irregularityMapService->m_showWorstSectionProfile = true;
                        break;
                    }
                }
            }

            ImGui::SameLine();

            const std::string deviationLabel =
                std::string{ICON_FA_CHART_LINE " "} + tr("Show deviation graphic");
            if (ImGui::Button(deviationLabel.c_str())) {
                if (!m_irregularityMapService->m_worstProfileData.isValid()) {
                    for (const auto& p : profiles) {
                        if (std::abs(p.angle - maxPV->angle) < 0.01) {
                            m_irregularityMapService->m_worstProfileData = p;
                            break;
                        }
                    }
                }
                m_irregularityMapService->m_showWorstSectionDeviation = true;
            }

            ImGui::SameLine();
            copyTableButton("##copyWorstSectionTable",
                tr("Worst-section metrics (P-V, RMS, Ra)"), pvCopyRows);
        }

        if (!mapRms.has_value()) {
            ImGui::Spacing();
            const bool canCalcRms = m_irregularityMapService->m_nominalSurfaceData.isValid();
            ImGui::BeginDisabled(!canCalcRms);
            const std::string findRmsLabel =
                std::string{ICON_FA_MAGNIFYING_GLASS " "} + tr("Find RMS");
            if (ImGui::Button(findRmsLabel.c_str())) {
                m_irregularityMapService->calculateMapRms();
            }
            ImGui::EndDisabled();
        }

        if (hasMapRms) {
            ImGui::Spacing();
            ImGuiUtils::SubSectionHeader(tr("Surface metrics (RMS, Sa)"));
            const float helpWidth = ImGui::CalcTextSize(ICON_FA_CIRCLE_QUESTION).x
                                    + ImGui::GetStyle().ItemInnerSpacing.x;
            const float surfaceLabelWidth = [&]() {
                const char* labels[] = {
                    "Result units", "Decimals",
                    "Surface RMS (relative to nominal, area-weighted)",
                    "Surface RMS (relative to mean deviation, area-weighted)",
                    "Surface Sa (relative to nominal, area-weighted)",
                    "Surface Sa (relative to mean deviation, area-weighted)",
                };
                float w = 0.0f;
                for (const char* label : labels) {
                    w = std::max(w, ImGui::CalcTextSize(tr(label)).x);
                }
                return w + cp * 2.0f + helpWidth;
            }();
            const std::string surfaceUnit = displayUnitName(state.surfaceMetricsUnits);
            auto addSurfaceRow = [&](const std::string& label, const std::string& value,
                                     const char* tooltip = nullptr) {
                surfaceCopyRows.push_back({label, value, surfaceUnit});
                const std::string shown = value + " " + surfaceUnit;
                ImGuiUtils::PropertyGridRow(label.c_str(), shown.c_str(), tooltip);
            };
            ImGuiUtils::BeginPropertyGrid("##SurfaceMetrics", surfaceLabelWidth);
            renderUnitRows(state.surfaceMetricsUnits, state.surfaceMetricsDecimals, "Surface",
                "Units used to display RMS and Sa values of the surface; calculations stay in lens units (mm).");
            const int surfaceDecimals = std::clamp(state.surfaceMetricsDecimals, 0, 9);
            addSurfaceRow(tr("Surface RMS (relative to nominal, area-weighted)"),
                formatResultNumber(mapRms->rmsNominal, state.surfaceMetricsUnits, surfaceDecimals),
                tr(kRmsHelpText));
            addSurfaceRow(tr("Surface RMS (relative to mean deviation, area-weighted)"),
                formatResultNumber(mapRms->rmsMean, state.surfaceMetricsUnits, surfaceDecimals));
            addSurfaceRow(tr("Surface Sa (relative to nominal, area-weighted)"),
                formatResultNumber(mapRms->maeNominal, state.surfaceMetricsUnits, surfaceDecimals),
                tr(kSaHelpText));
            addSurfaceRow(tr("Surface Sa (relative to mean deviation, area-weighted)"),
                formatResultNumber(mapRms->maeMean, state.surfaceMetricsUnits, surfaceDecimals));
            ImGuiUtils::EndPropertyGrid();
        }

        if (hasMapData) {
            ImGui::Spacing();

            ImGui::BeginDisabled(!m_irregularityMapService->m_nominalSurfaceData.isValid() || !maxPV.has_value());
            const std::string deviationMapLabel =
                std::string{ICON_FA_CHART_LINE " "} + tr("Show 3D deviation map");
            if (ImGui::Button(deviationMapLabel.c_str())) {
                m_irregularityMapService->m_showDeviationSurfaceMap = true;
            }
            ImGui::EndDisabled();

            ImGui::SameLine();

            if (hasMapRms) {
                copyTableButton("##copySurfaceMetricsTable",
                    tr("Surface metrics (RMS, Sa)"), surfaceCopyRows);
                ImGui::SameLine();
            }

            ImGuiUtils::PushFilledButton(sem.dangerButton, sem.dangerButtonHover, sem.dangerButtonActive, sem.onAccent);
            const std::string clearAllLabel = std::string{ICON_FA_TRASH " "} + tr("Clear all");
            if (ImGui::Button(clearAllLabel.c_str())) {
                m_irregularityMapService->m_nominalSurfaceData.clear();
                m_irregularityMapService->clearData();
                m_irregularityMapService->m_showTolerancedSurfaceMap = false;
                m_irregularityMapService->m_showDeviationSurfaceMap = false;
                m_irregularityMapService->m_showWorstSectionProfile = false;
                m_irregularityMapService->m_showWorstSectionDeviation = false;
                m_irregularityMapService->m_worstProfileData.clear();
            }
            ImGuiUtils::PopFilledButton();
        }

        ImGui::EndDisabled(); // calculating
        ImGui::EndDisabled(); // !hasMapData

        ImGui::EndChild();
    }
}
