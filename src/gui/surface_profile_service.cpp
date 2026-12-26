#include <format>
#include <cmath>

#include <windows.h>
#include <shellapi.h>

#include "assets/icons/fa/IconsFontAwesome6.h"
#include "lib/imgui/imgui.h"
#include "lib/implot/implot.h"

#include "gui/surface_profile_service.h"
#include "app/services/surface_map_service.h"
#include "gui/imgui_utils.h"
#include "gui/notifications.h"
#include "gui/plot_image_exporter.h"
#include "gui/settings_manager.h"
#include "gui/utils.h"
#include "i18n/translator.h"
#include "logger/logger.h"

namespace gui {
    using i18n::tr;
    using i18n::trFormat;

    namespace {
        ImPlotAxisFlags axisFlagsForGrid(bool showGrid) {
            return showGrid ? ImPlotAxisFlags_None : ImPlotAxisFlags_NoGridLines;
        }

        ImPlotSpec buildLineSpec(float lineWeight, float markerSize) {
            return ImPlotSpec(ImPlotProp_LineWeight, lineWeight,
                              ImPlotProp_MarkerSize, markerSize);
        }

        std::string surfaceSeriesCsv(const std::vector<double>& x, const std::vector<double>& y) {
            std::string csv;
            for (size_t i = 0; i < x.size(); ++i) {
                csv += std::to_string(x[i]);
                csv += ',';
                csv += std::to_string(y[i]);
                csv += '\n';
            }
            return csv;
        }

        std::string labelledSeriesCsv(const std::string& label, const std::vector<double>& x, const std::vector<double>& y) {
            std::string csv;
            for (size_t i = 0; i < x.size(); ++i) {
                csv += label;
                csv += ',';
                csv += std::to_string(x[i]);
                csv += ',';
                csv += std::to_string(y[i]);
                csv += '\n';
            }
            return csv;
        }

        const char* kDisplayUnitNames[] = { "mm", "μm" };

        int displayUnitCombo(const char* label, app::services::DisplayUnit& unit) {
            int staticUnit = static_cast<int>(unit);
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
            if (ImGui::Combo(label, &staticUnit, kDisplayUnitNames, IM_ARRAYSIZE(kDisplayUnitNames))) {
                unit = static_cast<app::services::DisplayUnit>(staticUnit);
                return 1;
            }
            return 0;
        }
    }

    void SurfaceProfileService::saveCrossSectionToFile(const app::models::SurfaceData& surface) {
        if (surface.sagDataPoints.empty()) {
            m_logger.addLog(std::format("[GUI] No Sag Cross Section data to save for surface {}", surface.id));
            notify::warning(tr("No cross-section data to export"));
            return;
        }

        std::string content;
        content += "Listing of Surface Sag Cross Section Data\n\n";
        content += std::format("Surface {}.\n", surface.id);
        content += std::format("Coordinate units are {}.\n", gui::getUnitString(surface.units, true));
        content += std::format("Units are {}.\n", gui::getUnitString(surface.units, true));
        content += std::format("Width = {} {}.\n", surface.diameter(), gui::getUnitString(surface.units, true));
        content += std::format("Cross section is oriented at an angle of {:.2f} degrees.\n", surface.angle);
        content += std::format("Cross section calculated with {} sampling points.\n\n", surface.sampling);
        content += std::format("{:<15}{:<15}{:<15}\n", "X-Coordinate", "Y-Coordinate", "Sag");

        for (const auto& point : surface.sagDataPoints) {
            content += std::format("{:<15.6e}{:<15.6e}{:<15.6e}\n", point.x, point.y, point.sag);
        }

        auto tempPathOpt = gui::writeToTemporaryFile("ZemaxDDE_SagCrossSection_Temp.txt", content);
        if (!tempPathOpt) {
            m_logger.addLog("[GUI] Failed to create temporary file for Surface Sag Cross Section export");
            notify::error(tr("Cross-section export failed"));
            return;
        }

        ShellExecuteW(nullptr, L"open", tempPathOpt->c_str(), nullptr, nullptr, SW_SHOW);
        m_logger.addLog(std::format("[GUI] Surface Sag Cross Section saved to {}", tempPathOpt->string()));
        notify::success(tr("Cross section exported to a temporary file"));
    }

    static constexpr const char* kColormapNames[] = { "Cool", "Aqua-Purple", "Ocean", "Aurora" };

