#include <nfd.h>

#include "logger/logger.h"
#include "app/app.h"
#include "app/settings.h"
#include "i18n/translator.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

namespace App {
    constexpr int BASE_WIDTH = 800;
    constexpr int BASE_HEIGHT = 600;

    // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 has no public symbol in
    // MinGW <dde.h> / <winuser.h>, so it must be expressed as a literal pointer.
    // The numeric value is fixed by Windows SDK and is guaranteed stable.
    // Not constexpr: reinterpret_cast from integer to pointer is not allowed
    // in constant expressions in C++23. The variable is initialized once at
    // program startup and never changes, so the cost difference is negligible.
    void* const kDpiAwarenessContextPerMonitorV2 = reinterpret_cast<void*>(-4);

    std::unique_ptr<AppContext> initialize(Logger& logger) {
        auto ctx = std::make_unique<AppContext>();

        ctx->pLogger = &logger;

        // Dynamically load SetProcessDpiAwarenessContext to avoid MinGW header issues
        HMODULE user32 = LoadLibraryW(L"user32.dll");
        if (user32) {
            using SetProcessDpiAwarenessContextFunc = BOOL (WINAPI*)(void*);
            auto fp = GetProcAddress(user32, "SetProcessDpiAwarenessContext");
            auto* func = reinterpret_cast<SetProcessDpiAwarenessContextFunc>(
                reinterpret_cast<void(*)()>(fp));
            if (func) {
                func(kDpiAwarenessContextPerMonitorV2);
                logger.addLog("[APP] DPI Awareness set to Per-Monitor V2 (runtime)");
            } else {
                SetProcessDPIAware();
                logger.addLog("[APP] DPI Awareness set to legacy mode (fallback)");
            }
            FreeLibrary(user32);
        } else {
            SetProcessDPIAware();
            logger.addLog("[APP] DPI Awareness set to legacy mode (user32 load failed)");
        }

        if (!glfwInit()) {
            logger.addLog("[APP] Failed to initialize GLFW");
            return nullptr;
        }

        logger.addLog("[APP] GLFW initialized");

        // Per NFDe docs, the dialog framework is initialized after the frameworks
        if (NFD_Init() != NFD_OKAY) {
            logger.addLog("[APP] Failed to initialize NFD");
            glfwTerminate();
            return nullptr;
        }

        glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
        glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);

        ctx->glfwWindow = glfwCreateWindow(BASE_WIDTH, BASE_HEIGHT, APP_TITLE, NULL, NULL);
        
        if (!ctx->glfwWindow) {
            logger.addLog("[APP] Failed to create GLFW window");
            // NFD was initialized above; unwind it together with GLFW.
            NFD_Quit();
            glfwTerminate();
            return nullptr;
        }

        float xScale = 0, yScale = 0;
        glfwGetWindowContentScale(ctx->glfwWindow, &xScale, &yScale);
        ctx->dpiScale = xScale;
        logger.addLog(std::format("[APP] Initial DPI scale factor: {:.2f}", ctx->dpiScale));

        glfwMakeContextCurrent(ctx->glfwWindow);
        glfwSwapInterval(1);

