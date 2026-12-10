// SPDX-License-Identifier: MPL-2.0
#include "schema.hpp"
#include "scene.hpp"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace lab {
namespace {
constexpr double radToDeg = 57.295779513082320876798154814105;
bool isFloat(FieldType t) {
    switch (t) {
    case FieldType::F32: case FieldType::Vec2: case FieldType::Vec3: case FieldType::Vec4:
    case FieldType::Quat: case FieldType::ColorRgb: case FieldType::ColorRgba: return true;
    default: return false;
    }
}
std::string shortest(double v, bool single) { return numberText(v, single); }
std::string hex(uint64_t v) {
    char buffer[24];
    std::snprintf(buffer, sizeof buffer, "0x%llX", static_cast<unsigned long long>(v));
    return buffer;
}
// Every lane of the value as a double, for bounds and display.
std::vector<double> lanes(const Field& f, const Value& v) {
    std::vector<double> out;
    switch (f.type) {
    case FieldType::U32: case FieldType::Enum: case FieldType::Flags: case FieldType::Bool: out.push_back(v.get<uint32_t>()); break;
    case FieldType::I32: out.push_back(v.get<int32_t>()); break;
    case FieldType::U64: out.push_back(double(v.get<uint64_t>())); break;
    case FieldType::I64: out.push_back(double(v.get<int64_t>())); break;
    case FieldType::F64: out.push_back(v.get<double>()); break;
    default:
        if (isFloat(f.type)) for (uint32_t i = 0; i < components(f.type); ++i) out.push_back(v.get<float>(i));
    }
    return out;
}
std::string bound(const Field& f, double v) {
    const bool degrees = f.has(hint::AngleDegrees);
    std::string s = shortest(degrees ? v * radToDeg : v, f.type != FieldType::F64);
    if (degrees) return s + "°";
    return f.units.empty() ? s : s + " " + f.units;
}
uint64_t clampU(double v, uint64_t max) {
    if (!(v > 0)) return 0;
    if (v >= double(max)) return max;
    return uint64_t(v);
}
int64_t clampI(double v, int64_t min, int64_t max) {
    if (std::isnan(v)) return 0;
    if (v <= double(min)) return min;
    if (v >= double(max)) return max;
    return int64_t(v);
}
}

std::string numberText(double v, bool single) {
    auto same = [&](const char* text) {
        const double back = std::strtod(text, nullptr);
        if (!single) return std::memcmp(&back, &v, sizeof v) == 0;
        const float a = float(back), b = float(v);
        return std::memcmp(&a, &b, sizeof a) == 0;
    };
    char buffer[64];
    for (int precision = 1; precision <= (single ? 9 : 17); ++precision) {
        std::snprintf(buffer, sizeof buffer, "%.*g", precision, v);
        if (same(buffer)) break;
    }
    // "%g" switches to exponents early ("3e+01"); prefer plain digits where they stay short.
    if (std::strchr(buffer, 'e') && std::fabs(v) >= 1e-4 && std::fabs(v) < 1e9) {
        char plain[64];
        for (int decimals = 0; decimals <= 20; ++decimals) {
            std::snprintf(plain, sizeof plain, "%.*f", decimals, v);
            if (same(plain)) return plain;
        }
    }
    return buffer;
}
uint32_t fieldSize(FieldType t) {
    switch (t) {
    case FieldType::U32: case FieldType::I32: case FieldType::F32: case FieldType::Str: case FieldType::Bool:
    case FieldType::Enum: case FieldType::Flags: return 4;
    case FieldType::U64: case FieldType::I64: case FieldType::F64: case FieldType::Vec2: return 8;
    case FieldType::Vec3: case FieldType::ColorRgb: return 12;
    case FieldType::Vec4: case FieldType::Quat: case FieldType::ColorRgba: case FieldType::Guid: case FieldType::AssetRef: return 16;
    }
    return 0;
}
const char* typeName(FieldType t) {
    static const char* names[] = {"?", "u32", "i32", "f32", "string", "u64", "bool", "i64", "f64", "vec2", "vec3", "vec4",
                                  "quat", "rgb", "rgba", "enum", "flags", "guid", "asset"};
    const auto i = size_t(t);
    return i < sizeof names / sizeof *names ? names[i] : "?";
}
uint32_t components(FieldType t) {
    switch (t) {
    case FieldType::Vec2: return 2;
    case FieldType::Vec3: case FieldType::ColorRgb: return 3;
    case FieldType::Vec4: case FieldType::Quat: case FieldType::ColorRgba: return 4;
    default: return 1;
    }
}
std::string Field::label() const {
    if (!display.empty() && display != name) return display;
    std::string base = name;
    // "mass_kg" with units "kg" reads as "Mass"; the units are shown beside the value.
    if (!units.empty() && base.size() > units.size() + 1 && base.compare(base.size() - units.size() - 1, std::string::npos, "_" + units) == 0)
        base.resize(base.size() - units.size() - 1);
    for (auto& c : base) if (c == '_' || c == '-') c = ' ';
    if (!base.empty()) base[0] = char(std::toupper(static_cast<unsigned char>(base[0])));
    return base;
}

