// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <filesystem>
#include <string>

namespace lab::sdk_header {
// Reads an installed SDK header and returns the declaration starting at `begin`
// and ending with `end` (inclusive), with comments and all whitespace removed.
// The editor never compiles against SDK headers; adapters compare these
// normalized declarations with their frozen layouts and refuse a mismatch
// rather than guessing field offsets. Throws if the declaration is absent.
std::string declaration(const std::filesystem::path& header, const std::string& begin, const std::string& end);
// Throws unless `declaration(header, begin, end) == expected`.
void require(const std::filesystem::path& header, const std::string& begin, const std::string& end,
             const std::string& expected, const std::string& what);
}
