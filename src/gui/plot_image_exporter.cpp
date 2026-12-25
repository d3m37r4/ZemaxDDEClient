#include <algorithm>
#include <cstring>
#include <exception>
#include <format>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <nfd.h>

#include "lib/imgui/imgui.h"
#include "lib/imgui/backends/imgui_impl_opengl3.h"
// Declarations only: the entry points come from imgui_impl_opengl3.cpp's own
// IMGL3W_IMPL instance (extern imgl3wProcs) - defining the impl here would
// duplicate every symbol.
#include "lib/imgui/backends/imgui_impl_opengl3_loader.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "lib/imgui_test_engine/imgui_test_engine/thirdparty/stb/imstb_image_write.h"

#include "gui/plot_image_exporter.h"
#include "gui/plot_image_export_util.h"
#include "gui/notifications.h"
#include "logger/logger.h"

// Framebuffer enums/entry points are absent from the vendored loader (it is
// filtered to what imgui_impl_opengl3.cpp itself uses), so the exporter keeps
// its own copies and resolves the functions at first use.
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_FRAMEBUFFER_BINDING
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#endif
#ifndef GL_PACK_ALIGNMENT
#define GL_PACK_ALIGNMENT 0x0D05
#endif
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif

namespace gui::plot_export {
    namespace {
        constexpr int kMinExportSide = 16;
        // 8K per side is the ceiling: the side clamp alone bounds one capture
        // at 8192^2 pixels (256 MB RGBA readback).
        constexpr int kMaxExportSide = 8192;

        using GenFramebuffersFn = void (APIENTRY*)(GLsizei, GLuint*);
        using BindFramebufferFn = void (APIENTRY*)(GLenum, GLuint);
        using FramebufferTexture2DFn = void (APIENTRY*)(GLenum, GLenum, GLenum, GLuint, GLint);
        using CheckFramebufferStatusFn = GLenum (APIENTRY*)(GLenum);
        using DeleteFramebuffersFn = void (APIENTRY*)(GLsizei, const GLuint*);

        struct FramebufferApi {
            GenFramebuffersFn gen = nullptr;
            BindFramebufferFn bind = nullptr;
            FramebufferTexture2DFn texture = nullptr;
            CheckFramebufferStatusFn check = nullptr;
            DeleteFramebuffersFn destroy = nullptr;
        };

        FramebufferApi& framebufferApi() {
            static FramebufferApi api = [] {
                FramebufferApi loaded;
                loaded.gen = reinterpret_cast<GenFramebuffersFn>(
                    imgl3wGetProcAddress("glGenFramebuffers"));
                loaded.bind = reinterpret_cast<BindFramebufferFn>(
                    imgl3wGetProcAddress("glBindFramebuffer"));
                loaded.texture = reinterpret_cast<FramebufferTexture2DFn>(
                    imgl3wGetProcAddress("glFramebufferTexture2D"));
                loaded.check = reinterpret_cast<CheckFramebufferStatusFn>(
                    imgl3wGetProcAddress("glCheckFramebufferStatus"));
                loaded.destroy = reinterpret_cast<DeleteFramebuffersFn>(
                    imgl3wGetProcAddress("glDeleteFramebuffers"));
                return loaded;
            }();
            return api;
        }

        Job g_job;
        bool g_hasJob = false;

        GLuint g_fbo = 0;
        GLuint g_texture = 0;
        int g_targetWidth = 0;
        int g_targetHeight = 0;

        void destroyTarget() {
            FramebufferApi& api = framebufferApi();
            if (g_fbo && api.destroy) {
                api.destroy(1, &g_fbo);
            }
            if (g_texture) {
                glDeleteTextures(1, &g_texture);
            }
            g_fbo = 0;
            g_texture = 0;
            g_targetWidth = 0;
            g_targetHeight = 0;
        }

        bool ensureTarget(int width, int height) {
            FramebufferApi& api = framebufferApi();
            if (!api.gen || !api.bind || !api.texture || !api.check || !api.destroy) {
                return false;
            }
            if (g_fbo && g_targetWidth == width && g_targetHeight == height) {
                return true;
            }
            destroyTarget();

            glGenTextures(1, &g_texture);
            glBindTexture(GL_TEXTURE_2D, g_texture);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

            api.gen(1, &g_fbo);
            api.bind(GL_FRAMEBUFFER, g_fbo);
            api.texture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_texture, 0);
            const bool complete = api.check(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            api.bind(GL_FRAMEBUFFER, 0);
            if (!complete) {
                destroyTarget();
                return false;
            }
            g_targetWidth = width;
            g_targetHeight = height;
            return true;
        }

