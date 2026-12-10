// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>
namespace lab {
struct Thumbnail {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba; // width * height * 4; empty when the source cannot be decoded
};
// Decodes an image source and box-filters it to fit within size×size, preserving
// aspect ratio. Small sources are never upscaled. Unsupported or corrupt files
// yield an empty thumbnail so the browser can fall back to a kind glyph.
Thumbnail makeThumbnail(const std::filesystem::path& source, int size);
}
