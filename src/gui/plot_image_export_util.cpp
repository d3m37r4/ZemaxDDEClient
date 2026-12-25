#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <format>

#include "gui/plot_image_export_util.h"
#include "app/models/surface_data.h"

namespace gui::plot_export {

    std::string defaultImageName(const char* kind, const app::models::SurfaceData& surface) {
        std::string angle = std::format("{:.2f}", surface.angle);
        if (angle.find('.') != std::string::npos) {
            while (angle.back() == '0') angle.pop_back();
            if (angle.back() == '.') angle.pop_back();
        }
        std::string name = std::format("{}_surf{}_{}deg", kind, surface.id, angle);
        if (surface.sourceSlot >= 0) {
            name += std::format("_slot{}", surface.sourceSlot);
        }
        return name;
    }

    ImageFormat imageFormatFromPath(const std::string& path) {
        const size_t dotPos = path.find_last_of('.');
        const size_t slashPos = path.find_last_of("/\\");
        if (dotPos == std::string::npos ||
            (slashPos != std::string::npos && dotPos < slashPos)) {
            return ImageFormat::Unknown;
        }
        std::string ext = path.substr(dotPos + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == "png") return ImageFormat::Png;
        if (ext == "jpg" || ext == "jpeg") return ImageFormat::Jpeg;
        if (ext == "bmp") return ImageFormat::Bmp;
        return ImageFormat::Unknown;
    }

    std::vector<unsigned char> buildClipboardDib(const std::vector<unsigned char>& rgba,
                                                 int width, int height) {
        if (width <= 0 || height <= 0) {
            return {};
        }
        const size_t srcStride = static_cast<size_t>(width) * 4;
        if (rgba.size() < srcStride * static_cast<size_t>(height)) {
            return {};
        }
        const size_t dstStride = (static_cast<size_t>(width) * 3 + 3) & ~static_cast<size_t>(3);
        const size_t pixelBytes = dstStride * static_cast<size_t>(height);
        std::vector<unsigned char> out(40 + pixelBytes, 0);
        auto put16 = [&out](size_t at, uint16_t value) {
            out[at] = static_cast<unsigned char>(value & 0xff);
            out[at + 1] = static_cast<unsigned char>((value >> 8) & 0xff);
        };
        auto put32 = [&out](size_t at, uint32_t value) {
            out[at] = static_cast<unsigned char>(value & 0xff);
            out[at + 1] = static_cast<unsigned char>((value >> 8) & 0xff);
            out[at + 2] = static_cast<unsigned char>((value >> 16) & 0xff);
            out[at + 3] = static_cast<unsigned char>((value >> 24) & 0xff);
        };
        put32(0, 40);                                    // biSize
        put32(4, static_cast<uint32_t>(width));          // biWidth
        put32(8, static_cast<uint32_t>(height));         // biHeight (+ = bottom-up)
        put16(12, 1);                                    // biPlanes
        put16(14, 24);                                   // biBitCount
        put32(16, 0);                                    // BI_RGB
        put32(20, static_cast<uint32_t>(pixelBytes));    // biSizeImage
        for (int y = 0; y < height; ++y) {
            const size_t srcRow = static_cast<size_t>(y) * srcStride;
            const size_t dstRow = 40 + static_cast<size_t>(height - 1 - y) * dstStride;
            for (int x = 0; x < width; ++x) {
                const size_t s = srcRow + static_cast<size_t>(x) * 4;
                const size_t d = dstRow + static_cast<size_t>(x) * 3;
                out[d] = rgba[s + 2];
                out[d + 1] = rgba[s + 1];
                out[d + 2] = rgba[s];
            }
        }
        return out;
    }

    void flipRows(std::vector<unsigned char>& pixels, int width, int height) {
        if (width <= 0 || height <= 0) {
            return;
        }
        const size_t stride = static_cast<size_t>(width) * 4;
        if (pixels.size() < stride * static_cast<size_t>(height)) {
            return;
        }
        std::vector<unsigned char> line(stride, 0);
        unsigned char* top = pixels.data();
        unsigned char* bottom = pixels.data() + stride * static_cast<size_t>(height - 1);
        for (int i = 0; i < height / 2; ++i) {
            std::memcpy(line.data(), top, stride);
            std::memcpy(top, bottom, stride);
            std::memcpy(bottom, line.data(), stride);
            top += stride;
            bottom -= stride;
        }
    }

}
