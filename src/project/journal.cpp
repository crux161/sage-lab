// SPDX-License-Identifier: MPL-2.0
#include "journal.hpp"
#include <algorithm>
#include <map>
#include <stdexcept>

namespace lab {
namespace {
class TransformCommand final : public Command {
    Guid entity_;
    std::optional<Transform> before_, after_;
    std::string name_;
public:
    TransformCommand(Guid e, std::optional<Transform> b, std::optional<Transform> a, std::string n)
        : entity_(e), before_(std::move(b)), after_(std::move(a)), name_(std::move(n)) {}
    void apply(SceneWorld& w) override { w.setTransform(entity_, after_); }
    void revert(SceneWorld& w) override { w.setTransform(entity_, before_); }
    std::string name() const override { return name_; }
    Guid focus(bool) const override { return entity_; }
};
class RenameCommand final : public Command {
    Guid entity_;
    std::string before_, after_;
public:
    RenameCommand(Guid e, std::string b, std::string a) : entity_(e), before_(std::move(b)), after_(std::move(a)) {}
    void apply(SceneWorld& w) override { w.setLabel(entity_, after_); }
    void revert(SceneWorld& w) override { w.setLabel(entity_, before_); }
    std::string name() const override { return "Rename"; }
    Guid focus(bool) const override { return entity_; }
};
class ComponentCommand final : public Command {
    Guid entity_;
    std::string type_, name_;
    std::optional<std::vector<uint8_t>> before_, after_;
public:
    ComponentCommand(Guid e, std::string type, std::optional<std::vector<uint8_t>> b, std::optional<std::vector<uint8_t>> a, std::string name)
        : entity_(e), type_(std::move(type)), name_(std::move(name)), before_(std::move(b)), after_(std::move(a)) {}
    void apply(SceneWorld& w) override { w.setComponent(entity_, type_, after_); }
    void revert(SceneWorld& w) override { w.setComponent(entity_, type_, before_); }
    std::string name() const override { return name_; }
    Guid focus(bool) const override { return entity_; }
};
class ReparentCommand final : public Command {
    Guid entity_, oldParent_, newParent_;
    std::optional<Transform> oldLocal_, newLocal_;
    bool entityHadRecord_, parentHadRecord_;
    static void move(SceneWorld& w, Guid e, Guid fromParent, Guid toParent, const std::optional<Transform>& fromLocal,
                     const std::optional<Transform>& toLocal) {
        w.setParent(e, toParent);
        try { w.setTransform(e, toLocal); }
        catch (...) { w.setParent(e, fromParent); w.setTransform(e, fromLocal); throw; }
    }
public:
    ReparentCommand(Guid e, Guid op, Guid np, std::optional<Transform> ol, std::optional<Transform> nl, bool entityHad, bool parentHad)
        : entity_(e), oldParent_(op), newParent_(np), oldLocal_(std::move(ol)), newLocal_(std::move(nl)),
          entityHadRecord_(entityHad), parentHadRecord_(parentHad) {}
    void apply(SceneWorld& w) override { move(w, entity_, oldParent_, newParent_, oldLocal_, newLocal_); }
    void revert(SceneWorld& w) override {
        move(w, entity_, newParent_, oldParent_, newLocal_, oldLocal_);
        // Parenting gave both entities hierarchy records; forget the ones that were new.
        try {
            if (!parentHadRecord_) w.dropHierarchyRecord(newParent_);
            if (!entityHadRecord_) w.dropHierarchyRecord(entity_);
        } catch (...) {
            try { move(w, entity_, oldParent_, newParent_, oldLocal_, newLocal_); } catch (...) {}
            throw;
        }
    }
    std::string name() const override { return newParent_.null() ? "Clear parent" : "Set parent"; }
    Guid focus(bool) const override { return entity_; }
};
// Creates states in order; removes leaves first. Partial failures roll back.
void createAll(SceneWorld& w, const std::vector<EntityState>& states) {
    size_t made = 0;
    try { for (; made < states.size(); ++made) w.restore(states[made]); }
    catch (...) {
        while (made > 0) { try { w.destroy(states[--made].guid); } catch (...) {} }
        throw;
    }
}
void destroyAll(SceneWorld& w, const std::vector<EntityState>& states) {
    size_t left = states.size();
    try { for (; left > 0; --left) w.destroy(states[left - 1].guid); }
    catch (...) {
        for (; left < states.size(); ++left) { try { w.restore(states[left]); } catch (...) {} }
        throw;
    }
}
class CreateCommand final : public Command {
    std::vector<EntityState> states_;
    std::string name_;
    bool create_;
    std::vector<Guid> bareParents_; // parents outside the set that had no hierarchy record before creation
    void make(SceneWorld& w) {
        std::vector<Guid> bare;
        for (const auto& s : states_) {
            if (s.parent.null() || std::find(bare.begin(), bare.end(), s.parent) != bare.end()) continue;
            const bool inside = std::any_of(states_.begin(), states_.end(), [&](const EntityState& o) { return o.guid == s.parent; });
            if (!inside && w.exists(s.parent) && !w.hierarchyRecord(s.parent)) bare.push_back(s.parent);
        }
        try { createAll(w, states_); }
        catch (...) { for (auto g : bare) { try { w.dropHierarchyRecord(g); } catch (...) {} } throw; }
        bareParents_ = std::move(bare);
    }
    void unmake(SceneWorld& w) {
        destroyAll(w, states_);
        try { for (auto g : bareParents_) w.dropHierarchyRecord(g); }
        catch (...) { try { createAll(w, states_); } catch (...) {} throw; }
    }
public:
    CreateCommand(std::vector<EntityState> s, std::string n, bool create) : states_(std::move(s)), name_(std::move(n)), create_(create) {
        if (states_.empty()) throw std::runtime_error("Nothing to " + std::string(create ? "create" : "delete"));
    }
    void apply(SceneWorld& w) override { create_ ? make(w) : unmake(w); }
    void revert(SceneWorld& w) override { create_ ? unmake(w) : make(w); }
    std::string name() const override { return name_; }
    Guid focus(bool applied) const override { return applied == create_ ? states_.front().guid : Guid{}; }
};
}

void validateLabel(const std::string& label) {
    if (label.size() > maxLabelBytes) throw std::runtime_error("Names are limited to 256 bytes");
    for (unsigned char c : label) if (c < 0x20 || c == 0x7f) throw std::runtime_error("Names cannot contain control characters");
}
std::unique_ptr<Command> transformCommand(Guid e, std::optional<Transform> before, std::optional<Transform> after, std::string name) {
    return std::make_unique<TransformCommand>(e, std::move(before), std::move(after), std::move(name));
}
std::unique_ptr<Command> renameCommand(Guid e, std::string before, std::string after) {
    validateLabel(after);
    return std::make_unique<RenameCommand>(e, std::move(before), std::move(after));
}
std::unique_ptr<Command> componentCommand(Guid e, std::string type, std::optional<std::vector<uint8_t>> before,
                                          std::optional<std::vector<uint8_t>> after, std::string name) {
    return std::make_unique<ComponentCommand>(e, std::move(type), std::move(before), std::move(after), std::move(name));
}
bool isDescendant(const SceneWorld& w, Guid entity, Guid ancestor) {
    // Bounded walk: SAGE caps hierarchy depth at 1024.
    for (int depth = 0; !entity.null() && depth < 4096; ++depth) {
        entity = w.parent(entity);
        if (entity == ancestor) return true;
    }
    return false;
}
std::unique_ptr<Command> reparentCommand(const SceneWorld& w, Guid e, Guid newParent) {
    if (!w.exists(e)) throw std::runtime_error("The entity no longer exists");
    if (!newParent.null() && !w.exists(newParent)) throw std::runtime_error("The new parent no longer exists");
    if (e == newParent || (!newParent.null() && isDescendant(w, newParent, e)))
        throw std::runtime_error("An entity cannot be parented to itself or one of its children");
    const Guid oldParent = w.parent(e);
    if (oldParent == newParent) throw std::runtime_error("The entity already has that parent");
    const auto oldLocal = w.transform(e);
    const Transform parentWorld = newParent.null() ? Transform{} : w.worldTransform(newParent);
    std::optional<Transform> newLocal = math::relativeTo(parentWorld, w.worldTransform(e));
    if (!oldLocal && sameTransform(*newLocal, Transform{})) newLocal.reset();
    return std::make_unique<ReparentCommand>(e, oldParent, newParent, oldLocal, newLocal, w.hierarchyRecord(e),
                                             newParent.null() || w.hierarchyRecord(newParent));
}
std::unique_ptr<Command> createCommand(std::vector<EntityState> states, std::string name) {
    for (const auto& s : states) validateLabel(s.label);
    return std::make_unique<CreateCommand>(std::move(states), std::move(name), true);
}
std::vector<Guid> subtree(const SceneWorld& w, Guid root) {
    std::map<Guid, std::vector<Guid>> children;
    for (auto g : w.entities()) children[w.parent(g)].push_back(g);
    for (auto& entry : children) std::sort(entry.second.begin(), entry.second.end());
    std::vector<Guid> out{root};
    for (size_t i = 0; i < out.size(); ++i) {
        auto it = children.find(out[i]);
        if (it != children.end()) out.insert(out.end(), it->second.begin(), it->second.end());
    }
    return out;
}
std::unique_ptr<Command> deleteCommand(const SceneWorld& w, Guid root) {
    if (!w.exists(root)) throw std::runtime_error("The entity no longer exists");
    std::vector<EntityState> states;
    for (auto g : subtree(w, root)) states.push_back(w.capture(g));
    const std::string name = states.size() > 1 ? "Delete " + std::to_string(states.size()) + " entities" : "Delete";
    return std::make_unique<CreateCommand>(std::move(states), name, false);
}

Guid Journal::execute(SceneWorld& w, std::unique_ptr<Command> command) {
    command->apply(w);
    const Guid focus = command->focus(true);
    record(std::move(command));
    return focus;
}
void Journal::record(std::unique_ptr<Command> command) {
    undone_.clear();
    done_.push_back({std::move(command), nextId_++});
    if (done_.size() > limit_) {
        baseId_ = done_.front().id;
        done_.erase(done_.begin());
    }
}
std::optional<Guid> Journal::undo(SceneWorld& w) {
    if (done_.empty()) return std::nullopt;
    auto entry = std::move(done_.back());
    done_.pop_back();
    try { entry.command->revert(w); }
    catch (...) { done_.push_back(std::move(entry)); throw; }
    const Guid focus = entry.command->focus(false);
    undone_.push_back(std::move(entry));
    return focus;
}
std::optional<Guid> Journal::redo(SceneWorld& w) {
    if (undone_.empty()) return std::nullopt;
    auto entry = std::move(undone_.back());
    undone_.pop_back();
    try { entry.command->apply(w); }
    catch (...) { undone_.push_back(std::move(entry)); throw; }
    const Guid focus = entry.command->focus(true);
    done_.push_back(std::move(entry));
    return focus;
}
}
