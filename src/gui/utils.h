#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace app::services { enum class DisplayUnit : int; }

namespace gui {
    const char* getUnitString(int unitCode, bool full = false);
    const char* getRayAimingTypeString(int rayAimingType);
    std::optional<std::filesystem::path> writeToTemporaryFile(const std::string& filename, const std::string& content);

    double unitScaleFactor(app::services::DisplayUnit unit);
    const char* displayUnitName(app::services::DisplayUnit unit);

    /// Number with thousand separators: "12 060 000" reads better than
    /// "12060000". Separators are placed right to left, so the index
    /// decreases by three after each insertion.
    inline std::string formatCount(long long value) {
        const bool negative = value < 0;
        std::string digits = std::to_string(negative ? -value : value);
        for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) {
            digits.insert(static_cast<size_t>(i), " ");
        }
        return (negative ? "-" : "") + digits;
    }

    /// Greedy menu-bar fit: how many leading items stay visible so the rest
    /// fit into an overflow menu. Returns itemWidths.size() when everything
    /// fits without an overflow slot; otherwise reserves overflowWidth plus a
    /// spacing gap before it.
    inline size_t visibleMenuBarItems(const std::vector<float>& itemWidths,
                                      float availableWidth, float overflowWidth, float spacing) {
        if (itemWidths.empty()) return 0;
        float total = 0.0f;
        for (size_t i = 0; i < itemWidths.size(); ++i) {
            if (i > 0) total += spacing;
            total += itemWidths[i];
        }
        if (total <= availableWidth) return itemWidths.size();

        float used = overflowWidth;
        size_t visible = 0;
        for (size_t i = 0; i < itemWidths.size(); ++i) {
            const float next = used + spacing + itemWidths[i];
            if (next > availableWidth) break;
            used = next;
            visible = i + 1;
        }
        return visible;
    }
}