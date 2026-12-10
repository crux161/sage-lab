// SPDX-License-Identifier: MPL-2.0
// Reflected schema regressions. Without arguments the INI rewriter, value
// rules and schema documents run against an in-memory compiler. With an SDK
// zip, SAGE itself compiles project schema INIs and validates values; every
// schema asset of a project and every engine component type is edited through
// the generated editor model and round-trips exactly.
#include "backends/sage/sage_scene.hpp"
#include "backends/sage/sage_schema.hpp"
#include "backends/sage/schema_ini.hpp"
#include "build/build.hpp"
#include "core/json.hpp"
#include "engine/registry.hpp"
#include "project/journal.hpp"
#include "project/project.hpp"
#include "project/scene_document.hpp"
#include "project/schema_document.hpp"
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
using namespace lab;
#define CHECK(x) do { if (!(x)) throw std::runtime_error("Failed line " + std::to_string(__LINE__) + ": " #x); } while (0)
template <class F> void rejects(F fn, int line = __builtin_LINE()) {
    bool rejected = false;
    try { fn(); } catch (const std::exception&) { rejected = true; }
    if (!rejected) throw std::runtime_error("Not rejected at line " + std::to_string(line));
}
namespace {
Value f32(float v) { return Value::of<float>({v}); }
Value u32(uint32_t v) { return Value::of<uint32_t>({v}); }
Field field(std::string name, FieldType type, uint32_t offset = 0) { Field f; f.name = std::move(name); f.type = type; f.offset = offset; return f; }
bool contains(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }
std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
    return s;
}
std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) out.push_back(line);
    return out;
}

// A different value that `f`'s metadata accepts: what a user's edit would produce.
Value edited(const Field& f, const Value& v) {
    Value out = v;
    switch (f.type) {
    case FieldType::Str: out.text += " II"; break;
    case FieldType::Enum: {
        const auto now = v.get<uint32_t>();
        for (const auto& c : f.choices) if (c.value != now) { out.set(uint32_t(c.value)); break; }
        if (f.choices.empty()) out.set(now + 1);
        break;
    }
    case FieldType::Flags: out.set(v.get<uint32_t>() ^ uint32_t(f.choices.empty() ? 1 : f.choices.front().value)); break;
    case FieldType::U32: {
        const auto now = v.get<uint32_t>();
        out.set(std::isfinite(f.max) && now + 1.0 > f.max ? now - 1 : now + 1);
        break;
    }
    case FieldType::Bool: out.set(v.get<uint32_t>() ^ 1u); break;
    default:
        for (uint32_t lane = 0; lane < components(f.type); ++lane) {
            const float now = v.get<float>(lane);
            float next = now + 0.25f;
            if (std::isfinite(f.max) && next > f.max) next = std::isfinite(f.min) ? float((f.min + now) / 2) : now - 0.25f;
            out.set(next, lane);
        }
    }
    return out;
}