        // glReadPixels returns bottom-up rows; the encoders expect top-down.
        // The encoder follows the path extension; BMP is written as 24-bit
        // because 32-bit BMP is not handled by every viewer.
        bool writeImage(const std::string& path, int width, int height,
                        const std::vector<unsigned char>& pixels) {
            const int stride = width * 4;
            switch (imageFormatFromPath(path)) {
                case ImageFormat::Png:
                    return stbi_write_png(path.c_str(), width, height, 4,
                                          pixels.data(), stride) == 1;
                case ImageFormat::Jpeg:
                    return stbi_write_jpg(path.c_str(), width, height, 4,
                                          pixels.data(), 90) == 1;
                case ImageFormat::Bmp: {
                    std::vector<unsigned char> rgb(static_cast<size_t>(width) * height * 3);
                    for (size_t i = 0, j = 0; j < rgb.size(); i += 4, j += 3) {
                        rgb[j] = pixels[i];
                        rgb[j + 1] = pixels[i + 1];
                        rgb[j + 2] = pixels[i + 2];
                    }
                    return stbi_write_bmp(path.c_str(), width, height, 3, rgb.data()) == 1;
                }
                case ImageFormat::Unknown:
                    return false;
            }
            return false;
        }

        bool setClipboardBytes(UINT format, const void* data, size_t bytes) {
            HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (!handle) {
                return false;
            }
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

        // Puts the top-down RGBA frame on the clipboard in two formats: CF_DIB
        // (Word/Excel/Paint) and the registered PNG format (browsers, modern
        // Office). Either one succeeding counts as a copy.
        bool copyImageToClipboard(const std::vector<unsigned char>& pixels, int width, int height) {
            const std::vector<unsigned char> dib = buildClipboardDib(pixels, width, height);
            if (dib.empty()) {
                return false;
            }
            int pngSize = 0;
            unsigned char* png = stbi_write_png_to_mem(pixels.data(), width * 4,
                                                       width, height, 4, &pngSize);
            if (!OpenClipboard(nullptr)) {
                if (png) STBIW_FREE(png);
                return false;
            }
            bool copied = false;
            if (EmptyClipboard()) {
                const bool dibOk = setClipboardBytes(CF_DIB, dib.data(), dib.size());
                bool pngOk = false;
                if (png && pngSize > 0) {
                    const UINT pngFormat = RegisterClipboardFormatW(L"PNG");
                    if (pngFormat != 0) {
                        pngOk = setClipboardBytes(pngFormat, png, static_cast<size_t>(pngSize));
                    }
                }
                copied = dibOk || pngOk;
            }
            CloseClipboard();
            if (png) STBIW_FREE(png);
            return copied;
        }
    }

    void queueJob(const Job& job) {
        g_job = job;
        g_hasJob = true;
    }