Record decode(const SchemaStruct& s, const std::vector<uint8_t>& bytes) {
    if (bytes.size() != s.stride) throw std::runtime_error(s.name + " data is " + std::to_string(bytes.size()) + " bytes, not " + std::to_string(s.stride));
    Record out;
    for (const auto& f : s.fields) {
        const auto size = fieldSize(f.type);
        if (f.type == FieldType::Str || !size) throw std::runtime_error(s.name + "." + f.name + " has no fixed-layout form");
        if (size_t(f.offset) + size > bytes.size()) throw std::runtime_error(s.name + "." + f.name + " lies outside the record");
        Value v;
        v.bytes.assign(bytes.begin() + f.offset, bytes.begin() + f.offset + size);
        out.push_back(std::move(v));
    }
    return out;
}
void encode(const SchemaStruct& s, const Record& record, std::vector<uint8_t>& bytes) {
    if (record.size() != s.fields.size() || bytes.size() != s.stride) throw std::runtime_error(s.name + " record does not match its layout");
    for (size_t i = 0; i < record.size(); ++i) {
        const auto& f = s.fields[i];
        const auto size = fieldSize(f.type);
        if (f.type == FieldType::Str || record[i].bytes.size() != size || size_t(f.offset) + size > bytes.size())
            throw std::runtime_error(s.name + "." + f.name + " cannot be stored at its offset");
        std::memcpy(bytes.data() + f.offset, record[i].bytes.data(), size);
    }
}
Value defaultValue(const Field& f) {
    const double d = f.defaultValue;
    Value v;
    v.bytes.resize(f.type == FieldType::Str ? 0 : fieldSize(f.type));
    switch (f.type) {
    case FieldType::U32: case FieldType::Enum: case FieldType::Flags: v.set(uint32_t(clampU(d, UINT32_MAX))); break;
    case FieldType::Bool: v.set(uint32_t(d != 0)); break;
    case FieldType::I32: v.set(int32_t(clampI(d, INT32_MIN, INT32_MAX))); break;
    case FieldType::U64: v.set(clampU(d, UINT64_MAX)); break;
    case FieldType::I64: v.set(clampI(d, INT64_MIN, INT64_MAX)); break;
    case FieldType::F64: v.set(d); break;
    case FieldType::Quat: v = Value::of<float>({0, 0, 0, 1}); break;
    case FieldType::ColorRgba: v = Value::of<float>({float(d), float(d), float(d), 1}); break;
    default:
        if (isFloat(f.type)) for (uint32_t i = 0; i < components(f.type); ++i) v.set(float(d), i);
    }
    return v;
}
std::string format(const Field& f, const Value& v) {
    if (f.type == FieldType::Str) return v.text;
    if (v.bytes.size() != fieldSize(f.type)) return "?";
    if (f.type == FieldType::Guid || f.type == FieldType::AssetRef) return formatGuid({v.get<uint64_t>(0), v.get<uint64_t>(1)});
    if (f.type == FieldType::Bool) return v.get<uint32_t>() ? "true" : "false";
    if (f.type == FieldType::Enum) {
        const auto u = v.get<uint32_t>();
        for (const auto& c : f.choices) if (c.value == u) return c.label;
        return std::to_string(u);
    }
    if (f.type == FieldType::Flags) {
        uint64_t rest = v.get<uint32_t>();
        if (f.choices.empty()) return hex(rest);
        std::string out;
        for (const auto& c : f.choices) if (c.value && (rest & c.value) == c.value) { out += (out.empty() ? "" : " | ") + c.label; rest &= ~c.value; }
        if (rest) out += (out.empty() ? "" : " | ") + hex(rest);
        return out.empty() ? "None" : out;
    }
    const auto values = lanes(f, v);
    const bool degrees = f.has(hint::AngleDegrees);
    std::string out;
    for (size_t i = 0; i < values.size(); ++i) {
        if (i) out += ", ";
        const double x = degrees ? values[i] * radToDeg : values[i];
        if (f.type == FieldType::U64) out += std::to_string(v.get<uint64_t>());
        else if (f.type == FieldType::I64) out += std::to_string(v.get<int64_t>());
        else out += shortest(x, f.type != FieldType::F64);
    }
    if (values.size() > 1) out = "(" + out + ")";
    if (degrees) return out + "°";
    return f.units.empty() ? out : out + " " + f.units;
}
std::string explain(const Field& f, const Value& v) {
    if (f.type == FieldType::Str) return v.text.find('\0') == std::string::npos ? "" : "cannot contain a NUL character";
    if (v.bytes.size() != fieldSize(f.type)) return "has the wrong size for " + std::string(typeName(f.type));
    if (f.type == FieldType::Bool && v.get<uint32_t>() > 1) return "must be on or off";
    if (f.type == FieldType::Enum && !f.choices.empty()) {
        const auto u = v.get<uint32_t>();
        std::string names;
        for (const auto& c : f.choices) { if (c.value == u) return ""; names += (names.empty() ? "" : ", ") + c.label; }
        return "must be one of " + names;
    }
    if (f.type == FieldType::Flags && !f.choices.empty()) {
        uint64_t allowed = 0;
        for (const auto& c : f.choices) allowed |= c.value;
        const uint64_t extra = v.get<uint32_t>() & ~allowed;
        return extra ? "sets bits no flag defines (" + hex(extra) + ")" : "";
    }
    if (f.type == FieldType::Enum || f.type == FieldType::Flags || f.type == FieldType::Guid || f.type == FieldType::AssetRef) return "";
    for (double x : lanes(f, v)) {
        if (!std::isfinite(x)) return "must be a finite number";
        const bool low = std::isfinite(f.min) && x < f.min, high = std::isfinite(f.max) && x > f.max;
        if (!low && !high) continue;
        if (std::isfinite(f.min) && std::isfinite(f.max)) return "must be between " + bound(f, f.min) + " and " + bound(f, f.max);
        return low ? "must be at least " + bound(f, f.min) : "must be at most " + bound(f, f.max);
    }
    return "";
}
}
