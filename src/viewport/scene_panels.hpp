// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "project/scene_document.hpp"
#include "inspector/property_grid.hpp"
#include "ui/nodo.hpp"
#include "core/math.hpp"
#include <optional>
#include <string>
#include <utility>

namespace lab {
enum class NewEntity { Empty, Box, Sphere, Capsule };
// Entity state for an "Add" action, named uniquely among existing labels.
EntityState newEntity(const SceneDocument& doc, NewEntity kind, Guid parent, math::Vec3 worldPosition);

// Scene hierarchy (outliner) and the selected entity's properties. All edits
// become journal commands; field drags preview live and record one command.
class ScenePanels {
public:
    struct Requests { bool remove = false, frame = false; std::optional<NewEntity> add; Guid addParent; };
    // Returns true when the user selected an entity this frame.
    bool outliner(SceneDocument& doc, const nodo::Fonts& fonts, Requests& requests, std::string& status);
    // `schemas` supplies the engine's reflected component types; without it,
    // components are summarized read-only.
    void inspector(SceneDocument& doc, const nodo::Fonts& fonts, Requests& requests, std::string& status, const SchemaRuntime* schemas);
    void reset() { editing_.reset(); renaming_ = {}; eulerFor_ = {}; components_.reset(); }
private:
    struct Edit { Guid entity; std::optional<Transform> before; };
    std::optional<Edit> editing_;
    PropertyGrid components_;
    // Draws a generated panel for each engine component the entity has; returns the types drawn.
    std::vector<std::string> componentPanels(SceneDocument& doc, Guid g, const nodo::Fonts& fonts, std::string& status, const SchemaRuntime& schemas);
    Guid renaming_, eulerFor_;
    char renameBuffer_[257]{}, nameBuffer_[257]{};
    // Structural edits wait until the tree is drawn: the hierarchy index must stay stable meanwhile.
    std::optional<std::pair<Guid, Guid>> pendingReparent_;
    std::optional<std::pair<Guid, std::string>> pendingRename_;
    bool focusRename_ = false;
    math::Quat eulerSource_{};
    math::Vec3 eulerDegrees_{};
    bool node(SceneDocument& doc, Guid guid, Requests& requests, std::string& status);
    void contextMenu(SceneDocument& doc, Guid guid, Requests& requests);
};
}