// A cut-down typed-INI compiler (f32, u32 and string fields; @range and
// @readonly) so schema documents can be tested without an SDK.
class FakeSchemas final : public SchemaRuntime {
public:
    mutable int compiles = 0;
    std::string sdkId() const override { return "fake"; }
    Schema compile(const std::string& text, const std::string& name) const override {
        ++compiles;
        Schema out;
        std::istringstream in(text);
        for (std::string line; std::getline(in, line);) {
            while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
            while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front()))) line.erase(0, 1);
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            if (line.front() == '[' && line.back() == ']') { out.structs.push_back({}); out.structs.back().name = line.substr(1, line.size() - 2); out.structs.back().records.resize(1); continue; }
            if (out.structs.empty()) continue;
            auto& st = out.structs.back();
            if (line[0] == '@') {
                std::istringstream words(line);
                std::string directive, target;
                words >> directive >> target;
                for (auto& f : st.fields) if (f.name == target) {
                    if (directive == "@range") words >> f.min >> f.max;
                    if (directive == "@readonly") f.flags |= hint::ReadOnly;
                }
                continue;
            }
            const auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string key = line.substr(0, eq), value = line.substr(eq + 1);
            while (!key.empty() && key.back() == ' ') key.pop_back();
            while (!value.empty() && value.front() == ' ') value.erase(0, 1);
            if (key.empty() || value.empty()) continue;
            Field f = field(key, FieldType::F32, uint32_t(st.fields.size() * 4));
            Value v;
            if (value.size() >= 2 && value.front() == '"' && value.back() == '"') { f.type = FieldType::Str; v.text = value.substr(1, value.size() - 2); }
            else if (value.back() == 'u') { f.type = FieldType::U32; v = u32(uint32_t(std::strtoul(value.c_str(), nullptr, 0))); }
            else v = f32(float(std::strtod(value.c_str(), nullptr)));
            st.fields.push_back(f);
            st.records[0].push_back(v);
            st.stride += 4;
        }
        if (out.structs.empty()) throw std::runtime_error(name + " has no [Struct] section");
        return out;
    }
    std::string rewrite(const std::string& source, const Schema& compiled, const Schema& edited) const override {
        return sage_ini::rewrite(source, compiled, edited);
    }
    std::vector<std::string> types() const override { return {}; }
    const SchemaStruct& type(const std::string& name) const override { throw std::runtime_error("No type " + name); }
    std::string check(const Field& f, const Value& v) const override { return explain(f, v); }
};

void ini() {
    const std::string text =
        "top = 1\r\n"            // before any section: the compiler ignores it
        "# Vehicle tuning\r\n"
        "[Vehicle]\r\n"
        "  speed =  42.5   \r\n"
        "@range speed 0 120\r\n"
        "; gears = 3u\r\n"
        "gears=6u\r\n"
        "empty =\r\n"
        "= 7\r\n"
        "stray line\r\n"
        "name = \"Road ster\"\r\n"
        "[Camera]\n"
        "fov = 70";              // no final newline
    const auto spans = sage_ini::locate(text);
    auto at = [&](sage_ini::Span s) { return text.substr(s.begin, s.end - s.begin); };
    CHECK(spans.size() == 2 && spans[0].size() == 3 && spans[1].size() == 1);
    CHECK(at(spans[0][0]) == "42.5" && at(spans[0][1]) == "6u" && at(spans[0][2]) == "\"Road ster\"" && at(spans[1][0]) == "70");

    // Floats: the shortest text the compiler reads back as the same bits.
    const auto speed = field("speed", FieldType::F32);
    std::mt19937 random(7);
    for (int i = 0; i < 50000; ++i) {
        const uint32_t bits = random();
        float v;
        std::memcpy(&v, &bits, 4);
        if (!std::isfinite(v)) continue;
        const auto t = sage_ini::token(speed, f32(v), "1");
        const float back = float(std::strtod(t.c_str(), nullptr));
        CHECK(std::memcmp(&back, &v, 4) == 0 && t.back() != 'u' && t.back() != 'U' && t.front() != '"');
    }
    CHECK(sage_ini::token(speed, f32(0.1f), "1") == "0.1" && sage_ini::token(speed, f32(-0.0f), "1") == "-0");
    CHECK(sage_ini::token(speed, f32(12.5f), "3") == "12.5" && sage_ini::token(speed, f32(30), "1") == "30");
    CHECK(sage_ini::token(speed, f32(1e10f), "1") == "1e+10" && sage_ini::token(speed, f32(0.00025f), "1") == "0.00025");
    rejects([&] { sage_ini::token(speed, f32(INFINITY), "1"); });
    // Integers keep their u suffix and hexadecimal style; enum and flag text keeps its own.
    const auto count = field("count", FieldType::U32), mode = field("mode", FieldType::Enum);
    CHECK(sage_ini::token(count, u32(7), "4u") == "7u" && sage_ini::token(count, u32(255), "0x10U") == "0xFFU");
    CHECK(sage_ini::token(count, u32(3), "4") == "3u");
    CHECK(sage_ini::token(mode, u32(2), "1") == "2" && sage_ini::token(mode, u32(2), "1u") == "2u" && sage_ini::token(mode, u32(10), "0x1") == "0xA");
    const auto name = field("name", FieldType::Str);
    CHECK(sage_ini::token(name, Value::string("a \"b\" c"), "\"x\"") == "\"a \"b\" c\"");
    rejects([&] { sage_ini::token(name, Value::string("two\nlines"), "\"x\""); });
    rejects([&] { sage_ini::token(field("v", FieldType::Vec3), Value::of<float>({1, 2, 3}), "1"); });

    // Rewriting touches only changed values.
    Schema compiled;
    compiled.structs.resize(2);
    compiled.structs[0].name = "Vehicle";
    compiled.structs[0].fields = {speed, field("gears", FieldType::U32), name};
    compiled.structs[0].records = {{f32(42.5f), u32(6), Value::string("Road ster")}};
    compiled.structs[1].name = "Camera";
    compiled.structs[1].fields = {field("fov", FieldType::F32)};
    compiled.structs[1].records = {{f32(70)}};
    CHECK(sage_ini::rewrite(text, compiled, compiled) == text);
    Schema changed = compiled;
    changed.structs[0].records[0][0] = f32(50);
    changed.structs[0].records[0][2] = Value::string("Coupe");
    changed.structs[1].records[0][1 - 1] = f32(90.5f);
    auto want = replaceAll(replaceAll(text, "  speed =  42.5   ", "  speed =  50   "), "\"Road ster\"", "\"Coupe\"");
    want = replaceAll(want, "fov = 70", "fov = 90.5");
    CHECK(sage_ini::rewrite(text, compiled, changed) == want);
    Schema fewer = compiled;
    fewer.structs.pop_back();
    rejects([&] { sage_ini::rewrite(text, fewer, fewer); });
    rejects([&] { sage_ini::rewrite(text + "\nextra = 1\n", compiled, changed); });
    Schema retyped = changed;
    retyped.structs[0].fields[0].type = FieldType::U32;
    rejects([&] { sage_ini::rewrite(text, compiled, retyped); });
}

