// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "project/journal.hpp"
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace lab {
// An open scene: its engine world, command journal, file and selection.
// Every persistent change goes through execute()/record(); preview() is for
// transient feedback during a drag that is later recorded as one command.
class SceneDocument {
public:
    struct Node { Guid guid, parent; std::string label, key; std::vector<Guid> children; };
    struct Index { std::vector<Guid> roots; std::map<Guid, Node> nodes; };

    SceneDocument(std::unique_ptr<SceneWorld> world, std::string assetId, std::string name, std::filesystem::path path);
    static std::vector<uint8_t> read(const std::filesystem::path&);
    static void write(const std::filesystem::path&, const std::vector<uint8_t>&); // atomic replace

    const SceneWorld& world() const { return *world_; }
    const std::string& assetId() const { return assetId_; }
    const std::string& name() const { return name_; }
    const std::filesystem::path& path() const { return path_; }
    const Journal& journal() const { return journal_; }
    uint64_t revision() const { return revision_; }
    bool dirty() const { return journal_.dirty(); }
    // A read-only document shows a world that changes outside the journal (a
    // play session's): every mutation throws, and simulated() refreshes views.
    bool readOnly() const { return readOnly_; }
    void setReadOnly(bool r) { readOnly_ = r; }
    void simulated() { ++revision_; }

    void execute(std::unique_ptr<Command>);
    void record(std::unique_ptr<Command>);
    void preview(Guid entity, const std::optional<Transform>&);
    void previewComponent(Guid entity, const std::string& type, const std::optional<std::vector<uint8_t>>&);
    bool undo();
    bool redo();
    void save();

    Guid selection() const { return selection_; }
    void select(Guid g) { selection_ = g.null() || world_->exists(g) ? g : Guid{}; }
    // Hierarchy snapshot rebuilt after commands (not during previews). Children and roots
    // sort by name, then GUID, so the outliner order is stable across undo.
    const Index& index();
    std::string displayName(Guid) const;

private:
    std::unique_ptr<SceneWorld> world_;
    std::string assetId_, name_;
    std::filesystem::path path_;
    Journal journal_;
    Guid selection_;
    bool readOnly_ = false;
    uint64_t revision_ = 1, structure_ = 1, indexed_ = 0;
    Index index_;
    void focus(Guid g) { select(g); ++revision_; ++structure_; }
    void writable() const;
};
}
