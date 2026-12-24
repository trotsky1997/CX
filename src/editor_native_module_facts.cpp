// SPDX-License-Identifier: Apache-2.0
#include "editor_native_module_facts.hpp"
#include "editor_current.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace cx::editor {
namespace {
struct Observation {
    string kind, name, uri, identity;
    std::size_t start = 0, end = 0;
    bool has_range = false;
};

bool string_field(const Json& j, const char* key, string& out) {
    if (!j.is_object() || !j.contains(key) || !j[key].is_string()) return false;
    out = j[key].get<string>();
    return true;
}

bool uint_field(const Json& j, const char* key, std::size_t& out) {
    if (!j.is_object() || !j.contains(key) || !j[key].is_number_unsigned() && !j[key].is_number_integer()) return false;
    const auto n = j[key].get<std::int64_t>();
    if (n < 0) return false;
    out = static_cast<std::size_t>(n);
    return true;
}

bool parse_observation(const Json& item, Observation& o) {
    if (!string_field(item, "kind", o.kind) || !string_field(item, "name", o.name) ||
        !string_field(item, "documentUri", o.uri)) return false;
    if (o.kind != "module" && o.kind != "partition" && o.kind != "import") return false;
    if (item.contains("identity") && !string_field(item, "identity", o.identity)) return false;
    if (item.contains("start") || item.contains("end")) {
        if (!uint_field(item, "start", o.start) || !uint_field(item, "end", o.end) || o.end < o.start) return false;
        o.has_range = true;
    }
    return !o.name.empty() && !o.uri.empty();
}

const Json* report_document(const Json& report, const string& uri) {
    if (!report.is_object() || !report.contains("documents") || !report["documents"].is_object()) return nullptr;
    return editor_document(report["documents"], uri);
}

bool report_is_current(const Json& report, const Json& documents, std::uint64_t snapshot) {
    if (!report.is_object() || !report.contains("schema") || !report["schema"].is_string() ||
        report["schema"] != "cxc.editor-modules.v1" || !report.contains("snapshot") ||
        !report["snapshot"].is_number_integer() || report["snapshot"].get<std::int64_t>() < 0 ||
        static_cast<std::uint64_t>(report["snapshot"].get<std::int64_t>()) != snapshot ||
        !report.contains("documents") || !report["documents"].is_object() ||
        !report.contains("observations") || !report["observations"].is_array()) return false;
    string root;
    if (!string_field(report, "workspaceRoot", root) || root.empty()) return false;
    for (auto it = report["documents"].begin(); it != report["documents"].end(); ++it) {
        const string uri = document_uri_key(it.key());
        const auto* current = editor_document(documents, uri);
        const Json& stamped = it.value();
        if (!current || !stamped.is_object() || !stamped.contains("version") || !stamped.contains("sourceText") ||
            !stamped["sourceText"].is_string() || stamped["version"] != current->value("version", Json()) ||
            stamped["sourceText"] != current->value("text", Json())) return false;
    }
    return true;
}

Json position_range(const string& text, std::size_t start, std::size_t end) {
    return Json{{"start", offset_position(text, start)}, {"end", offset_position(text, end)}};
}
} // namespace

