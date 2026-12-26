#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "gui/clipboard_table.h"

namespace gui::clipboard {
namespace {

std::vector<TableRow> sampleRows() {
    return {
        {"\xD0\xA3\xD0\xB3\xD0\xBE\xD0\xBB", "129.00", "\xC2\xB0"},
        {"\xD0\x9F\xD0\xB8\xD0\xBA (P)", "0.000331", "mm"},
    };
}

size_t headerOffset(const std::string& payload, const char* key) {
    const size_t pos = payload.find(key);
    if (pos == std::string::npos) return pos;
    return static_cast<size_t>(std::stoull(payload.substr(pos + std::char_traits<char>::length(key))));
}

TEST(ClipboardTable, TsvHasTitleHeadersAndThreeColumns) {
    const std::string tsv = buildTsv("Metrics",
                                     "\xD0\x9F\xD0\xB0\xD1\x80\xD0\xB0\xD0\xBC\xD0\xB5\xD1\x82\xD1\x80",
                                     "\xD0\x97\xD0\xBD\xD0\xB0\xD1\x87\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5",
                                     "\xD0\x95\xD0\xB4\xD0\xB8\xD0\xBD\xD0\xB8\xD1\x86\xD1\x8B", sampleRows());
    EXPECT_EQ(tsv,
              "Metrics\n"
              "\xD0\x9F\xD0\xB0\xD1\x80\xD0\xB0\xD0\xBC\xD0\xB5\xD1\x82\xD1\x80\t"
              "\xD0\x97\xD0\xBD\xD0\xB0\xD1\x87\xD0\xB5\xD0\xBD\xD0\xB8\xD0\xB5\t"
              "\xD0\x95\xD0\xB4\xD0\xB8\xD0\xBD\xD0\xB8\xD1\x86\xD1\x8B\n"
              "\xD0\xA3\xD0\xB3\xD0\xBE\xD0\xBB\t129.00\t\xC2\xB0\n"
              "\xD0\x9F\xD0\xB8\xD0\xBA (P)\t0.000331\tmm\n");
}

TEST(ClipboardTable, HtmlTableHasTitleHeadersAndThreeColumns) {
    const std::string html = buildHtmlTable("Metrics", "Parameter", "Value", "Units", sampleRows());
    EXPECT_NE(html.find("<table"), std::string::npos);
    EXPECT_NE(html.find("<tr><td colspan=\"3\" align=\"left\"><b>Metrics</b></td></tr>"),
              std::string::npos);
    EXPECT_NE(html.find("<th align=\"left\">Parameter</th>"), std::string::npos);
    EXPECT_NE(html.find("<td>\xD0\xA3\xD0\xB3\xD0\xBE\xD0\xBB</td>"), std::string::npos);
    EXPECT_NE(html.find("<td align=\"right\">0.000331</td><td>mm</td>"), std::string::npos);
}

TEST(ClipboardTable, HtmlEscapesSpecialCharacters) {
    const std::vector<TableRow> rows = {{"A & <B>", "\"1\"", "x"}};
    const std::string html = buildHtmlTable("T & <t>", "L", "V", "U", rows);
    EXPECT_NE(html.find("<b>T &amp; &lt;t&gt;</b>"), std::string::npos);
    EXPECT_NE(html.find("<td>A &amp; &lt;B&gt;</td>"), std::string::npos);
    EXPECT_NE(html.find("<td align=\"right\">&quot;1&quot;</td>"), std::string::npos);
}

TEST(ClipboardTable, CfHtmlOffsetsAreByteAccurate) {
    const std::string fragment = "<table><tr><td>\xD0\xA3\xD0\xB3\xD0\xBE\xD0\xBB</td></tr></table>";
    const std::string cf = buildCfHtml(fragment);
    const size_t startHtml = headerOffset(cf, "StartHTML:");
    const size_t endHtml = headerOffset(cf, "EndHTML:");
    const size_t startFragment = headerOffset(cf, "StartFragment:");
    const size_t endFragment = headerOffset(cf, "EndFragment:");
    EXPECT_EQ(cf.compare(0, 12, "Version:0.9\r"), 0);
    EXPECT_EQ(cf.compare(startHtml, 12, "<html><body>"), 0);
    EXPECT_EQ(cf.compare(startFragment, fragment.size(), fragment), 0);
    EXPECT_EQ(cf.compare(endFragment, 18, "<!--EndFragment-->"), 0);
    EXPECT_EQ(cf.compare(endHtml - 7, 7, "</html>"), 0);
}

TEST(ClipboardTable, EmptyRowsKeepTitleAndHeader) {
    const std::string tsv = buildTsv("T", "L", "V", "U", {});
    EXPECT_EQ(tsv, "T\nL\tV\tU\n");
}

TEST(ClipboardTable, EmptyTitleOmitsTitleRow) {
    EXPECT_EQ(buildTsv("", "L", "V", "U", {}), "L\tV\tU\n");
    const std::string html = buildHtmlTable("", "L", "V", "U", {});
    EXPECT_EQ(html.find("<b>"), std::string::npos);
    EXPECT_NE(html.find("<thead><tr><th align=\"left\">L</th>"), std::string::npos);
}

} // namespace
} // namespace gui::clipboard