void values() {
    auto mass = field("mass_kg", FieldType::F32);
    mass.units = "kg";
    CHECK(mass.label() == "Mass" && field("top_speed", FieldType::F32).label() == "Top speed");
    auto shown = field("name", FieldType::Str);
    shown.display = "Display name";
    CHECK(shown.label() == "Display name");

    // Fixed-layout records decode and encode at field offsets.
    SchemaStruct body;
    body.name = "Body"; body.stride = 24; // 4 bytes of padding at the end
    body.fields = {field("shape", FieldType::Enum, 0), field("mass", FieldType::F32, 4), field("size", FieldType::Vec3, 8)};
    std::vector<uint8_t> bytes(24, 0xAB);
    const uint32_t shape = 3;
    const float m = 2.5f, size[3] = {1, 2, 3};
    std::memcpy(bytes.data(), &shape, 4); std::memcpy(bytes.data() + 4, &m, 4); std::memcpy(bytes.data() + 8, size, 12);
    auto record = decode(body, bytes);
    CHECK(record.size() == 3 && record[0].get<uint32_t>() == 3 && record[1].get<float>() == 2.5f && record[2].get<float>(2) == 3);
    record[2].set(9.0f, 1);
    auto copy = bytes;
    encode(body, record, copy);
    CHECK(copy[20] == 0xAB && copy != bytes); // padding is untouched; the edited lane changed
    float y;
    std::memcpy(&y, copy.data() + 12, 4);
    CHECK(y == 9);
    rejects([&] { decode(body, std::vector<uint8_t>(23)); });
    auto withText = body;
    withText.fields.push_back(field("label", FieldType::Str, 20));
    rejects([&] { decode(withText, bytes); });

    // Explanations and display text follow the metadata.
    auto speed = field("top_speed", FieldType::F32);
    speed.min = 0; speed.max = 120; speed.units = "m/s";
    CHECK(explain(speed, f32(50)).empty() && explain(speed, f32(500)) == "must be between 0 m/s and 120 m/s");
    CHECK(explain(speed, f32(NAN)) == "must be a finite number" && format(speed, f32(42.5f)) == "42.5 m/s");
    auto low = field("mass", FieldType::F32);
    low.min = 0;
    CHECK(explain(low, f32(-1)) == "must be at least 0");
    auto mode = field("mode", FieldType::Enum);
    mode.choices = {{0, "Eco"}, {1, "Normal"}, {2, "Sport"}};
    CHECK(format(mode, u32(2)) == "Sport" && explain(mode, u32(7)) == "must be one of Eco, Normal, Sport" && format(mode, u32(7)) == "7");
    auto assists = field("assists", FieldType::Flags);
    assists.choices = {{1, "ABS"}, {2, "Traction"}, {4, "Stability"}};
    CHECK(format(assists, u32(5)) == "ABS | Stability" && format(assists, u32(0)) == "None" && format(assists, u32(13)) == "ABS | Stability | 0x8");
    CHECK(contains(explain(assists, u32(8)), "0x8") && explain(assists, u32(7)).empty());
    CHECK(format(field("mask", FieldType::Flags), u32(255)) == "0xFF");
    auto steer = field("steer", FieldType::F32);
    steer.flags = hint::AngleDegrees; steer.min = 0; steer.max = 1.2;
    CHECK(format(steer, f32(float(M_PI / 2))) == "90°" && contains(explain(steer, f32(2)), "°"));
    CHECK(format(field("up", FieldType::Vec3), Value::of<float>({0, 1, 0})) == "(0, 1, 0)");
    CHECK(explain(field("on", FieldType::Bool), u32(2)) == "must be on or off");
    CHECK(explain(field("v", FieldType::Vec2), Value::of<float>({1, INFINITY})) == "must be a finite number");

    auto wide = field("mask", FieldType::U64);
    wide.defaultValue = 4294967295.0;
    CHECK(defaultValue(wide).get<uint64_t>() == 4294967295ull);
    CHECK(defaultValue(field("q", FieldType::Quat)) == Value::of<float>({0, 0, 0, 1}));
    auto on = field("on", FieldType::Bool);
    on.defaultValue = 1;
    CHECK(defaultValue(on).get<uint32_t>() == 1 && defaultValue(field("s", FieldType::Str)).text.empty());
}