Json cxc_native_module_facts(const Json& compiler_report, const Json& documents, std::uint64_t snapshot) {
    Json result = Json{{"snapshot", snapshot}, {"modules", Json::array()}, {"documents", Json::object()},
                       {"limitations", Json::array()}};
    if (!report_is_current(compiler_report, documents, snapshot)) {
        result["limitations"].push_back("native module report is missing, stale, or not cxc.editor-modules.v1");
        return result;
    }

    std::vector<Observation> observations;
    for (const auto& item : compiler_report["observations"]) {
        Observation o;
        if (!parse_observation(item, o)) {
            result["limitations"].push_back("ignored malformed native module observation");
            continue;
        }
        o.uri = document_uri_key(o.uri);
        if (!report_document(compiler_report, o.uri) || !editor_document(documents, o.uri)) {
            result["limitations"].push_back("ignored observation outside the owning workspace report");
            continue;
        }
        observations.push_back(std::move(o));
    }

    // A declaration key is local to this one report and workspace root. A
    // partition attaches to its named primary module; imports resolve by name.
    std::map<string, std::size_t> declarations;
    Json modules = Json::array();
    for (std::size_t i = 0; i < observations.size(); ++i) {
        const auto& o = observations[i];
        if (o.kind != "module" && o.kind != "partition") continue;
        string key = o.kind == "partition" && !o.identity.empty() ? o.identity : o.name;
        if (declarations.count(key)) {
            result["limitations"].push_back("duplicate module identity was not resolved");
            continue;
        }
        declarations.emplace(key, modules.size());
        modules.push_back(Json{{"name", o.name}, {"identity", key}, {"kind", o.kind},
                               {"provenance", Json{{"documentUri", o.uri}, {"reportSchema", "cxc.editor-modules.v1"}}}});
    }
    result["modules"] = modules;

    for (const auto& o : observations) {
        const auto* doc = editor_document(documents, o.uri);
        if (!doc || !doc->is_object() || !doc->contains("text") || !doc->at("text").is_string()) continue;
        const string& text = doc->at("text").get_ref<const string&>();
        if (o.kind == "import") {
            if (!o.has_range || o.end > text.size()) {
                result["limitations"].push_back("import observation has no valid source range");
                continue;
            }
            try {
                if (position_offset(text, offset_position(text, o.start)) != o.start ||
                    position_offset(text, offset_position(text, o.end)) != o.end) {
                    result["limitations"].push_back("import observation is not on an exact UTF-8 boundary"); continue;
                }
            } catch (const std::exception&) {
                result["limitations"].push_back("import observation has an unavailable source position"); continue;
            }
            const auto declaration = declarations.find(o.name);
            Json ref{{"name", o.name}, {"range", position_range(text, o.start, o.end)},
                     {"source", Json{{"documentUri", o.uri}, {"start", o.start}, {"end", o.end}}}};
            if (declaration != declarations.end()) ref["targetIdentity"] = o.name;
            else result["limitations"].push_back("unresolved import: " + o.name);
            auto& dest = result["documents"][o.uri];
            if (!dest.is_object()) dest = Json{{"imports", Json::array()}};
            dest["imports"].push_back(std::move(ref));
        } else {
            auto& dest = result["documents"][o.uri];
            if (!dest.is_object()) dest = Json::object();
            dest["module"] = Json{{"name", o.name}, {"identity", o.kind == "partition" && !o.identity.empty() ? o.identity : o.name},
                                  {"kind", o.kind}, {"provenance", Json{{"reportSchema", "cxc.editor-modules.v1"}}}};
        }
    }
    return result;
}
Json native_module_query(const Session& session, const Json& params) {
    if (!params.is_object()) throw RpcFault(-32602, "Native module query must be an object");
    if (params.contains("snapshot") && params.at("snapshot") != session.snapshot)
        return {{"status", "stale"}, {"snapshot", session.snapshot}, {"cxcEmitterAvailable", false}};
    const Json* report = nullptr;
    string source;
    if (params.contains("report")) { report = &params.at("report"); source = "explicit-current-buffer-observations"; }
    else if (session.provider_facts.contains("snapshot") && session.provider_facts.at("snapshot") == session.snapshot && session.provider_facts.contains("nativeModuleReport")) {
        report = &session.provider_facts.at("nativeModuleReport"); source = "bound-provider-observations";
    }
    if (!report) return {{"status", "unavailable"}, {"snapshot", session.snapshot}, {"cxcEmitterAvailable", false},
        {"modules", Json::array()}, {"reason", "No explicit current native module report; CXC has no named-module AST emitter"}};
    if (!report->is_object() || !report->contains("workspaceRoot") || !report->at("workspaceRoot").is_string())
        throw RpcFault(-32602, "Native module report requires its explicit local workspaceRoot");
    const auto root = report->at("workspaceRoot").get<string>();
    if (root.find('\0') != string::npos || (root.find("://") != string::npos && !root.starts_with("file:")))
        throw RpcFault(-32602, "Native module report workspaceRoot must be local");
    const auto root_path = root.starts_with("file:") ? document_file_path(root) : path(root);
    if (!root_path.is_absolute() || document_uri_key(document_file_uri(root_path)) != document_uri_key(document_file_uri(session.root)))
        throw RpcFault(-32602, "Native module report belongs to another workspace");
    auto result = cxc_native_module_facts(*report, session.documents, session.snapshot);
    result["status"] = report_is_current(*report, session.documents, session.snapshot) ? "ok" : "stale";
    result["source"] = source; result["cxcEmitterAvailable"] = false;
    return result;
}
} // namespace cx::editor
