// SPDX-License-Identifier: MPL-2.0
#include "thumbnail.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <system_error>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "stb_image.h"

namespace lab {
namespace {
namespace fs = std::filesystem;
constexpr uintmax_t kMaxCompressedBytes = 256ull * 1024 * 1024;
constexpr uint64_t kMaxPixels = 64ull * 1024 * 1024;

struct Source {
    std::vector<unsigned char> bytes;
    int width = 0, height = 0;
};
Source readSource(const fs::path& path) {
    Source s;
    std::error_code ec;
    auto size = fs::file_size(path, ec);
    if (ec || size == 0 || size > kMaxCompressedBytes) return s;
    FILE* file = std::fopen(path.string().c_str(), "rb");
    if (!file) return s;
    s.bytes.resize(size_t(size));
    auto read = std::fread(s.bytes.data(), 1, s.bytes.size(), file);
    std::fclose(file);
    if (read != s.bytes.size()) s.bytes.clear();
    return s;
}
bool isHdr(const fs::path& path) {
    auto ext = path.extension().string();
    for (auto& c : ext) c = char(std::tolower((unsigned char)c));
    return ext == ".hdr";
}
}

Thumbnail makeThumbnail(const fs::path& source, int size) {
    Thumbnail out;
    if (size < 1) return out;
    auto raw = readSource(source);
    if (raw.bytes.empty()) return out;
    if (!stbi_info_from_memory(raw.bytes.data(), int(raw.bytes.size()), &raw.width, &raw.height, nullptr)) return out;
    if (raw.width < 1 || raw.height < 1 || uint64_t(raw.width) * uint64_t(raw.height) > kMaxPixels) return out;

    std::vector<uint8_t> pixels(size_t(raw.width) * size_t(raw.height) * 4);
    if (isHdr(source)) {
        float* hdr = stbi_loadf_from_memory(raw.bytes.data(), int(raw.bytes.size()), &raw.width, &raw.height, nullptr, 4);
        if (!hdr) return out;
        for (size_t i = 0; i < pixels.size() / 4; ++i) {
            for (int c = 0; c < 3; ++c) {
                float v = std::max(0.0f, hdr[i * 4 + size_t(c)]);
                pixels[i * 4 + size_t(c)] = uint8_t(std::min(255.0f, 255.0f * v / (1.0f + v)));
            }
            pixels[i * 4 + 3] = 255;
        }
        stbi_image_free(hdr);
    } else {
        unsigned char* decoded = stbi_load_from_memory(raw.bytes.data(), int(raw.bytes.size()), &raw.width, &raw.height, nullptr, 4);
        if (!decoded) return out;
        std::copy(decoded, decoded + pixels.size(), pixels.begin());
        stbi_image_free(decoded);
    }

    out.width = raw.width; out.height = raw.height;
    if (raw.width <= size && raw.height <= size) { out.rgba = std::move(pixels); return out; }
    const double scale = double(size) / double(std::max(raw.width, raw.height));
    out.width = std::max(1, int(raw.width * scale));
    out.height = std::max(1, int(raw.height * scale));
    out.rgba.resize(size_t(out.width) * size_t(out.height) * 4);
    for (int ty = 0; ty < out.height; ++ty) {
        const int y0 = int(int64_t(ty) * raw.height / out.height);
        const int y1 = std::max(y0 + 1, int(int64_t(ty + 1) * raw.height / out.height));
        for (int tx = 0; tx < out.width; ++tx) {
            const int x0 = int(int64_t(tx) * raw.width / out.width);
            const int x1 = std::max(x0 + 1, int(int64_t(tx + 1) * raw.width / out.width));
            uint64_t sum[4] = {0, 0, 0, 0};
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x)
                    for (int c = 0; c < 4; ++c) sum[c] += pixels[(size_t(y) * raw.width + x) * 4 + size_t(c)];
            const uint64_t count = uint64_t(x1 - x0) * uint64_t(y1 - y0);
            for (int c = 0; c < 4; ++c)
                out.rgba[(size_t(ty) * out.width + tx) * 4 + size_t(c)] = uint8_t((sum[c] + count / 2) / count);
        }
    }
    return out;
}
}
