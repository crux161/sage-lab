// SPDX-License-Identifier: MPL-2.0
#include "sdk_header.hpp"
#include "core/json.hpp"
#include <cctype>
#include <stdexcept>

namespace lab::sdk_header {
namespace {
std::string stripComments(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '*') {
            auto close = text.find("*/", i + 2);
            if (close == std::string::npos) break;
            i = close + 1; out += ' ';
        } else if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            auto newline = text.find('\n', i);
            if (newline == std::string::npos) break;
            i = newline - 1;
        } else out += text[i];
    }
    return out;
}
std::string compact(const std::string& text) {
    std::string out;
    for (char c : text) if (!std::isspace(static_cast<unsigned char>(c))) out += c;
    return out;
}
}
std::string declaration(const std::filesystem::path& header, const std::string& begin, const std::string& end) {
    const auto text = compact(stripComments(readText(header)));
    const auto first = compact(begin), last = compact(end);
    auto start = text.find(first);
    if (start == std::string::npos) throw std::runtime_error("SDK header " + header.filename().string() + " has no " + begin);
    auto finish = text.find(last, start + first.size());
    if (finish == std::string::npos) throw std::runtime_error("SDK header " + header.filename().string() + " has an incomplete " + begin);
    return text.substr(start, finish + last.size() - start);
}
void require(const std::filesystem::path& header, const std::string& begin, const std::string& end,
             const std::string& expected, const std::string& what) {
    if (declaration(header, begin, end) != expected)
        throw std::runtime_error("This SDK has an unsupported " + what + " layout; the editor will not guess its ABI");
}
}
