#pragma once

// Locale catalogs ship inside the executable as RCDATA and are unpacked into
// the app's config directory on the first run. The user's files are never
// overwritten: translations stay editable, missing keys fall back to the
// built-in catalog at lookup time (i18n::Translator).

#include <filesystem>
#include <string>
#include <string_view>

namespace i18n {
    /// The embedded resource name of a language: "ru" -> "LOCALE_RU".
    /// The .rc line must use the same convention (see locales.rc.in).
    std::string resourceName(std::string_view languageCode);

    /// The embedded catalog of @p languageCode as UTF-8 JSON, empty when the
    /// resource is absent (unit-test binaries link no .rc).
    std::string readLocaleResource(std::string_view languageCode);

    /// Writes @p content to @p dir/<languageCode>.json unless the file
    /// already exists - the first run extracts, later runs keep user edits.
    /// Creates @p dir. An empty @p content (failed resource read) writes
    /// nothing. Returns true only when a file was written.
    bool extractCatalog(const std::filesystem::path& dir, std::string_view languageCode,
                        std::string_view content);

    /// Extracts every embedded language into @p dir; returns how many files
    /// were written.
    size_t extractLocales(const std::filesystem::path& dir);

    /// The user catalog of @p languageCode from @p dir, empty when the file
    /// is missing or unreadable - the caller falls back to the built-in one.
    std::string readUserCatalog(const std::filesystem::path& dir, std::string_view languageCode);
}
