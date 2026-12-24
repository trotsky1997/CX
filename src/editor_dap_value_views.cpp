// SPDX-License-Identifier: Apache-2.0
#include "editor_dap_value_views.hpp"
#include "editor_dap_local_value_paging.hpp"
#include <algorithm>
#include <limits>

namespace cx::editor {

DapLocalValue DapLocalValue::scalar(string display, string type) {
    DapLocalValue v(Kind::scalar);
    v.display_ = std::move(display);
    v.type_ = std::move(type);
    return v;
}
DapLocalValue DapLocalValue::text(string value) {
    DapLocalValue v(Kind::text);
    v.display_ = Json(value).dump();
    v.type_ = "text";
    return v;
}
DapLocalValue DapLocalValue::object(Fields fields, string type) {
    DapLocalValue v(Kind::object);
    v.fields_ = std::move(fields);
    v.type_ = std::move(type);
    v.display_ = "{" + std::to_string(v.fields_.size()) + " fields}";
    return v;
}
DapLocalValue DapLocalValue::array(Elements elements, string type) {
    DapLocalValue v(Kind::array);
    v.elements_ = std::move(elements);
    v.type_ = std::move(type);
    v.display_ = "[" + std::to_string(v.elements_.size()) + "]";
    return v;
}
DapLocalValue DapLocalValue::result(bool ok, DapLocalValue payload) {
    DapLocalValue v(Kind::result);
    v.type_ = "result";
    v.display_ = ok ? "ok" : "error";
    v.fields_.emplace_back(ok ? "value" : "error", std::move(payload));
    return v;
}
DapLocalValue DapLocalValue::unavailable(string reason) {
    DapLocalValue v(Kind::unavailable);
    v.display_ = reason.empty() ? "<unavailable>" : "<unavailable: " + reason + ">";
    return v;
}
DapLocalValue DapLocalValue::optimized(string reason) {
    DapLocalValue v(Kind::optimized);
    v.display_ = reason.empty() ? "<optimized out>" : "<optimized out: " + reason + ">";
    return v;
}
DapLocalValue DapLocalValue::from_json(const Json& value) {
    return DapValueViews::from_json_at(value, 0);
}

DapLocalValue DapValueViews::from_json_at(const Json& value, unsigned depth) {
    if (depth > 128) throw std::invalid_argument("JSON value nesting exceeds 128 levels");
    if (value.is_object()) {
        DapLocalValue::Fields fields;
        for (auto it = value.begin(); it != value.end(); ++it)
            fields.emplace_back(it.key(), from_json_at(it.value(), depth + 1));
        return DapLocalValue::object(std::move(fields));
    }
    if (value.is_array()) {
        DapLocalValue::Elements elements;
        elements.reserve(value.size());
        for (const auto& child : value) elements.push_back(from_json_at(child, depth + 1));
        return DapLocalValue::array(std::move(elements));
    }
    if (value.is_string()) return DapLocalValue::text(value.get<string>());
    if (value.is_null()) return DapLocalValue::scalar("null", "null");
    if (value.is_boolean()) return DapLocalValue::scalar(value.dump(), "bool");
    if (value.is_number()) return DapLocalValue::scalar(value.dump(), "number");
    throw std::invalid_argument("Unsupported JSON value in debugger snapshot");
}

void DapValueViews::clear() {
    reverse_.clear();
    references_.clear();
    frames_.clear();
    stopped_ = false;
}
void DapValueViews::begin_stop() {
    clear();
    stopped_ = true;
}
DapValueViews::Reference DapValueViews::reference_for(const DapLocalValue& value) {
    auto it = reverse_.find(&value);
    if (it != reverse_.end()) return it->second;
    // DAP integers must fit the protocol's signed 32-bit reference range.
    if (next_ > std::numeric_limits<std::int32_t>::max())
        throw std::overflow_error("DAP variablesReference space exhausted");
    const Reference ref = next_++;
    references_.emplace(ref, &value);
    reverse_.emplace(&value, ref);
    return ref;
}
DapValueViews::Reference DapValueViews::add_frame(
    std::int64_t frame_id, DapLocalValue::Fields locals) {
    if (!stopped_) throw DapValueReferenceError("No active debugger stop");
    if (frames_.find(frame_id) != frames_.end())
        throw std::invalid_argument("Duplicate debugger frame ID");
    auto inserted = frames_.emplace(frame_id, Frame{DapLocalValue::object(std::move(locals), "locals"), 0});
    auto& frame = inserted.first->second;
    frame.reference = reference_for(frame.root);
    return frame.reference;
}
DapValueViews::Reference DapValueViews::frame_reference(std::int64_t frame_id) const {
    auto it = frames_.find(frame_id);
    if (it == frames_.end()) throw DapValueReferenceError("Unknown or stale debugger frame");
    return it->second.reference;
}
Json DapValueViews::describe(const string& name, const DapLocalValue& value) {
    const bool named = !value.fields_.empty();
    const bool indexed = !value.elements_.empty();
    DapLocalVariable child;
    child.variable.name=name;
    child.variable.value=value.display_;
    child.variable.type=value.type_;
    child.variable.variables_reference=named || indexed?reference_for(value):0;
    child.named_count=value.fields_.size();
    child.indexed_count=value.elements_.size();
    if(value.kind_==DapLocalValue::Kind::unavailable || value.kind_==DapLocalValue::Kind::optimized)
        child.presentation_hint=Json{{"attributes",Json::array({"readOnly"})}};
    return dap_local_variable_json(child);
}
Json DapValueViews::variables(Reference reference, const string& filter,
                             std::int64_t start, std::int64_t count) {
    if (filter != "" && filter != "named" && filter != "indexed")
        throw std::invalid_argument("Invalid DAP variables filter");
    if (start < 0 || count < 0) throw std::invalid_argument("Negative DAP pagination");
    auto it = references_.find(reference);
    if (it == references_.end()) throw DapValueReferenceError("Unknown or stale variablesReference");
    const auto& value = *it->second;
    const bool use_named = filter != "indexed";
    const bool use_indexed = filter != "named";
    const std::size_t named_count = use_named ? value.fields_.size() : 0;
    const std::size_t indexed_count = use_indexed ? value.elements_.size() : 0;
    const std::size_t total = named_count + indexed_count;
    const auto first = static_cast<std::uint64_t>(start) >= total ? total : static_cast<std::size_t>(start);
    const auto remaining = total - first;
    const auto length = count == 0 || static_cast<std::uint64_t>(count) >= remaining
        ? remaining : static_cast<std::size_t>(count);
    Json items = Json::array();
    for (std::size_t n = 0; n < length; ++n) {
        const auto pos = first + n;
        if (pos < named_count) {
            const auto& field = value.fields_[pos];
            items.push_back(describe(field.first, field.second));
        } else {
            const auto index = pos - named_count;
            items.push_back(describe(std::to_string(index), value.elements_[index]));
        }
    }
    return Json{{"variables", std::move(items)}};
}

std::optional<Json> DapValueViews::lookup_local(Reference locals_reference, std::string_view name) {
    auto it = references_.find(locals_reference);
    if (it == references_.end()) throw DapValueReferenceError("Unknown or stale variablesReference");
    const DapLocalValue* root = it->second;
    const auto frame = std::find_if(frames_.begin(), frames_.end(),
        [locals_reference](const auto& entry) { return entry.second.reference == locals_reference; });
    if (frame == frames_.end()) throw DapValueReferenceError("variablesReference is not a frame locals reference");

    const DapLocalValue::Fields::value_type* match = nullptr;
    for (const auto& field : root->fields_) {
        if (std::string_view(field.first) != name) continue;
        if (match) return std::nullopt;
        match = &field;
    }
    if (!match) return std::nullopt;
    return describe(match->first, match->second);
}

} // namespace cx::editor