void document(const fs::path& root) {
    FakeSchemas fake;
    const auto path = root / "tuning.ini";
    writeText(path, "# Tuning\n[Tuning]\nspeed = 12.5\n@range speed 0 100\ncount = 4u\nlabel = \"Fast\"\nseed = 7u\n@readonly seed\n");
    SchemaDocument doc(fake, "a1", "tuning.ini", path);
    CHECK(!doc.dirty() && doc.schema().structs.size() == 1 && doc.schema().structs[0].fields.size() == 4);
    const SchemaDocument::Address speed{0, 0, 0}, count{0, 0, 1}, label{0, 0, 2}, seed{0, 0, 3};

    // Rejected values leave the document untouched.
    rejects([&] { doc.set(speed, f32(250)); });
    CHECK(doc.value(speed) == f32(12.5f) && !doc.canUndo() && !doc.dirty());
    CHECK(doc.check(speed, f32(250)) == "must be between 0 and 100");
    rejects([&] { doc.set(label, Value::string("two\nlines")); });
    rejects([&] { doc.set(seed, u32(8)); });
    CHECK(doc.check(seed, u32(8)) == "is read-only");

    // A drag previews without history and commits once.
    doc.preview(speed, f32(20));
    doc.preview(speed, f32(30));
    CHECK(!doc.canUndo() && doc.dirty() && doc.modified(speed));
    doc.commit(speed, f32(12.5f), f32(30));
    CHECK(doc.undoDepth() == 1 && doc.undoName() == "Edit Speed");
    doc.set(count, u32(9));
    doc.set(label, Value::string("Faster"));
    doc.set(label, Value::string("Faster")); // no change, no history
    CHECK(doc.undoDepth() == 3 && doc.modified(count) && !doc.modified(seed));
    // Undo back to the file's values is clean again; redo restores the edits.
    CHECK(doc.undo() && doc.undo() && doc.undo() && !doc.undo() && !doc.dirty() && doc.value(speed) == f32(12.5f));
    CHECK(doc.redo() && doc.redo() && doc.redo() && !doc.redo() && doc.dirty() && doc.redoName().empty());
    // A rejected commit restores the value from before the gesture.
    doc.preview(speed, f32(40));
    rejects([&] { doc.commit(speed, f32(30), f32(400)); });
    CHECK(doc.value(speed) == f32(30) && doc.undoDepth() == 3);

    // Saving rewrites only the edited values; comments and annotations stay.
    doc.save();
    CHECK(readText(path) == "# Tuning\n[Tuning]\nspeed = 30\n@range speed 0 100\ncount = 9u\nlabel = \"Faster\"\nseed = 7u\n@readonly seed\n");
    CHECK(!doc.dirty() && !doc.modified(speed) && doc.undoDepth() == 3);
    // History survives a save: undo makes the document dirty again.
    CHECK(doc.undo() && doc.dirty() && doc.redo() && !doc.dirty());
    // An unchanged save does not touch the file.
    const auto stamp = fs::last_write_time(path);
    doc.save();
    CHECK(fs::last_write_time(path) == stamp);

    // A file edited elsewhere blocks saving until it is reloaded.
    doc.set(count, u32(10));
    writeText(path, readText(path) + "# touched elsewhere\n");
    CHECK(doc.changedOnDisk());
    rejects([&] { doc.save(); });
    CHECK(contains(readText(path), "count = 9u"));
    doc.reload();
    CHECK(!doc.dirty() && !doc.canUndo() && doc.value(count) == u32(9) && !doc.changedOnDisk());

    // The history keeps the newest edits up to its limit.
    SchemaDocument small(fake, "a1", "tuning.ini", path, 2);
    small.set(count, u32(1)); small.set(count, u32(2)); small.set(count, u32(3));
    CHECK(small.undoDepth() == 2 && small.undo() && small.undo() && !small.undo() && small.value(count) == u32(1));

    // Files that do not compile, or are not regular files, do not open.
    writeText(root / "bad.ini", "no sections here\n");
    rejects([&] { SchemaDocument(fake, "b", "bad.ini", root / "bad.ini"); });
    fs::create_symlink(path, root / "link.ini");
    rejects([&] { SchemaDocument(fake, "c", "link.ini", root / "link.ini"); });
    rejects([&] { SchemaDocument(fake, "d", "missing.ini", root / "missing.ini"); });
}