    void SurfaceProfileService::renderToolbar(app::services::AxisUnits& units, bool is3D,
                                               int* colormapIdx, bool* showWorst, float* worstColor,
                                               int* renderMode) {
        // Capture the host window storage before opening any menu: popups
        // (including the overflow menu) have their own ImGuiStorage.
        ImGuiStorage* plotStorage = ImGuiUtils::PlotStorage();
        if (!ImGui::BeginMenuBar()) return;

        enum class Item { Settings, Colormap, ResetZoom, CopyData, CopyImage, SaveImage };
        const std::string settingsLabel = std::string{ICON_FA_GEARS " "} + tr("Settings");
        const std::string colormapLabel = std::string{ICON_FA_PALETTE " "} + tr("Colormap");
        const std::string resetLabel = ImGuiUtils::ResetZoomMenuLabel();
        const std::string copyLabel = ImGuiUtils::CopyDataMenuLabel();
        const std::string copyImageLabel = ImGuiUtils::CopyImageMenuLabel();
        const std::string saveLabel = ImGuiUtils::SaveImageMenuLabel();

        struct Entry {
            Item item;
            const std::string* label;
        };
        std::vector<Entry> entries;
        entries.push_back({Item::Settings, &settingsLabel});
        if (is3D && colormapIdx) entries.push_back({Item::Colormap, &colormapLabel});
        entries.push_back({Item::ResetZoom, &resetLabel});
        entries.push_back({Item::CopyData, &copyLabel});
        entries.push_back({Item::CopyImage, &copyImageLabel});
        entries.push_back({Item::SaveImage, &saveLabel});

        auto drawItem = [&](Item item) {
            switch (item) {
                case Item::Settings: {
                    if (!ImGui::BeginMenu(settingsLabel.c_str())) break;
                    ImGui::TextUnformatted(tr("X axis"));
                    ImGui::SameLine(ImGui::GetFontSize() * 6.0f);
                    displayUnitCombo("##UnitX", units.x);

                    if (is3D) {
                        ImGui::TextUnformatted(tr("Y axis"));
                        ImGui::SameLine(ImGui::GetFontSize() * 6.0f);
                        displayUnitCombo("##UnitY", units.y);
                    }

                    // "Sag" is a term and stays English (see plan.md).
                    const char* yLabel = is3D ? tr("Z axis") : tr("Sag axis");
                    ImGui::TextUnformatted(yLabel);
                    ImGui::SameLine(ImGui::GetFontSize() * 6.0f);
                    displayUnitCombo(is3D ? "##UnitZ" : "##UnitY", is3D ? units.z : units.y);

                    if (is3D && showWorst && worstColor) {
                        ImGui::Separator();
                        ImGui::Checkbox("##ShowWorst", showWorst);
                        ImGui::SameLine();
                        ImGui::TextUnformatted(tr("Show worst"));
                        ImGui::SameLine();
                        ImGui::ColorEdit3("##WorstColor", worstColor,
                            ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel);
                        // The worst section only exists once it was computed.
                        ImGui::TextDisabled("%s", tr("Shown after \"Find MaxPV\" computes the worst section"));
                    }

                    if (is3D && renderMode) {
                        // How the 3D map draws its sections. The modes are compared
                        // side by side, so the choice lives in the window itself.
                        ImGui::Separator();
                        // Rebuilt every frame: tr() must see the current language.
                        const char* kRenderModes[] = {
                            tr(app::services::mapRenderModeName(app::services::MapRenderMode::Profiles)),
                            tr(app::services::mapRenderModeName(app::services::MapRenderMode::Wireframe)),
                            tr(app::services::mapRenderModeName(app::services::MapRenderMode::Surface)),
                        };
                        ImGui::TextUnformatted(tr("Rendering"));
                        ImGui::SameLine(ImGui::GetFontSize() * 6.0f);
                        int mode = *renderMode;
                        if (ImGui::Combo("##RenderMode", &mode, kRenderModes, IM_ARRAYSIZE(kRenderModes))) {
                            *renderMode = mode;
                        }
                        // What the selected mode shows, so the name alone is enough.
                        const char* hint = mode == 1
                            ? tr("Rings and spokes of the sections")
                            : (mode == 2 ? tr("One filled, triangulated surface")
                                         : tr("Radial profiles, coloured by radius"));
                        ImGui::TextDisabled("%s", hint);
                    }

                    ImGui::EndMenu();
                    break;
                }
                case Item::Colormap: {
                    if (!ImGui::BeginMenu(colormapLabel.c_str())) break;
                    for (int i = 0; i < IM_ARRAYSIZE(kColormapNames); ++i) {
                        if (ImGui::MenuItem(kColormapNames[i], nullptr, *colormapIdx == i)) {
                            *colormapIdx = i;
                        }
                    }
                    ImGui::EndMenu();
                    break;
                }
                case Item::ResetZoom:
                    ImGuiUtils::ResetZoomMenuItem(plotStorage);
                    break;
                case Item::CopyData:
                    ImGuiUtils::CopyDataMenuItem(plotStorage);
                    break;
                case Item::CopyImage:
                    ImGuiUtils::CopyImageMenuItem(plotStorage);
                    break;
                case Item::SaveImage:
                    ImGuiUtils::SaveImageMenu(plotStorage);
                    break;
            }
        };

        std::vector<float> widths;
        widths.reserve(entries.size());
        for (const auto& entry : entries) {
            widths.push_back(ImGui::CalcTextSize(entry.label->c_str()).x);
        }
        const ImGuiStyle& style = ImGui::GetStyle();
        const float spacing = style.ItemSpacing.x * 2.0f;
        const float overflowWidth = ImGui::CalcTextSize(ICON_FA_ELLIPSIS_VERTICAL).x;
        const size_t visible = gui::visibleMenuBarItems(
            widths, ImGui::GetContentRegionAvail().x, overflowWidth, spacing);
        for (size_t i = 0; i < visible; ++i) {
            drawItem(entries[i].item);
        }
        if (visible < entries.size()) {
            const std::string overflowLabel = std::string{ICON_FA_ELLIPSIS_VERTICAL "##ToolbarOverflow"};
            if (ImGui::BeginMenu(overflowLabel.c_str())) {
                for (size_t i = visible; i < entries.size(); ++i) {
                    drawItem(entries[i].item);
                }
                ImGui::EndMenu();
            }
        }

        ImGui::EndMenuBar();
    }