    void renderPendingJob() {
        if (!g_hasJob) {
            return;
        }
        Job job = g_job;
        g_hasJob = false;

        auto log = [&job](std::string message) {
            if (job.logger) {
                job.logger->addLog(message);
            }
        };

        const char* action = job.toClipboard ? "copy" : "export";
        if (!job.drawList) {
            log(std::format("[GUI] Plot image {} skipped: no draw list captured", action));
            return;
        }
        if (job.displaySize.x <= 0.0f || job.displaySize.y <= 0.0f) {
            log(std::format("[GUI] Plot image {} skipped: empty plot rect", action));
            return;
        }
        const int width = std::clamp(job.targetWidth, kMinExportSide, kMaxExportSide);
        const int height = std::clamp(job.targetHeight, kMinExportSide, kMaxExportSide);
        GLint maxTextureSize = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
        if (maxTextureSize > 0 && (width > maxTextureSize || height > maxTextureSize)) {
            log(std::format("[GUI] Plot image {} skipped: {}x{} exceeds the GPU limit of {} px",
                            action, width, height, maxTextureSize));
            return;
        }
        if (!job.toClipboard && imageFormatFromPath(job.targetPath) == ImageFormat::Unknown) {
            log(std::format("[GUI] Plot image export skipped: unsupported file type '{}'",
                            job.targetPath));
            return;
        }
        if (!ensureTarget(width, height)) {
            log(std::format("[GUI] Plot image {} failed: cannot create {}x{} offscreen target",
                            action, width, height));
            return;
        }

        GLint previousFbo = 0;
        GLint previousViewport[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFbo);
        glGetIntegerv(GL_VIEWPORT, previousViewport);
        framebufferApi().bind(GL_FRAMEBUFFER, g_fbo);
        glViewport(0, 0, width, height);
        const ImVec4 background = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
        glClearColor(background.x, background.y, background.z, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        ImDrawData drawData;
        drawData.Valid = true;
        drawData.AddDrawList(job.drawList);
        drawData.DisplayPos = job.displayPos;
        drawData.DisplaySize = job.displaySize;
        drawData.FramebufferScale = ImVec2(static_cast<float>(width) / job.displaySize.x,
                                           static_cast<float>(height) / job.displaySize.y);
        drawData.Textures = ImGui::GetDrawData() ? ImGui::GetDrawData()->Textures : nullptr;
        ImGui_ImplOpenGL3_RenderDrawData(&drawData);

        std::vector<unsigned char> pixels(
            static_cast<size_t>(width) * static_cast<size_t>(height) * 4, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        framebufferApi().bind(GL_FRAMEBUFFER, static_cast<GLuint>(previousFbo));
        glViewport(previousViewport[0], previousViewport[1],
                   previousViewport[2], previousViewport[3]);
        flipRows(pixels, width, height);

        if (job.toClipboard) {
            if (!copyImageToClipboard(pixels, width, height)) {
                log(std::format("[GUI] Plot image copy failed: clipboard unavailable ({}x{})",
                                width, height));
                notify::error(i18n::tr("Copy failed"));
                return;
            }
            log(std::format("[GUI] Plot image copied to clipboard ({}x{})", width, height));
            notify::success(i18n::tr("Image copied to clipboard"));
            return;
        }

        if (!writeImage(job.targetPath, width, height, pixels)) {
            log(std::format("[GUI] Plot image write failed: {}", job.targetPath));
            return;
        }
        log(std::format("[GUI] Plot image saved to {} ({}x{})", job.targetPath, width, height));
        const size_t slash = job.targetPath.find_last_of("/\\");
        notify::success(i18n::trFormat("Image saved: {}",
            slash == std::string::npos ? job.targetPath : job.targetPath.substr(slash + 1)));
    }

    void shutdown() {
        destroyTarget();
    }

    bool chooseSavePath(Logger& logger, const std::string& defaultName, std::string& outPath) {
        static const nfdu8filteritem_t kFormats[] = {
            {"PNG image", "png"},
            {"JPEG image", "jpg,jpeg"},
            {"Windows Bitmap", "bmp"},
        };
        const nfdsavedialogu8args_t args = {
            kFormats, static_cast<nfdfiltersize_t>(IM_ARRAYSIZE(kFormats)),
            nullptr, defaultName.c_str(), {}, nullptr, nullptr, nullptr};
        nfdu8char_t* path = nullptr;
        const nfdresult_t result = NFD_SaveDialogU8_With(&path, &args);
        if (result == NFD_CANCEL) {
            return false;
        }
        if (result == NFD_ERROR || !path) {
            logger.addLog(std::format("[GUI] Save dialog failed: {}",
                                      NFD_GetError() ? NFD_GetError() : "unknown NFD error"));
            return false;
        }
        outPath = reinterpret_cast<const char*>(path);
        NFD_FreePathU8(path);

        // The dialog may return an extensionless path (file type set via the
        // filter dropdown); fall back to PNG, the encoder follows the
        // extension resolved in writeImage().
        const size_t slashPos = outPath.find_last_of("/\\");
        const size_t dotPos = outPath.find_last_of('.');
        const bool hasExtension = dotPos != std::string::npos &&
                                  (slashPos == std::string::npos || dotPos > slashPos);
        if (!hasExtension) {
            outPath += ".png";
        }
        return true;
    }

    void requestSave(Logger& logger, const char* kind, const app::models::SurfaceData& surface,
                     ImDrawList* drawList, const ImVec2& plotPos, const ImVec2& plotSize,
                     const ImVec2& resolution) {
        try {
            std::string path;
            if (!chooseSavePath(logger, defaultImageName(kind, surface), path)) {
                return;
            }
            Job job;
            job.drawList = drawList;
            job.displayPos = plotPos;
            job.displaySize = plotSize;
            job.targetWidth = static_cast<int>(resolution.x);
            job.targetHeight = static_cast<int>(resolution.y);
            job.targetPath = std::move(path);
            job.logger = &logger;
            queueJob(job);
        } catch (const std::exception& ex) {
            logger.addLog(std::format("[GUI] Plot image save threw: {}", ex.what()));
        }
    }

    void requestCopyToClipboard(Logger& logger, ImDrawList* drawList,
                                const ImVec2& plotPos, const ImVec2& plotSize,
                                const ImVec2& resolution) {
        try {
            Job job;
            job.drawList = drawList;
            job.displayPos = plotPos;
            job.displaySize = plotSize;
            job.targetWidth = static_cast<int>(resolution.x);
            job.targetHeight = static_cast<int>(resolution.y);
            job.toClipboard = true;
            job.logger = &logger;
            queueJob(job);
        } catch (const std::exception& ex) {
            logger.addLog(std::format("[GUI] Plot image copy threw: {}", ex.what()));
        }
    }
}
