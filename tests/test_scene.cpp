// SPDX-License-Identifier: MPL-2.0
// Scene editing regressions. Without arguments the command journal and scene
// document run against an in-memory world. With an SDK zip they also run
// against the real engine: SAGEBIN1 round trips, undo-to-identical-bytes and
// GUID text that matches SAGE's own formatter.
#include "backends/sage/sage_scene.hpp"
#include "build/build.hpp"
#include "engine/registry.hpp"
#include "project/journal.hpp"
#include "project/project.hpp"
#include "project/scene_document.hpp"
#include <SDL3/SDL_loadso.h>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
using namespace lab;
#define CHECK(x) do { if (!(x)) throw std::runtime_error("Failed line " + std::to_string(__LINE__) + ": " #x); } while (0)
template <class F> void rejects(F fn, int line = __builtin_LINE()) {
    bool rejected = false;
    try { fn(); } catch (const std::exception&) { rejected = true; }
    if (!rejected) throw std::runtime_error("Not rejected at line " + std::to_string(line));
}
namespace {
bool near(math::Vec3 a, math::Vec3 b, float e = 1e-4f) { return math::length(a - b) <= e; }
bool nearQ(math::Quat a, math::Quat b, float e = 1e-4f) {
    const float d = std::fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
    return d >= 1 - e;
}
bool nearT(const Transform& a, const Transform& b) {
    return near(a.position, b.position) && nearQ(a.rotation, b.rotation) && near(a.scale, b.scale);
}
Guid id(uint64_t n) { return {n, 0x5a6e000000000000ull + n}; }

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
EntityState entity(Guid g, Guid parent, std::string label, std::optional<Transform> t = std::nullopt) {
    EntityState s; s.guid = g; s.parent = parent; s.label = std::move(label); s.transform = std::move(t);
    return s;
}
Transform trs(math::Vec3 p, math::Quat r = math::identity(), math::Vec3 s = {1, 1, 1}) { Transform t; t.position = p; t.rotation = r; t.scale = s; return t; }

void guidText() {
    const Guid g{0x0011223344556677ull, 0x8899aabbccddeeffull};
    CHECK(formatGuid(g) == "8899aabb-ccdd-eeff-0011-223344556677");
    CHECK(parseGuid("8899AABB-CCDD-EEFF-0011-223344556677") == g);
    CHECK(!parseGuid("8899aabb-ccdd-eeff-0011-22334455667"));
    CHECK(!parseGuid("8899aabbxccdd-eeff-0011-223344556677"));
    CHECK(!parseGuid("8899aabb-ccdd-eeff-0011-22334455667g"));
    const Guid a = randomGuid(), b = randomGuid();
    CHECK(!a.null() && a != b);
}

void journal() {
    FakeWorld w;
    Journal j;
    CHECK(!j.dirty() && !j.canUndo());
    // create, undo, redo
    CHECK(j.execute(w, createCommand({entity(id(1), {}, "Root", trs({1, 2, 3}))}, "Add Root")) == id(1));
    CHECK(w.exists(id(1)) && j.dirty() && j.undoName() == "Add Root");
    CHECK(j.undo(w) == Guid{} && !w.exists(id(1)) && !j.dirty() && j.canRedo());
    CHECK(j.redo(w) == id(1) && w.exists(id(1)) && j.dirty());
    j.markSaved(); CHECK(!j.dirty());
    const auto saved = w.serialize();

    // transform + rename, then undo back to the save point
    j.execute(w, transformCommand(id(1), w.transform(id(1)), trs({4, 5, 6}), "Move"));
    j.execute(w, renameCommand(id(1), "Root", "Renamed"));
    CHECK(w.label(id(1)) == "Renamed" && j.undoDepth() == 3 && j.dirty());
    j.undo(w); j.undo(w);
    CHECK(w.serialize() == saved && !j.dirty() && j.redoDepth() == 2);
    j.redo(w); CHECK(j.dirty() && w.transform(id(1))->position == math::Vec3({4, 5, 6}));
    // a new command discards the redo branch
    j.execute(w, renameCommand(id(1), "Root", "Other"));
    CHECK(!j.canRedo() && j.undoName() == "Rename");
    rejects([&] { renameCommand(id(1), "Other", "bad\nname"); });
    rejects([&] { renameCommand(id(1), "Other", std::string(maxLabelBytes + 1, 'x')); });
    CHECK(renameCommand(id(1), "Other", "")); // clearing a label is allowed; panels show "Entity xxxxxxxx"

    // record() keeps a change already in the world (gizmo drag) as one step
    const auto before = w.transform(id(1));
    w.setTransform(id(1), trs({9, 9, 9}));
    j.record(transformCommand(id(1), before, trs({9, 9, 9}), "Move"));
    j.undo(w); CHECK(w.transform(id(1))->position == before->position);
    j.redo(w); CHECK(w.transform(id(1))->position == math::Vec3({9, 9, 9}));

    // a failing command leaves history untouched
    const auto depth = j.undoDepth();
    rejects([&] { j.execute(w, transformCommand(id(99), std::nullopt, trs({1, 1, 1}))); });
    CHECK(j.undoDepth() == depth);
}

void hierarchy() {
    FakeWorld w;
    Journal j;
    const auto spin = math::axisAngle({0, 1, 0}, math::pi / 2);
    j.execute(w, createCommand({entity(id(1), {}, "Parent", trs({1, 2, 3}, spin, {2, 2, 2})),
                                entity(id(2), {}, "Child", trs({5, 0, 0}, math::axisAngle({1, 0, 0}, 0.3f))),
                                entity(id(3), {}, "Loose")},
                               "Add"));
    j.markSaved();
    const auto saved = w.serialize();
    const auto world = w.worldTransform(id(2));

    // keep-world reparent
    j.execute(w, reparentCommand(w, id(2), id(1)));
    CHECK(w.parent(id(2)) == id(1) && j.undoName() == "Set parent");
    CHECK(nearT(w.worldTransform(id(2)), world));
    CHECK(!nearT(*w.transform(id(2)), world));
    // an entity without a transform gains one that keeps it in place
    j.execute(w, reparentCommand(w, id(3), id(2)));
    CHECK(w.transform(id(3)) && nearT(w.worldTransform(id(3)), Transform{}));
    rejects([&] { reparentCommand(w, id(1), id(3)); }); // cycle through grandchild
    rejects([&] { reparentCommand(w, id(1), id(1)); });
    rejects([&] { reparentCommand(w, id(2), id(1)); }); // already the parent
    CHECK(isDescendant(w, id(3), id(1)) && !isDescendant(w, id(1), id(3)));
    j.execute(w, reparentCommand(w, id(2), {}));
    CHECK(w.parent(id(2)).null() && j.undoName() == "Clear parent" && nearT(w.worldTransform(id(2)), world));
    j.undo(w); j.undo(w); j.undo(w);
    CHECK(w.serialize() == saved && !j.dirty());

    // delete a subtree; undo restores it byte for byte
    j.execute(w, reparentCommand(w, id(2), id(1)));
    j.execute(w, reparentCommand(w, id(3), id(2)));
    j.execute(w, createCommand({entity(id(4), id(1), "Sibling")}, "Add Sibling"));
    const auto order = subtree(w, id(1));
    CHECK(order.size() == 4 && order[0] == id(1) && order[1] == id(2) && order[2] == id(4) && order[3] == id(3));
    const auto full = w.serialize();
    CHECK(j.execute(w, deleteCommand(w, id(1))).null());
    CHECK(j.undoName() == "Delete 4 entities" && w.entities().empty());
    CHECK(j.undo(w) == id(1) && w.serialize() == full);
    j.redo(w); CHECK(w.entities().empty());
    j.undo(w); CHECK(w.serialize() == full);

    // parenting under a childless root records it; undo forgets that record again
    j.execute(w, createCommand({entity(id(20), {}, "Bare")}, "Add Bare"));
    const auto bare = w.serialize();
    CHECK(!w.hierarchyRecord(id(20)));
    j.execute(w, createCommand({entity(id(21), id(20), "Kid")}, "Add Kid"));
    CHECK(w.hierarchyRecord(id(20)));
    j.undo(w); CHECK(w.serialize() == bare);
    j.redo(w); j.undo(w); CHECK(w.serialize() == bare);
    j.execute(w, reparentCommand(w, id(20), id(4)));
    j.undo(w); CHECK(w.serialize() == bare && !w.hierarchyRecord(id(20)));
    
    // creating many entities rolls back completely on a partial failure
    w.failRestoreAfter = 1;
    rejects([&] { j.execute(w, createCommand({entity(id(10), {}, "A"), entity(id(11), id(10), "B")}, "Add two")); });
    CHECK(!w.exists(id(10)) && !w.exists(id(11)) && w.serialize() == bare);
    w.failRestoreAfter = -1;
}

void historyLimit() {
    FakeWorld w;
    Journal j(3);
    j.execute(w, createCommand({entity(id(1), {}, "E", trs({0, 0, 0}))}, "Add"));
    j.markSaved();
    for (int i = 1; i <= 5; ++i) j.execute(w, transformCommand(id(1), w.transform(id(1)), trs({float(i), 0, 0}), "Move"));
    CHECK(j.undoDepth() == 3);
    while (j.canUndo()) j.undo(w);
    // two moves fell off the history, so the save point is unreachable
    CHECK(w.transform(id(1))->position == math::Vec3({2, 0, 0}) && j.dirty());
    while (j.canRedo()) j.redo(w);
    CHECK(w.transform(id(1))->position == math::Vec3({5, 0, 0}));
}

void document(const fs::path& root) {
    auto fake = std::make_unique<FakeWorld>();
    auto* w = fake.get();
    const auto path = root / "Fake.scene";
    SceneDocument doc(std::move(fake), "asset", "Fake", path);
    CHECK(!doc.dirty() && doc.index().nodes.empty());
    doc.execute(createCommand({entity(id(2), {}, "b"), entity(id(1), {}, "B"), entity(id(3), id(1), "child")}, "Add"));
    CHECK(doc.selection() == id(2));
    // Outliner order: case-folded name, then GUID; children under parents.
    const auto& index = doc.index();
    CHECK(index.roots.size() == 2 && index.roots[0] == id(1) && index.roots[1] == id(2));
    CHECK(index.nodes.at(id(1)).children.size() == 1 && index.nodes.at(id(1)).children[0] == id(3));
    CHECK(doc.displayName(id(3)) == "child");

    // previews are not edits until recorded
    const auto rev = doc.revision();
    doc.preview(id(3), trs({1, 0, 0}));
    CHECK(doc.revision() > rev && doc.journal().undoDepth() == 1);
    doc.record(transformCommand(id(3), std::nullopt, trs({1, 0, 0}), "Move"));
    doc.save();
    CHECK(!doc.dirty() && SceneDocument::read(path) == w->serialize());
    CHECK(doc.undo() && doc.dirty() && !w->transform(id(3)));
    CHECK(doc.selection() == id(3));
    CHECK(doc.undo() && doc.index().nodes.empty() && doc.selection().null());
    CHECK(!doc.undo());
    CHECK(doc.redo() && doc.redo() && !doc.dirty());
    doc.select(id(77)); CHECK(doc.selection().null());

    // reading refuses symlinks; writing replaces atomically
    fs::create_symlink(path, root / "link.scene");
    rejects([&] { SceneDocument::read(root / "link.scene"); });
    SceneDocument::write(path, {1, 2, 3});
    CHECK(SceneDocument::read(path) == std::vector<uint8_t>({1, 2, 3}));
    for (auto& entry : fs::directory_iterator(root)) CHECK(entry.path().extension() == ".scene");
}

// ---- Real engine -------------------------------------------------------------

void sage(const fs::path& root, const std::string& zip) {
    Registry registry(root / "registry");
    const auto sdk = registry.importSdk(zip);
    auto runtime = loadSageScenes(sdk);
    CHECK(runtime->sdkId() == sdk.id);

    // GUID text matches the engine's own formatter and parser.
    SDL_SharedObject* lib = SDL_LoadObject(sdk.engineLibrary.string().c_str());
    if (!lib) throw std::runtime_error("Cannot load " + sdk.engineLibrary.string() + ": " + SDL_GetError());
    auto format = reinterpret_cast<void (*)(Guid, char*)>(SDL_LoadFunction(lib, "sage_guid_format"));
    auto parse = reinterpret_cast<int (*)(const char*, Guid*)>(SDL_LoadFunction(lib, "sage_guid_parse"));
    auto compare = reinterpret_cast<int (*)(Guid, Guid)>(SDL_LoadFunction(lib, "sage_guid_compare"));
    CHECK(format && parse && compare);
    for (int i = 0; i < 64; ++i) {
        const Guid a = randomGuid(), b = randomGuid();
        char text[37] = {};
        format(a, text);
        CHECK(formatGuid(a) == text);
        Guid parsed{};
        CHECK(parse(formatGuid(a).c_str(), &parsed) && parsed == a);
        CHECK((compare(a, b) < 0) == (a < b));
    }
    SDL_UnloadObject(lib);

    // Author a small scene through the adapter.
    auto world = runtime->create();
    PhysicsBody box; box.flags = PhysicsBody::Static; box.dimensions = {0.5f, 0.5f, 0.5f};
    EntityState ground = entity(randomGuid(), {}, "Ground", trs({0, 0, 0}, math::identity(), {4, 0.2f, 4}));
    ground.physics = box; ground.tags = {"static", "level"};
    ground.render = RenderBinding{3, 7, 1};
    ground.assets = {AssetRef{randomGuid(), 2, 0}};
    EntityState crate = entity(randomGuid(), {}, "Crate", trs({2, 1, 0}, math::axisAngle({0, 1, 0}, 0.4f)));
    crate.physics = box;
    EntityState lamp = entity(randomGuid(), crate.guid, "Lamp", trs({0, 1.5f, 0}));
    lamp.audio = AudioTrigger{5, 1, 0.5f, 1.25f};
    for (const auto& s : {ground, crate, lamp}) world->restore(s);
    CHECK(world->entities().size() == 3 && world->parent(lamp.guid) == crate.guid);
    const auto captured = world->capture(ground.guid);
    CHECK(captured.label == "Ground" && captured.tags == ground.tags && captured.physics && captured.render && captured.render->material == 7);
    CHECK(captured.assets.size() == 1 && captured.assets[0].guid == ground.assets[0].guid);
    CHECK(world->capture(lamp.guid).audio && world->capture(lamp.guid).audio->gain == 0.5f);
    CHECK(nearT(world->worldTransform(lamp.guid), math::compose(*crate.transform, *lamp.transform)));

    // Canonical bytes: save → load → save is identical.
    const auto original = world->serialize();
    CHECK(original.size() > 8 && std::memcmp(original.data(), "SAGEBIN1", 8) == 0);
    auto loaded = runtime->load(original);
    CHECK(loaded->serialize() == original && loaded->label(lamp.guid) == "Lamp");
    rejects([&] { runtime->load({'n', 'o', 'p', 'e'}); });

    // Picking hits colliders; entities without one are not pickable.
    auto hit = loaded->pick({2, 10, 0}, {0, -1, 0}, 100);
    CHECK(hit && hit->guid == crate.guid && std::fabs(hit->distance - 8.5f) < 0.05f);
    CHECK(!loaded->pick({20, 10, 20}, {0, -1, 0}, 100));

    // Edit through the document, then undo back to the original bytes.
    const auto path = root / "Level.scene";
    SceneDocument::write(path, original);
    SceneDocument doc(runtime->load(SceneDocument::read(path)), "level", "Level", path);
    CHECK(doc.world().serialize() == original);
    // Every step must undo to exactly the bytes before it, and redo to exactly the bytes after it.
    std::vector<std::vector<uint8_t>> states{original};
    auto step = [&](std::unique_ptr<Command> c) { doc.execute(std::move(c)); states.push_back(doc.world().serialize()); };
    auto same = [&](const std::vector<uint8_t>& want, const char* what, size_t i) {
        const auto got = doc.world().serialize();
        if (got == want) return;
        SceneDocument::write(root / "want.bin", want); SceneDocument::write(root / "got.bin", got);
        throw std::runtime_error(std::string(what) + " of step " + std::to_string(i) + " is not byte-identical");
    };
    step(transformCommand(crate.guid, crate.transform, trs({3, 1, -2}, math::axisAngle({0, 1, 0}, 1.1f), {1, 2, 1}), "Move"));
    step(renameCommand(ground.guid, "Ground", "Floor"));
    step(reparentCommand(doc.world(), lamp.guid, ground.guid));
    CHECK(nearT(doc.world().worldTransform(lamp.guid), math::compose(*doc.world().transform(crate.guid), *lamp.transform)));
    step(createCommand({entity(randomGuid(), crate.guid, "Marker", trs({0, 2, 0}))}, "Add Marker"));
    step(deleteCommand(doc.world(), crate.guid));
    CHECK(doc.world().entities().size() == 2);
    const auto edited = states.back();
    CHECK(edited != original && doc.dirty());
    for (size_t i = states.size() - 1; i > 0; --i) { CHECK(doc.undo()); same(states[i - 1], "Undo", i); }
    CHECK(!doc.undo() && !doc.dirty());
    for (size_t i = 1; i < states.size(); ++i) { CHECK(doc.redo()); same(states[i], "Redo", i); }
    CHECK(doc.dirty());

    // Delete + undo restores the exact bytes, including components and tags.
    doc.execute(deleteCommand(doc.world(), ground.guid));
    doc.undo();
    CHECK(doc.world().serialize() == edited);

    // Saving writes the canonical bytes; saving again is a no-op diff.
    doc.save();
    CHECK(SceneDocument::read(path) == edited && !doc.dirty());
    CHECK(runtime->load(SceneDocument::read(path))->serialize() == edited);
    doc.save();
    CHECK(SceneDocument::read(path) == edited);

    // Projects register scenes as assets that build into the pack.
    fs::create_directories(root / "game");
    auto project = Project::create(root / "game/project.sagelab", "Scenes", sdk.id, "");
    rejects([&] { project.createScene("Bad/Name", original); });
    rejects([&] { project.createScene("Level", {'x'}); });
    const auto asset = project.createScene("Level", original);
    CHECK(asset.kind == "scene" && SceneDocument::read(project.sourcePath(asset)) == original);
    rejects([&] { project.createScene("Level", original); });
    CHECK(Project::open(project.manifest).assets.size() == 1);
    std::atomic<bool> cancel{false};
    const auto built = buildProject(project, sdk, "", cancel);
    CHECK(built.total == 1 && built.rebuilt == 1 && fs::file_size(built.output) > original.size());
    CHECK(buildProject(project, sdk, "", cancel).cached == 1);
    std::cout << "SDK scenes: " << original.size() << "-byte SAGEBIN1 round trip, undo to identical bytes, GUID text matches SAGE\n";
}
}

// Usage: sagelab_scene_test [<sdk.zip> [<fixture dir>]]. A fixture directory keeps
// the registry and the "Scenes" project for opening in the editor.
int main(int argc, char** argv) {
    const bool keep = argc == 3;
    const auto root = keep ? fs::path(argv[2])
                           : fs::temp_directory_path() / ("sagelab-scene-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        if (keep && fs::exists(root) && !fs::is_empty(root)) throw std::runtime_error("Fixture directory must be empty");
        fs::create_directories(root);
        guidText();
        journal();
        hierarchy();
        historyLimit();
        document(root);
        if (argc >= 2) sage(root, argv[1]);
        if (!keep) fs::remove_all(root);
        std::cout << "Scene regressions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\nFixture: " << root << "\n";
        return 1;
    }
}
