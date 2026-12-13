// SPDX-License-Identifier: MPL-2.0
#include "schema_document.hpp"
#include "core/json.hpp"
#include "project/scene_document.hpp"
#include <stdexcept>

namespace lab {
namespace fs = std::filesystem;
namespace {
std::string readSource(const fs::path& path) {
    if (fs::is_symlink(fs::symlink_status(path)) || !fs::is_regular_file(path)) throw std::runtime_error(path.filename().string() + " is not a regular file");
    if (fs::file_size(path) > (16u << 20)) throw std::runtime_error(path.filename().string() + " is too large to edit (over 16 MiB)");
    return readText(path);
}
}

SchemaDocument::SchemaDocument(const SchemaRuntime& runtime, std::string assetId, std::string name, fs::path path, size_t historyLimit)
    : runtime_(&runtime), assetId_(std::move(assetId)), name_(std::move(name)), path_(std::move(path)), limit_(historyLimit ? historyLimit : 1) {
    reload();
}
void SchemaDocument::reload() {
    auto text = readSource(path_);
    auto compiled = runtime_->compile(text, path_.filename().string());
    source_ = std::move(text);
    compiled_ = std::move(compiled);
    edited_ = compiled_;
    done_.clear(); undone_.clear();
    ++revision_;
}
const Field& SchemaDocument::field(Address a) const {
    if (a.structIndex >= edited_.structs.size() || a.field >= edited_.structs[a.structIndex].fields.size())
        throw std::out_of_range("No such schema field");
    return edited_.structs[a.structIndex].fields[a.field];
}
const Value& SchemaDocument::value(Address a) const {
    field(a);
    const auto& records = edited_.structs[a.structIndex].records;
    if (a.record >= records.size()) throw std::out_of_range("No such schema record");
    return records[a.record][a.field];
}
Value& SchemaDocument::slot(Address a) { return const_cast<Value&>(value(a)); }
std::string SchemaDocument::check(Address a, const Value& v) const {
    const auto& f = field(a);
    if (f.has(hint::ReadOnly)) return "is read-only";
    if (f.type == FieldType::Str && v.text.find_first_of("\r\n") != std::string::npos) return "must be a single line of text";
    return runtime_->check(f, v);
}
void SchemaDocument::preview(Address a, const Value& v) {
    if (auto why = check(a, v); !why.empty()) throw std::runtime_error(field(a).label() + " " + why);
    slot(a) = v;
    ++revision_;
}
void SchemaDocument::commit(Address a, Value before, Value after) {
    if (auto why = check(a, after); !why.empty()) {
        slot(a) = std::move(before);
        ++revision_;
        throw std::runtime_error(field(a).label() + " " + why);
    }
    slot(a) = after;
    ++revision_;
    if (before == after) return;
    undone_.clear();
    done_.push_back({a, std::move(before), std::move(after)});
    if (done_.size() > limit_) done_.erase(done_.begin());
}
bool SchemaDocument::undo() {
    if (done_.empty()) return false;
    auto edit = std::move(done_.back());
    done_.pop_back();
    slot(edit.at) = edit.before;
    undone_.push_back(std::move(edit));
    ++revision_;
    return true;
}
bool SchemaDocument::redo() {
    if (undone_.empty()) return false;
    auto edit = std::move(undone_.back());
    undone_.pop_back();
    slot(edit.at) = edit.after;
    done_.push_back(std::move(edit));
    ++revision_;
    return true;
}
std::string SchemaDocument::describe(const Edit& e) const { return "Edit " + field(e.at).label(); }
std::string SchemaDocument::undoName() const { return done_.empty() ? std::string() : describe(done_.back()); }
std::string SchemaDocument::redoName() const { return undone_.empty() ? std::string() : describe(undone_.back()); }
bool SchemaDocument::modified(Address a) const {
    return value(a) != compiled_.structs[a.structIndex].records[a.record][a.field];
}
bool SchemaDocument::dirty() const { return !sameValues(edited_, compiled_); }
bool SchemaDocument::changedOnDisk() const {
    try { return readSource(path_) != source_; } catch (const std::exception&) { return true; }
}
void SchemaDocument::save() {
    if (changedOnDisk())
        throw std::runtime_error(name_ + " changed on disk after it was opened; reload it before saving (your edits here would be lost)");
    auto text = runtime_->rewrite(source_, compiled_, edited_);
    // Prove the new text means exactly what the editor shows before replacing the file.
    auto verified = runtime_->compile(text, path_.filename().string());
    if (!sameValues(verified, edited_)) throw std::runtime_error("The rewritten " + name_ + " does not compile to the edited values; nothing was saved");
    if (text != source_) SceneDocument::write(path_, std::vector<uint8_t>(text.begin(), text.end()));
    source_ = std::move(text);
    compiled_ = std::move(verified);
    edited_ = compiled_; // same values; fresh metadata (INI defaults are the saved values)
    ++revision_;
}
bool sameValues(const Schema& a, const Schema& b) {
    if (a.structs.size() != b.structs.size()) return false;
    for (size_t s = 0; s < a.structs.size(); ++s) {
        const auto& x = a.structs[s];
        const auto& y = b.structs[s];
        if (x.name != y.name || x.fields.size() != y.fields.size() || x.records != y.records) return false;
        for (size_t f = 0; f < x.fields.size(); ++f)
            if (x.fields[f].name != y.fields[f].name || x.fields[f].type != y.fields[f].type) return false;
    }
    return true;
}
}
