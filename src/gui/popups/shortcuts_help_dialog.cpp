#include "gui/popups/shortcuts_help_dialog.h"

#include <algorithm>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "gui/constants.h"
#include "gui/imgui_utils.h"
#include "gui/shortcuts.h"
#include "i18n/translator.h"
#include "lib/imgui/imgui.h"

using i18n::tr;

namespace gui {
    void ShortcutsHelpDialog::open() noexcept {
        m_open = true;
    }

    void ShortcutsHelpDialog::close() noexcept {
        m_open = false;
    }

    void ShortcutsHelpDialog::render() {
        // The popup name doubles as its title: tr() at every open/check/begin
        // point so the ID matches within a frame on both languages.
        if (m_open && !ImGui::IsPopupOpen(tr(SHORTCUTS_POPUP_NAME))) {
            ImGui::OpenPopup(tr(SHORTCUTS_POPUP_NAME));
        }

        ImGuiUtils::CenterNextWindow();
        ImGuiUtils::SetDpiScaledWindowConstraints(SHORTCUTS_POPUP_MIN_SIZE.x, SHORTCUTS_POPUP_MIN_SIZE.y);
        ImGuiUtils::SetDpiScaledWindowSize(SHORTCUTS_POPUP_DEFAULT_SIZE);

        if (!ImGuiUtils::BeginPopupModalEx(tr(SHORTCUTS_POPUP_NAME), &m_open, ImGuiWindowFlags_NoCollapse)) {
            return;
        }

        ImGui::BeginChild("##shortcuts_body", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_Borders);

        const auto sections = shortcuts::buildDisplaySections();

        float maxHintWidth = 0.0f;
        for (const auto& section : sections) {
            for (const auto& row : section.rows) {
                // Measure the translated text: a Russian gesture label can be
                // wider than the English one and would clip in the fixed column.
                maxHintWidth = std::max(maxHintWidth, ImGui::CalcTextSize(tr(row.hint.c_str())).x);
            }
        }
        const float hintColumnWidth =
            maxHintWidth + ImGui::GetStyle().FramePadding.x * 2.0f;

        int tableIndex = 0;
        for (const auto& section : sections) {
            // Bigger air before every section but the first: the groups must
            // read as separate blocks inside the scrolling list.
            if (tableIndex > 0) {
                ImGuiUtils::SpacingY(0.5f);
            }
            ImGuiUtils::SectionHeader(tr(section.name));
            // BeginTable() opens no scope when the section is scrolled out of
            // the clipped child; the rows below would crash without the guard.
            if (ImGui::BeginTable(std::format("##shortcuts_table_{}", tableIndex++).c_str(), 2,
                                  ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBody)) {
                ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Shortcut", ImGuiTableColumnFlags_WidthFixed, hintColumnWidth);
                for (const auto& row : section.rows) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    // Wrap instead of clipping: at the minimum window width long
                    // actions must stay readable; the row grows in height.
                    ImGui::TextWrapped("%s", tr(row.action));
                    ImGui::TableSetColumnIndex(1);
                    const char* hint = tr(row.hint.c_str());
                    const float textWidth = ImGui::CalcTextSize(hint).x;
                    const float available = ImGui::GetContentRegionAvail().x;
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                                         std::max(0.0f, available - textWidth));
                    // Merged hints ("F1 / Ctrl+/") and raw chords have no
                    // catalog entry - tr() returns them unchanged.
                    ImGui::TextUnformatted(hint);
                }
                ImGui::EndTable();
            }
        }
        ImGui::EndChild();

        float okBtnW = ImGuiUtils::DpiScale(BASE_POPUP_BUTTON_WIDTH);
        ImGui::SetCursorPosX((ImGui::GetWindowSize().x - okBtnW) * 0.5f);
        if (ImGui::Button(tr("OK"), ImVec2(okBtnW, 0))) {
            close();
        }
        ImGui::EndPopup();
    }
}