    void SurfaceProfileService::renderSurfaceProfilePlot(const char* plotLabel, const char* caption,
                                                         const app::models::SurfaceData& surface,
                                                         const app::services::AxisUnits& units, const ImVec2& size) {
        if (surface.sagDataPoints.empty()) return;

        auto [x_vals, y_vals] = app::services::extractSagCoordinates(surface);
        const bool showGrid = m_settingsManager ? m_settingsManager->showGridByDefault() : true;
        const float lineWeight = m_settingsManager ? m_settingsManager->plotLineWeight() : 1.0f;
        const float markerSize = m_settingsManager ? m_settingsManager->plotMarkerSize() : 4.0f;

        double scaleX = gui::unitScaleFactor(units.x);
        double scaleY = gui::unitScaleFactor(units.y);

        std::vector<double> x_scaled(x_vals.size()), y_scaled(y_vals.size());
        for (size_t i = 0; i < x_vals.size(); ++i) {
            x_scaled[i] = x_vals[i] * scaleX;
            y_scaled[i] = y_vals[i] * scaleY;
        }

        // The toolbar may issue a one-shot plot request (reset zoom / copy
        // data). Apply it only on the click frame, so it never refits or
        // re-copies away later zooms.
        const int plotRequest = ImGuiUtils::ConsumePlotRequest();
        if (plotRequest == ImGuiUtils::kPlotRequestReset) {
            ImPlot::SetNextAxesToFit();
        }
        if (plotRequest == ImGuiUtils::kPlotRequestCopy) {
            ImGui::SetClipboardText(surfaceSeriesCsv(x_scaled, y_scaled).c_str());
            notify::copied(tr("surface profile data (CSV)"));
        }

        ImGuiUtils::DrawPlotCard(ImGui::GetCursorScreenPos(), ImGuiUtils::PlotTotalSize(size));
        ImPlot::PushStyleColor(ImPlotCol_FrameBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
        if (ImPlot::BeginPlot(plotLabel, ImGuiUtils::PlotSizeWithCaption(size))) {
            const ImVec2 framePos = ImGui::GetItemRectMin();
            const ImVec2 frameSize = ImGui::GetItemRectSize();
            const char* unitX = gui::displayUnitName(units.x);
            const char* unitY = gui::displayUnitName(units.y);
            ImPlot::SetupAxes(std::format("X ({})", unitX).c_str(),
                              std::format("Sag ({})", unitY).c_str(),
                              axisFlagsForGrid(showGrid), axisFlagsForGrid(showGrid));
            ImPlot::SetupLegend(ImPlotLocation_NorthEast, ImPlotLegendFlags_Outside);
            ImPlot::PlotLine(tr("Surface"), x_scaled.data(), y_scaled.data(), x_scaled.size(),
                             buildLineSpec(lineWeight, markerSize));
            ImPlot::EndPlot();

            // Caption under the X axis names the chart; the export crop covers
            // the whole card (plot frame + caption strip).
            ImVec2 capturePos, captureSize;
            ImGuiUtils::DrawPlotCaption(caption, framePos, frameSize, capturePos, captureSize);
            ImGuiUtils::SetPlotFrameSize(captureSize);
            if (plotRequest == ImGuiUtils::kPlotRequestSaveImage) {
                plot_export::requestSave(m_logger, "sag", surface, ImGui::GetWindowDrawList(),
                                         capturePos, captureSize,
                                         ImGuiUtils::PlotExportResolution());
            }
            if (plotRequest == ImGuiUtils::kPlotRequestCopyImage) {
                plot_export::requestCopyToClipboard(m_logger, ImGui::GetWindowDrawList(),
                                                    capturePos, captureSize,
                                                    ImGuiUtils::PlotExportResolution());
            }
        }
        ImGui::PopStyleColor();
        ImPlot::PopStyleColor();
    }

    void SurfaceProfileService::renderProfileComparisonPlot(const char* plotLabel, const char* caption,
                                                            const app::models::SurfaceData& nominal,
                                                            const app::models::SurfaceData& toleranced,
                                                            const app::services::AxisUnits& units, const ImVec2& size) {
        auto [x_nom, y_nom] = app::services::extractSagCoordinates(nominal);
        auto [x_tol, y_tol] = app::services::extractSagCoordinates(toleranced);
        const bool showGrid = m_settingsManager ? m_settingsManager->showGridByDefault() : true;
        const float lineWeight = m_settingsManager ? m_settingsManager->plotLineWeight() : 1.0f;
        const float markerSize = m_settingsManager ? m_settingsManager->plotMarkerSize() : 4.0f;

        double scaleX = gui::unitScaleFactor(units.x);
        double scaleY = gui::unitScaleFactor(units.y);

        std::vector<double> x_nom_s(x_nom.size()), y_nom_s(y_nom.size());
        std::vector<double> x_tol_s(x_tol.size()), y_tol_s(y_tol.size());
        for (size_t i = 0; i < x_nom.size(); ++i) {
            x_nom_s[i] = x_nom[i] * scaleX;
            y_nom_s[i] = y_nom[i] * scaleY;
        }
        for (size_t i = 0; i < x_tol.size(); ++i) {
            x_tol_s[i] = x_tol[i] * scaleX;
            y_tol_s[i] = y_tol[i] * scaleY;
        }

        const int plotRequest = ImGuiUtils::ConsumePlotRequest();
        if (plotRequest == ImGuiUtils::kPlotRequestReset) {
            ImPlot::SetNextAxesToFit();
        }
        if (plotRequest == ImGuiUtils::kPlotRequestCopy) {
            std::string csv = labelledSeriesCsv("Nominal", x_nom_s, y_nom_s)
                            + labelledSeriesCsv("Toleranced", x_tol_s, y_tol_s);
            ImGui::SetClipboardText(csv.c_str());
            notify::copied(tr("profile comparison data (CSV)"));
        }

        ImGuiUtils::DrawPlotCard(ImGui::GetCursorScreenPos(), ImGuiUtils::PlotTotalSize(size));
        ImPlot::PushStyleColor(ImPlotCol_FrameBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
        if (ImPlot::BeginPlot(plotLabel, ImGuiUtils::PlotSizeWithCaption(size))) {
            const ImVec2 framePos = ImGui::GetItemRectMin();
            const ImVec2 frameSize = ImGui::GetItemRectSize();
            const char* unitX = gui::displayUnitName(units.x);
            const char* unitY = gui::displayUnitName(units.y);
            ImPlot::SetupAxes(std::format("X ({})", unitX).c_str(),
                              std::format("Sag ({})", unitY).c_str(),
                              axisFlagsForGrid(showGrid), axisFlagsForGrid(showGrid));
            ImPlot::SetupLegend(ImPlotLocation_NorthEast, ImPlotLegendFlags_Outside);
            ImPlot::PlotLine(tr("Nominal"), x_nom_s.data(), y_nom_s.data(), x_nom_s.size(),
                             buildLineSpec(lineWeight, markerSize));
            ImPlot::PlotLine(tr("Toleranced"), x_tol_s.data(), y_tol_s.data(), x_tol_s.size(),
                             buildLineSpec(lineWeight, markerSize));
            ImPlot::EndPlot();

            ImVec2 capturePos, captureSize;
            ImGuiUtils::DrawPlotCaption(caption, framePos, frameSize, capturePos, captureSize);
            ImGuiUtils::SetPlotFrameSize(captureSize);
            if (plotRequest == ImGuiUtils::kPlotRequestSaveImage) {
                plot_export::requestSave(m_logger, "compare", nominal, ImGui::GetWindowDrawList(),
                                         capturePos, captureSize,
                                         ImGuiUtils::PlotExportResolution());
            }
            if (plotRequest == ImGuiUtils::kPlotRequestCopyImage) {
                plot_export::requestCopyToClipboard(m_logger, ImGui::GetWindowDrawList(),
                                                    capturePos, captureSize,
                                                    ImGuiUtils::PlotExportResolution());
            }
        }
        ImGui::PopStyleColor();
        ImPlot::PopStyleColor();
    }

    void SurfaceProfileService::renderProfileDeviationPlot(const char* plotLabel, const char* caption,
                                                           const app::models::SurfaceData& nominal,
                                                           const app::models::SurfaceData& toleranced,
                                                           const app::services::AxisUnits& units, const ImVec2& size) {
        auto [x_nom, y_nom] = app::services::extractSagCoordinates(nominal);
        auto [x_tol, y_tol] = app::services::extractSagCoordinates(toleranced);

        if (x_nom.size() != x_tol.size()) return;

        std::vector<double> y_dev;
        y_dev.reserve(x_nom.size());
        for (size_t i = 0; i < x_nom.size(); ++i)
            y_dev.push_back(y_tol[i] - y_nom[i]);

        const bool showGrid = m_settingsManager ? m_settingsManager->showGridByDefault() : true;
        const float lineWeight = m_settingsManager ? m_settingsManager->plotLineWeight() : 1.0f;
        const float markerSize = m_settingsManager ? m_settingsManager->plotMarkerSize() : 4.0f;

        double scaleX = gui::unitScaleFactor(units.x);
        double scaleY = gui::unitScaleFactor(units.y);

        std::vector<double> x_s(x_nom.size()), y_s(y_dev.size());
        for (size_t i = 0; i < x_nom.size(); ++i) {
            x_s[i] = x_nom[i] * scaleX;
            y_s[i] = y_dev[i] * scaleY;
        }

        const int plotRequest = ImGuiUtils::ConsumePlotRequest();
        if (plotRequest == ImGuiUtils::kPlotRequestReset) {
            ImPlot::SetNextAxesToFit();
        }
        if (plotRequest == ImGuiUtils::kPlotRequestCopy) {
            ImGui::SetClipboardText(labelledSeriesCsv("Deviation", x_s, y_s).c_str());
            notify::copied(tr("deviation data (CSV)"));
        }

        ImGuiUtils::DrawPlotCard(ImGui::GetCursorScreenPos(), ImGuiUtils::PlotTotalSize(size));
        ImPlot::PushStyleColor(ImPlotCol_FrameBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
        if (ImPlot::BeginPlot(plotLabel, ImGuiUtils::PlotSizeWithCaption(size))) {
            const ImVec2 framePos = ImGui::GetItemRectMin();
            const ImVec2 frameSize = ImGui::GetItemRectSize();
            const char* unitX = gui::displayUnitName(units.x);
            const char* unitY = gui::displayUnitName(units.y);
            ImPlot::SetupAxes(std::format("X ({})", unitX).c_str(),
                              std::format("ΔSag ({})", unitY).c_str(),
                              axisFlagsForGrid(showGrid), axisFlagsForGrid(showGrid));
            ImPlot::SetupLegend(ImPlotLocation_NorthEast, ImPlotLegendFlags_Outside);
            ImPlot::PlotLine(tr("Deviation"), x_s.data(), y_s.data(), x_s.size(),
                             buildLineSpec(lineWeight, markerSize));
            ImPlot::EndPlot();

            ImVec2 capturePos, captureSize;
            ImGuiUtils::DrawPlotCaption(caption, framePos, frameSize, capturePos, captureSize);
            ImGuiUtils::SetPlotFrameSize(captureSize);
            if (plotRequest == ImGuiUtils::kPlotRequestSaveImage) {
                plot_export::requestSave(m_logger, "dev", nominal, ImGui::GetWindowDrawList(),
                                         capturePos, captureSize,
                                         ImGuiUtils::PlotExportResolution());
            }
            if (plotRequest == ImGuiUtils::kPlotRequestCopyImage) {
                plot_export::requestCopyToClipboard(m_logger, ImGui::GetWindowDrawList(),
                                                    capturePos, captureSize,
                                                    ImGuiUtils::PlotExportResolution());
            }
        }
        ImGui::PopStyleColor();
        ImPlot::PopStyleColor();
    }
}
