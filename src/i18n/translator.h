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

    /// CLDR plural forms of one catalog entry. Counts are integers in the UI,
    /// so "other" is only needed for languages whose rule differs from the
    /// Russian one (and as a fallback for a missing form).
    struct PluralForms {
        std::string one;
        std::string few;
        std::string many;
        std::string other;
    };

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
            ///
            /// A value may also be a plural object {"one","few","many","other"}
            /// for keys passed to plural(). Each form is validated against the
            /// key's placeholders on its own; an invalid form is dropped.
            bool loadUser(std::string_view json);

            /// Same, for the built-in catalog shipped inside the executable.
            bool loadBuiltin(std::string_view json);

            /// Selects the plural rule used by plural(): "ru" (and ru-*) picks
            /// one/few/many per the Russian CLDR rule, anything else one/other.
            void setLanguage(std::string_view code);

            /// The translation of @p key, or @p key itself when no catalog
            /// has it (the English original).
            [[nodiscard]] const char* tr(const char* key) const;

            /// Plural-aware lookup for @p count. @p key is the English plural
            /// (other) source string. A plural object selects its form by the
            /// active language rule; a legacy plain-string entry is returned
            /// for every count. Returns nullptr when no layer has the key so
            /// the caller can fall back to its English source pair.
            [[nodiscard]] const char* plural(const char* key, long long count) const;

        private:
            enum class PluralRule { OneOther, Russian };

            std::unordered_map<std::string, std::string> m_user;
            std::unordered_map<std::string, std::string> m_builtin;
            std::unordered_map<std::string, PluralForms> m_userPlural;
            std::unordered_map<std::string, PluralForms> m_builtinPlural;
            PluralRule m_pluralRule = PluralRule::OneOther;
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

    /// Plural-aware trFormat. The English source is the pair @p oneKey
    /// (count == 1) and @p otherKey (every other count); @p otherKey is also
    /// the catalog key, whose value may be a plural object (see plural()).
    /// Falls back to the English form of the count when the catalogs miss,
    /// and to the raw English form if the format string throws.
    template <class... Args>
    [[nodiscard]] std::string trFormatPlural(long long count, const char* oneKey,
                                             const char* otherKey, Args&&... args) {
        const char* english = (count == 1) ? oneKey : otherKey;
        const char* format = translator().plural(otherKey, count);
        if (format == nullptr) format = english;
        try {
            return std::vformat(format, std::make_format_args(args...));
        } catch (const std::format_error&) {
            if (format == english) return std::string(english);
            try {
                return std::vformat(english, std::make_format_args(args...));
            } catch (const std::format_error&) {
                return std::string(english);
            }
        }
    }

}
