#include "editor_signature_from_facts.hpp"
#include "editor_call_signature_overloads.hpp"
#include <algorithm>
#include <set>
#include <vector>
namespace cx::editor {
namespace {
std::optional<std::vector<const Json*>> ordered_call_parameters(const Json& parameters) {
    if (!parameters.is_array()) return std::nullopt;
    bool positional = false;
    for (const auto& parameter : parameters) {
        if (!parameter.is_object()) return std::nullopt;
        positional = positional || parameter.contains("position");
    }
    std::vector<const Json*> ordered;
    if (!positional) {
        // Older explicit call contexts report an ordered array without indices.
        for (const auto& parameter : parameters) ordered.push_back(&parameter);
        return ordered;
    }
    ordered.resize(parameters.size(), nullptr);
    for (const auto& parameter : parameters) {
        if (!parameter.contains("position") || !parameter.at("position").is_number_integer() ||
            (!parameter.at("position").is_number_unsigned() &&
             parameter.at("position").get<std::int64_t>() < 0)) return std::nullopt;
        const auto index = parameter.at("position").get<std::uint64_t>();
        if (index >= ordered.size() || ordered[index]) return std::nullopt;
        ordered[index] = &parameter;
    }
    return ordered;
}

string reported_spelling(const Json& type) {
    for (const char* field : {"cppSpelling", "spelling"})
        if (type.contains(field) && type.at(field).is_string() &&
            !type.at(field).get_ref<const string&>().empty())
            return type.at(field).get<string>();
    return {};
}
// Render a complete selected direct call without manufacturing missing parameter facts.
Json selected_direct_signature(const Json& row, const string& name, bool label_offsets) {
    if (row.contains("cx") && row["cx"].is_object() && row["cx"].contains("callContext")) {
        const auto& call = row["cx"]["callContext"];
        if (call.is_object() && call.value("arityKnown", Json{}) == true && call.contains("parameters") &&
            call["parameters"].is_array() && call.contains("returnType") && call["returnType"].is_object()) {
            const auto& returned = call["returnType"];
            const auto result = reported_spelling(returned);
            Json parameters = Json::array();
            string label = result + " " + name + "(";
            const auto ordered = ordered_call_parameters(call["parameters"]);
            bool complete = !result.empty() && ordered.has_value() &&
                (!call.contains("variadic") || call.at("variadic").is_boolean());
            if (ordered) for (const auto* observed : *ordered) {
                const auto& parameter = *observed;
                if (!parameter.contains("type") || !parameter["type"].is_object() ||
                    (parameter.contains("name") && !parameter.at("name").is_string())) {
                    complete = false; break;
                }
                const auto& type = parameter["type"];
                string spelling = reported_spelling(type);
                if (spelling.empty()) { complete = false; break; }
                const auto parameter_name = parameter.value("name", string{});
                if (!parameter_name.empty()) spelling += " " + parameter_name;
                append_signature_parameter(label, parameters, spelling, label_offsets);
            }
            if (complete) {
                if (call.value("variadic", Json{}) == true) {
                    append_signature_parameter(label, parameters, "...", label_offsets);
                }
                label += ")";
                return {{"label", label}, {"parameters", std::move(parameters)},
                    {"documentation", "CXC selected direct call"}};
            }
        }
    }
    return nullptr;
}
// Cross-report ambiguity is meaningful only for the exact explicitly
// observed same callee, not an enclosing type range or legacy lexical guess.
bool exact_native_callee(const Json& row, const string& text,
                         std::size_t callee_offset, const string& name) {
    if (name.empty() || callee_offset > text.size() ||
        name.size() > text.size() - callee_offset ||
        text.compare(callee_offset, name.size(), name) != 0 ||
        !row.is_object() || !row.contains("range") || !row.contains("cx") ||
        !row.at("cx").is_object()) return false;
    const auto& metadata = row.at("cx");
    if (metadata.value("origin", string{}) != "cxc.editor-facts.v1" ||
        metadata.value("observationKind", string{}) != "expression" ||
        !metadata.contains("entity") || !metadata.at("entity").is_object() ||
        metadata.at("entity").value("name", string{}) != name) return false;
    try {
        const auto& range = row.at("range");
        const auto begin = position_offset(text, range.at("start"));
        const auto end = position_offset(text, range.at("end"));
        if (begin != callee_offset) return false;
        const auto meaning = metadata.value("rangeMeaning", string{});
        return (meaning == "compiler-source-point" && begin == end) ||
            (meaning == "compiler-identifier-byte-range" && end == begin + name.size());
    } catch (const std::exception&) { return false; }
}

}
bool signature_parameter_offsets_supported(const Json& capabilities) {
    const Json* node = &capabilities;
    for (const char* field : {"textDocument", "signatureHelp", "signatureInformation", "parameterInformation"}) {
        if (!node->is_object() || !node->contains(field)) return false;
        node = &node->at(field);
    }
    return node->is_object() && node->value("labelOffsetSupport", Json(false)) == true;
}
Json adapt_native_signature_active_parameters(Json result, std::size_t active_parameter,
                                              const Json& capabilities) {
    const Json* node = &capabilities;
    for (const char* field : {"textDocument", "signatureHelp", "signatureInformation"}) {
        if (!node->is_object() || !node->contains(field)) return result;
        node = &node->at(field);
    }
    if (!node->is_object() || node->value("activeParameterSupport", Json(false)) != true ||
        !result.is_object() || !result.contains("signatures") || !result.at("signatures").is_array()) return result;
    for (auto& signature : result.at("signatures")) {
        if (!signature.is_object() || !signature.contains("parameters") ||
            !signature.at("parameters").is_array() || signature.at("parameters").empty()) continue;
        signature["activeParameter"] = std::min(active_parameter, signature.at("parameters").size() - 1);
    }
    result.erase("activeParameter");
    return result;
}
NativeSignatureSelection select_native_signature(const Json& native_document,const string& text,
                          std::size_t callee_offset,const string& name,
                          std::size_t active_parameter, bool label_offsets) {
    if(!native_document.is_object()||!native_document.contains("types")||
       !native_document["types"].is_array())return {};
    // A pair of complete selected call observations at the exact same
    // callee can disagree across compiler configurations. There is no
    // project-wide selected overload: decline this native selection instead
    // of choosing the first as activeSignature. Explicit conflict differs from
    // unavailable facts: only the latter allows lexical fallback.
    std::set<string> selected_labels;
    for (const auto& row : native_document.at("types")) {
        if (!exact_native_callee(row,text,callee_offset,name)) continue;
        const auto selected = selected_direct_signature(row,name,label_offsets);
        if (selected.is_null()) continue;
        selected_labels.insert(selected.at("label").get<string>());
        if (selected_labels.size() > 1) return {NativeSignatureStatus::conflicting, nullptr};
    }
    Json signatures=Json::array();std::set<string> seen;
    for(const auto& row:native_document["types"]){
        if(!row.is_object()||!row.contains("range"))continue;
        const auto& range=row["range"];
        std::size_t begin,end;
        try {begin=position_offset(text,range.at("start"));end=position_offset(text,range.at("end"));}
        catch(const std::exception&){continue;}
        if(begin==end ? callee_offset!=begin : callee_offset<begin||callee_offset>=end)continue;
        auto selected = selected_direct_signature(row,name,label_offsets);
        if (!selected.is_null() && seen.insert(selected.at("label").get<string>()).second)
            signatures.push_back(std::move(selected));
        for(const char* field:{"declared","computed"}){
            if(!row.contains(field)||!row[field].is_object())continue;
            const auto& type=row[field];
            if(type.value("provider",string{})!="cxc")continue;
            const bool function=type.value("typeKindName",string{})=="function"||
                type.value("typeKind",Json{})==10;
            if(function){auto overloads=signature_from_overloads(native_document,text,callee_offset,name,active_parameter,type,label_offsets);if(!overloads.is_null())return {NativeSignatureStatus::available, std::move(overloads)};}
            if(!function||!type.contains("parameterSpellings")||!type["parameterSpellings"].is_array())continue;
            auto result=type.value("elementSpelling",Json{});
            if(!result.is_string()||result.get_ref<const string&>().empty())continue;
            string label=result.get<string>()+" "+name+"(";
            Json parameters=Json::array();bool complete=true;
            for(const auto& arg:type["parameterSpellings"]){
                if(!arg.is_string()||arg.get_ref<const string&>().empty()){complete=false;break;}
                const auto spelling=arg.get<string>();
                append_signature_parameter(label, parameters, spelling, label_offsets);
            }
            if(!complete)continue;
            if(type.value("variadic",false)){
                append_signature_parameter(label, parameters, "...", label_offsets);
            }
            label+=")";
            if(seen.insert(label).second)signatures.push_back({{"label",label},{"parameters",std::move(parameters)},
                {"documentation","CXC compiler function type"}});
        }
    }
    if(signatures.empty())return {};
    Json response={{"signatures",signatures},{"activeSignature",0}};
    const auto count=signatures[0]["parameters"].size();
    if(count)response["activeParameter"]=std::min(active_parameter,count-1);
    return {NativeSignatureStatus::available, std::move(response)};
}
Json signature_from_facts(const Json& native_document, const string& text,
                          std::size_t callee_offset, const string& name,
                          std::size_t active_parameter, bool label_offsets) {
    return select_native_signature(native_document, text, callee_offset, name,
                                   active_parameter, label_offsets).value;
}
Json signature_help_for_model(const Json& model, const Json* native_document,
                              const string& text, std::size_t offset, const Json& capabilities) {
    const Json* selected = nullptr;
    for (const auto& call : model["calls"])
        if (call["begin"].get<std::size_t>() <= offset && offset <= call["end"].get<std::size_t>() &&
            (!selected || call["begin"].get<std::size_t>() > (*selected)["begin"].get<std::size_t>())) selected = &call;
    if (!selected) return nullptr;
    const auto& declaration = model["declarations"][(*selected)["symbol"].get<std::size_t>()];
    std::size_t parameter = 0;
    for (const auto& comma : (*selected)["commas"]) if (comma.get<std::size_t>() < offset) ++parameter;
    if (native_document && selected->contains("callee")) {
        auto typed = select_native_signature(*native_document, text,
            (*selected)["callee"].get<std::size_t>(), declaration["name"].get<string>(),
            parameter, signature_parameter_offsets_supported(capabilities));
        if (typed.status == NativeSignatureStatus::conflicting) return nullptr;
        if (typed.status == NativeSignatureStatus::available)
            return adapt_native_signature_active_parameters(std::move(typed.value), parameter, capabilities);
    }
    if (!declaration.contains("signature")) return nullptr;
    auto signature = declaration["signature"];
    const auto count = signature["signatures"][0]["parameters"].size();
    if (count) signature["activeParameter"] = std::min(parameter, count - 1);
    return signature;
}
}
