// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/schema.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace lab {
// An open project schema asset: its source text, what that text compiles to,
// the edited values, and an undo history of field edits. Every value is checked
// by the engine before it is applied. Saving rewrites only the changed values,
// recompiles the new text with the engine to prove it yields exactly the edited
// values, and only then replaces the file.
class SchemaDocument {
public:
    struct Address {
        size_t structIndex = 0, record = 0, field = 0;
        friend bool operator==(Address a, Address b) { return a.structIndex == b.structIndex && a.record == b.record && a.field == b.field; }
    };
    struct Edit { Address at; Value before, after; };

    // Reads and compiles the file; throws if it does not compile.
    SchemaDocument(const SchemaRuntime&, std::string assetId, std::string name, std::filesystem::path path, size_t historyLimit = 1000);

    const std::string& assetId() const { return assetId_; }
    const std::string& name() const { return name_; }
    const std::filesystem::path& path() const { return path_; }
    const std::string& source() const { return source_; }
    const Schema& schema() const { return edited_; }  // current values
    const Schema& saved() const { return compiled_; } // values in the file
    const Field& field(Address) const;
    const Value& value(Address) const;
    uint64_t revision() const { return revision_; }

    // "" if `value` may be applied at `at`, else the reason (read-only field, or
    // the engine rejects it, or the source format cannot hold it).
    std::string check(Address, const Value&) const;
    // Applies a value without history: live feedback while a drag is under way.
    void preview(Address, const Value&);
    // Applies `after` and records one undoable edit from `before` (the value when
    // the gesture began). Throws, leaving the value at `before`, if it is rejected.
    // Takes copies: either value may refer to the document's own storage.
    void commit(Address, Value before, Value after);
    void set(Address at, Value v) { commit(at, value(at), std::move(v)); }

    bool undo();
    bool redo();
    bool canUndo() const { return !done_.empty(); }
    bool canRedo() const { return !undone_.empty(); }
    std::string undoName() const;
    std::string redoName() const;
    size_t undoDepth() const { return done_.size(); }
    size_t redoDepth() const { return undone_.size(); }

    bool dirty() const;            // some value differs from the file
    bool modified(Address) const;  // this value differs from the file
    bool changedOnDisk() const;    // the file no longer holds the text this document compiled
    void save();
    void reload();                 // discards edits and history

private:
    const SchemaRuntime* runtime_;
    std::string assetId_, name_;
    std::filesystem::path path_;
    std::string source_;
    Schema compiled_, edited_;
    std::vector<Edit> done_, undone_;
    size_t limit_;
    uint64_t revision_ = 1;
    Value& slot(Address);
    std::string describe(const Edit&) const;
};
// Whether two compiled schemas hold the same layout and values (metadata aside).
bool sameValues(const Schema&, const Schema&);
}
