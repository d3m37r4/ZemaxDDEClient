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
        /// Parses a flat string->string catalog. Nullopt only when the JSON
        /// itself is unusable; individual malformed entries are dropped so a
        /// single bad translation cannot take the whole catalog down.
        std::optional<std::unordered_map<std::string, std::string>>
        parseCatalog(std::string_view json) {
            nlohmann::json root = nlohmann::json::parse(json, nullptr, false);
            if (root.is_discarded() || !root.is_object()) {
                return std::nullopt;
            }

            std::unordered_map<std::string, std::string> catalog;
            for (auto it = root.begin(); it != root.end(); ++it) {
                if (!it.value().is_string()) {
                    continue;
                }
                const std::string& key = it.key();
                std::string value = it.value().get<std::string>();

                // The translation becomes the format string at the call site,
                // so it must keep exactly the placeholder bodies of the key.
                const auto keyFields = formatFields(key);
                const auto valueFields = formatFields(value);
                if (!keyFields || !valueFields || *keyFields != *valueFields) {
                    continue;
                }
                catalog.emplace(key, std::move(value));
            }
            return catalog;
        }
    }

    bool Translator::loadUser(std::string_view json) {
        auto parsed = parseCatalog(json);
        if (!parsed) {
            return false;   // keep the previous catalog: fallback, not crash
        }
        m_user = std::move(*parsed);
        return true;
    }

    bool Translator::loadBuiltin(std::string_view json) {
        auto parsed = parseCatalog(json);
        if (!parsed) {
            return false;
        }
        m_builtin = std::move(*parsed);
        return true;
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

    Translator& translator() {
        static Translator instance;
        return instance;
    }

}
