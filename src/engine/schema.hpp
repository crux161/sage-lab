// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

// Editor-owned vocabulary for reflected, typed data (SAGEBIN1 schemas). Engine
// adapters translate their schema format into these types; the generated
// property panels, schema documents and tests never see engine types. A field
// carries everything a panel needs: type, layout, bounds, choices and hints.
namespace lab {
enum class FieldType : uint16_t {
    U32 = 1, I32, F32, Str, U64, Bool, I64, F64, Vec2, Vec3, Vec4, Quat, ColorRgb, ColorRgba, Enum, Flags, Guid, AssetRef
};
uint32_t fieldSize(FieldType);   // bytes of one value; 0 for an unknown type. Strings are stored as text.
const char* typeName(FieldType); // "f32", "vec3", "enum", ...
uint32_t components(FieldType);  // float lanes of vector and colour types; 1 for scalars

namespace hint {
constexpr uint32_t ReadOnly = 1, Hidden = 2, Slider = 4, ColorSrgb = 8, ColorLinear = 16, ColorHdr = 32,
                   AngleDegrees = 64, AssetFilter = 128; // AngleDegrees: stored in radians, edited in degrees
}
struct Choice { uint64_t value = 0; std::string label; };
struct Field {
    std::string name, display, units, tooltip, category;
    FieldType type = FieldType::F32;
    uint32_t offset = 0, flags = 0, assetType = 0;
    // Bounds apply to every lane of vector types and are inactive when not finite.
    double min = -std::numeric_limits<double>::infinity(), max = std::numeric_limits<double>::infinity();
    double step = 0, defaultValue = 0;
    std::vector<Choice> choices; // enum values or flag bits
    bool has(uint32_t h) const { return (flags & h) != 0; }
    std::string label() const;   // display name, or the field name in sentence case
};
// One field value: little-endian bytes of fieldSize(type), or text for strings.
struct Value {
    std::vector<uint8_t> bytes;
    std::string text;
    friend bool operator==(const Value& a, const Value& b) { return a.bytes == b.bytes && a.text == b.text; }
    friend bool operator!=(const Value& a, const Value& b) { return !(a == b); }
    template<class T> T get(size_t lane = 0) const {
        T v{};
        if ((lane + 1) * sizeof(T) > bytes.size()) throw std::out_of_range("schema value lane");
        std::memcpy(&v, bytes.data() + lane * sizeof(T), sizeof(T));
        return v;
    }
    template<class T> void set(T v, size_t lane = 0) {
        if ((lane + 1) * sizeof(T) > bytes.size()) throw std::out_of_range("schema value lane");
        std::memcpy(bytes.data() + lane * sizeof(T), &v, sizeof(T));
    }
    template<class T> static Value of(std::initializer_list<T> lanes) {
        Value out;
        out.bytes.resize(lanes.size() * sizeof(T));
        size_t i = 0;
        for (T v : lanes) out.set(v, i++);
        return out;
    }
    static Value string(std::string s) { Value out; out.text = std::move(s); return out; }
};
using Record = std::vector<Value>; // one value per field, in field order
struct SchemaStruct {
    std::string name, display, tooltip, category;
    uint32_t flags = 0, stride = 0;
    std::vector<Field> fields;
    std::vector<Record> records; // instances; engine type schemas describe layouts and have none
    std::string label() const { return display.empty() ? name : display; }
};
struct Schema {
    std::vector<SchemaStruct> structs;
    std::vector<std::string> diagnostics; // compiler warnings, e.g. an annotation naming an unknown field
};

// Shortest decimal text that strtod reads back as exactly `v` (as a float when
// `single`), sign of zero included; plain notation for everyday magnitudes.
std::string numberText(double v, bool single);
// Fixed-layout records (engine component structs): values live at each field's
// offset in `stride` bytes. Strings have no fixed-layout form and are refused.
Record decode(const SchemaStruct&, const std::vector<uint8_t>& bytes);
void encode(const SchemaStruct&, const Record&, std::vector<uint8_t>& bytes); // writes every field in place
Value defaultValue(const Field&);
// Human-readable value, e.g. "42.5 m/s", "Sport", "ABS | Traction", "(1, 0, 0)".
std::string format(const Field&, const Value&);
// Why a value breaks the field's metadata (bounds, choices, flag bits, finiteness), or "" if it does not.
// Engines remain the authority; this explains a rejection in words.
std::string explain(const Field&, const Value&);

// Engine services for reflected schemas: compiling a project's schema sources,
// the engine's own type schemas, and value validation by the engine itself.
class SchemaRuntime {
public:
    virtual ~SchemaRuntime() = default;
    virtual std::string sdkId() const = 0;
    // Compiles schema source text with the engine's asset compiler and reads
    // back the result: layout, metadata and the values it holds. `name` labels
    // messages. Throws with the compiler's message if the text does not compile.
    virtual Schema compile(const std::string& source, const std::string& name) const = 0;
    // Rewrites schema source text so it compiles to `edited`, touching only the
    // values that differ from `compiled` (what `source` compiled to). Throws if a
    // value cannot be written in the source format.
    virtual std::string rewrite(const std::string& source, const Schema& compiled, const Schema& edited) const = 0;
    virtual std::vector<std::string> types() const = 0;         // engine type schemas, e.g. "SagePhysicsBody"
    virtual const SchemaStruct& type(const std::string&) const = 0; // throws for an unknown type
    // "" when the engine accepts `value` for `field`, else the reason.
    virtual std::string check(const Field&, const Value&) const = 0;
};
}
