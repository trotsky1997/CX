// SPDX-License-Identifier: Apache-2.0
#include "editor_module_dependency_context.hpp"
#include "editor_current.hpp"

namespace cx::editor {
namespace {
Json failure(const char* status, std::uint64_t snapshot, const string& reason) {
    return Json{{"status", status}, {"snapshot", snapshot}, {"reason", reason},
                {"modules", Json::array()}, {"headers", Json::array()},
                {"sources", Json::array()}};
}

bool string_value(const Json& value, string& out) {
    if (!value.is_string()) return false;
    out = value.get<string>();
    return true;
}

bool optional_string(const Json& object, const char* key, string& out) {
    if (!object.is_object() || !object.contains(key)) return true;
    return string_value(object.at(key), out);
}
}

Json editor_module_dependency_context(Session& session, const Json& params) {
    string uri;
    const Json* document = nullptr;
    try {
        document = &current_editor_document(session, params, uri);
    } catch (const RpcFault& fault) {
        if (fault.code == -32802) throw;
        return failure("unresolved", session.snapshot, fault.what());
    }

    if (params.is_object() && params.contains("snapshot")) {
        if (!params["snapshot"].is_number_integer() || params["snapshot"].get<std::int64_t>() < 0 ||
            static_cast<std::uint64_t>(params["snapshot"].get<std::int64_t>()) != session.snapshot)
            return failure("unresolved", session.snapshot, "requested snapshot is stale or invalid");
    }

    if (!session.project_selection)
        return failure("unresolved", session.snapshot, "no project context is selected");
    const auto selected = session.project_selection->current(session);
    if (!selected)
        return failure("unresolved", session.snapshot, "selected project context is not current");
    if (document_uri_key(selected->source) != uri)
        return failure("unresolved", session.snapshot, "selected project context belongs to another source");

    Json material = selected->compile_context;
    if (!material.is_object())
        return failure("unsupported", session.snapshot, "selected compile context has no dependency material");
    string requested_material;
    if (!optional_string(params, "material", requested_material))
        return failure("unresolved", session.snapshot, "material must be a string");
    if (!requested_material.empty()) {
        if (!material.contains("materials") || !material["materials"].is_object() ||
            !material["materials"].contains(requested_material))
            return failure("unresolved", session.snapshot, "requested material is not bound to the selected context");
        material = material["materials"][requested_material];
        if (!material.is_object())
            return failure("unsupported", session.snapshot, "bound material is not an object");
    }

    const Json* provider = current_editor_provider_document(session, uri);
    if (!provider || !provider->contains("sourceText") || provider->at("sourceText") != document->at("text") ||
        !session.provider_facts.contains("snapshot") || session.provider_facts.at("snapshot") != session.snapshot)
        return failure("unresolved", session.snapshot, "current provider facts are unavailable for the source");

    Json result{{"status", "resolved"}, {"snapshot", session.snapshot},
                {"source", uri}, {"version", document->value("version", Json())},
                {"target", selected->target}, {"profile", selected->configuration},
                {"modules", Json::array()}, {"headers", Json::array()},
                {"sources", Json::array()}};
    if (!requested_material.empty()) result["material"] = requested_material;

    // Preserve the provider's explicit dependency records and their location,
    // module/interface/partition, target, and profile fields as owning JSON.
    for (const auto* key : {"modules", "headers", "sources"}) {
        if (!material.contains(key)) continue;
        if (!material[key].is_array())
            return failure("unsupported", session.snapshot, string("compile context field is not an array: ") + key);
        result[key] = material[key];
    }
    if (material.contains("status") && material["status"].is_string() && material["status"] != "resolved") {
        result["status"] = material["status"];
        if (material.contains("reason")) result["reason"] = material["reason"];
    }
    if (material.contains("target") && material["target"].is_string()) result["target"] = material["target"];
    if (material.contains("profile") && material["profile"].is_string()) result["profile"] = material["profile"];
    if (material.contains("interface")) result["interface"] = material["interface"];
    if (material.contains("partition")) result["partition"] = material["partition"];
    if (material.contains("owner")) result["owner"] = material["owner"];
    if (material.contains("limitations")) result["limitations"] = material["limitations"];
    return result;
}

} // namespace cx::editor
