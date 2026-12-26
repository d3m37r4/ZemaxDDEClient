#pragma once

#include <format>
#include <string>
#include <vector>

namespace gui::clipboard {

struct TableRow {
    std::string label;
    std::string value;
    std::string unit;
};

inline std::string htmlEscape(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out += c; break;
        }
    }
    return out;
}

inline std::string buildTsv(const std::string& title,
                            const std::string& labelHeader, const std::string& valueHeader,
                            const std::string& unitHeader, const std::vector<TableRow>& rows) {
    std::string out;
    if (!title.empty()) {
        out += title;
        out += '\n';
    }
    out += labelHeader + "\t" + valueHeader + "\t" + unitHeader + "\n";
    for (const auto& row : rows) {
        out += row.label;
        out += '\t';
        out += row.value;
        out += '\t';
        out += row.unit;
        out += '\n';
    }
    return out;
}

inline std::string buildHtmlTable(const std::string& title,
                                  const std::string& labelHeader, const std::string& valueHeader,
                                  const std::string& unitHeader, const std::vector<TableRow>& rows) {
    std::string out = "<table border=\"1\" cellspacing=\"0\" cellpadding=\"4\"><thead>";
    if (!title.empty()) {
        out += "<tr><td colspan=\"3\" align=\"left\"><b>" + htmlEscape(title) + "</b></td></tr>";
    }
    out += "<tr>";
    out += "<th align=\"left\">" + htmlEscape(labelHeader) + "</th>";
    out += "<th align=\"right\">" + htmlEscape(valueHeader) + "</th>";
    out += "<th align=\"left\">" + htmlEscape(unitHeader) + "</th>";
    out += "</tr></thead><tbody>";
    for (const auto& row : rows) {
        out += "<tr>";
        out += "<td>" + htmlEscape(row.label) + "</td>";
        out += "<td align=\"right\">" + htmlEscape(row.value) + "</td>";
        out += "<td>" + htmlEscape(row.unit) + "</td>";
        out += "</tr>";
    }
    out += "</tbody></table>";
    return out;
}

/// Builds the CF_HTML payload: an ASCII header with byte offsets followed by
/// the UTF-8 HTML fragment markers. Offsets are byte positions from the start
/// of the returned string, as required by the Windows "HTML Format".
inline std::string buildCfHtml(const std::string& htmlFragment) {
    const std::string startMarker = "<!--StartFragment-->";
    const std::string endMarker = "<!--EndFragment-->";
    const std::string htmlPrefix = "<html><body>" + startMarker;
    const std::string htmlSuffix = endMarker + "</body></html>";
    const std::string html = htmlPrefix + htmlFragment + htmlSuffix;
    static constexpr const char* kHeaderFormat =
        "Version:0.9\r\n"
        "StartHTML:{:010d}\r\n"
        "EndHTML:{:010d}\r\n"
        "StartFragment:{:010d}\r\n"
        "EndFragment:{:010d}\r\n";
    const std::string emptyHeader = std::format(kHeaderFormat, 0, 0, 0, 0);
    const size_t headerLength = emptyHeader.size();
    const size_t startHtml = headerLength;
    const size_t endHtml = headerLength + html.size();
    const size_t startFragment = headerLength + htmlPrefix.size();
    const size_t endFragment = startFragment + htmlFragment.size();
    return std::format(kHeaderFormat, startHtml, endHtml, startFragment, endFragment) + html;
}

/// Puts both CF_HTML (for Word/Excel tables) and CF_UNICODETEXT TSV fallback
/// on the Windows clipboard. ownerHwnd may be null.
bool copyTableToClipboard(void* ownerHwnd, const std::string& htmlFragment,
                          const std::string& text);

} // namespace gui::clipboard
