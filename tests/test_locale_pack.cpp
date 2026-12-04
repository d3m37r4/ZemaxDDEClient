#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

#include "i18n/locale_pack.h"

using namespace i18n;

namespace {
    // Unique per test: extraction tests race nothing, but leftovers from a
    // previous run must not make "file already exists" pass by accident.
    std::filesystem::path makeTempDir(const char* name) {
        const auto dir = std::filesystem::temp_directory_path() / "zemax_i18n_test" / name;
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        return dir;
    }

    std::string readFile(const std::filesystem::path& file) {
        std::ifstream in(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }
}

TEST(LocalePack, ResourceNameUppercasesTheCode) {
    EXPECT_EQ(resourceName("ru"), "LOCALE_RU");
    EXPECT_EQ(resourceName("de"), "LOCALE_DE");
}

TEST(LocalePack, MissingResourceYieldsEmptyString) {
    // The test binary links no .rc: every lookup must miss cleanly instead
    // of failing - the same path the app takes when a catalog is absent.
    EXPECT_TRUE(readLocaleResource("ru").empty());
    EXPECT_TRUE(readLocaleResource("xx").empty());
}

TEST(LocalePack, ExtractWritesTheFileAndTheDirectory) {
    const auto dir = makeTempDir("extract");
    ASSERT_TRUE(extractCatalog(dir, "ru", R"({"A": "А"})"));
    EXPECT_TRUE(std::filesystem::exists(dir / "ru.json"));
    EXPECT_EQ(readFile(dir / "ru.json"), R"({"A": "А"})");
}

TEST(LocalePack, ExtractNeverOverwritesAnExistingFile) {
    const auto dir = makeTempDir("overwrite");
    std::filesystem::create_directories(dir);
    {
        std::ofstream out(dir / "ru.json", std::ios::binary);
        out << "user edit";
    }
    ASSERT_FALSE(extractCatalog(dir, "ru", R"({"A": "Б"})"));
    EXPECT_EQ(readFile(dir / "ru.json"), "user edit");
}

TEST(LocalePack, ExtractWithEmptyContentWritesNothing) {
    const auto dir = makeTempDir("empty");
    ASSERT_FALSE(extractCatalog(dir, "ru", ""));
    EXPECT_FALSE(std::filesystem::exists(dir / "ru.json"));
}

TEST(LocalePack, ReadUserCatalogReturnsFileContents) {
    const auto dir = makeTempDir("read");
    std::filesystem::create_directories(dir);
    {
        std::ofstream out(dir / "ru.json", std::ios::binary);
        out << R"({"Key": "Значение"})";
    }
    EXPECT_EQ(readUserCatalog(dir, "ru"), R"({"Key": "Значение"})");
}

TEST(LocalePack, ReadUserCatalogOfMissingFileIsEmpty) {
    const auto dir = makeTempDir("missing");
    EXPECT_TRUE(readUserCatalog(dir, "ru").empty());
}

TEST(LocalePack, ExtractLocalesWithNoResourcesWritesNothing) {
    // The test binary embeds no catalogs: the loop must be a no-op, not a
    // crash and not an empty ru.json.
    const auto dir = makeTempDir("nores");
    EXPECT_EQ(extractLocales(dir), 0u);
    EXPECT_FALSE(std::filesystem::exists(dir / "ru.json"));
}
