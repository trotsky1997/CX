// SPDX-License-Identifier: Apache-2.0
#include "editor_call_signature_overloads.hpp"
#include <algorithm>
#include <map>

namespace cx::editor {
namespace {
bool contains_offset(const Json& range, const string& text, std::size_t offset) {
    if (!range.is_object()) return false;
    try {
        const auto begin = position_offset(text, range.at("start"));
        const auto end = position_offset(text, range.at("end"));
        return begin == end ? offset == begin : offset >= begin && offset < end;
    } catch (const std::exception&) {
        return false;
    }
}

bool same_type_record(const Json& record, const Json& selected) {
    if (!record.is_object() || !selected.is_object()) return false;
    // The normalized native type identity is its provider plus report type id.
    // Spelling is intentionally not used as identity: distinct overload types
    // can have identical display spellings.
    if (record.value("provider", string{}) != "cxc" ||
        selected.value("provider", string{}) != "cxc") return false;
    if (record.contains("reportTypeId") && selected.contains("reportTypeId"))
        return record["reportTypeId"] == selected["reportTypeId"] &&
               record.value("reportUnit",Json{})==selected.value("reportUnit",Json{});
    return false;
}

bool parameter_spellings(const Json& type, Json& parameters, string& label,
                         const string& name, bool label_offsets) {
    if (!type.is_object() ||
        !(type.value("typeKindName", string{}) == "function" ||
          type.value("typeKind", Json{}) == 10) ||
        !type.contains("parameterSpellings") ||
        !type["parameterSpellings"].is_array()) return false;
    const auto result = type.value("elementSpelling", Json{});
    if (!result.is_string() || result.get_ref<const string&>().empty()) return false;

    label = result.get<string>() + " " + name + "(";
    parameters = Json::array();
    for (const auto& value : type["parameterSpellings"]) {
        if (!value.is_string() || value.get_ref<const string&>().empty()) return false;
        const auto spelling = value.get<string>();
        append_signature_parameter(label, parameters, spelling, label_offsets);
    }
    if (type.value("variadic", false)) {
        append_signature_parameter(label, parameters, "...", label_offsets);
    }
    label += ")";
    return true;
}
} // namespace

Json signature_from_overloads(const Json& native_document, const string& text,
                              std::size_t callee_offset, const string& name,
                              std::size_t active_parameter,
                              const Json& selected_callee_type, bool label_offsets) {
    if (!native_document.is_object() || !native_document.contains("overloads") ||
        !native_document["overloads"].is_array() || name.empty() ||
        !selected_callee_type.is_object()) return nullptr;

    Json signatures = Json::array();
    Json group=nullptr;
    for(const auto& candidate:native_document["overloads"])
        if(candidate.is_object()&&candidate.contains("type")&&candidate.contains("range")&&
           contains_offset(candidate["range"],text,callee_offset)&&candidate.value("name",string{})==name&&
           same_type_record(candidate["type"],selected_callee_type)&&candidate.contains("overloadGroupId")&&
           !candidate["overloadGroupId"].is_null()) {
            if (!group.is_null() && group != candidate["overloadGroupId"]) return nullptr;
            group=candidate["overloadGroupId"];
        }
    std::map<string, std::size_t> labels;
    std::optional<std::size_t> active_signature;
    for (const auto& overload : native_document["overloads"]) {
        if (!overload.is_object() || !overload.contains("range") ||
            !contains_offset(overload["range"], text, callee_offset) ||
            overload.value("name", string{}) != name ||
            !overload.contains("type") ||
            !(same_type_record(overload["type"],selected_callee_type)||
              (!group.is_null()&&overload.value("overloadGroupId",Json{})==group&&
               overload["type"].value("reportUnit",Json{})==selected_callee_type.value("reportUnit",Json{})))) continue;

        Json parameters;
        string label;
        if (!parameter_spellings(overload["type"], parameters, label, name, label_offsets)) continue;
        const auto [entry, inserted] = labels.emplace(label, signatures.size());
        if (overload.value("selected", false)) active_signature = entry->second;
        if (!inserted) continue;
        signatures.push_back({{"label", label}, {"parameters", std::move(parameters)},
                              {"documentation", "CXC compiler overload"}});
    }
    if (signatures.empty()) return nullptr;

    Json response = {{"signatures", std::move(signatures)},
                     {"activeSignature", active_signature.value_or(0)}};
    const auto count = response["signatures"][response["activeSignature"].get<std::size_t>()]["parameters"].size();
    if (count != 0) response["activeParameter"] = std::min(active_parameter, count - 1);
    return response;
}
} // namespace cx::editor