        bool isDarkMode = false;
        HKEY hKey = nullptr;
        LONG regResult = RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &hKey);
        if (regResult == ERROR_SUCCESS) {
            DWORD lightTheme = 1;
            DWORD dataSize = sizeof(DWORD);
            if (RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, nullptr,
                    (LPBYTE)&lightTheme, &dataSize) == ERROR_SUCCESS) {
                isDarkMode = (lightTheme == 0);
            }
            RegCloseKey(hKey);
        }

        logger.addLog("[APP] Application starting");

        ctx->ddeConnectionManager = std::make_unique<DDEConnectionManager>(logger);

        ctx->gui = std::make_unique<gui::GuiManager>(ctx->glfwWindow, ctx->ddeConnectionManager.get(), logger);

        // Load saved settings (JSON only, no apply) to resolve the correct theme
        (void)ctx->gui->getSettingsManager().loadFromDisk();

        auto themeMode = ctx->gui->getSettingsManager().current().appearance.themeMode;
        bool useDark;
        switch (themeMode) {
            case app::ThemeMode::Light:  useDark = false; break;
            case app::ThemeMode::Dark:   useDark = true;  break;
            case app::ThemeMode::System: default: useDark = isDarkMode; break;
        }

        #ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
        #define DWMWA_USE_IMMERSIVE_DARK_MODE 19
        #endif

        HMODULE dwmApi = LoadLibraryW(L"dwmapi.dll");
        if (dwmApi) {
            using DwmSetWindowAttributeFunc = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
            auto* dwmFunc = reinterpret_cast<DwmSetWindowAttributeFunc>(
                reinterpret_cast<void*>(GetProcAddress(dwmApi, "DwmSetWindowAttribute")));

            if (dwmFunc) {
                BOOL useDarkMode = useDark;
                HWND hwnd = glfwGetWin32Window(ctx->glfwWindow);
                if (hwnd) {
                    dwmFunc(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDarkMode, sizeof(useDarkMode));
                }

                logger.addLog(std::format("[APP] Title bar theme applied (dark mode: {})", useDark));
            }
            FreeLibrary(dwmApi);
        }

        // Initialize graphics with the correct theme (no re-apply needed)
        ctx->gui->initialize(!useDark, ctx->dpiScale);

        // Push the persisted runtime settings into bound subsystems. loadFromDisk()
        // above only resolved the JSON into memory so the theme could be picked; it
        // does not apply DDE timeouts, file-logging or update channels. bind() is now
        // complete (post-initialize) so these can take effect safely.
        const auto& settings = ctx->gui->getSettingsManager().current();
        ctx->gui->getSettingsManager().applyTheme(settings.appearance);
        ctx->gui->getSettingsManager().applyLanguage(settings.appearance);
        ctx->gui->getSettingsManager().applyDDE(settings.dde);
        ctx->gui->getSettingsManager().applyLogging(settings.logging);
        ctx->gui->getSettingsManager().applyUpdates(settings.updates);

        if (ctx->gui->getUpdateChecker() && ctx->gui->getUpdateChecker()->isAutoCheckEnabled()) {
            logger.addLog("[APP] Auto-checking for updates on startup");
            ctx->gui->getUpdateChecker()->checkForUpdates(false);
        }

        // Store context pointer for callback access (must be before callback registration)
        glfwSetWindowUserPointer(ctx->glfwWindow, ctx.get());

        glfwSetWindowContentScaleCallback(ctx->glfwWindow, [](GLFWwindow* window, float xScale, float yScale) {
            AppContext* ctx = static_cast<AppContext*>(glfwGetWindowUserPointer(window));
            if (!ctx || !ctx->pLogger) return;

            Logger& logger = *ctx->pLogger;
            float newDpiScale = (xScale + yScale) / 2.0f;

            ctx->gui->updateDpiStyle(newDpiScale);
            ctx->dpiScale = newDpiScale;

            logger.addLog(std::format("[APP] DPI scale changed to: {:.2f}", newDpiScale));
        });

        return ctx;
    }

    void shutdown(AppContext& ctx) {
        // GUI depends on DDE connection manager and GLFW
        ctx.gui.reset();

        ctx.ddeConnectionManager.reset();

        if (ctx.glfwWindow) {
            glfwDestroyWindow(ctx.glfwWindow);
            ctx.glfwWindow = nullptr;
        }

        // Deinitialize NFD before deinitializing the framework (per NFDe docs)
        NFD_Quit();

        glfwTerminate();
    }

    void openZmxFileInZemax(Logger& logger) {
        nfdu8char_t* outPath = nullptr;
        const nfdu8filteritem_t filters[] = { {"Zemax files", "zmx"} };
        nfdresult_t result = NFD_OpenDialogU8(&outPath, filters, 1, nullptr);

        if (result == NFD_OKAY) {
            struct NFDPathDeleter { void operator()(nfdu8char_t* p) const { NFD_FreePathU8(p); } };
            std::unique_ptr<nfdu8char_t, NFDPathDeleter> pathGuard{outPath};

            #ifdef DEBUG_LOG
            logger.addLog(std::format("[APP] Selected file: {}", outPath));
            #endif

            int size = MultiByteToWideChar(CP_UTF8, 0, outPath, -1, nullptr, 0);
            std::wstring widePath(size, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, outPath, -1, widePath.data(), size);

            HINSTANCE ret = ShellExecuteW(nullptr, L"open", widePath.c_str(), nullptr, nullptr, SW_SHOW);
            if (reinterpret_cast<intptr_t>(ret) <= 32) {
                // MessageBoxW takes UTF-16; tr() returns UTF-8.
                const auto toWide = [](const char* utf8) {
                    int len = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
                    if (len <= 0) return std::wstring{};
                    std::wstring wide(static_cast<size_t>(len), L'\0');
                    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide.data(), len);
                    wide.resize(static_cast<size_t>(len - 1));
                    return wide;
                };
                const std::wstring message = toWide(i18n::tr("Failed to open file. Is Zemax installed?"));
                const std::wstring title = toWide(i18n::tr("Error"));
                MessageBoxW(nullptr, message.c_str(), title.c_str(), MB_ICONERROR);
                logger.addLog(std::format("[APP] ShellExecute failed to open file: {}. (Error code: {})", outPath, static_cast<int>(reinterpret_cast<intptr_t>(ret))));
            } else {
                #ifdef DEBUG_LOG
                logger.addLog(std::format("[APP] Successfully sent file to ShellExecute: {}", outPath));
                #endif
            }
        } else if (result == NFD_CANCEL) {
            #ifdef DEBUG_LOG
            logger.addLog("[APP] File open dialog canceled by user");
            #endif
        } else {
            const char* error = NFD_GetError();
            logger.addLog(std::format("[APP] NFD Error: {}", error ? error : "Unknown error"));
        }
    }
}
