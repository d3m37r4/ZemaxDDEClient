#pragma once

// UI string localization: the English source text is the key, so an
// untranslated string simply stays English - there is no separate en catalog.

#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace i18n {

    /// The {...} placeholder bodies of a format string, in order of appearance.
    ///
    /// Nullopt on an unbalanced brace: std::format throws on such a string at
    /// the call site, so a translation like that must never be loaded.
    std::optional<std::vector<std::string>> formatFields(std::string_view text);

    /// The lookup chain: user catalog (AppData) -> built-in catalog (the
    /// resource embedded in the executable) -> the key itself (English).
    ///
    /// tr() returns a pointer into the catalogs. It stays valid until the
    /// catalogs are reloaded, so it must not outlive them: calls come from the
    /// UI thread only and the result is consumed within the same frame.
    class Translator {
        public:
            /// Parses a flat {"English": "Translation"} JSON catalog and
            /// replaces the user catalog. Returns false and keeps the previous
            /// catalog on invalid JSON - a broken file falls back, it must not
            /// crash. Entries whose placeholders differ from the key's are
            /// dropped: the translation becomes the std::format string of the
            /// call site and a mismatched one throws there.
            bool loadUser(std::string_view json);

            /// Same, for the built-in catalog shipped inside the executable.
            bool loadBuiltin(std::string_view json);

            /// The translation of @p key, or @p key itself when no catalog
            /// has it (the English original).
            [[nodiscard]] const char* tr(const char* key) const;

        private:
            std::unordered_map<std::string, std::string> m_user;
            std::unordered_map<std::string, std::string> m_builtin;
    };

    /// The process-wide translator the UI calls through tr().
    Translator& translator();

    /// Shorthand for translator().tr(key) at the call sites.
    [[nodiscard]] inline const char* tr(const char* key) { return translator().tr(key); }

    /// tr() + std::vformat in one call. std::format() cannot take the
    /// translated string: its format_string constructor is consteval and
    /// accepts only compile-time constants, so runtime formatting goes
    /// through vformat. The catalog validates placeholder structure, but a
    /// spec or argument type the call site cannot satisfy is detectable
    /// only while formatting - and locale files are user-editable - so a
    /// std::format_error falls back to the English key instead of escaping
    /// into the UI frame.
    template <class... Args>
    [[nodiscard]] std::string trFormat(const char* key, Args&&... args) {
        try {
            return std::vformat(tr(key), std::make_format_args(args...));
        } catch (const std::format_error&) {
            try {
                return std::vformat(key, std::make_format_args(args...));
            } catch (const std::format_error&) {
                return std::string(key);
            }
        }
    }

}
