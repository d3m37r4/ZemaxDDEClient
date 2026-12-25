#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>
#include "imgui.h"
#include "imgui_internal.h"
#include "gui/theme_manager.h"
#include "gui/notifications.h"
#include "i18n/translator.h"
#include "assets/icons/fa/IconsFontAwesome6.h"

namespace ImGuiUtils {
    /// Vertical spacer proportional to current font size.
    /// @param multiplier  Fraction of FontSize (e.g. 0.5f = half line, 1.0f = one line)
    inline void SpacingY(float multiplier = 1.0f) {
        ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * multiplier));
    }

    /// Horizontal spacer proportional to current font size.
    /// @param multiplier  Fraction of FontSize
    inline void SpacingX(float multiplier = 1.0f) {
        ImGui::Dummy(ImVec2(ImGui::GetFontSize() * multiplier, 0.0f));
    }

    /// Separator with vertical padding proportional to font size.
    /// @param topMultiplier    Vertical spacing before separator (× FontSize)
    /// @param bottomMultiplier Vertical spacing after separator (× FontSize)
    inline void SpacedSeparator(float topMultiplier = 0.5f, float bottomMultiplier = 0.5f) {
        SpacingY(topMultiplier);
        ImGui::Separator();
        SpacingY(bottomMultiplier);
    }

    /// Shows a (?)-mark with a tooltip on hover. The tip wraps at ~30 em so
    /// long explanations read as a short paragraph instead of one wide line.
    inline void HelpMarker(const char* desc, float wrapEm = 30.0f) {
        ImGui::TextDisabled("%s", ICON_FA_CIRCLE_QUESTION);
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * wrapEm);
            ImGui::TextUnformatted(desc);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }

    /// One-shot plot request slot (window state storage; key via ImHashStr so
    /// it matches the scope the toolbar menu writes from and the plot consumer
    /// reads at window scope - GetID() would hash into two different IDs).
    /// kPlotRequestReset (1) -> refit the axes on the click frame;
    /// kPlotRequestCopy (2) -> copy the plot series to the clipboard as CSV;
    /// kPlotRequestSaveImage (3) -> open a save dialog for the plot frame;
    /// kPlotRequestCopyImage (4) -> copy the rendered plot image to the clipboard.
    inline constexpr int kPlotRequestReset = 1;
    inline constexpr int kPlotRequestCopy = 2;
    inline constexpr int kPlotRequestSaveImage = 3;
    inline constexpr int kPlotRequestCopyImage = 4;

    inline ImGuiID PlotRequestFlagId() {
        return ImHashStr("PlotRequest");
    }

    /// Storage of the current window, which owns every plot-toolbar key. A
    /// menu is a popup window with its own ImGuiStorage, so callers inside
    /// BeginMenu must capture this pointer BEFORE the menu opens.
    inline ImGuiStorage* PlotStorage() {
        return &ImGui::GetCurrentWindow()->StateStorage;
    }

    /// Explicit host storage matters inside an overflow popup menu: the
    /// current window there is the popup, not the plot window.
    inline void SetPlotRequest(int value, ImGuiStorage* storage = nullptr) {
        (storage ? storage : PlotStorage())->SetInt(PlotRequestFlagId(), value);
    }

    inline int ConsumePlotRequest() {
        ImGuiStorage* storage = PlotStorage();
        const ImGuiID flagId = PlotRequestFlagId();
        const int value = storage->GetInt(flagId, 0);
        storage->SetInt(flagId, 0);
        return value;
    }

    /// Height reserved under a plot for its caption line (text line plus
    /// symmetric top/bottom air inside the plot card).
    inline float PlotCaptionHeight() {
        return ImGui::GetTextLineHeight() + ImGui::GetStyle().ItemSpacing.y * 2.0f;
    }

    /// Total size the plot card (plot widget + caption strip) would occupy,
    /// resolving negative "fill the available area" components like ImGui does.
    inline ImVec2 PlotTotalSize(const ImVec2& size) {
        ImVec2 out = size;
        if (out.x < 0.0f || out.y < 0.0f) {
            const ImVec2 avail = ImGui::GetContentRegionAvail();
            if (out.x < 0.0f) out.x = std::max(4.0f, avail.x + out.x);
            if (out.y < 0.0f) out.y = std::max(4.0f, avail.y + out.y);
        }
        return out;
    }

    /// Shrinks the requested plot height so the caption below the X axis stays
    /// inside the same card and in the export crop.
    inline ImVec2 PlotSizeWithCaption(const ImVec2& size) {
        ImVec2 out = PlotTotalSize(size);
        out.y = std::max(1.0f, out.y - PlotCaptionHeight());
        return out;
    }

    /// Draws the shared card background (matching the plot frame colors) that
    /// covers both the plot and the caption strip, so the caption does not sit
    /// on a contrasting window-background band.
    inline void DrawPlotCard(const ImVec2& pos, const ImVec2& size) {
        const ImVec2 max(pos.x + size.x, pos.y + size.y);
        ImGui::GetWindowDrawList()->AddRectFilled(
            pos, max, ImGui::GetColorU32(ImGuiCol_FrameBg), ImGui::GetStyle().FrameRounding);
        const float borderSize = ImGui::GetStyle().FrameBorderSize;
        if (borderSize > 0.0f) {
            ImGui::GetWindowDrawList()->AddRect(
                pos, max, ImGui::GetColorU32(ImGuiCol_Border),
                ImGui::GetStyle().FrameRounding, ImDrawFlags_None, borderSize);
        }
    }

    /// Draws the plot caption centered below the plot frame (same card) and
    /// returns the full card rect used by the plot image export.
    inline void DrawPlotCaption(const char* caption, const ImVec2& framePos, const ImVec2& frameSize,
                                ImVec2& outPos, ImVec2& outSize) {
        outPos = framePos;
        outSize = ImVec2(frameSize.x, frameSize.y + PlotCaptionHeight());
        if (!caption || !*caption) return;
        const float textWidth = ImGui::CalcTextSize(caption).x;
        const ImVec2 textPos(framePos.x + std::max(0.0f, (frameSize.x - textWidth) * 0.5f),
                             framePos.y + frameSize.y + ImGui::GetStyle().ItemSpacing.y);
        ImGui::GetWindowDrawList()->AddText(textPos, ImGui::GetColorU32(ImGuiCol_Text), caption);
    }

    /// Menu-bar item "Reset Zoom" for the detached-plot toolbar; records a
    /// one-shot fit request for the current window. The toolbar and the
    /// detached plot render into one ImGui window even though they belong to
    /// different service classes, so the window state storage carries the
    /// request without flag plumbing. The same-frame consumer applies the
    /// result to the first plot the window creates (ImPlot::SetNextAxesToFit
    /// before 2D BeginPlot, Always-cond Setup calls inside 3D BeginPlot).
    inline std::string ResetZoomMenuLabel() {
        return std::string{ICON_FA_EXPAND " "} + i18n::tr("Reset Zoom");
    }

    inline std::string CopyDataMenuLabel() {
        return std::string{ICON_FA_COPY " "} + i18n::tr("Copy Data");
    }

    inline std::string SaveImageMenuLabel() {
        return std::string{ICON_FA_IMAGE " "} + i18n::tr("Save Image");
    }

    inline std::string CopyImageMenuLabel() {
        return std::string{ICON_FA_CLIPBOARD " "} + i18n::tr("Copy Image");
    }

    inline void ResetZoomMenuItem(ImGuiStorage* storage = nullptr) {
        if (ImGui::MenuItem(ResetZoomMenuLabel().c_str())) {
            SetPlotRequest(kPlotRequestReset, storage);
        }
    }

    inline void CopyDataMenuItem(ImGuiStorage* storage = nullptr) {
        if (ImGui::MenuItem(CopyDataMenuLabel().c_str())) {
            SetPlotRequest(kPlotRequestCopy, storage);
        }
    }

    inline void CopyImageMenuItem(ImGuiStorage* storage = nullptr) {
        if (ImGui::MenuItem(CopyImageMenuLabel().c_str())) {
            SetPlotRequest(kPlotRequestCopyImage, storage);
        }
    }

    /// Storage keys are hashed rather than taken from GetID(): the toolbar
    /// writes from inside BeginMenuBar/BeginMenu (which push their own IDs)
    /// while the plot consumer reads at window scope. The frame size mirrors
    /// the last rendered plot so the resolution fields of the Save Image menu
    /// can default to "1x" (as on screen).
    inline ImGuiID PlotStorageKey(const char* key) {
        return ImHashStr(key);
    }

    inline void SetPlotFrameSize(const ImVec2& size) {
        ImGuiStorage* storage = PlotStorage();
        storage->SetFloat(PlotStorageKey("PlotFrameWidth"), size.x);
        storage->SetFloat(PlotStorageKey("PlotFrameHeight"), size.y);
    }

    /// Effective export resolution: the values the user set in the Save Image
    /// menu, falling back to the on-screen plot size and then to 1280x720.
    inline ImVec2 PlotExportResolution() {
        ImGuiStorage* storage = PlotStorage();
        int width = storage->GetInt(PlotStorageKey("PlotExportWidth"), 0);
        int height = storage->GetInt(PlotStorageKey("PlotExportHeight"), 0);
        if (width <= 0) width = static_cast<int>(storage->GetFloat(PlotStorageKey("PlotFrameWidth"), 0.0f));
        if (height <= 0) height = static_cast<int>(storage->GetFloat(PlotStorageKey("PlotFrameHeight"), 0.0f));
        if (width <= 0) width = 1280;
        if (height <= 0) height = 720;
        return ImVec2(static_cast<float>(width), static_cast<float>(height));
    }

    /// Menu "Save Image" for the detached-plot toolbar: export resolution only
    /// (the file format is picked in the native save dialog). Width/height
    /// default to the plot size; "Lock aspect" keeps the on-screen ratio.
    ///
    /// Every key targets the HOST window's storage, captured before the menu
    /// opens: a menu/popup has its own ImGuiStorage, so a lookup inside it
    /// would never reach the plot consumer. The overflow toolbar passes the
    /// host storage explicitly.
    inline void SaveImageMenu(ImGuiStorage* targetStorage = nullptr) {
        ImGuiStorage* storage = targetStorage ? targetStorage : PlotStorage();
        const float frameWidth = storage->GetFloat(PlotStorageKey("PlotFrameWidth"), 0.0f);
        const float frameHeight = storage->GetFloat(PlotStorageKey("PlotFrameHeight"), 0.0f);
        const int fallbackWidth = frameWidth > 0.0f ? static_cast<int>(frameWidth) : 1280;
        const int fallbackHeight = frameHeight > 0.0f ? static_cast<int>(frameHeight) : 720;

        const std::string menuLabel = SaveImageMenuLabel();
        if (!ImGui::BeginMenu(menuLabel.c_str())) return;

        int width = storage->GetInt(PlotStorageKey("PlotExportWidth"), fallbackWidth);
        int height = storage->GetInt(PlotStorageKey("PlotExportHeight"), fallbackHeight);
        bool lockAspect = storage->GetBool(PlotStorageKey("PlotExportLockAspect"), true);

        // Step buttons are hidden (0,0) so the digits get the full field width
        // and any value can be typed directly; the width fits four digits
        // (the clamp ceiling is 8192).
        const ImGuiStyle& style = ImGui::GetStyle();
        const float fieldWidth = ImGui::CalcTextSize("8192").x + style.FramePadding.x * 2.0f +
                                 style.ItemInnerSpacing.x;
        ImGui::TextUnformatted(i18n::tr("Resolution"));
        ImGui::SetNextItemWidth(fieldWidth);
        const bool widthEdited = ImGui::InputInt("##ExportWidth", &width, 0, 0);
        ImGui::SameLine();
        ImGui::TextUnformatted("x");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(fieldWidth);
        const bool heightEdited = ImGui::InputInt("##ExportHeight", &height, 0, 0);
        ImGui::SameLine();
        ImGui::TextUnformatted("px");

        width = std::clamp(width, 16, 8192);
        height = std::clamp(height, 16, 8192);
        if (lockAspect && frameWidth > 0.0f && frameHeight > 0.0f) {
            if (widthEdited) {
                height = std::clamp(static_cast<int>(std::lround(
                    static_cast<double>(width) * frameHeight / frameWidth)), 16, 8192);
            } else if (heightEdited) {
                width = std::clamp(static_cast<int>(std::lround(
                    static_cast<double>(height) * frameWidth / frameHeight)), 16, 8192);
            }
        }
        ImGui::Checkbox(i18n::tr("Lock aspect"), &lockAspect);

        storage->SetInt(PlotStorageKey("PlotExportWidth"), width);
        storage->SetInt(PlotStorageKey("PlotExportHeight"), height);
        storage->SetBool(PlotStorageKey("PlotExportLockAspect"), lockAspect);

        if (ImGui::Selectable(i18n::tr("Reset to plot size"), false,
                              ImGuiSelectableFlags_DontClosePopups)) {
            storage->SetInt(PlotStorageKey("PlotExportWidth"), fallbackWidth);
            storage->SetInt(PlotStorageKey("PlotExportHeight"), fallbackHeight);
        }

        ImGui::Separator();
        if (ImGui::MenuItem(i18n::tr("Save image as..."))) {
            storage->SetInt(PlotRequestFlagId(), kPlotRequestSaveImage);
        }
        ImGui::EndMenu();
    }

    /// Centers the next window in the viewport (call every frame; takes effect
    /// on appearing). A viewport resize (maximize/restore, monitor change)
    /// while the window is already open forces an immediate recenter in that
    /// frame: Appearing-only centering leaves an open dialog stranded.
    ///
    /// The resize detection is resolved once per frame: this helper is called
    /// several times in a frame (one per popup), and the first caller would
    /// otherwise refresh the cache leaving nothing for the actually-open
    /// dialog rendered later in the same frame.
    inline void CenterNextWindow() {
        static int lastDetectionFrame = -1;
        static ImVec2 lastViewportSize(-1.0f, -1.0f);
        static bool viewportResizedThisFrame = false;
        const int frame = ImGui::GetFrameCount();
        if (frame != lastDetectionFrame) {
            const ImVec2 viewportSize = ImGui::GetMainViewport()->Size;
            viewportResizedThisFrame = lastViewportSize.x != viewportSize.x ||
                                       lastViewportSize.y != viewportSize.y;
            lastViewportSize = viewportSize;
            lastDetectionFrame = frame;
        }

        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(),
            viewportResizedThisFrame ? ImGuiCond_Always : ImGuiCond_Appearing,
            ImVec2(0.5f, 0.5f));
    }

    /// Keeps a floating window fully inside its viewport: after a main window
    /// shrink (or a stale ini position), an undocked window keeps its absolute
    /// position and may end up out of sight. Docked windows live inside a
    /// dock node and are always visible - never move those. Call right after
    /// Begin() returned true. The clamp region is the window's OWN viewport,
    /// which under multi-viewport is the bounds of its platform (OS) window
    /// and otherwise the main viewport - one formula covers both. Windows
    /// with a forced chrome rect (maximized floating panels) pass skip=true:
    /// their geometry is managed by window_chrome and spans exactly.
    inline void ClampWindowToViewport(bool skip = false) {
        if (skip || ImGui::IsWindowDocked()) return;
        const ImVec2 vpPos = ImGui::GetWindowViewport()->Pos;
        const ImVec2 vpSize = ImGui::GetWindowViewport()->Size;
        const ImVec2 size = ImGui::GetWindowSize();
        const ImVec2 pos = ImGui::GetWindowPos();
        // Fully-inside clamp; a window wider/taller than the viewport anchors
        // to the corresponding edge.
        ImVec2 target = pos;
        target.x = (size.x >= vpSize.x) ? vpPos.x
            : std::min(std::max(pos.x, vpPos.x), vpPos.x + vpSize.x - size.x);
        target.y = (size.y >= vpSize.y) ? vpPos.y
            : std::min(std::max(pos.y, vpPos.y), vpPos.y + vpSize.y - size.y);
        ImGui::SetWindowPos(target, ImGuiCond_Always);
    }

    /// Begin a two-column property grid (label | value).
    /// Rows are collected so PropertyGridRow can recognise its index and the
    /// grid owner; both are needed for the selectable value cell.
    namespace detail {
        struct PropertyGridFrame {
            ImGuiID id;
            int nextRow = 0;
            bool active = false;
        };

        inline std::vector<PropertyGridFrame>& propertyGridStack() {
            static std::vector<PropertyGridFrame> stack;
            return stack;
        }

        inline ImGuiID propertyGridSelectionId() { return ImHashStr("PropertyGridSelection"); }
    }

    inline void BeginPropertyGrid(const char* id, float labelWidth) {
        const ImGuiID gridId = ImGui::GetID(id);
        // BeginTable() returns false when the hosting window is clipped away
        // (SkipItems) and opens no table scope; a Table* call below would then
        // dereference a null g.CurrentTable and crash (seen when the Find MaxPV
        // block scrolled the grid out of view). The frame carries the flag so
        // rows and EndPropertyGrid() stay in sync with the table scope.
        const bool active = ImGui::BeginTable(id, 2);
        if (active) {
            ImGui::TableSetupColumn("##L", ImGuiTableColumnFlags_WidthFixed, labelWidth);
            ImGui::TableSetupColumn("##V", ImGuiTableColumnFlags_WidthStretch);
        }
        detail::propertyGridStack().push_back({gridId, 0, active});
    }

    inline void EndPropertyGrid() {
        auto& stack = detail::propertyGridStack();
        if (stack.empty()) return;
        // EndTable() is legal only when BeginTable() returned true.
        if (stack.back().active) {
            ImGui::EndTable();
        }
        stack.pop_back();
    }

    /// Two-column row whose value cell is selectable: a click selects it,
    /// double-click or Ctrl+C (while selected) copies the visible value.
    /// The value text is drawn over an empty Selectable so the highlight spans
    /// the whole cell, matching the rest of the UI.
    /// An optional tooltip adds a (?) help marker after the label.
    inline void PropertyGridRow(const char* label, const char* value, const char* tooltip = nullptr) {
        auto& stack = detail::propertyGridStack();
        // No active table scope (clipped window): skip the row entirely —
        // TableNextRow() would crash on the missing table, see BeginPropertyGrid.
        if (stack.empty() || !stack.back().active) return;
        const ImGuiID gridId = stack.back().id;
        const int rowIndex = stack.back().nextRow++;

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(label);
        if (tooltip != nullptr && *tooltip) {
            ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
            HelpMarker(tooltip);
        }
        ImGui::TableSetColumnIndex(1);

        const char* text = value ? value : "";
        ImGuiStorage* storage = ImGui::GetStateStorage();
        const ImGuiID selectionId = detail::propertyGridSelectionId();
        const bool selected = gridId != 0 &&
            storage->GetInt(selectionId, -1) == static_cast<int>(gridId) &&
            storage->GetInt(selectionId + 1, -1) == rowIndex;

        ImGui::PushID(rowIndex);
        const float textWidth = ImGui::CalcTextSize(text).x;
        const float padX = ImGui::GetStyle().FramePadding.x;
        const float cellWidth = ImGui::GetContentRegionAvail().x;
        if (ImGui::Selectable("##value", selected, ImGuiSelectableFlags_AllowDoubleClick,
                              ImVec2(textWidth + padX * 2.0f, 0.0f))) {
            storage->SetInt(selectionId, static_cast<int>(gridId));
            storage->SetInt(selectionId + 1, rowIndex);
        }
        const ImVec2 cellMin = ImGui::GetItemRectMin();
        const ImVec2 cellMax = ImGui::GetItemRectMax();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const float textHeight = ImGui::GetTextLineHeight();
        const ImVec2 textPos(cellMin.x + padX,
                             cellMin.y + (cellMax.y - cellMin.y - textHeight) * 0.5f);
        drawList->PushClipRect(cellMin, cellMax, true);
        drawList->AddText(textPos, ImGui::GetColorU32(ImGuiCol_Text), text);
        drawList->PopClipRect();

        const bool hovered = ImGui::IsItemHovered();
        const bool clipped = textWidth > cellWidth - padX * 2.0f;
        if (hovered && clipped) {
            ImGui::SetTooltip("%s", text);
        }
        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && *text) {
            ImGui::SetClipboardText(text);
            gui::notify::copied(label);
        }
        if (selected && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
            ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C) && *text) {
            ImGui::SetClipboardText(text);
            gui::notify::copied(label);
        }
        ImGui::PopID();
    }

    /// Two-column row whose value cell hosts a custom widget (for example a
    /// combo box) instead of selectable text. An optional tooltip adds a (?)
    /// help marker after the label.
    template <typename DrawWidget>
    inline void PropertyGridControlRow(const char* label, const char* tooltip, DrawWidget&& drawWidget) {
        auto& stack = detail::propertyGridStack();
        if (stack.empty() || !stack.back().active) return;
        const int rowIndex = stack.back().nextRow++;

        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(label);
        if (tooltip != nullptr && *tooltip) {
            ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
            HelpMarker(tooltip);
        }
        ImGui::TableSetColumnIndex(1);
        ImGui::PushID(rowIndex);
        drawWidget();
        ImGui::PopID();
    }

    /// Width of the title-bar chrome strip (menu, minimize, maximize and
    /// close squares with pitch), computed from the live style - used as a
    /// floor so any theme/DPI keeps the text clear of the buttons
    /// (DESIGN.md rules).
    inline float ChromeTitleBarStripWidth() {
        const ImGuiStyle& s = ImGui::GetStyle();
        const float b = ImGui::GetFontSize();
        return s.FramePadding.x * 2.0f     // edge pads
            + 4.0f * b                     // menu, −, □, ✕ squares
            + 3.0f * s.ItemInnerSpacing.x; // button pitch
    }

    /// Applies DPI-aware min-size constraints to the next window.
    inline void SetDpiScaledWindowConstraints(float minWidth, float minHeight) {
        float dpiScale = ImGui::GetWindowDpiScale();
        ImGui::SetNextWindowSizeConstraints(
            ImVec2(minWidth * dpiScale, minHeight * dpiScale),
            ImVec2(FLT_MAX, FLT_MAX)
        );
    }

    /// Min-size constraint for chrome windows:
    /// width = max(per-window content constant, title-bar strip).
    inline void SetChromeWindowConstraints(float minWidth, float minHeight) {
        SetDpiScaledWindowConstraints(
            std::max(minWidth, ChromeTitleBarStripWidth()), minHeight);
    }

    /// Sets DPI-scaled window size for the next window.
    inline void SetDpiScaledWindowSize(const ImVec2& size, ImGuiCond cond = ImGuiCond_Once) {
        float dpi = ImGui::GetWindowDpiScale();
        ImGui::SetNextWindowSize(ImVec2(size.x * dpi, size.y * dpi), cond);
    }

    /// Scales a value by the current window DPI factor.
    inline float DpiScale(float value) {
        return value * ImGui::GetWindowDpiScale();
    }

    /// Scales an ImVec2 (e.g. a size or position) by the current window DPI factor.
    inline ImVec2 DpiScaleVec2(const ImVec2& value) {
        return ImVec2(value.x * ImGui::GetWindowDpiScale(),
                      value.y * ImGui::GetWindowDpiScale());
    }

    /// Low-level 270-degree arc spinner: draws a background ring plus a rotating
    /// arc at an absolute position (no layout). Shared by BusyArc and SpinnerButton.
    /// @param speed  Revolutions scaled by time (6.0 matches the approved look).
    inline void DrawBusyArc(const ImVec2& center, float radius, const ImVec4& color,
                            float speed = 6.0f) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        // The stroke scales with the radius, so that the small spinner in a
        // button and the large one in the status bar carry the same weight.
        // The radius is already in device pixels.
        const float thickness = std::clamp(radius * 0.22f, 1.5f, 3.0f);
        dl->AddCircle(center, radius,
            ImGui::GetColorU32(ImVec4(color.x, color.y, color.z, color.w * 0.5f)), 32, thickness);
        const float a0 = static_cast<float>(ImGui::GetTime()) * speed;
        dl->PathArcTo(center, radius, a0, a0 + 1.5f * std::numbers::pi_v<float>, 32);
        // StrokeInside puts the arc on the same circle as the background ring:
        // paths stroke on the path center by default, closed shapes inside.
        dl->PathStroke(ImGui::GetColorU32(color), thickness, ImDrawFlags_StrokeInside);
    }

    /// Disabled button with animated spinner arc (3/4 circle) inside.
    /// Shows a spinning indicator when @p isActive=true, otherwise a normal Button.
    /// @return true only when clicked in non-active state.
    inline bool SpinnerButton(const char* label, bool isActive,
                              const ImVec2& size = ImVec2(0, 0)) {
        if (!isActive)
            return ImGui::Button(label, size);

        ImGuiStyle& style = ImGui::GetStyle();
        ImVec2 textSize = ImGui::CalcTextSize(label);

        float spinnerRadius = (textSize.y + style.FramePadding.y * 2.0f) * 0.3f;
        float spinnerDiameter = spinnerRadius * 2.0f;
        float spacing = style.ItemSpacing.x;

        ImVec2 btnSize = size;
        if (btnSize.x == 0.0f) {
            btnSize.x = textSize.x + spinnerDiameter + spacing + style.FramePadding.x * 2.0f;
            btnSize.y = textSize.y + style.FramePadding.y * 2.0f;
        }

        ImGui::PushID(label);
        ImGui::InvisibleButton("##spinner", btnSize);
        ImGui::PopID();

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2& pos = ImGui::GetItemRectMin();

        float disabledAlpha = style.DisabledAlpha;
        const ImVec2 btnMax(pos.x + btnSize.x, pos.y + btnSize.y);
        // A disabled button is drawn by hand, so it needs a fill of its own:
        // the light theme's button fill is white and would dissolve into the
        // panel. The inactive tab tone is the muted neutral of both themes.
        dl->AddRectFilled(pos, btnMax,
                          ImGui::GetColorU32(ImGuiCol_Tab),
                          style.FrameRounding);
        // The frame the theme puts on its widgets: without it the button has
        // no edge at all.
        if (style.FrameBorderSize > 0.0f) {
            dl->AddRect(pos, btnMax, ImGui::GetColorU32(ImGuiCol_Border),
                        style.FrameRounding, style.FrameBorderSize);
        }

        ImVec4 spinCol = ImGui::GetStyleColorVec4(ImGuiCol_Text);
        spinCol.w *= disabledAlpha;
        DrawBusyArc(ImVec2(pos.x + style.FramePadding.x + spinnerRadius,
                           pos.y + btnSize.y * 0.5f),
                    spinnerRadius, spinCol);

        ImVec2 textPos(pos.x + style.FramePadding.x + spinnerDiameter + spacing,
                       pos.y + (btnSize.y - textSize.y) * 0.5f);
        dl->AddText(textPos, ImGui::GetColorU32(ImGuiCol_Text, disabledAlpha), label);

        return false;
    }

    /// Horizontal splitter that resizes left/right panels.
    /// Call between two SameLine() pairs.
    /// @param id       Unique ID (e.g. "##splitter_1")
    /// @param value    Current left-panel width (modified by drag)
    /// @param height   Splitter height
    /// @param width    Splitter bar thickness (default 4.0f)
    /// @param minVal   Minimum value clamp
    /// @param maxVal   Maximum value clamp
    /// @return true if value changed
    inline bool SplitterH(const char* id, float& value, float height,
                           float width = 4.0f, float minVal = 0.0f, float maxVal = FLT_MAX) {
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton(id, ImVec2(width, height));

        if (ImGui::IsItemActive() || ImGui::IsItemHovered())
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);

        bool changed = false;
        if (ImGui::IsItemActive()) {
            value += ImGui::GetIO().MouseDelta.x;
            value = std::clamp(value, minVal, maxVal);
            changed = true;
        }

        ImU32 col;
        // Same token the window resize border uses on hover, so the splitter
        // highlights in the accent color exactly like the popup frame.
        const bool hovered = ImGui::IsItemHovered();
        const bool active = ImGui::IsItemActive();
        if (active)
            col = ImGui::GetColorU32(ImGuiCol_SeparatorActive);
        else if (hovered)
            col = ImGui::GetColorU32(ImGuiCol_SeparatorHovered);
        else
            col = ImGui::GetColorU32(ImGuiCol_Separator);

        // Thin border-like line centered in the grab area: the idle state reads
        // as a divider, hover/active thickens exactly like the window frame
        // (RenderWindowOuterBorders uses max(2, WindowBorderSize)).
        const float borderSize = ImGui::GetStyle().WindowBorderSize;
        const float thickness = (active || hovered) ? std::max(2.0f, borderSize)
                                                    : std::max(1.0f, borderSize);
        const float lineX = sp.x + (width - thickness) * 0.5f;
        ImGui::GetWindowDrawList()->AddRectFilled(
            ImVec2(lineX, sp.y), ImVec2(lineX + thickness, sp.y + height), col);

        return changed;
    }
    /// Disabled hint paragraph that wraps at the current content width.
    inline void HintText(const char* text) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", text);
        ImGui::PopStyleColor();
    }

    /// Section header: a neutral bar ahead of the title, with an optional
    /// wrapped description underneath. Replaces SeparatorText, whose line hung
    /// at the text baseline and read as a cut-off divider. The band is padded
    /// vertically beyond the text line box so descenders stay inside it, and
    /// the title sits on a horizontal neutral gradient fading to transparent.
    /// No explicit spacer follows the title: ItemSpacing plus the padding of the
    /// next widget already separate it, and adding a spacer on top of that read
    /// as a full missing line. The description stays closer to the title than
    /// the content below it because it gets an extra gap of its own.
    inline void SectionHeader(const char* title, const char* description = nullptr) {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float barWidth = DpiScale(3.0f);
        const float barRounding = DpiScale(1.0f);
        const float bandPad = DpiScale(2.0f);

        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float lineHeight = ImGui::GetTextLineHeight();
        const float bandWidth = ImGui::GetContentRegionAvail().x;
        const ImVec2 bandMin(start.x, start.y - bandPad);
        const ImVec2 bandMax(start.x + bandWidth, start.y + lineHeight + bandPad);

        // Neutral in both themes: the muted text tone is already theme-tuned.
        const ImVec4 neutral = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
        const ImU32 tintLeft = ImGui::GetColorU32(ImVec4(neutral.x, neutral.y, neutral.z, 0.18f));
        const ImU32 tintRight = ImGui::GetColorU32(ImVec4(neutral.x, neutral.y, neutral.z, 0.0f));
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilledMultiColor(bandMin, bandMax,
            tintLeft, tintRight, tintRight, tintLeft);

        drawList->AddRectFilled(
            bandMin, ImVec2(bandMin.x + barWidth, bandMax.y),
            ImGui::GetColorU32(ImGuiCol_TextDisabled), barRounding);

        ImGui::SetCursorScreenPos(
            ImVec2(start.x + barWidth + style.ItemInnerSpacing.x, start.y));
        ImGui::TextUnformatted(title);

        if (description) {
            HintText(description);
            SpacingY(0.25f);
        }
    }

    /// Sub-section header inside an existing SectionHeader: a 2 px accent tick
    /// ahead of regular text, no band or gradient. Lighter than SectionHeader
    /// so top-level and nested headings stay distinct.
    inline void SubSectionHeader(const char* title) {
        const ImGuiStyle& style = ImGui::GetStyle();
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float lineHeight = ImGui::GetTextLineHeight();
        const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_TabSelectedOverline);
        const float barWidth = DpiScale(2.0f);
        const float gap = style.ItemInnerSpacing.x;
        ImGui::GetWindowDrawList()->AddRectFilled(start,
            ImVec2(start.x + barWidth, start.y + lineHeight),
            ImGui::GetColorU32(accent), DpiScale(1.0f));
        ImGui::SetCursorScreenPos(ImVec2(start.x + barWidth + gap, start.y));
        ImGui::TextUnformatted(title);
    }

    /// Pushes a danger-tinted FrameBg while the field holds a value that was
    /// clamped/snapped on the last edit. Returns true when pushed — the caller
    /// must call ImGui::PopStyleColor() after the input. Colors come from
    /// SemanticPalette — never hardcode.
    inline bool BeginAdjustedHighlight(bool adjusted, const ImVec4& danger) {
        if (!adjusted) return false;
        ImVec4 tint = danger;
        tint.w = 0.28f;
        ImGui::PushStyleColor(ImGuiCol_FrameBg, tint);
        return true;
    }

    /// Warning hint beside the input row whose value was clamped/snapped.
    /// No-op when @p adjusted is false. Drawn on the same line so the transient
    /// hint never reflows the rows below it. Call after the input row.
    inline void AdjustedHint(bool adjusted, const char* text, const ImVec4& warning) {
        if (!adjusted) return;
        ImGui::SameLine();
        ImGui::TextColored(warning, "%s", text);
    }

    /// 270-degree arc spinner (custom draw, no third-party dependency).
    /// Reserves a full row height (like BusyEqualizer) so the arc centers on
    /// tall neighbours such as combo boxes instead of sticking to the top.
    /// @param diameterPx  Final pixel diameter (already DPI-aware).
    /// @param color       Theme color — never hardcode.
    /// @param rowHeightPx Full row box height; 0 keeps the legacy compact box.
    inline void BusyArc(const char* id, float diameterPx, const ImVec4& color, float rowHeightPx = 0.0f) {
        (void)id;
        const float r = diameterPx * 0.5f;
        const float boxH = rowHeightPx > diameterPx ? rowHeightPx : diameterPx;
        ImGui::Dummy(ImVec2(diameterPx, boxH));
        const ImVec2 mn = ImGui::GetItemRectMin();
        const ImVec2 mx = ImGui::GetItemRectMax();
        DrawBusyArc(ImVec2((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f), r, color);
    }

    /// Rectangular busy indicator: three fading bars strictly inside their
    /// layout box (the vendored FadeBars overpaints neighbouring items, so it
    /// is unsuitable for dense rows). Reserves exactly one text-line height —
    /// the same box Selectable uses — so bars center on the text by construction.
    /// Fits combo items.
    /// @param widthPx   Final pixel width of the whole widget (DPI-aware).
    /// @param heightPx  Final pixel bar-area height (DPI-aware, e.g. text height).
    /// @param color     Theme color — never hardcode.
    inline void BusyEqualizer(float widthPx, float heightPx, const ImVec4& color) {
        const float lineH = ImGui::GetTextLineHeight();
        const float h = std::min(heightPx, lineH);
        ImGui::Dummy(ImVec2(widthPx, lineH));
        const ImVec2 mn = ImGui::GetItemRectMin();
        const ImVec2 mx = ImGui::GetItemRectMax();
        const float yc = (mn.y + mx.y) * 0.5f;
        const float y0 = yc - h * 0.5f;
        const float y1 = yc + h * 0.5f;
        const float t = static_cast<float>(ImGui::GetTime()) * 2.8f;
        const float bw = (mx.x - mn.x) / 3.0f;
        for (int i = 0; i < 3; ++i) {
            const float frac = 0.35f + 0.65f * (0.5f + 0.5f * sinf(t - i * std::numbers::pi_v<float> / 3.0f));
            const float bh = h * frac;
            const float bc = (y0 + y1) * 0.5f;
            ImGui::GetWindowDrawList()->AddRectFilled(
                ImVec2(mn.x + bw * i + 1.0f, bc - bh * 0.5f),
                ImVec2(mn.x + bw * (i + 1) - 1.0f, bc + bh * 0.5f),
                ImGui::GetColorU32(ImVec4(color.x, color.y, color.z,
                    color.w * (0.35f + 0.65f * frac))));
        }
    }

    /// Width of an icon-only CopyButton (for SetNextItemWidth math at call sites).
    inline float CopyButtonWidth() {
        return ImGui::CalcTextSize(ICON_FA_COPY).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    }

    /// Icon-only copy button. Uses the theme's neutral button color (the
    /// "control" step of the surface ladder), so it matches every other
    /// neutral button. One click instead of select + Ctrl+C.
    /// Disabled when text is empty.
    /// @param labelWithId  Visible icon + unique ID, e.g. ICON_FA_COPY "##copy_x".
    /// @return true when clicked.
    inline bool CopyButton(const char* labelWithId, const char* text,
                           const char* tooltip = nullptr) {
        ImGui::BeginDisabled(!text || !*text);
        const bool clicked = ImGui::Button(labelWithId);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", tooltip ? tooltip : i18n::tr("Copy to clipboard"));
        if (clicked && text && *text) {
            ImGui::SetClipboardText(text);
            gui::notify::info(i18n::tr("Copied to clipboard"));
        }
        return clicked;
    }

    /// Pushes the style of a filled (status) button: the fill, its hover and
    /// active shades, the text color, and a border in the fill color.
    ///
    /// The border is what keeps a light theme whose widgets carry a hairline
    /// frame (the input fields) from putting a grey ring around a colored
    /// button.
    inline void PushFilledButton(const ImVec4& fill, const ImVec4& hover,
                                 const ImVec4& active, const ImVec4& text) {
        ImGui::PushStyleColor(ImGuiCol_Button, fill);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, active);
        ImGui::PushStyleColor(ImGuiCol_Border, fill);
        ImGui::PushStyleColor(ImGuiCol_Text, text);
    }

    /// Pops what PushFilledButton() pushed.
    inline void PopFilledButton() {
        ImGui::PopStyleColor(5);
    }

    /// True while a value clamped at @p clampedAt (ImGui::GetTime()) should keep
    /// its "adjusted" flash. Self-expiring — no flag to clear, no stale states.
    inline bool AdjustedFlashActive(double clampedAt, float windowSec = 3.0f) {
        if (clampedAt <= 0.0) return false;
        return (ImGui::GetTime() - clampedAt) < static_cast<double>(windowSec);
    }

    /// BeginPopupModal with a taller title bar (extraPadY added to FramePadding.y).
    /// PopStyleVar is called immediately after BeginPopupModal so content is unaffected.
    inline bool BeginPopupModalEx(const char* name, bool* p_open = nullptr,
        ImGuiWindowFlags flags = 0, float extraPadY = 4.0f)
    {
        ImVec2 pad = ImGui::GetStyle().FramePadding;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(pad.x, pad.y + extraPadY));
        bool open = ImGui::BeginPopupModal(name, p_open, flags);
        ImGui::PopStyleVar();
        return open;
    }

} // namespace ImGuiUtils
