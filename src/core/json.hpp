// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
struct json_object;

namespace lab {
class Json {
    json_object* value_ = nullptr;
public:
    explicit Json(json_object* value = nullptr);
    Json(const Json& other);
    Json(Json&& other) noexcept;
    Json& operator=(Json other) noexcept;
    ~Json();
    static Json parse(const std::string& text);
    static Json object();
    static Json array();
    static Json text(const std::string& s);
    static Json number(int64_t n);
    bool has(const char* key) const;
    Json at(const char* key) const;
    std::string string() const;
    uint64_t integer() const;
    bool boolean() const;
    std::vector<Json> elements() const;
    std::vector<std::string> keys() const;
    void set(const char* key, const Json& value);
    void append(const Json& value);
    std::string dump() const;
};
std::string readText(const std::filesystem::path& path);
void writeText(const std::filesystem::path& path, const std::string& text);
std::string sha256(const std::filesystem::path& path);
std::filesystem::path relativePath(const std::string& path);
}
