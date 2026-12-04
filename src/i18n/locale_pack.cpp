#include "i18n/locale_pack.h"

#include <cctype>
#include <fstream>
#include <windows.h>

namespace {
    // Embedded catalog registry: adding a language means a row here and a
    // matching RCDATA line in locales.rc.in - the two are kept in sync by
    // the naming convention (LOCALE_<CODE>).
    struct EmbeddedCatalog {
        const char* languageCode;
        const char* resourceName;
    };
    constexpr EmbeddedCatalog EMBEDDED_CATALOGS[] = {
        {"ru", "LOCALE_RU"},
    };

    std::string readResourceBytes(const char* name) {
        // RT_RCDATA is MAKEINTRESOURCE(10) and follows the UNICODE define, so
        // the explicit A-form keeps the type argument on the char*-API.
        const auto rcdataType = MAKEINTRESOURCEA(10);
        const HMODULE module = GetModuleHandleW(nullptr);   // this executable
        const HRSRC resource = FindResourceA(module, name, rcdataType);
        if (resource == nullptr) {
            return {};
        }
        const HGLOBAL loaded = LoadResource(module, resource);
        const auto* data = static_cast<const char*>(LockResource(loaded));
        const DWORD size = SizeofResource(module, resource);
        if (data == nullptr || size == 0) {
            return {};
        }
        return std::string(data, size);
    }
}

namespace i18n {
    std::string resourceName(std::string_view languageCode) {
        std::string name = "LOCALE_";
        for (const char c : languageCode) {
            name += static_cast<char>(::toupper(static_cast<unsigned char>(c)));
        }
        return name;
    }

    std::string readLocaleResource(std::string_view languageCode) {
        return readResourceBytes(resourceName(languageCode).c_str());
    }

    bool extractCatalog(const std::filesystem::path& dir, std::string_view languageCode,
                        std::string_view content) {
        if (content.empty()) {
            return false;   // a failed resource read must not create an empty catalog
        }
        const std::filesystem::path file = dir / (std::string(languageCode) + ".json");
        std::error_code ec;
        if (std::filesystem::exists(file, ec)) {
            return false;   // user edits are sacred: never overwrite
        }
        std::filesystem::create_directories(dir, ec);
        if (ec) {
            return false;
        }
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        return out.good();
    }

    size_t extractLocales(const std::filesystem::path& dir) {
        size_t written = 0;
        for (const auto& catalog : EMBEDDED_CATALOGS) {
            if (extractCatalog(dir, catalog.languageCode,
                               readResourceBytes(catalog.resourceName))) {
                ++written;
            }
        }
        return written;
    }

    std::string readUserCatalog(const std::filesystem::path& dir, std::string_view languageCode) {
        const std::filesystem::path file = dir / (std::string(languageCode) + ".json");
        std::ifstream in(file, std::ios::binary);
        if (!in) {
            return {};
        }
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }
}
