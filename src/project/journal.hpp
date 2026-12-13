// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/scene.hpp"
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lab {
// One reversible scene edit. Commands address entities by persistent GUID and
// store complete before/after values, so revert restores exact bytes.
// apply/revert either succeed or throw with the world unchanged.
class Command {
public:
    virtual ~Command() = default;
    virtual void apply(SceneWorld&) = 0;
    virtual void revert(SceneWorld&) = 0;
    virtual std::string name() const = 0;
    // Entity to select after apply (applied = true) or revert; null clears.
    virtual Guid focus(bool applied) const = 0;
};

std::unique_ptr<Command> transformCommand(Guid entity, std::optional<Transform> before, std::optional<Transform> after,
                                          std::string name = "Transform");
std::unique_ptr<Command> renameCommand(Guid entity, std::string before, std::string after);
// Replaces (or adds or removes) one engine component's bytes; see SceneWorld::component.
std::unique_ptr<Command> componentCommand(Guid entity, std::string type, std::optional<std::vector<uint8_t>> before,
                                          std::optional<std::vector<uint8_t>> after, std::string name);
// Keeps the entity's world pose: its local transform is recomputed beneath the new parent.
std::unique_ptr<Command> reparentCommand(const SceneWorld&, Guid entity, Guid newParent);
// States are created in order, so parents must precede their children.
std::unique_ptr<Command> createCommand(std::vector<EntityState> parentsFirst, std::string name);
// Deletes the entity and all of its descendants.
std::unique_ptr<Command> deleteCommand(const SceneWorld&, Guid root);

// `root` and its descendants, breadth first (parents before children; siblings in GUID order).
std::vector<Guid> subtree(const SceneWorld&, Guid root);
bool isDescendant(const SceneWorld&, Guid entity, Guid ancestor);
constexpr size_t maxLabelBytes = 256;
void validateLabel(const std::string&);

// Linear undo/redo history with a save point. Executing a new command after
// undoing discards the redo branch. The oldest entries drop beyond `limit`.
class Journal {
    struct Entry { std::unique_ptr<Command> command; uint64_t id; };
    std::vector<Entry> done_, undone_;
    uint64_t nextId_ = 1, savedId_ = 0, baseId_ = 0;
    size_t limit_;
    uint64_t top() const { return done_.empty() ? baseId_ : done_.back().id; }
public:
    explicit Journal(size_t limit = 1000) : limit_(limit ? limit : 1) {}
    Guid execute(SceneWorld&, std::unique_ptr<Command>);
    // Records a command whose effect is already in the world (e.g. a finished gizmo drag).
    void record(std::unique_ptr<Command>);
    std::optional<Guid> undo(SceneWorld&);
    std::optional<Guid> redo(SceneWorld&);
    bool canUndo() const { return !done_.empty(); }
    bool canRedo() const { return !undone_.empty(); }
    std::string undoName() const { return done_.empty() ? std::string() : done_.back().command->name(); }
    std::string redoName() const { return undone_.empty() ? std::string() : undone_.back().command->name(); }
    size_t undoDepth() const { return done_.size(); }
    size_t redoDepth() const { return undone_.size(); }
    bool dirty() const { return top() != savedId_; }
    void markSaved() { savedId_ = top(); }
};
}
