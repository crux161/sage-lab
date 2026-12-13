// SPDX-License-Identifier: MPL-2.0
#include "scene.hpp"
#include "play.hpp"
#include <openssl/rand.h>
#include <cctype>
#include <stdexcept>

namespace lab {
std::string formatGuid(Guid guid) {
    // Byte order matches SAGE's canonical UUID text: hi word first.
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (int i = 0; i < 32; ++i) {
        if (i == 8 || i == 12 || i == 16 || i == 20) out += '-';
        const uint64_t word = i < 16 ? guid.hi : guid.lo;
        out += hex[(word >> (60 - 4 * (i % 16))) & 15];
    }
    return out;
}
std::optional<Guid> parseGuid(const std::string& text) {
    if (text.size() != 36) return std::nullopt;
    Guid guid;
    int digit = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (c != '-') return std::nullopt; continue; }
        if (!std::isxdigit(static_cast<unsigned char>(c))) return std::nullopt;
        const uint64_t v = uint64_t(std::isdigit(static_cast<unsigned char>(c)) ? c - '0' : std::tolower(static_cast<unsigned char>(c)) - 'a' + 10);
        (digit < 16 ? guid.hi : guid.lo) = ((digit < 16 ? guid.hi : guid.lo) << 4) | v;
        ++digit;
    }
    return guid;
}
Guid randomGuid() {
    Guid guid;
    do {
        unsigned char bytes[16];
        if (RAND_bytes(bytes, 16) != 1) throw std::runtime_error("Cannot create an entity identity");
        guid = {};
        for (int i = 0; i < 8; ++i) { guid.hi = (guid.hi << 8) | bytes[i]; guid.lo = (guid.lo << 8) | bytes[8 + i]; }
    } while (guid.null());
    return guid;
}
std::string SceneRuntime::playSupport() const { return "This engine cannot play scenes"; }
std::unique_ptr<PlaySession> SceneRuntime::play(const std::vector<uint8_t>&, const PlayOptions&) {
    throw std::runtime_error(playSupport());
}
}
