// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/scene.hpp"
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace lab::testing {
// Minimal SceneWorld with SAGE's documented semantics: GUID-addressed entities,
// cycle-checked parenting, destroy reparents children to the grandparent and
// serialize is canonical (sorted by GUID).
class FakeWorld final : public SceneWorld {
    std::map<Guid, EntityState> e_;
    std::set<Guid> records_; // like SAGE: set by parenting, kept after unlinking
    const EntityState& at(Guid g) const {
        auto it = e_.find(g);
        if (it == e_.end()) throw std::runtime_error("No such entity");
        return it->second;
    }
public:
    int failRestoreAfter = -1; // fault injection: restore throws once this many have succeeded
    std::vector<Guid> entities() const override { std::vector<Guid> out; for (auto& [g, _] : e_) out.push_back(g); return out; }
    bool exists(Guid g) const override { return e_.count(g) != 0; }
    Guid parent(Guid g) const override { return at(g).parent; }
    std::string label(Guid g) const override { return at(g).label; }
    std::optional<Transform> transform(Guid g) const override { return at(g).transform; }
    Transform worldTransform(Guid g) const override {
        const auto& s = at(g);
        const Transform local = s.transform.value_or(Transform{});
        return s.parent.null() ? local : math::compose(worldTransform(s.parent), local);
    }
    std::optional<PhysicsBody> physics(Guid g) const override { return at(g).physics; }
    bool hierarchyRecord(Guid g) const override { at(g); return records_.count(g) != 0; }
    EntityState capture(Guid g) const override { auto s = at(g); s.hierarchyRecord = hierarchyRecord(g); return s; }
    void restore(const EntityState& s) override {
        if (failRestoreAfter == 0) throw std::runtime_error("Injected failure");
        if (failRestoreAfter > 0) --failRestoreAfter;
        if (s.guid.null() || exists(s.guid)) throw std::runtime_error("GUID in use");
        if (!s.parent.null() && !exists(s.parent)) throw std::runtime_error("Missing parent");
        e_[s.guid] = s;
        if (!s.parent.null() || s.hierarchyRecord) records_.insert(s.guid);
        if (!s.parent.null()) records_.insert(s.parent);
    }
    void destroy(Guid g) override {
        const Guid up = at(g).parent;
        for (auto& [_, s] : e_) if (s.parent == g) s.parent = up;
        e_.erase(g);
        records_.erase(g);
    }
    void setParent(Guid child, Guid p) override {
        at(child);
        for (Guid a = p; !a.null(); a = at(a).parent) if (a == child) throw std::runtime_error("Cycle");
        e_[child].parent = p;
        records_.insert(child);
        if (!p.null()) records_.insert(p);
    }
    void dropHierarchyRecord(Guid g) override {
        if (!at(g).parent.null()) throw std::runtime_error("Has a parent");
        for (auto& [_, s] : e_) if (s.parent == g) throw std::runtime_error("Has children");
        records_.erase(g);
    }
    void setTransform(Guid g, const std::optional<Transform>& t) override { at(g); e_[g].transform = t; }
    void setLabel(Guid g, const std::string& l) override { at(g); e_[g].label = l; }
    std::map<std::pair<Guid, std::string>, std::vector<uint8_t>> components_;
    std::vector<std::string> componentTypes() const override { return {"Test"}; }
    std::optional<std::vector<uint8_t>> component(Guid g, const std::string& type) const override {
        at(g);
        auto it = components_.find({g, type});
        return it == components_.end() ? std::nullopt : std::optional<std::vector<uint8_t>>(it->second);
    }
    void setComponent(Guid g, const std::string& type, const std::optional<std::vector<uint8_t>>& bytes) override {
        at(g);
        if (bytes) components_[{g, type}] = *bytes; else components_.erase({g, type});
    }
    std::optional<PickHit> pick(math::Vec3, math::Vec3, float) const override { return std::nullopt; }
    std::vector<uint8_t> serialize() const override {
        std::vector<uint8_t> out;
        auto put = [&](const void* p, size_t n) { auto b = static_cast<const uint8_t*>(p); out.insert(out.end(), b, b + n); };
        for (auto& [g, s] : e_) {
            put(&g, sizeof g); put(&s.parent, sizeof s.parent);
            put(s.label.data(), s.label.size()); out.push_back(0);
            out.push_back(s.transform ? 1 : 0);
            if (s.transform) { put(s.transform->position.data(), 12); put(s.transform->rotation.data(), 16); put(s.transform->scale.data(), 12); }
            out.push_back(s.physics ? 1 : 0);
            if (s.physics) put(s.physics->dimensions.data(), 12);
            out.push_back(records_.count(g) ? 1 : 0);
        }
        return out;
    }
};
}
