// SPDX-License-Identifier: Apache-2.0
#include "editor_analyzer_workspace_diagnostics.hpp"
#include "editor_analyzer.hpp"
#include <limits>
#include <map>

namespace cx::editor {
namespace {
bool byte_count(const Json& value, std::size_t& out) {
    if (!value.is_number_integer()) return false;
    if (!value.is_number_unsigned() && value.get<std::int64_t>() < 0) return false;
    const auto n = value.get<std::uint64_t>();
    if (n > std::numeric_limits<std::size_t>::max()) return false;
    out = static_cast<std::size_t>(n);
    return true;
}

bool boundary(const string& text, std::size_t offset) {
    return offset <= text.size() && (offset == text.size() ||
        (static_cast<unsigned char>(text[offset]) & 0xc0) != 0x80);
}

struct Binding {
    string uri;
    Json version;
    string text;
};

Json context_of(const Json& diagnostic) {
    return diagnostic.contains("analysisContext") ? diagnostic.at("analysisContext") : Json(nullptr);
}
}

Json project_analyzer_workspace_diagnostics(const Json& analysis, const Json& bindings) {
    Json groups = Json::array(), unplaced = Json::array();
    Json result{{"groups", groups}, {"unplaced", unplaced}};
    if (!analysis.is_object()) {
        result["status"] = "unsupported";
        return result;
    }
    // Keep coverage and other report metadata, including each compiler analysis.
    // Diagnostic rows are projected separately and retain their original data.
    result["report"] = analysis;
    result["status"] = analysis.contains("status") && analysis.at("status").is_string()
        ? analysis.at("status") : Json("unknown");
    if (!analysis.contains("diagnostics") || !analysis.at("diagnostics").is_array()) {
        result["status"] = "unsupported";
        return result;
    }
    result["report"].erase("diagnostics");
    std::map<string, Binding> sources;
    std::map<string, bool> ambiguous;
    if (bindings.is_array()) for (const auto& binding : bindings) {
        if (!binding.is_object() || !binding.contains("source") || !binding.at("source").is_string() ||
            !binding.contains("uri") || !binding.at("uri").is_string() ||
            !binding.contains("version") || !binding.at("version").is_number_integer() ||
            !binding.contains("text") || !binding.at("text").is_string()) continue;
        const auto source = binding.at("source").get<string>();
        Binding value{binding.at("uri").get<string>(), binding.at("version"), binding.at("text").get<string>()};
        if (source.empty() || value.uri.empty()) continue;
        const auto [it, inserted] = sources.emplace(source, value);
        if (!inserted && (it->second.uri != value.uri || it->second.version != value.version || it->second.text != value.text))
            ambiguous[source] = true;
    }
    auto& rows = result["groups"];
    for (const auto& diagnostic : analysis.at("diagnostics")) {
        auto reject = [&](const char* reason) {
            result["unplaced"].push_back({{"reason", reason}, {"diagnostic", diagnostic}});
        };
        if (!diagnostic.is_object()) { reject("unsupported"); continue; }
        if (diagnostic.contains("location") && !diagnostic.at("location").is_object()) {
            reject("unsupported-location"); continue;
        }
        const Json& location = diagnostic.contains("location") ? diagnostic.at("location") : diagnostic;
        if (!location.contains("source") || !location.at("source").is_string() ||
            !location.contains("version") || !location.at("version").is_number_integer() ||
            !location.contains("offset")) { reject("unsupported-location"); continue; }
        const auto source = location.at("source").get<string>();
        const auto it = sources.find(source);
        if (it == sources.end() || ambiguous[source]) { reject("unbound-source"); continue; }
        const auto& binding = it->second;
        if (location.at("version") != binding.version) { reject("stale-version"); continue; }
        std::size_t offset = 0, length = 0;
        if (!byte_count(location.at("offset"), offset) ||
            (location.contains("length") && !byte_count(location.at("length"), length)) ||
            offset > binding.text.size() || length > binding.text.size() - offset ||
            !boundary(binding.text, offset) || !boundary(binding.text, offset + length)) {
            reject("unsupported-byte-range"); continue;
        }
        Json projected;
        try {
            projected = Json{{"range", {{"start", offset_position(binding.text, offset)},
                                        {"end", offset_position(binding.text, offset + length)}}},
                             {"diagnostic", diagnostic}};
        } catch (const RpcFault&) {
            // CRLF interiors and malformed UTF-8 have no editor position.
            // Keep the offending evidence unplaced without losing other rows.
            reject("unsupported-byte-range"); continue;
        }
        const auto context = context_of(diagnostic);
        std::size_t index = 0;
        while (index < rows.size() && !(rows.at(index).at("uri") == binding.uri &&
               rows.at(index).at("source") == source && rows.at(index).at("analysisContext") == context)) ++index;
        if (index == rows.size()) rows.push_back({{"uri", binding.uri}, {"source", source},
            {"version", binding.version}, {"analysisContext", context}, {"diagnostics", Json::array()}});
        rows.at(index)["diagnostics"].push_back(std::move(projected));
    }
    return result;
}

Json analyzer_workspace_diagnostics(const Session& session) {
    Json bindings = Json::array();
    for (const auto& [uri, document] : session.documents.items()) {
        if (!document.is_object() || !document.contains("text") || !document.at("text").is_string() ||
            !document.contains("version") || !document.at("version").is_number_integer()) continue;
        const auto language = document.value("languageId", uri.ends_with(".cpp2") ? string("cpp2") : string("cpp"));
        if (language != "cpp" && language != "c++" && language != "cpp2" && language != "c") continue;
        bindings.push_back({{"uri", uri}, {"source", u8(document_file_path(uri))},
                            {"version", document.at("version")}, {"text", document.at("text")}});
    }
    // The existing request owns snapshot validation and imports only current
    // compiler materials. Retain excluded material metadata as coverage evidence.
    const auto analysis = editor_analyzer_request(session, "cx/analyze", {{"snapshot", session.snapshot}});
    auto result = project_analyzer_workspace_diagnostics(analysis, bindings);
    result["snapshot"] = session.snapshot;
    result["excludedMaterials"] = Json::array();
    if (session.analyzer_materials.is_array()) {
        for (std::size_t i = 0; i < session.analyzer_materials.size(); ++i) {
            const auto& material = session.analyzer_materials.at(i);
            if (!material.is_object() || !material.contains("snapshot") || material.at("snapshot") != session.snapshot) {
                Json entry{{"index", i}, {"reason", "stale-or-unsupported"}};
                if (material.is_object() && material.contains("snapshot")) entry["snapshot"] = material.at("snapshot");
                result["excludedMaterials"].push_back(std::move(entry));
            }
        }
    }
    return result;
}
} // namespace cx::editor
