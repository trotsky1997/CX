// SPDX-License-Identifier: Apache-2.0
#include "catalog_vcpkg_version_history.hpp"
#include "catalog_vcpkg_version_rules.hpp"
#include <set>
namespace cx::upstream_native {
namespace {
string leaf(const string& value) { const auto at = value.rfind('/'); return at == string::npos ? value : value.substr(at + 1); }
string parent_leaf(const string& value) { const auto at = value.rfind('/'); return at == string::npos ? string{} : leaf(value.substr(0, at)); }
bool safe(const string& value) { return !value.empty() && value.front() != '/' && value.find('\\') == string::npos && value.find(':') == string::npos && value.find("../") == string::npos && value != ".."; }
}
CollectionResult collect_vcpkg_version_history(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "vcpkg", bounds);
    const auto baseline_path = input.documents.contains("baseline.json") ? string("baseline.json") : string("versions/baseline.json");
    const auto baseline = input.documents.contains(baseline_path) ? builder.json_document(baseline_path) : Json{};
    const bool has_baseline = baseline.is_object() && baseline.contains("default") && baseline.at("default").is_object();
    const auto declared = has_baseline ? baseline.at("default") : Json::object();
    std::set<string> names, selected_names;
    bool histories = false;
    for (const auto& [source, bytes] : input.documents) {
        (void)bytes;
        if (!safe(source) || !source.ends_with(".json") || leaf(source) == "baseline.json" || source.starts_with("ports/")) continue;
        const auto document = builder.json_document(source);
        if (!document.is_object()) { builder.issue(source, "invalid-version-history", "version history document must be an object"); continue; }
        string name; Json entries;
        const bool explicit_port = leaf(source) == "port.json";
        if (explicit_port) {
            name = document.value("name", string{}); entries = Json::array({document});
            if (name.empty() || parent_leaf(source) != name.substr(0, 2)) { builder.issue(source, "vcpkg-prefix-mismatch", "explicit port.json name does not match its supplied prefix"); continue; }
        } else {
            name = leaf(source); name.resize(name.size() - 5);
            if (name.empty() || parent_leaf(source) != name.substr(0, 1) + "-" || !document.contains("versions") || !document.at("versions").is_array()) {
                builder.issue(source, "invalid-version-history", "expected versions/<first-letter->/<port>.json with a versions array"); continue;
            }
            entries = document.at("versions"); histories = true;
        }
        for (const auto& entry : entries) {
            VcpkgVersion version;
            if (!normalize_vcpkg_version(entry, version)) { builder.issue(source, "invalid-vcpkg-version", "version entry requires a supported version field and valid port-version"); continue; }
            if (!explicit_port && (!entry.contains("git-tree") || !entry.at("git-tree").is_string() || entry.at("git-tree").get_ref<const string&>().empty())) {
                builder.issue(source, "missing-source-coordinate", "version entry requires its opaque git-tree coordinate"); continue;
            }
            const auto revision = vcpkg_revision(entry), port_version = entry.value("port-version", Json(0));
            const auto baseline_entry = declared.contains(name) ? declared.at(name) : Json{};
            const bool selected = baseline_entry.is_object() && baseline_entry.value("baseline", string{}) == version.value && baseline_entry.value("port-version", Json(0)) == port_version;
            Json metadata{{"version-scheme", version.scheme}, {"declared-coverage", declared.contains(name)}, {"baseline-selected", selected},
                {"baseline", baseline_entry}, {"history-source", "explicit-local-vcpkg-versions"}, {"source", {{"path", source}}}};
            const auto native_id = "vcpkg:" + name + "#" + Json::array({version.scheme, version.value, port_version, entry.value("git-tree", Json{})}).dump();
            builder.add(name, version.value, native_id, revision, {{"version-scheme", version.scheme}}, Json::array(), metadata, source);
            names.insert(name); if (selected) selected_names.insert(name);
        }
    }
    if (!has_baseline) builder.issue(baseline_path, "incomplete-baseline", "baseline file is absent or lacks its explicit default map");
    else for (const auto& [name, entry] : declared.items()) {
        if (!entry.is_object()) builder.issue(baseline_path, "invalid-baseline-entry", "baseline entry must be an object");
        else if (!names.contains(name) || !selected_names.contains(name)) builder.issue(baseline_path, "baseline-version-unavailable", "baseline's exact version/port-version for " + name + " is absent from the supplied history");
    }
    return builder.finish("explicit-vcpkg-version-history", histories);
}
}
