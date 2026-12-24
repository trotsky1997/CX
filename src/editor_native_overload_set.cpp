// SPDX-License-Identifier: Apache-2.0
#include "editor_native_overload_set.hpp"
#include "editor_current.hpp"

namespace cx::editor {
namespace {
bool contains_point(const Json& range, const string& text, std::size_t point) {
    if (!range.is_object() || !range.contains("start") || !range.contains("end")) return false;
    try {
        const auto start = position_offset(text, range.at("start"));
        const auto end = position_offset(text, range.at("end"));
        return start == end ? point == start : start <= point && point < end;
    } catch (const std::exception&) {
        return false;
    }
}

Json report_unit(const Json& record) {
    if (record.contains("reportUnit")) return record.at("reportUnit");
    if (record.contains("type") && record.at("type").is_object() &&
        record.at("type").contains("reportUnit")) return record.at("type").at("reportUnit");
    return nullptr;
}

bool native_type(const Json& record) {
    if (!record.contains("type") || !record.at("type").is_object()) return false;
    const auto& type = record.at("type");
    return type.contains("provider") && type.at("provider") == "cxc";
}

Json failure(Json result, const string& status, const string& code, const string& message) {
    result["status"] = status;
    result["reason"] = {{"code", code}, {"message", message}};
    result["candidates"] = Json::array();
    result["selectedCandidate"] = nullptr;
    result["reportUnit"] = nullptr;
    return result;
}
} // namespace

Json native_overload_set(const Session& session, const Json& params) {
    Json result{{"status", "unavailable"}, {"snapshot", session.snapshot},
                {"reportUnit", nullptr}, {"candidates", Json::array()},
                {"selectedCandidate", nullptr}};
    string uri;
    const Json* document = nullptr;
    try {
        document = &current_editor_document(session, params, uri);
    } catch (const RpcFault& fault) {
        if (fault.code != -32802) throw;
        return failure(std::move(result), "stale", "documentVersion", fault.what());
    }
    result["uri"] = uri;
    result["version"] = document->at("version");
    if (params.contains("snapshot") && params.at("snapshot") != session.snapshot)
        return failure(std::move(result), "stale", "snapshot", "The requested snapshot is no longer current");
    if (!params.contains("position")) throw RpcFault(-32602, "A position is required");
    const auto& text = document->at("text").get_ref<const string&>();
    const auto point = position_offset(text, params.at("position"));

    const auto* facts = current_editor_provider_document(session, uri);
    if (!facts || !facts->contains("sourceText") || facts->at("sourceText") != document->at("text") ||
        !session.provider_facts.contains("snapshot") || session.provider_facts.at("snapshot") != session.snapshot)
        return failure(std::move(result), "unavailable", "exactBufferFacts", "No exact-buffer provider facts are bound to this snapshot");
    if (!facts->contains("overloads") || !facts->at("overloads").is_array())
        return failure(std::move(result), "unavailable", "overloadsUnavailable", "The provider supplied no overload records for this document");

    Json unit = nullptr, group = nullptr;
    bool have_group = false;
    for (const auto& record : facts->at("overloads")) {
        if (!record.is_object() || !record.contains("range") ||
            !contains_point(record.at("range"), text, point) || !native_type(record)) continue;
        const auto current_unit = report_unit(record);
        if (current_unit.is_null())
            return failure(std::move(result), "unavailable", "reportUnitUnavailable", "A matching native overload has no report unit identity");
        const auto current_group = record.value("overloadGroupId", Json{});
        if (!have_group) {
            unit = current_unit;
            group = current_group;
            have_group = true;
        } else if (unit != current_unit || group != current_group || group.is_null()) {
            return failure(std::move(result), "unavailable", "ambiguousOverloads", "Matching records do not identify one native overload set");
        }
        result["candidates"].push_back(record);
        if (record.contains("selected") && record.at("selected") == true) {
            if (!result["selectedCandidate"].is_null())
                return failure(std::move(result), "unavailable", "ambiguousSelection", "Multiple native overloads are explicitly selected");
            result["selectedCandidate"] = record;
        }
    }
    if (!have_group)
        return failure(std::move(result), "unavailable", "noMatchingOverload", "No native overload record covers the requested position");
    result["reportUnit"] = unit;
    result["status"] = "ok";
    return result;
}
} // namespace cx::editor