const Field& named(const SchemaStruct& s, const std::string& name) {
    for (const auto& f : s.fields) if (f.name == name) return f;
    throw std::runtime_error(s.name + " has no field " + name);
}
size_t indexOf(const SchemaStruct& s, const std::string& name) { return size_t(&named(s, name) - s.fields.data()); }

void sage(const fs::path& root, const std::string& zip) {
    Registry registry(root / "registry");
    const auto sdk = registry.importSdk(zip);
    auto schemas = loadSageSchemas(sdk);
    CHECK(schemas->sdkId() == sdk.id);

    // Engine type schemas: each reflects completely, and its defaults pass the engine's own checks.
    const auto types = schemas->types();
    CHECK(types.size() >= 2);
    size_t typeFields = 0;
    for (const auto& t : types) {
        const auto& st = schemas->type(t);
        CHECK(st.name == t && st.stride > 0 && !st.fields.empty() && st.records.empty() && !st.label().empty());
        for (const auto& f : st.fields) {
            CHECK(fieldSize(f.type) && f.offset + fieldSize(f.type) <= st.stride && !f.name.empty());
            if (f.type != FieldType::Str && f.type != FieldType::Guid && f.type != FieldType::AssetRef) {
                const auto why = schemas->check(f, defaultValue(f));
                if (!why.empty()) throw std::runtime_error(t + "." + f.name + " default " + why);
            }
            ++typeFields;
        }
    }
    rejects([&] { schemas->type("NoSuchType"); });
    const auto& body = schemas->type("SagePhysicsBody");
    CHECK(body.label() == "Physics Body" && body.stride == 56);
    const auto& shape = named(body, "shape");
    CHECK(shape.type == FieldType::Enum && shape.choices.size() == 7 && shape.choices[0].label == "Box");
    const auto& friction = named(body, "friction");
    CHECK(friction.has(hint::Slider) && friction.min == 0 && friction.max == 10 && named(body, "mass_kg").label() == "Mass");
    CHECK(named(body, "backend_handle").has(hint::Hidden) && named(body, "backend_handle").has(hint::ReadOnly));

    // The engine validates values: bounds, finiteness, enum members and flag bits.
    CHECK(schemas->check(friction, f32(0.5f)).empty() && schemas->check(friction, f32(11)) == "must be between 0 and 10");
    CHECK(schemas->check(friction, f32(NAN)) == "must be a finite number");
    CHECK(schemas->check(shape, u32(3)).empty() && contains(schemas->check(shape, u32(9)), "must be one of Box"));
    const auto& flags = named(body, "flags");
    CHECK(schemas->check(flags, u32(5)).empty() && contains(schemas->check(flags, u32(8)), "0x8"));

    // A project schema using every INI feature compiles with its metadata.
    const std::string vehicle =
        "# Vehicle tuning. Comments and annotations survive edits.\n"
        "[Vehicle]\n"
        "top_speed = 42.5\n@range top_speed 0 120\n@units top_speed m/s\n@tooltip top_speed \"Maximum forward speed\"\n@category top_speed Drive\n"
        "gears = 6u\n@range gears 1 10\n@category gears Drive\n"
        "mode = 1\n@enum mode 0 Eco 1 Normal 2 Sport\n"
        "assists = 0x5\n@flags assists 1 ABS 2 Traction 4 Stability\n"
        "name = \"Roadster\"\n@display name \"Display name\"\n"
        "steer = 0.6\n@angle-deg steer\n@step steer 0.01\n@range steer 0 1.2\n"
        "secret = 3\n@readonly secret\n"
        "debug = 1u\n@hidden debug\n"
        "\n[Camera]\nfov = 70\n@slider fov\n@range fov 30 110\n";
    const auto compiled = schemas->compile(vehicle, "vehicle.ini");
    CHECK(compiled.structs.size() == 2 && compiled.diagnostics.empty());
    const auto& car = compiled.structs[0];
    CHECK(car.name == "Vehicle" && car.fields.size() == 8 && car.records.size() == 1 && compiled.structs[1].fields.size() == 1);
    const auto& top = named(car, "top_speed");
    CHECK(top.type == FieldType::F32 && top.units == "m/s" && top.tooltip == "Maximum forward speed" && top.category == "Drive");
    CHECK(top.min == 0 && top.max == 120 && car.records[0][0] == f32(42.5f));
    CHECK(named(car, "gears").type == FieldType::U32 && car.records[0][indexOf(car, "gears")] == u32(6));
    CHECK(named(car, "mode").type == FieldType::Enum && named(car, "mode").choices.size() == 3 && named(car, "mode").choices[2].label == "Sport");
    CHECK(named(car, "assists").type == FieldType::Flags && car.records[0][indexOf(car, "assists")] == u32(5));
    CHECK(named(car, "name").type == FieldType::Str && named(car, "name").label() == "Display name" && car.records[0][indexOf(car, "name")].text == "Roadster");
    CHECK(named(car, "steer").has(hint::AngleDegrees) && named(car, "steer").has(hint::Slider) && named(car, "steer").step > 0.0099);
    CHECK(named(car, "secret").has(hint::ReadOnly) && named(car, "debug").has(hint::Hidden));
    CHECK(named(compiled.structs[1], "fov").has(hint::Slider) && named(compiled.structs[1], "fov").max == 110);
    CHECK(sameValues(schemas->compile(replaceAll(vehicle, "\n", "\r\n"), "crlf.ini"), compiled));
    const auto warned = schemas->compile("[A]\nx = 1\n@range y 0 1\n", "warn.ini");
    CHECK(warned.diagnostics.size() == 1 && contains(warned.diagnostics[0], "Line 3"));
    rejects([&] { schemas->compile("nothing here\n", "empty.ini"); });

    // Every schema asset in a project opens, every editable field takes an edit,
    // and saving produces a file SAGE compiles to exactly the edited values.
    fs::create_directories(root / "external");
    fs::create_directories(root / "game");
    writeText(root / "external/vehicle.ini", vehicle);
    writeText(root / "external/world.ini", "; World constants\r\n[World]\r\ngravity = -9.81\r\n@units gravity m/s2\r\nseed = 0xC0FFEEu\r\n\r\n[Spawn]\r\nlives = 3u\r\n@range lives 1 9\r\nzone = \"North\"\r\n");
    auto project = Project::create(root / "game/project.sagelab", "Schemas", sdk.id, "");
    project.importAsset(root / "external/vehicle.ini");
    project.importAsset(root / "external/world.ini");
    size_t edits = 0, schemaAssets = 0;
    for (const auto& a : project.assets) {
        if (a.kind != "schema") continue;
        ++schemaAssets;
        const auto path = project.sourcePath(a);
        const auto before = readText(path);
        SchemaDocument doc(*schemas, a.id, a.name, path);
        for (size_t s = 0; s < doc.schema().structs.size(); ++s)
            for (size_t r = 0; r < doc.schema().structs[s].records.size(); ++r)
                for (size_t f = 0; f < doc.schema().structs[s].fields.size(); ++f) {
                    const SchemaDocument::Address at{s, r, f};
                    if (doc.field(at).has(hint::ReadOnly)) { rejects([&] { doc.set(at, edited(doc.field(at), doc.value(at))); }); continue; }
                    const auto next = edited(doc.field(at), doc.value(at));
                    const auto why = doc.check(at, next);
                    if (!why.empty()) throw std::runtime_error(a.name + " " + doc.field(at).name + " " + why);
                    doc.set(at, next);
                    ++edits;
                }
        CHECK(doc.dirty());
        doc.save();
        CHECK(!doc.dirty() && sameValues(schemas->compile(readText(path), a.name), doc.schema()));
        // Only value text changed: same lines, and each changed line keeps its key.
        const auto old = lines(before), now = lines(readText(path));
        CHECK(old.size() == now.size());
        for (size_t i = 0; i < old.size(); ++i)
            if (old[i] != now[i]) CHECK(old[i].find('=') != std::string::npos && old[i].substr(0, old[i].find('=')) == now[i].substr(0, now[i].find('=')));
    }
    CHECK(schemaAssets == 2 && edits == 12);
    CHECK(contains(readText(project.sourcePath(project.assets[1])), "seed = 0xC0FFEFu\r\n"));
    {
        SchemaDocument doc(*schemas, project.assets[0].id, project.assets[0].name, project.sourcePath(project.assets[0]));
        rejects([&] { doc.set({0, 0, 0}, f32(500)); });
        CHECK(doc.check({0, 0, 0}, f32(500)) == "must be between 0 m/s and 120 m/s" && !doc.dirty());
    }
    std::atomic<bool> cancel{false};
    const auto built = buildProject(project, sdk, "", cancel);
    CHECK(built.total == 2 && built.rebuilt == 2);

    // Engine components edit through the same generated model, and undo to identical scene bytes.
    auto scenes = loadSageScenes(sdk);
    auto world = scenes->create();
    EntityState crate;
    crate.guid = randomGuid(); crate.label = "Crate"; crate.transform = Transform{};
    crate.physics = PhysicsBody{}; crate.physics->flags = PhysicsBody::Static;
    crate.audio = AudioTrigger{5, 1, 0.5f, 1.25f};
    world->restore(crate);
    SceneDocument scene(std::move(world), "level", "Level", root / "Level.scene");
    std::vector<std::vector<uint8_t>> states{scene.world().serialize()};
    size_t componentEdits = 0;
    for (const auto& type : scene.world().componentTypes()) {
        const auto& layout = schemas->type(type);
        const auto initial = decode(layout, *scene.world().component(crate.guid, type));
        if (type == "SagePhysicsBody") CHECK(initial[indexOf(layout, "friction")] == f32(0.5f) && initial[indexOf(layout, "shape")] == u32(1));
        if (type == "SageAudioTrigger") CHECK(initial[indexOf(layout, "gain")] == f32(0.5f) && initial[indexOf(layout, "event_id")] == u32(5));
        for (size_t i = 0; i < layout.fields.size(); ++i) {
            const auto& f = layout.fields[i];
            if (f.has(hint::ReadOnly) || f.has(hint::Hidden)) continue;
            const auto bytes = *scene.world().component(crate.guid, type);
            auto record = decode(layout, bytes);
            record[i] = edited(f, record[i]);
            const auto why = schemas->check(f, record[i]);
            if (!why.empty()) throw std::runtime_error(type + "." + f.name + " " + why);
            auto after = bytes;
            encode(layout, record, after);
            scene.execute(componentCommand(crate.guid, type, bytes, after, "Edit " + f.label()));
            CHECK(*scene.world().component(crate.guid, type) == after);
            states.push_back(scene.world().serialize());
            ++componentEdits;
        }
    }
    CHECK(componentEdits >= 12 && scene.world().physics(crate.guid)->shape == ColliderShape::Sphere);
    CHECK(scene.world().physics(crate.guid)->friction == 0.75f && !(scene.world().physics(crate.guid)->flags & PhysicsBody::Static));
    const auto last = states.back();
    CHECK(scenes->load(last)->component(crate.guid, "SageAudioTrigger") == scene.world().component(crate.guid, "SageAudioTrigger"));
    for (size_t i = states.size() - 1; i > 0; --i) { CHECK(scene.undo()); CHECK(scene.world().serialize() == states[i - 1]); }
    for (size_t i = 1; i < states.size(); ++i) { CHECK(scene.redo()); CHECK(scene.world().serialize() == states[i]); }
    rejects([&] { scene.world().component(crate.guid, "SageCamera3D"); });

    std::cout << "SDK schemas: " << types.size() << " engine types (" << typeFields << " fields), " << edits
              << " project schema edits saved and verified, " << componentEdits << " component edits undone to identical bytes\n";
}
}

// Usage: sagelab_schema_test [<sdk.zip> [<fixture dir>]]. A fixture directory is kept.
int main(int argc, char** argv) {
    const bool keep = argc == 3;
    const auto root = keep ? fs::path(argv[2])
                           : fs::temp_directory_path() / ("sagelab-schema-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        if (keep && fs::exists(root) && !fs::is_empty(root)) throw std::runtime_error("Fixture directory must be empty");
        fs::create_directories(root);
        ini();
        values();
        document(root);
        if (argc >= 2) sage(root, argv[1]);
        if (!keep) fs::remove_all(root);
        std::cout << "Schema regressions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\nFixture: " << root << "\n";
        return 1;
    }
}
