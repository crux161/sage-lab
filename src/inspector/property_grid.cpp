// SPDX-License-Identifier: MPL-2.0
#include "property_grid.hpp"
#include "engine/scene.hpp"
#include "ui/phosphor.hpp"
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>

namespace lab {
namespace {
namespace icon = nodo::icon;
constexpr double radToDeg = 57.295779513082320876798154814105;

std::string escape(const std::string& s) {
    std::string out;
    for (char c : s) { out += c; if (c == '%') out += '%'; }
    return out;
}
std::string suffix(const Field& f) {
    if (f.has(hint::AngleDegrees)) return "°";
    return f.units.empty() ? "" : " " + escape(f.units);
}
int decimals(double step) {
    if (!(step > 0)) return 3;
    int d = 0;
    for (double scaled = step; d < 6 && std::fabs(scaled - std::round(scaled)) > 1e-6 * std::max(1.0, std::fabs(scaled)); ++d) scaled *= 10;
    return d;
}
bool inputString(const char* id, const char* hint, std::string& s, ImGuiInputTextFlags flags = 0) {
    return ImGui::InputTextWithHint(id, hint, s.data(), s.capacity() + 1, flags | ImGuiInputTextFlags_CallbackResize,
        [](ImGuiInputTextCallbackData* d) {
            if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) {
                auto* str = static_cast<std::string*>(d->UserData);
                str->resize(size_t(d->BufTextLen));
                d->Buf = str->data();
            }
            return 0;
        }, &s);
}
template<class T> T lowBound(const Field& f, double scale = 1) {
    const double v = f.min * scale;
    if (!std::isfinite(v) || v <= double(std::numeric_limits<T>::lowest())) return std::numeric_limits<T>::lowest();
    return v >= double(std::numeric_limits<T>::max()) ? std::numeric_limits<T>::max() : T(v);
}
template<class T> T highBound(const Field& f, double scale = 1) {
    const double v = f.max * scale;
    if (!std::isfinite(v) || v >= double(std::numeric_limits<T>::max())) return std::numeric_limits<T>::max();
    return v <= double(std::numeric_limits<T>::lowest()) ? std::numeric_limits<T>::lowest() : T(v);
}
bool bounded(const Field& f) { return std::isfinite(f.min) && std::isfinite(f.max) && f.min < f.max; }
bool anyBound(const Field& f) { return std::isfinite(f.min) || std::isfinite(f.max); }

// Numeric scalar or vector widget for one field; edits `v` in place.
template<class T> bool numeric(const Field& f, Value& v, ImGuiDataType type, int lanes, const char* integerFormat) {
    const bool degrees = f.has(hint::AngleDegrees) && !integerFormat;
    const double k = degrees ? radToDeg : 1;
    T x[4]{};
    for (int i = 0; i < lanes; ++i) x[i] = degrees ? T(double(v.get<T>(size_t(i))) * k) : v.get<T>(size_t(i));
    T lo = lowBound<T>(f, k), hi = highBound<T>(f, k);
    const std::string format = (integerFormat ? std::string(integerFormat) : "%." + std::to_string(decimals(f.step * k)) + "f") + suffix(f);
    const ImGuiSliderFlags flags = anyBound(f) ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;
    bool changed;
    if (bounded(f) && (f.has(hint::Slider) || f.step > 0) && double(hi) - double(lo) < double(FLT_MAX) / 2)
        changed = ImGui::SliderScalarN("##value", type, x, lanes, &lo, &hi, format.c_str(), flags);
    else {
        double speed = f.step > 0 ? f.step * k : integerFormat ? 0.25 : std::max(0.001, std::fabs(double(x[0])) * 0.01);
        if (bounded(f) && !(f.step > 0) && !integerFormat) speed = std::min(speed, (double(hi) - double(lo)) / 200);
        changed = anyBound(f) ? ImGui::DragScalarN("##value", type, x, lanes, float(speed), &lo, &hi, format.c_str(), flags)
                              : ImGui::DragScalarN("##value", type, x, lanes, float(speed), nullptr, nullptr, format.c_str(), flags);
    }
    if (changed) for (int i = 0; i < lanes; ++i) v.set(degrees ? T(double(x[i]) / k) : x[i], size_t(i));
    return changed;
}
}

