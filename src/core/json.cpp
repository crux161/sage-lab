// SPDX-License-Identifier: MPL-2.0
#include "json.hpp"
#include <json.h>
#include <openssl/evp.h>
#include <array>
#include <fstream>
#include <iomanip>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace lab {
Json::Json(json_object* value) : value_(value) {}
Json::Json(const Json& other) : value_(json_object_get(other.value_)) {}
Json::Json(Json&& other) noexcept : value_(other.value_) { other.value_ = nullptr; }
Json& Json::operator=(Json other) noexcept { std::swap(value_, other.value_); return *this; }
Json::~Json() { json_object_put(value_); }
Json Json::object() { return Json(json_object_new_object()); }
Json Json::array() { return Json(json_object_new_array()); }
Json Json::text(const std::string& s) { return Json(json_object_new_string_len(s.data(), int(s.size()))); }
Json Json::number(int64_t n) { return Json(json_object_new_int64(n)); }
namespace {
void require(bool ok, const std::string& message) { if (!ok) throw std::runtime_error(message); }
void type(json_object* v, json_type t) { require(v && json_object_get_type(v) == t, "Unexpected JSON value type"); }
}
Json Json::parse(const std::string& text) {
    require(text.size() < 32 * 1024 * 1024, "JSON manifest exceeds 32 MiB");
    auto tok = std::unique_ptr<json_tokener, decltype(&json_tokener_free)>(json_tokener_new(), json_tokener_free);
    json_tokener_set_flags(tok.get(), JSON_TOKENER_STRICT | JSON_TOKENER_VALIDATE_UTF8);
    Json result(json_tokener_parse_ex(tok.get(), text.c_str(), int(text.size()) + 1));
    require(json_tokener_get_error(tok.get()) == json_tokener_success && result.value_, "Invalid JSON manifest");
    return result;
}
bool Json::has(const char* key) const {
    type(value_, json_type_object);
    json_object* out = nullptr;
    return json_object_object_get_ex(value_, key, &out);
}
Json Json::at(const char* key) const {
    require(has(key), std::string("Missing manifest field: ") + key);
    return Json(json_object_get(json_object_object_get(value_, key)));
}
std::string Json::string() const {
    type(value_, json_type_string);
    std::string out(json_object_get_string(value_), json_object_get_string_len(value_));
    require(out.find('\0') == std::string::npos, "NUL in manifest string");
    return out;
}
uint64_t Json::integer() const {
    type(value_, json_type_int);
    require(json_object_get_int64(value_) >= 0, "Expected nonnegative integer");
    return json_object_get_uint64(value_);
}
bool Json::boolean() const { type(value_, json_type_boolean); return json_object_get_boolean(value_); }
std::vector<Json> Json::elements() const {
    type(value_, json_type_array);
    std::vector<Json> out;
    for (size_t i = 0; i < json_object_array_length(value_); ++i)
        out.emplace_back(json_object_get(json_object_array_get_idx(value_, i)));
    return out;
}
std::vector<std::string> Json::keys() const {
    type(value_, json_type_object);
    std::vector<std::string> out;
    json_object_object_foreach(value_, key, val) { (void)val; out.emplace_back(key); }
    return out;
}
void Json::set(const char* key, const Json& value) { type(value_, json_type_object); json_object_object_add(value_, key, json_object_get(value.value_)); }
void Json::append(const Json& value) { type(value_, json_type_array); json_object_array_add(value_, json_object_get(value.value_)); }
std::string Json::dump() const { return json_object_to_json_string_ext(value_, JSON_C_TO_STRING_PRETTY); }
std::string readText(const std::filesystem::path& path) {
    require(std::filesystem::file_size(path) < 32 * 1024 * 1024, "Text file exceeds 32 MiB: " + path.string());
    std::ifstream stream(path, std::ios::binary);
    require(bool(stream), "Cannot read " + path.string());
    return {std::istreambuf_iterator<char>(stream), {}};
}
void writeText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(text.data(), std::streamsize(text.size()));
    stream.close();
    require(bool(stream), "Cannot write " + path.string());
}
std::string sha256(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    require(bool(stream), "Cannot hash " + path.string());
    auto ctx = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    require(ctx && EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) == 1, "Cannot initialize SHA-256");
    std::array<char, 64 * 1024> buffer{};
    while (stream) {
        stream.read(buffer.data(), buffer.size());
        require(EVP_DigestUpdate(ctx.get(), buffer.data(), size_t(stream.gcount())) == 1, "SHA-256 update failed");
    }
    require(stream.eof(), "Read failed while hashing " + path.string());
    unsigned char digest[EVP_MAX_MD_SIZE]; unsigned length = 0;
    require(EVP_DigestFinal_ex(ctx.get(), digest, &length) == 1, "SHA-256 finalization failed");
    std::ostringstream out;
    for (unsigned i = 0; i < length; ++i) out << std::hex << std::setw(2) << std::setfill('0') << unsigned(digest[i]);
    return out.str();
}
std::filesystem::path relativePath(const std::string& input) {
    require(!input.empty() && input.find('\\') == std::string::npos && input.find(':') == std::string::npos &&
            input.find('\0') == std::string::npos, "Unsafe SDK path: " + input);
    std::filesystem::path path(input);
    require(!path.is_absolute(), "Absolute SDK path: " + input);
    for (const auto& component : path) require(component != "..", "Path traversal in SDK: " + input);
    path = path.lexically_normal();
    require(path != "." && !path.empty(), "Empty SDK path");
    return path;
}
}
