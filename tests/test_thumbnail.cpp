// SPDX-License-Identifier: MPL-2.0
#include "asset_browser/thumbnail.hpp"
#include "core/json.hpp"
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace lab;
namespace fs = std::filesystem;
#define CHECK(x) do {if(!(x))throw std::runtime_error("Failed: " #x);}while(0)
namespace {
void writeBytes(const fs::path& path, const unsigned char* data, size_t size) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data), std::streamsize(size));
    out.close(); CHECK(bool(out));
}
void pixel(const Thumbnail& t, int x, int y, int r, int g, int b, int tolerance = 0) {
    CHECK(x < t.width && y < t.height);
    const auto* p = t.rgba.data() + (size_t(y) * t.width + x) * 4;
    CHECK(std::abs(int(p[0]) - r) <= tolerance && std::abs(int(p[1]) - g) <= tolerance &&
          std::abs(int(p[2]) - b) <= tolerance && p[3] == 255);
}
}
int main() {
    auto root = fs::temp_directory_path() / ("sagelab-thumb-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        fs::create_directories(root);
        // 4×4 PNG: red/green/blue/white 2×2 quadrants.
        const unsigned char png[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,4,0,0,0,4,8,2,0,0,0,38,147,9,41,0,0,0,24,73,68,65,84,120,218,99,248,207,192,0,68,12,255,145,16,140,2,211,16,128,194,1,0,238,83,23,233,4,41,95,201,0,0,0,0,73,69,78,68,174,66,96,130};
        writeBytes(root/"quad.png", png, sizeof(png));
        auto down = makeThumbnail(root/"quad.png", 2);
        CHECK(down.width == 2 && down.height == 2 && down.rgba.size() == 16);
        pixel(down, 0, 0, 255, 0, 0); pixel(down, 1, 0, 0, 255, 0);
        pixel(down, 0, 1, 0, 0, 255); pixel(down, 1, 1, 255, 255, 255);
        auto full = makeThumbnail(root/"quad.png", 64);
        CHECK(full.width == 4 && full.height == 4); // never upscales
        pixel(full, 3, 3, 255, 255, 255);
        CHECK(makeThumbnail(root/"quad.png", 0).rgba.empty());

        // 8×4 uncompressed TGA, top-left origin: left half red, right half blue.
        unsigned char tga[18 + 8 * 4 * 4] = {0,0,2,0,0,0,0,0,0,0,0,0,8,0,4,0,32,0x20};
        for (int y = 0; y < 4; ++y) for (int x = 0; x < 8; ++x) {
            auto* p = tga + 18 + (size_t(y) * 8 + x) * 4;
            p[0] = x < 4 ? 0 : 255; p[1] = 0; p[2] = x < 4 ? 255 : 0; p[3] = 255;
        }
        writeBytes(root/"halves.tga", tga, sizeof(tga));
        auto wide = makeThumbnail(root/"halves.tga", 4);
        CHECK(wide.width == 4 && wide.height == 2); // aspect preserved
        pixel(wide, 0, 0, 255, 0, 0); pixel(wide, 3, 1, 0, 0, 255);

        // 2×2 Radiance HDR, flat RGBE scanlines; Reinhard tonemap of ~1.0 lands near 127.
        const char* hdrHeader = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 2\n";
        std::ofstream hdr(root/"probe.hdr", std::ios::binary);
        hdr.write(hdrHeader, std::streamsize(std::strlen(hdrHeader)));
        const unsigned char rgbe[16] = {255,0,0,128, 0,255,0,128, 0,0,255,128, 255,255,255,128};
        hdr.write(reinterpret_cast<const char*>(rgbe), 16); hdr.close();
        auto radiance = makeThumbnail(root/"probe.hdr", 8);
        CHECK(radiance.width == 2 && radiance.height == 2);
        pixel(radiance, 0, 0, 127, 0, 0, 1); pixel(radiance, 1, 1, 127, 127, 127, 1);

        writeBytes(root/"corrupt.png", reinterpret_cast<const unsigned char*>("not an image"), 12);
        CHECK(makeThumbnail(root/"corrupt.png", 32).rgba.empty());
        CHECK(makeThumbnail(root/"missing.png", 32).rgba.empty());
        fs::remove_all(root);
        std::cout << "Thumbnail regressions passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << "\nFixture: " << root << "\n"; return 1; }
}
