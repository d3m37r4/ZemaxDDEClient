#include "i18n/translator.h"

#include <nlohmann/json.hpp>

namespace i18n {

    std::optional<std::vector<std::string>> formatFields(std::string_view text) {
        std::vector<std::string> fields;
        for (size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (c == '{') {
                if (i + 1 < text.size() && text[i + 1] == '{') {   // escaped {{
                    ++i;
                    continue;
                }
                const size_t end = text.find('}', i + 1);
                if (end == std::string_view::npos) {
                    return std::nullopt;   // unbalanced: std::format would throw
                }
                fields.emplace_back(text.substr(i + 1, end - i - 1));
                i = end;
            }
            else if (c == '}') {
                if (i + 1 < text.size() && text[i + 1] == '}') {   // escaped }}
                    ++i;
                    continue;
                }
                return std::nullopt;   // stray closing brace
            }
        }
        return fields;
    }

    namespace {
        struct ParsedCatalog {
            std::unordered_map<std::string, std::string> text;
            std::unordered_map<std::string, PluralForms> plural;
        };

        /// Parses a catalog of flat string entries and plural objects. Nullopt
        /// only when the JSON itself is unusable; individual malformed entries
        /// or plural forms are dropped so a single bad translation cannot take
        /// the whole catalog down.
        std::optional<ParsedCatalog> parseCatalog(std::string_view json) {
            nlohmann::json root = nlohmann::json::parse(json, nullptr, false);
            if (root.is_discarded() || !root.is_object()) {
                return std::nullopt;
            }

            ParsedCatalog parsed;
            for (auto it = root.begin(); it != root.end(); ++it) {
                const std::string& key = it.key();
                // The translation becomes the format string at the call site,
                // so it must keep exactly the placeholder bodies of the key.
                const auto keyFields = formatFields(key);
                if (!keyFields) {
                    continue;
                }
                const auto& value = it.value();
                if (value.is_string()) {
                    std::string text = value.get<std::string>();
                    const auto valueFields = formatFields(text);
                    if (!valueFields || *keyFields != *valueFields) {
                        continue;
                    }
                    parsed.text.emplace(key, std::move(text));
                    continue;
                }
                if (!value.is_object()) {
                    continue;   // non-string, non-object: ignored, entry absent
                }
                PluralForms forms;
                bool any = false;
                for (auto form = value.begin(); form != value.end(); ++form) {
                    if (!form.value().is_string()) {
                        continue;
                    }
                    std::string text = form.value().get<std::string>();
                    const auto formFields = formatFields(text);
                    if (!formFields || *keyFields != *formFields) {
                        continue;
                    }
                    const std::string& name = form.key();
                    if (name == "one") { forms.one = std::move(text); any = true; }
                    else if (name == "few") { forms.few = std::move(text); any = true; }
                    else if (name == "many") { forms.many = std::move(text); any = true; }
                    else if (name == "other") { forms.other = std::move(text); any = true; }
                }
                if (any) {
                    parsed.plural.emplace(key, std::move(forms));
                }
            }
            return parsed;
        }

        enum class PluralCategory { One, Few, Many };

        /// CLDR cardinal rule for Russian: 1, 21, 101 -> one; 2-4, 22-24 ->
        /// few; 0, 5-20, 25-30, 11-14 -> many.
        PluralCategory russianCategory(long long count) {
            const long long n = count < 0 ? -count : count;
            const long long mod100 = n % 100;
            const long long mod10 = n % 10;
            if (mod10 == 1 && mod100 != 11) return PluralCategory::One;
            if (mod10 >= 2 && mod10 <= 4 && !(mod100 >= 12 && mod100 <= 14)) {
                return PluralCategory::Few;
            }
            return PluralCategory::Many;
        }

        const char* selectForm(const PluralForms& forms, long long count, bool russian) {
            const std::string* chosen = nullptr;
            if (russian) {
                switch (russianCategory(count)) {
                    case PluralCategory::One:  chosen = &forms.one; break;
                    case PluralCategory::Few:  chosen = &forms.few; break;
                    case PluralCategory::Many: chosen = &forms.many; break;
                }
            } else {
                chosen = (count == 1) ? &forms.one : &forms.other;
            }
            if (chosen != nullptr && !chosen->empty()) {
                return chosen->c_str();
            }
            // Missing form: "other" is the generic fallback; still missing ->
            // nullptr so the caller falls back to its English source pair.
            return forms.other.empty() ? nullptr : forms.other.c_str();
        }
    }

    bool Translator::loadUser(std::string_view json) {
        auto parsed = parseCatalog(json);
        if (!parsed) {
            return false;   // keep the previous catalog: fallback, not crash
        }
        m_user = std::move(parsed->text);
        m_userPlural = std::move(parsed->plural);
        return true;
    }

    bool Translator::loadBuiltin(std::string_view json) {
        auto parsed = parseCatalog(json);
        if (!parsed) {
            return false;
        }
        m_builtin = std::move(parsed->text);
        m_builtinPlural = std::move(parsed->plural);
        return true;
    }

    void Translator::setLanguage(std::string_view code) {
        m_pluralRule = code.starts_with("ru") ? PluralRule::Russian
                                              : PluralRule::OneOther;
    }

    const char* Translator::tr(const char* key) const {
        if (key == nullptr) {
            return nullptr;
        }
        if (const auto it = m_user.find(key); it != m_user.end()) {
            return it->second.c_str();
        }
        if (const auto it = m_builtin.find(key); it != m_builtin.end()) {
            return it->second.c_str();
        }
        return key;   // the English original
    }

    const char* Translator::plural(const char* key, long long count) const {
        if (key == nullptr) {
            return nullptr;
        }
        const bool russian = (m_pluralRule == PluralRule::Russian);
        auto look = [&](const auto& pluralMap, const auto& textMap) -> const char* {
            if (const auto it = pluralMap.find(key); it != pluralMap.end()) {
                if (const char* form = selectForm(it->second, count, russian)) {
                    return form;
                }
            }
            // Legacy catalog: a plain string under a plural key applies to
            // every count (catalogs extracted before plural support).
            if (const auto it = textMap.find(key); it != textMap.end()) {
                return it->second.c_str();
            }
            return nullptr;
        };
        if (const char* text = look(m_userPlural, m_user)) {
            return text;
        }
        return look(m_builtinPlural, m_builtin);
    }

    Translator& translator() {
        static Translator instance;
        return instance;
    }

}
