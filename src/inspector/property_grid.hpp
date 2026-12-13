// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/schema.hpp"
#include "ui/nodo.hpp"
#include <functional>
#include <map>
#include <optional>
#include <string>

namespace lab {
// A property panel generated from schema metadata alone: there is no UI code
// for any particular struct. Each field's type, bounds, step, units, choices,
// category, tooltip and hints pick and configure its widget:
//   numbers      drag (slider with a step or slider hint), clamped to bounds, units in the value
//   angles       stored in radians, edited in degrees
//   enum / flags dropdown / one checkbox per named bit (hex entry when unnamed)
//   colours      colour editor; HDR allows values above 1
//   text, GUIDs  single-line entry, applied on Enter or focus loss
// Fields group under collapsible categories; hidden fields stay out of view and
// read-only ones are disabled. Values are checked before they are reported.
class PropertyGrid {
public:
    // A drag reports changes with done = false while it runs (preview them) and
    // one done = true change when it ends, whose `before` is the value it began
    // from. Single-step widgets (checkbox, dropdown, text) report done = true.
    struct Change { size_t field = 0; Value before, after; bool done = false; };
    // "" when `value` may be applied to field `index`, else the reason.
    using Check = std::function<std::string(size_t index, const Value& value)>;
    struct Options {
        const char* id = "properties";
        const Record* baseline = nullptr; // saved values: modified fields are marked and can be reverted
        bool defaults = true;             // the schema's default values are meaningful ("Reset to default")
        bool readOnly = false;
    };
    std::optional<Change> draw(const SchemaStruct&, const Record&, const Check&, const nodo::Fonts&, const Options&);
    void reset() { active_.reset(); errors_.clear(); textField_ = SIZE_MAX; }

private:
    struct Active { unsigned scope; size_t field; Value before; };
    std::optional<Active> active_;
    std::map<std::pair<unsigned, size_t>, std::string> errors_;
    unsigned textScope_ = 0;
    size_t textField_ = SIZE_MAX;
    std::string text_;
    std::map<unsigned, std::string> filters_;
    bool showHidden_ = false;
};
}
