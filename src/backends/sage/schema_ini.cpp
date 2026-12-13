// SPDX-License-Identifier: MPL-2.0
#include "schema_ini.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace lab::sage_ini {
namespace {
// The pack compiler's trim set (trim_str in sage_pack_lib.cpp).
bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool hexStyle(const std::string& s) { return s.size() > 1 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'); }
char suffix(const std::string& s) { return !s.empty() && (s.back() == 'u' || s.back() == 'U') ? s.back() : 0; }
std::string integer(uint32_t v, bool hex) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, hex ? "0x%X" : "%u", v);
    return buffer;
}
}

std::vector<std::vector<Span>> locate(const std::string& text) {
    std::vector<std::vector<Span>> structs;
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t newline = text.find('\n', pos);
        const size_t lineEnd = newline == std::string::npos ? text.size() : newline;
        size_t a = pos, b = lineEnd;
        pos = newline == std::string::npos ? text.size() : newline + 1;
        while (a < b && space(text[a])) ++a;
        while (b > a && space(text[b - 1])) --b;
        if (a == b || text[a] == '#' || text[a] == ';') continue;
        if (text[a] == '[' && text[b - 1] == ']') { structs.emplace_back(); continue; }
        if (text[a] == '@') continue;
        const size_t eq = text.find('=', a);
        if (eq == std::string::npos || eq >= b || structs.empty()) continue;
        size_t keyEnd = eq;
        while (keyEnd > a && space(text[keyEnd - 1])) --keyEnd;
        size_t v = eq + 1;
        while (v < b && space(text[v])) ++v;
        if (keyEnd == a || v >= b) continue; // the compiler skips an empty key or value
        structs.back().push_back({v, b});
    }
    return structs;
}

std::string token(const Field& f, const Value& value, const std::string& original) {
    switch (f.type) {
    case FieldType::F32: {
        const float v = value.get<float>();
        if (!std::isfinite(v)) throw std::runtime_error(f.name + " must be a finite number");
        // The compiler reads floats with strtod; this text reads back as the same bits.
        return numberText(double(v), true);
    }
    case FieldType::U32: {
        const char s = suffix(original);
        return integer(value.get<uint32_t>(), hexStyle(original)) + (s ? s : 'u');
    }
    case FieldType::Enum: case FieldType::Flags: {
        // Any integer text works: @enum/@flags re-read it with strtoul.
        const char s = suffix(original);
        return integer(value.get<uint32_t>(), hexStyle(original)) + (s ? std::string(1, s) : std::string());
    }
    case FieldType::Str:
        if (value.text.find_first_of(std::string("\n\r\0", 3)) != std::string::npos)
            throw std::runtime_error(f.name + " must be a single line of text");
        return "\"" + value.text + "\"";
    default:
        throw std::runtime_error(f.name + " is a " + typeName(f.type) + " field, which schema INI files cannot hold");
    }
}

std::string rewrite(const std::string& text, const Schema& compiled, const Schema& edited) {
    const auto spans = locate(text);
    auto mismatch = [] { return std::runtime_error("The schema file no longer matches what was compiled; reload it before saving"); };
    if (spans.size() != compiled.structs.size() || edited.structs.size() != compiled.structs.size()) throw mismatch();
    std::string out;
    size_t copied = 0;
    for (size_t s = 0; s < spans.size(); ++s) {
        const auto& before = compiled.structs[s];
        const auto& after = edited.structs[s];
        if (spans[s].size() != before.fields.size() || after.fields.size() != before.fields.size() ||
            before.records.size() != 1 || after.records.size() != 1)
            throw mismatch();
        for (size_t f = 0; f < spans[s].size(); ++f) {
            if (after.fields[f].type != before.fields[f].type) throw mismatch();
            if (after.records[0][f] == before.records[0][f]) continue;
            const auto [begin, end] = spans[s][f];
            out.append(text, copied, begin - copied);
            out += token(after.fields[f], after.records[0][f], text.substr(begin, end - begin));
            copied = end;
        }
    }
    out.append(text, copied, std::string::npos);
    return out;
}
}
