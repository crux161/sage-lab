// SPDX-License-Identifier: MPL-2.0
#include "scene_panels.hpp"
#include "ui/phosphor.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <set>

namespace lab {
namespace {
namespace icon = nodo::icon;
constexpr const char* payloadType = "SAGELAB_ENTITY";
const char* shapeName(ColliderShape s) {
    switch (s) {
    case ColliderShape::Box: return "Box";
    case ColliderShape::Sphere: return "Sphere";
    case ColliderShape::Capsule: return "Capsule";
    case ColliderShape::ConvexHull: return "Convex hull";
    case ColliderShape::Mesh: return "Mesh";
    case ColliderShape::Heightfield: return "Heightfield";
    case ColliderShape::Compound: return "Compound";
    }
    return "Unknown";
}
const char* assetKindName(uint32_t kind) {
    static const char* names[] = {"Other", "Mesh", "Material", "Texture", "Shader", "Audio", "Collider", "Scene", "Script", "Sequence", "Light", "Camera"};
    return kind < 12 ? names[kind] : "Unknown";
}
void addMenu(ScenePanels::Requests& r, Guid parent) {
    const std::pair<const char*, NewEntity> kinds[] = {{"Empty", NewEntity::Empty}, {"Box collider", NewEntity::Box},
                                                       {"Sphere collider", NewEntity::Sphere}, {"Capsule collider", NewEntity::Capsule}};
    for (const auto& [label, kind] : kinds) if (ImGui::MenuItem(label)) { r.add = kind; r.addParent = parent; }
}
}

EntityState newEntity(const SceneDocument& doc, NewEntity kind, Guid parent, math::Vec3 worldPosition) {
    static const char* bases[] = {"Empty", "Box", "Sphere", "Capsule"};
    const std::string base = bases[int(kind)];
    std::set<std::string> used;
    for (auto g : doc.world().entities()) used.insert(doc.world().label(g));
    std::string label = base;
    for (int n = 2; used.count(label); ++n) label = base + " " + std::to_string(n);
    EntityState s;
    s.guid = randomGuid();
    s.parent = parent;
    s.label = label;
    Transform t;
    t.position = parent.null() ? worldPosition : math::localPosition(doc.world().worldTransform(parent), worldPosition);
    s.transform = t;
    if (kind != NewEntity::Empty) {
        PhysicsBody b;
        b.flags = PhysicsBody::Static;
        if (kind == NewEntity::Box) { b.shape = ColliderShape::Box; b.dimensions = {0.5f, 0.5f, 0.5f}; }
        if (kind == NewEntity::Sphere) { b.shape = ColliderShape::Sphere; b.dimensions = {0.5f, 0, 0}; }
        if (kind == NewEntity::Capsule) { b.shape = ColliderShape::Capsule; b.dimensions = {0.3f, 0.6f, 0}; }
        s.physics = b;
    }
    return s;
}

void ScenePanels::contextMenu(SceneDocument& doc, Guid guid, Requests& r) {
    if (!ImGui::BeginPopupContextItem("entity-menu")) return;
    doc.select(guid);
    if (doc.readOnly()) {
        if (ImGui::MenuItem("Frame in view", "F")) r.frame = true;
        ImGui::EndPopup();
        return;
    }
    if (ImGui::BeginMenu("Add child")) { addMenu(r, guid); ImGui::EndMenu(); }
    if (ImGui::MenuItem("Rename", "F2")) { renaming_ = guid; focusRename_ = true; std::snprintf(renameBuffer_, sizeof(renameBuffer_), "%s", doc.world().label(guid).c_str()); }
    if (ImGui::MenuItem("Clear parent", nullptr, false, !doc.world().parent(guid).null())) pendingReparent_ = std::make_pair(guid, Guid{});
    if (ImGui::MenuItem("Frame in view", "F")) r.frame = true;
    ImGui::Separator();
    if (ImGui::MenuItem("Delete", "Delete")) r.remove = true;
    ImGui::EndPopup();
}
bool ScenePanels::node(SceneDocument& doc, Guid guid, Requests& r, std::string& status) {
    const auto& n = doc.index().nodes.at(guid);
    const std::string id = formatGuid(guid);
    ImGui::PushID(id.c_str());
    bool clicked = false;
    if (renaming_ == guid) {
        if (focusRename_) { ImGui::SetKeyboardFocusHere(); focusRename_ = false; }
        ImGui::SetNextItemWidth(-1);
        const bool enter = ImGui::InputText("##rename", renameBuffer_, sizeof(renameBuffer_), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if (enter || (ImGui::IsItemDeactivated() && !ImGui::IsKeyPressed(ImGuiKey_Escape))) {
            if (renameBuffer_ != doc.world().label(guid)) pendingRename_ = std::make_pair(guid, std::string(renameBuffer_));
            renaming_ = {};
        } else if (ImGui::IsItemDeactivated()) renaming_ = {};
        ImGui::PopID();
        return false;
    }
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
    if (n.children.empty()) flags |= ImGuiTreeNodeFlags_Leaf;
    if (doc.selection() == guid) flags |= ImGuiTreeNodeFlags_Selected;
    const bool collider = doc.world().physics(guid).has_value();
    const bool open = ImGui::TreeNodeEx("entity", flags, "%s  %s", collider ? icon::Cube : icon::Circle, n.label.c_str());
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) { doc.select(guid); clicked = true; }
    if (!doc.readOnly() && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        renaming_ = guid; focusRename_ = true;
        std::snprintf(renameBuffer_, sizeof(renameBuffer_), "%s", doc.world().label(guid).c_str());
    }
    if (!doc.readOnly() && ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload(payloadType, &guid, sizeof(Guid));
        ImGui::Text("%s  %s", icon::TreeStructure, n.label.c_str());
        ImGui::EndDragDropSource();
    }
    if (!doc.readOnly() && ImGui::BeginDragDropTarget()) {
        if (auto p = ImGui::AcceptDragDropPayload(payloadType)) {
            Guid child;
            std::memcpy(&child, p->Data, sizeof(Guid));
            pendingReparent_ = std::make_pair(child, guid);
        }
        ImGui::EndDragDropTarget();
    }
    contextMenu(doc, guid, r);
    if (open) {
        for (auto c : n.children) clicked = node(doc, c, r, status) || clicked;
        ImGui::TreePop();
    }
    ImGui::PopID();
    return clicked;
}
bool ScenePanels::outliner(SceneDocument& doc, const nodo::Fonts& fonts, Requests& r, std::string& status) {
    const bool editable = !doc.readOnly();
    if (editable) {
        if (nodo::button(icon::Plus, "Add", "Add an entity at the centre of the view")) ImGui::OpenPopup("add-entity");
        if (ImGui::BeginPopup("add-entity")) { addMenu(r, {}); ImGui::EndPopup(); }
        ImGui::SameLine();
        ImGui::BeginDisabled(doc.selection().null());
        if (nodo::button(icon::Trash, "Delete", "Delete the selected entity and its children (Delete)")) r.remove = true;
        ImGui::EndDisabled();
    } else nodo::badge("PLAYING  ·  READ-ONLY", nodo::color::warning);
    nodo::eyebrow(fonts, (std::to_string(doc.index().nodes.size()) + (editable ? " ENTITIES  ·  DRAG ONTO AN ENTITY TO PARENT" : " ENTITIES  ·  LIVE")).c_str());
    bool clicked = false;
    pendingReparent_.reset(); pendingRename_.reset();
    ImGui::BeginChild("outliner-tree", {0, 0}, ImGuiChildFlags_None);
    const auto roots = doc.index().roots;
    for (auto g : roots) clicked = node(doc, g, r, status) || clicked;
    // The space below the tree clears the selection and accepts drops to unparent.
    const ImVec2 rest{std::max(ImGui::GetContentRegionAvail().x, 1.0f), std::max(ImGui::GetContentRegionAvail().y, 28.0f)};
    ImGui::InvisibleButton("##scene-root", rest);
    if (ImGui::IsItemClicked()) doc.select({});
    if (editable && ImGui::BeginDragDropTarget()) {
        if (auto p = ImGui::AcceptDragDropPayload(payloadType)) {
            Guid child;
            std::memcpy(&child, p->Data, sizeof(Guid));
            pendingReparent_ = std::make_pair(child, Guid{});
        }
        ImGui::EndDragDropTarget();
    }
    const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    ImGui::EndChild();
    if (focused && renaming_.null() && !ImGui::GetIO().WantTextInput && !doc.selection().null()) {
        if (editable && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))) r.remove = true;
        if (editable && ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
            renaming_ = doc.selection(); focusRename_ = true;
            std::snprintf(renameBuffer_, sizeof(renameBuffer_), "%s", doc.world().label(renaming_).c_str());
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F, false)) r.frame = true;
    }
    try {
        if (pendingReparent_) {
            const auto [child, parent] = *pendingReparent_;
            if (doc.world().exists(child) && doc.world().parent(child) != parent) doc.execute(reparentCommand(doc.world(), child, parent));
        }
        if (pendingRename_ && doc.world().exists(pendingRename_->first))
            doc.execute(renameCommand(pendingRename_->first, doc.world().label(pendingRename_->first), pendingRename_->second));
    } catch (const std::exception& e) { status = e.what(); }
    pendingReparent_.reset(); pendingRename_.reset();
    return clicked;
}
std::vector<std::string> ScenePanels::componentPanels(SceneDocument& doc, Guid g, const nodo::Fonts& fonts, std::string& status,
                                                      const SchemaRuntime& schemas) {
    std::vector<std::string> drawn;
    for (const auto& type : doc.world().componentTypes()) {
        const auto bytes = doc.world().component(g, type);
        if (!bytes) continue;
        const SchemaStruct* layout = nullptr;
        Record record;
        try { layout = &schemas.type(type); record = decode(*layout, *bytes); }
        catch (const std::exception& e) { status = e.what(); continue; }
        drawn.push_back(type);
        nodo::rule();
        std::string title = layout->label();
        for (auto& c : title) c = char(std::toupper(static_cast<unsigned char>(c)));
        nodo::eyebrow(fonts, (title + (layout->category.empty() ? "" : "  ·  " + layout->category)).c_str());
        if (!layout->tooltip.empty() && layout->tooltip != layout->name && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            ImGui::SetTooltip("%s", layout->tooltip.c_str());
        PropertyGrid::Options options;
        options.id = type.c_str();
        auto change = components_.draw(*layout, record, [&](size_t i, const Value& v) { return schemas.check(layout->fields[i], v); }, fonts, options);
        if (!change) continue;
        try {
            Record next = record;
            next[change->field] = change->after;
            auto after = *bytes;
            encode(*layout, next, after);
            if (!change->done) { doc.previewComponent(g, type, after); continue; }
            Record prior = record;
            prior[change->field] = change->before;
            auto before = *bytes;
            encode(*layout, prior, before);
            if (before != after) doc.execute(componentCommand(g, type, before, after, "Edit " + layout->fields[change->field].label()));
            else doc.previewComponent(g, type, after);
        } catch (const std::exception& e) { status = e.what(); }
    }
    return drawn;
}
void ScenePanels::inspector(SceneDocument& doc, const nodo::Fonts& fonts, Requests& r, std::string& status, const SchemaRuntime* schemas) {
    const Guid g = doc.selection();
    const auto& world = doc.world();
    if (g.null() || !world.exists(g)) {
        nodo::empty(fonts, icon::SlidersHorizontal, "Nothing selected", "Select an entity in the scene view or hierarchy.", 220);
        return;
    }
    const std::string id = formatGuid(g);
    ImGui::PushID(id.c_str());
    // While playing, fields track the simulation live but cannot be edited.
    const bool editable = !doc.readOnly();
    ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 0.85f);
    nodo::eyebrow(fonts, "NAME");
    ImGui::BeginDisabled(!editable);
    const ImGuiID nameId = ImGui::GetID("##name");
    if (ImGui::GetActiveID() != nameId) std::snprintf(nameBuffer_, sizeof(nameBuffer_), "%s", world.label(g).c_str());
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##name", "Unnamed entity", nameBuffer_, sizeof(nameBuffer_));
    if (ImGui::IsItemDeactivatedAfterEdit() && nameBuffer_ != world.label(g)) {
        try { doc.execute(renameCommand(g, world.label(g), nameBuffer_)); } catch (const std::exception& e) { status = e.what(); }
    }
    ImGui::EndDisabled();
    nodo::eyebrow(fonts, "IDENTITY");
    nodo::mono(fonts, id.c_str());
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("Persistent SageGuid. Click to copy.");
    if (ImGui::IsItemClicked()) ImGui::SetClipboardText(id.c_str());
    const Guid parent = world.parent(g);
    nodo::muted(parent.null() ? "Parent: scene root" : ("Parent: " + doc.displayName(parent)).c_str());
    nodo::rule();

    nodo::eyebrow(fonts, editable ? "TRANSFORM  ·  LOCAL" : "TRANSFORM  ·  LOCAL  ·  SIMULATED");
    ImGui::BeginDisabled(!editable);
    const auto local = world.transform(g);
    Transform t = local.value_or(Transform{});
    if (eulerFor_ != g || eulerSource_ != t.rotation) {
        const auto e = math::toEuler(t.rotation);
        eulerDegrees_ = {e[0] * 180 / math::pi, e[1] * 180 / math::pi, e[2] * 180 / math::pi};
        eulerFor_ = g; eulerSource_ = t.rotation;
    }
    auto field = [&](const char* label, float* values, float speed, const char* format, auto&& apply) {
        ImGui::SetNextItemWidth(-90);
        const bool changed = ImGui::DragFloat3(label, values, speed, 0, 0, format);
        if (ImGui::IsItemActivated()) editing_ = Edit{g, local};
        if (changed) {
            apply();
            try { doc.preview(g, t); } catch (const std::exception& e) { status = e.what(); }
        }
        if (ImGui::IsItemDeactivatedAfterEdit() && editing_ && editing_->entity == g) {
            try {
                const auto now = world.transform(g);
                if (now && !(editing_->before && sameTransform(*now, *editing_->before))) doc.record(transformCommand(g, editing_->before, now, "Edit transform"));
            } catch (const std::exception& e) { status = e.what(); }
            editing_.reset();
        }
    };
    float position[3] = {t.position[0], t.position[1], t.position[2]};
    field("Position", position, 0.01f, "%.3f m", [&] { t.position = {position[0], position[1], position[2]}; });
    float degrees[3] = {eulerDegrees_[0], eulerDegrees_[1], eulerDegrees_[2]};
    field("Rotation", degrees, 0.25f, "%.2f°", [&] {
        eulerDegrees_ = {degrees[0], degrees[1], degrees[2]};
        t.rotation = math::fromEuler({degrees[0] * math::pi / 180, degrees[1] * math::pi / 180, degrees[2] * math::pi / 180});
        eulerSource_ = t.rotation;
    });
    float scale[3] = {t.scale[0], t.scale[1], t.scale[2]};
    field("Scale", scale, 0.01f, "%.3f", [&] { t.scale = {scale[0], scale[1], scale[2]}; });
    nodo::muted("Rotation is shown as X, Y, Z degrees, applied in that order.");
    if (ImGui::Button("Reset transform") && local && !sameTransform(*local, Transform{})) {
        try { doc.execute(transformCommand(g, local, Transform{}, "Reset transform")); } catch (const std::exception& e) { status = e.what(); }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Frame in view")) r.frame = true;

    std::vector<std::string> generated;
    ImGui::BeginDisabled(!editable);
    if (schemas) generated = componentPanels(doc, g, fonts, status, *schemas);
    ImGui::EndDisabled();
    const bool reflectedPhysics = std::find(generated.begin(), generated.end(), "SagePhysicsBody") != generated.end();
    const bool reflectedAudio = std::find(generated.begin(), generated.end(), "SageAudioTrigger") != generated.end();
    if (auto body = world.physics(g); body && !reflectedPhysics) {
        nodo::rule();
        nodo::eyebrow(fonts, "COLLIDER");
        const auto& d = body->dimensions;
        if (body->shape == ColliderShape::Sphere) ImGui::Text("%s · radius %.3f m", shapeName(body->shape), double(d[0]));
        else if (body->shape == ColliderShape::Capsule) ImGui::Text("%s · radius %.3f m · half height %.3f m", shapeName(body->shape), double(d[0]), double(d[1]));
        else ImGui::Text("%s · half extents %.3f × %.3f × %.3f m", shapeName(body->shape), double(d[0]), double(d[1]), double(d[2]));
        std::string kind = body->flags & PhysicsBody::Static ? "Static" : body->flags & PhysicsBody::Kinematic ? "Kinematic" : "Dynamic";
        if (body->flags & PhysicsBody::Trigger) kind += " trigger";
        nodo::muted((kind + " · mass " + std::to_string(body->mass).substr(0, 6) + " kg").c_str());
        nodo::muted("Collider properties need an SDK with reflected component schemas to edit.");
    }
    const auto state = world.capture(g);
    const bool audioSummary = state.audio && !reflectedAudio;
    if (state.render || audioSummary || !state.assets.empty() || !state.tags.empty()) {
        nodo::rule();
        nodo::eyebrow(fonts, "COMPONENTS");
        if (state.render) ImGui::Text("Render binding · shader %u · material %u", state.render->shader, state.render->material);
        if (audioSummary) ImGui::Text("Audio trigger · event %u · gain %.2f", state.audio->event, double(state.audio->gain));
        for (const auto& ref : state.assets) {
            ImGui::TextUnformatted((std::string(assetKindName(ref.kind)) + " asset · slot " + std::to_string(ref.slot)).c_str());
            nodo::mono(fonts, formatGuid(ref.guid).c_str());
        }
        for (const auto& tag : state.tags) nodo::badge(tag.c_str());
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
}
}
