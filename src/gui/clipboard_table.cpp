#include "gui/clipboard_table.h"

#include <cstring>

#include <windows.h>

namespace gui::clipboard {
    namespace {
        std::wstring utf8ToWide(const std::string& text) {
            if (text.empty()) return {};
            const int len = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                                static_cast<int>(text.size()), nullptr, 0);
            if (len <= 0) return {};
            std::wstring wide(static_cast<size_t>(len), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                wide.data(), len);
            return wide;
        }

        bool setClipboardBytes(UINT format, const void* data, size_t bytes) {
            HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (!handle) return false;
            void* target = GlobalLock(handle);
            if (!target) {
                GlobalFree(handle);
                return false;
            }
            std::memcpy(target, data, bytes);
            GlobalUnlock(handle);
            if (!SetClipboardData(format, handle)) {
                GlobalFree(handle);
                return false;
            }
            return true;
        }
    }

    bool copyTableToClipboard(void* ownerHwnd, const std::string& htmlFragment,
                              const std::string& text) {
        const std::wstring wideText = utf8ToWide(text);
        const std::string cfHtml = buildCfHtml(htmlFragment);
        const UINT htmlFormat = RegisterClipboardFormatW(L"HTML Format");

        if (!OpenClipboard(static_cast<HWND>(ownerHwnd))) return false;
        bool copied = false;
        if (EmptyClipboard()) {
            const bool htmlOk = htmlFormat != 0 &&
                setClipboardBytes(htmlFormat, cfHtml.c_str(), cfHtml.size() + 1);
            const bool textOk = !wideText.empty() &&
                setClipboardBytes(CF_UNICODETEXT, wideText.c_str(),
                                  (wideText.size() + 1) * sizeof(wchar_t));
            copied = htmlOk || textOk;
        }
        CloseClipboard();
        return copied;
    }

} // namespace gui::clipboard
