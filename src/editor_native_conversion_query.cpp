// SPDX-License-Identifier: Apache-2.0
#include "editor_native_conversion_query.hpp"
#include "editor_current.hpp"
#include "editor_cxtsp.hpp"

namespace cx::editor {
namespace {
bool native_type(const Json& value) {
    return value.is_object() && value.contains("kind") &&
        value.at("kind").is_string() && value.at("kind") == "cx.native-type/1";
}

Json type_field(const Json& record, const char* name) {
    return record.contains(name) && native_type(record.at(name)) ? record.at(name) : Json(nullptr);
}

Json identity_field(const Json& record, const char* name) {
    return record.contains(name) ? record.at(name) : Json(nullptr);
}

// Reject positions inside UTF-8 sequences or UTF-16 surrogate pairs and
// positions clamped by the general LSP offset helper.
std::optional<std::size_t> exact_offset(const string& text, const Json& position) {
    if (!position.is_object() || !position.contains("line") || !position.contains("character")) return {};
    try {
        const auto offset = position_offset(text, position);
        const auto actual = offset_position(text, offset);
        if (actual.at("line") != position.at("line") || actual.at("character") != position.at("character")) return {};
        return offset;
    } catch (const std::exception&) { return {}; }
}

struct Span { std::size_t begin, end; };
std::optional<Span> exact_span(const string& text, const Json& range) {
    if (!range.is_object() || !range.contains("start") || !range.contains("end")) return {};
    const auto begin = exact_offset(text, range.at("start"));
    const auto end = exact_offset(text, range.at("end"));
    if (!begin || !end || *begin > *end) return {};
    return Span{*begin, *end};
}

Json material(const Json& record) {
    Json evidence = Json::array();
    if (record.contains("conversion") && record.at("conversion").is_object())
        evidence.push_back(record.at("conversion"));
    if (record.contains("conversions") && record.at("conversions").is_array())
        for (const auto& item : record.at("conversions"))
            if (item.is_object()) evidence.push_back(item);
    return Json{{"reportUnit", identity_field(record, "reportUnit")},
        {"typeId", identity_field(record, "typeId")},
        {"computed", type_field(record, "computed")},
        {"declared", type_field(record, "declared")},
        {"expected", type_field(record, "expected")},
        {"conversions", evidence}, {"conversionStatus", evidence.empty() ? "unavailable" : "recorded"}};
}
}

Json native_conversion_query(const Session& session, const Json& params) {
    string uri;
    Json result{{"status", "unavailable"}, {"snapshot", session.snapshot},
        {"materials", Json::array()}, {"conversionStatus", "unavailable"}};
    const Json* current=nullptr;
    try {
        current=&current_editor_document(session,params,uri);
    } catch(const RpcFault& fault) {
        if(fault.code!=-32802) throw;
        result["status"]="stale";
        result["reason"]=fault.what();
        return result;
    }
    const auto& document=*current;
    result["uri"]=uri;
    result["version"]=document.at("version");
    if (params.contains("snapshot") && params.at("snapshot") != session.snapshot) {
        result["status"] = "stale";
        result["reason"] = "The requested snapshot is no longer current";
        return result;
    }
    if (params.contains("nativeFacts")) throw RpcFault(-32602, "Queries use the bound provider facts");
    const auto& text = document.at("text").get_ref<const string&>();
    std::optional<Span> requested;
    bool point = false;
    if (params.contains("range")) requested = exact_span(text, params.at("range"));
    else if (params.contains("position")) {
        const auto offset = exact_offset(text, params.at("position"));
        if (offset) { requested = Span{*offset, *offset}; point = true; }
    }
    if (!requested) throw RpcFault(-32602, "An exact current UTF-16 position or range is required");
    const auto* facts = current_editor_provider_document(session, uri);
    if (!facts || !facts->contains("sourceText") || facts->at("sourceText") != document.at("text") ||
        !session.provider_facts.contains("snapshot") || session.provider_facts.at("snapshot") != session.snapshot) {
        result["reason"] = "No exact-buffer provider facts are bound to this snapshot";
        return result;
    }
    if (!facts->contains("types") || !facts->at("types").is_array()) return result;

    // A point selects the narrowest containing observation. Keep all equally
    // narrow observations, including distinct report units and type IDs.
    std::optional<std::size_t> width;
    for (const auto& record : facts->at("types")) {
        if (!record.is_object() || !record.contains("range")) continue;
        const auto span = exact_span(text, record.at("range"));
        if (!span) continue;
        const bool matches = point ? (span->begin <= requested->begin &&
            (requested->begin < span->end || (span->begin == span->end && span->begin == requested->begin))) :
            (span->begin == requested->begin && span->end == requested->end);
        if (!matches) continue;
        auto value = material(record);
        if (value.at("computed").is_null() && value.at("declared").is_null() &&
            value.at("expected").is_null() && value.at("conversions").empty()) continue;
        const auto size = span->end - span->begin;
        if (width && size > *width) continue;
        if (!width || size < *width) {
            result["materials"] = Json::array();
            width = size;
        }
        result["materials"].push_back(std::move(value));
    }
    if (!result["materials"].empty()) {
        result["status"] = "ok";
        for (const auto& value : result["materials"])
            if (!value.at("conversions").empty()) result["conversionStatus"] = "recorded";
        return result;
    }

    // Cpp2 mapping is provided by CXTSP. It requires exact current source and
    // generated buffers and an explicitly supplied mapping. It supplies types
    // only, so no conversion relation is synthesized from mapped spellings.
    if (session.native_tsp && params.contains("range")) {
        Json mapped = material(Json::object());
        const Json target{{"uri", uri}, {"range", params.at("range")}};
        for (const char* field : {"computed", "declared", "expected"}) {
            const auto type = cxtsp_mapped_type(session, Json{{"arg", target}, {"snapshot", session.snapshot}}, field);
            if (type && native_type(*type)) mapped[field] = *type;
        }
        if (!mapped.at("computed").is_null() || !mapped.at("declared").is_null() || !mapped.at("expected").is_null()) {
            result["materials"].push_back(std::move(mapped));
            result["status"] = "ok";
        }
    }
    return result;
}
}
