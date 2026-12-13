// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/schema.hpp"
#include <string>
#include <vector>

// SAGE's typed schema INI, as compiled by the SDK's pack library:
//   [Struct]            one struct, one instance
//   key = 1.5           f32          key = 4u   u32 (base prefixes 0x / 0 allowed)
//   key = "text"        string       # or ; at line start: comment
//   @range key 0 10     metadata annotations (@enum and @flags retype a field)
// Editing rewrites only the value text of changed fields. Comments,
// annotations, spacing, key order and line endings stay byte-identical.
namespace lab::sage_ini {
struct Span { size_t begin = 0, end = 0; }; // value bytes in the source text
// Value spans for each struct's fields, in the order the compiler assigns them.
std::vector<std::vector<Span>> locate(const std::string& text);
// Source text that compiles to `value`. `original` is the text it replaces; its
// style (hexadecimal, u suffix) is kept. Throws for values INI cannot express.
std::string token(const Field&, const Value&, const std::string& original);
// `text` with every value that differs between `compiled` and `edited` rewritten.
std::string rewrite(const std::string& text, const Schema& compiled, const Schema& edited);
}