std::optional<PropertyGrid::Change> PropertyGrid::draw(const SchemaStruct& st, const Record& record, const Check& check,
                                                      const nodo::Fonts& fonts, const Options& o) {
    if (record.size() != st.fields.size()) { nodo::muted("This record does not match its schema."); return std::nullopt; }
    ImGui::PushID(o.id);
    const unsigned scope = ImGui::GetID("scope");
    std::optional<Change> out;
    auto& filter = filters_[scope];
    auto emit = [&](size_t i, Value after, bool done) {
        if (after == record[i] && done && !(active_ && active_->scope == scope && active_->field == i)) return;
        if (auto why = check(i, after); !why.empty()) { errors_[{scope, i}] = st.fields[i].label() + " " + why; return; }
        errors_.erase({scope, i});
        if (done) { out = Change{i, record[i], std::move(after), true}; return; }
        if (!active_ || active_->scope != scope || active_->field != i) active_ = Active{scope, i, record[i]};
        out = Change{i, active_->before, std::move(after), false};
    };

    // Visible fields by category, in order of first appearance; uncategorized first.
    size_t hidden = 0, visible = 0;
    std::vector<std::string> order{""};
    std::map<std::string, std::vector<size_t>> groups;
    for (size_t i = 0; i < st.fields.size(); ++i) {
        const auto& f = st.fields[i];
        if (f.has(hint::Hidden)) { ++hidden; if (!showHidden_) continue; }
        ++visible;
        if (!filter.empty()) {
            auto lower = [](std::string s) { for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c))); return s; };
            const auto q = lower(filter);
            if (lower(f.label()).find(q) == std::string::npos && lower(f.name).find(q) == std::string::npos) continue;
        }
        if (!groups.count(f.category) && !f.category.empty()) order.push_back(f.category);
        groups[f.category].push_back(i);
    }
    if (visible > 10 || !filter.empty()) {
        ImGui::SetNextItemWidth(-FLT_MIN);
        inputString("##filter", (std::string(icon::MagnifyingGlass) + "  Filter " + std::to_string(visible) + " properties").c_str(), filter);
    }
    const bool headers = order.size() > 1;
    if (o.readOnly) ImGui::BeginDisabled();
    for (const auto& category : order) {
        auto g = groups.find(category);
        if (g == groups.end()) continue;
        ImGui::PushID(category.c_str());
        if (headers && !ImGui::CollapsingHeader(category.empty() ? "General" : category.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::PopID();
            continue;
        }
        if (ImGui::BeginTable("fields", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX)) {
            ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.42f);
            ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.58f);
            for (size_t i : g->second) {
                const auto& f = st.fields[i];
                const bool modified = o.baseline && o.baseline->size() == record.size() && (*o.baseline)[i] != record[i];
                const bool locked = f.has(hint::ReadOnly);
                ImGui::PushID(int(i));
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                const std::string label = (modified ? std::string("•  ") : std::string()) + f.label();
                if (modified) ImGui::PushStyleColor(ImGuiCol_Text, nodo::color::accent);
                ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_None);
                if (modified) ImGui::PopStyleColor();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled) && ImGui::BeginTooltip()) {
                    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 22);
                    ImGui::PushFont(fonts.medium, 0); ImGui::TextUnformatted(f.label().c_str()); ImGui::PopFont();
                    if (!f.tooltip.empty()) ImGui::TextUnformatted(f.tooltip.c_str());
                    std::string facts = f.name + "  ·  " + typeName(f.type) + (f.units.empty() ? "" : "  ·  " + f.units);
                    nodo::muted(facts.c_str());
                    Field rangeField = f;
                    auto edge = [&](double x) { Value v = Value::of<double>({x}); rangeField.type = FieldType::F64; return format(rangeField, v); };
                    if (bounded(f)) nodo::muted(("Range  " + edge(f.min) + " – " + edge(f.max)).c_str());
                    else if (std::isfinite(f.min)) nodo::muted(("Minimum  " + edge(f.min)).c_str());
                    else if (std::isfinite(f.max)) nodo::muted(("Maximum  " + edge(f.max)).c_str());
                    if (f.step > 0) nodo::muted(("Step  " + edge(f.step)).c_str());
                    if (o.defaults && f.type != FieldType::Str) nodo::muted(("Default  " + format(f, defaultValue(f))).c_str());
                    if (modified) nodo::muted(("Saved  " + format(f, (*o.baseline)[i])).c_str());
                    if (locked) nodo::muted("Read-only");
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }
                if (ImGui::BeginPopupContextItem("field-menu")) {
                    const bool editable = !locked && !o.readOnly;
                    if (o.defaults && f.type != FieldType::Str && f.type != FieldType::Guid && f.type != FieldType::AssetRef) {
                        const Value def = defaultValue(f);
                        if (ImGui::MenuItem("Reset to default", format(f, def).c_str(), false, editable && def != record[i])) emit(i, def, true);
                    }
                    if (o.baseline && o.baseline->size() == record.size() &&
                        ImGui::MenuItem("Revert to saved", format(f, (*o.baseline)[i]).c_str(), false, editable && modified))
                        emit(i, (*o.baseline)[i], true);
                    ImGui::Separator();
                    if (ImGui::MenuItem("Copy value")) ImGui::SetClipboardText(format(f, record[i]).c_str());
                    if (ImGui::MenuItem("Copy field name")) ImGui::SetClipboardText(f.name.c_str());
                    ImGui::EndPopup();
                }

                ImGui::TableSetColumnIndex(1);
                if (locked) ImGui::BeginDisabled();
                ImGui::SetNextItemWidth(-FLT_MIN);
                Value v = record[i];
                switch (f.type) {
                case FieldType::Bool: {
                    bool on = v.get<uint32_t>() != 0;
                    if (ImGui::Checkbox("##value", &on)) { v.set(uint32_t(on)); emit(i, v, true); }
                    break;
                }
                case FieldType::Enum:
                    if (!f.choices.empty()) {
                        const auto current = v.get<uint32_t>();
                        std::string preview = "Unknown (" + std::to_string(current) + ")";
                        for (const auto& c : f.choices) if (c.value == current) preview = c.label;
                        if (ImGui::BeginCombo("##value", preview.c_str())) {
                            for (const auto& c : f.choices) {
                                const std::string item = c.label.empty() ? std::to_string(c.value) : c.label;
                                if (ImGui::Selectable(item.c_str(), c.value == current) && c.value != current) {
                                    v.set(uint32_t(c.value)); emit(i, v, true);
                                }
                                if (c.value == current) ImGui::SetItemDefaultFocus();
                            }
                            ImGui::EndCombo();
                        }
                    } else if (numeric<uint32_t>(f, v, ImGuiDataType_U32, 1, "%u")) emit(i, v, false);
                    break;
                case FieldType::Flags:
                    if (!f.choices.empty()) {
                        uint32_t bits = v.get<uint32_t>(), named = 0;
                        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
                        const auto& style = ImGui::GetStyle();
                        for (size_t c = 0; c < f.choices.size(); ++c) {
                            const uint32_t bit = uint32_t(f.choices[c].value);
                            named |= bit;
                            const float width = ImGui::GetFrameHeight() + style.ItemInnerSpacing.x + ImGui::CalcTextSize(f.choices[c].label.c_str()).x;
                            if (c && ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right) ImGui::SameLine();
                            ImGui::PushID(int(c));
                            bool on = bit && (bits & bit) == bit;
                            if (ImGui::Checkbox(f.choices[c].label.c_str(), &on)) {
                                v.set(on ? bits | bit : bits & ~bit); emit(i, v, true);
                            }
                            ImGui::PopID();
                        }
                        if (bits & ~named) { char extra[32]; std::snprintf(extra, sizeof extra, "+ 0x%X", bits & ~named); nodo::muted(extra); }
                    } else {
                        uint32_t bits = v.get<uint32_t>();
                        if (ImGui::InputScalar("##value", ImGuiDataType_U32, &bits, nullptr, nullptr, "%08X", ImGuiInputTextFlags_CharsHexadecimal)) {
                            v.set(bits); emit(i, v, false);
                        }
                    }
                    break;
                case FieldType::U32: if (numeric<uint32_t>(f, v, ImGuiDataType_U32, 1, "%u")) emit(i, v, false); break;
                case FieldType::I32: if (numeric<int32_t>(f, v, ImGuiDataType_S32, 1, "%d")) emit(i, v, false); break;
                case FieldType::U64: if (numeric<uint64_t>(f, v, ImGuiDataType_U64, 1, "%llu")) emit(i, v, false); break;
                case FieldType::I64: if (numeric<int64_t>(f, v, ImGuiDataType_S64, 1, "%lld")) emit(i, v, false); break;
                case FieldType::F64: if (numeric<double>(f, v, ImGuiDataType_Double, 1, nullptr)) emit(i, v, false); break;
                case FieldType::F32: case FieldType::Vec2: case FieldType::Vec3: case FieldType::Vec4: case FieldType::Quat:
                    if (numeric<float>(f, v, ImGuiDataType_Float, int(components(f.type)), nullptr)) emit(i, v, false);
                    break;
                case FieldType::ColorRgb: case FieldType::ColorRgba: {
                    float c[4] = {v.get<float>(0), v.get<float>(1), v.get<float>(2), f.type == FieldType::ColorRgba ? v.get<float>(3) : 1.0f};
                    ImGuiColorEditFlags flags = ImGuiColorEditFlags_Float;
                    if (f.has(hint::ColorHdr)) flags |= ImGuiColorEditFlags_HDR;
                    const bool changed = f.type == FieldType::ColorRgba ? ImGui::ColorEdit4("##value", c, flags) : ImGui::ColorEdit3("##value", c, flags);
                    if (changed) { for (uint32_t k = 0; k < components(f.type); ++k) v.set(c[k], k); emit(i, v, false); }
                    break;
                }
                case FieldType::Str: case FieldType::Guid: case FieldType::AssetRef: {
                    const bool editing = textScope_ == scope && textField_ == i;
                    std::string shown = f.type == FieldType::Str ? v.text : format(f, v);
                    std::string& buffer = editing ? text_ : shown;
                    inputString("##value", f.type == FieldType::Str ? "" : "00000000-0000-0000-0000-000000000000", buffer);
                    if (ImGui::IsItemActivated()) { textScope_ = scope; textField_ = i; text_ = shown; }
                    if (ImGui::IsItemDeactivated() && editing) {
                        textField_ = SIZE_MAX;
                        if (ImGui::IsItemDeactivatedAfterEdit()) {
                            if (f.type == FieldType::Str) emit(i, Value::string(text_), true);
                            else if (auto g = parseGuid(text_)) emit(i, Value::of<uint64_t>({g->lo, g->hi}), true);
                            else errors_[{scope, i}] = f.label() + " must be a GUID such as 6f9619ff-8b86-d011-b42d-00c04fc964ff";
                        }
                    }
                    break;
                }
                }
                if (locked) ImGui::EndDisabled();
                if (auto e = errors_.find({scope, i}); e != errors_.end()) {
                    ImGui::PushTextWrapPos(0);
                    ImGui::TextColored(nodo::color::warning, "%s  %s", icon::WarningCircle, e->second.c_str());
                    ImGui::PopTextWrapPos();
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::PopID();
    }
    if (o.readOnly) ImGui::EndDisabled();
    if (hidden) {
        ImGui::Spacing();
        ImGui::Checkbox(("Show " + std::to_string(hidden) + (hidden == 1 ? " hidden field" : " hidden fields")).c_str(), &showHidden_);
    }
    if (!visible) nodo::muted("This struct has no visible fields.");
    // A continuous edit (drag, slider, colour picker, typed entry) ends when no widget is active.
    if (!out && active_ && active_->scope == scope && !ImGui::IsAnyItemActive()) {
        if (active_->field < record.size()) out = Change{active_->field, active_->before, record[active_->field], true};
        active_.reset();
    }
    ImGui::PopID();
    return out;
}
}
