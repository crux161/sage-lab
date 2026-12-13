// SPDX-License-Identifier: MPL-2.0
#include "scene_document.hpp"
#include <openssl/rand.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <stdexcept>

namespace lab {
namespace fs = std::filesystem;
namespace {
constexpr uintmax_t maxSceneBytes = 256u * 1024 * 1024;
std::string folded(const std::string& s) {
    std::string out(s);
    for (auto& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
}
SceneDocument::SceneDocument(std::unique_ptr<SceneWorld> world, std::string assetId, std::string name, fs::path path)
    : world_(std::move(world)), assetId_(std::move(assetId)), name_(std::move(name)), path_(std::move(path)) {
    if (!world_) throw std::runtime_error("A scene document needs a world");
}
std::vector<uint8_t> SceneDocument::read(const fs::path& path) {
    if (fs::is_symlink(fs::symlink_status(path)) || !fs::is_regular_file(path)) throw std::runtime_error("Missing scene file: " + path.string());
    if (fs::file_size(path) > maxSceneBytes) throw std::runtime_error("Scene file exceeds 256 MiB: " + path.string());
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot read " + path.string());
    return {std::istreambuf_iterator<char>(in), {}};
}
void SceneDocument::write(const fs::path& path, const std::vector<uint8_t>& bytes) {
    if (fs::is_symlink(fs::symlink_status(path))) throw std::runtime_error("Scene destination cannot be a symlink: " + path.string());
    unsigned char nonce[8];
    if (RAND_bytes(nonce, sizeof(nonce)) != 1) throw std::runtime_error("Cannot create a temporary name");
    std::string suffix = ".";
    for (auto b : nonce) { suffix += "0123456789abcdef"[b >> 4]; suffix += "0123456789abcdef"[b & 15]; }
    auto temporary = path;
    temporary += suffix + ".tmp";
    try {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        out.close();
        if (!out) throw std::runtime_error("Cannot write " + temporary.string());
        fs::rename(temporary, path);
    } catch (...) { std::error_code ec; fs::remove(temporary, ec); throw; }
}
void SceneDocument::writable() const {
    if (readOnly_) throw std::runtime_error("This scene is playing; stop it to edit");
}
void SceneDocument::execute(std::unique_ptr<Command> command) {
    writable();
    const Guid target = journal_.execute(*world_, std::move(command));
    focus(target);
}
void SceneDocument::record(std::unique_ptr<Command> command) {
    writable();
    const Guid target = command->focus(true);
    journal_.record(std::move(command));
    focus(target);
}
void SceneDocument::preview(Guid entity, const std::optional<Transform>& t) {
    writable();
    world_->setTransform(entity, t);
    ++revision_;
}
void SceneDocument::previewComponent(Guid entity, const std::string& type, const std::optional<std::vector<uint8_t>>& bytes) {
    writable();
    world_->setComponent(entity, type, bytes);
    ++revision_;
}
bool SceneDocument::undo() {
    writable();
    auto target = journal_.undo(*world_);
    if (!target) return false;
    focus(*target);
    return true;
}
bool SceneDocument::redo() {
    writable();
    auto target = journal_.redo(*world_);
    if (!target) return false;
    focus(*target);
    return true;
}
void SceneDocument::save() {
    writable();
    write(path_, world_->serialize());
    journal_.markSaved();
}
std::string SceneDocument::displayName(Guid g) const {
    auto label = world_->label(g);
    return label.empty() ? "Entity " + formatGuid(g).substr(0, 8) : label;
}
const SceneDocument::Index& SceneDocument::index() {
    if (indexed_ == structure_) return index_;
    index_ = {};
    for (auto g : world_->entities()) {
        auto label = displayName(g);
        index_.nodes[g] = {g, world_->parent(g), label, folded(label), {}};
    }
    for (auto& [g, node] : index_.nodes) {
        auto parent = index_.nodes.find(node.parent);
        (parent == index_.nodes.end() ? index_.roots : parent->second.children).push_back(g);
    }
    auto byName = [&](Guid a, Guid b) {
        const auto& la = index_.nodes.at(a).key;
        const auto& lb = index_.nodes.at(b).key;
        return la != lb ? la < lb : a < b;
    };
    std::sort(index_.roots.begin(), index_.roots.end(), byName);
    for (auto& entry : index_.nodes) std::sort(entry.second.children.begin(), entry.second.children.end(), byName);
    indexed_ = structure_;
    return index_;
}
}
