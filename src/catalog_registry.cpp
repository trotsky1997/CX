// SPDX-License-Identifier: Apache-2.0
#include "catalog_dependency_component_projection.hpp"
#include "catalog_registry.hpp"
#include "catalog_flow_dispatch.hpp"
#include <algorithm>
#include <limits>
#include <set>

namespace cx {
namespace {
string text(const Json &object, const char *key) {
    const auto entry = object.find(key);
    if (entry == object.end()) return {};
    if (!entry->is_string()) fail("catalog_selection", string(key) + " must be a string");
    const auto value = entry->get<string>();
    if (value.size() > 4096 || std::ranges::any_of(value, [](unsigned char c) { return c < 32 || c == 127; }))
        fail("catalog_selection", string(key) + " contains an invalid value");
    return value;
}

string snapshot_label(const Json &manifest) {
    if (manifest.contains("snapshotId")) return text(manifest, "snapshotId");
    if (manifest.contains("snapshot") && manifest.at("snapshot").is_string()) return text(manifest, "snapshot");
    return {};
}

[[noreturn]] void selection_error(const string &code, const string &message,
                                 const Registry &registry, const Json &alternatives) {
    internal::Failure error(code, message);
    error.evidence = {{"registry", registry.name}, {"provenance", registry.provenance},
                      {"alternatives", alternatives}, {"consumptionAllowed", false}};
    throw error;
}

Json selectors(const Registry &registry, const Json &settings) {
    Json selected = registry.provenance.value("selection", Json::object());
    const auto explicit_selection = settings.value("catalog", Json::object());
    if (!selected.is_object() || !explicit_selection.is_object())
        fail("catalog_selection", "catalog selection must be an object");
    for (const auto &[key, value] : explicit_selection.items()) {
        if (key != "provider" && key != "registry" && key != "id" && key != "revision" && key != "variant")
            fail("catalog_selection", "unknown catalog selection field: " + key);
        if ((key == "provider" || key == "registry") && selected.contains(key) && selected.at(key) != value)
            fail("catalog_selection", "dependency selection conflicts with the catalog's " + key);
        selected[key] = value;
    }
    return selected;
}

Json records(const Registry &registry, const string &name, const string &version,
             const Json &settings, const string &search = {}) {
    using namespace upstream_native;
    const auto chosen = selectors(registry, settings);
    Query query;
    query.operation = "show";
    query.name = name;
    query.version = version;
    query.text = search;
    query.provider = text(chosen, "provider");
    query.registry = text(chosen, "registry");
    query.id = text(chosen, "id");
    query.include_package = true;
    query.limit = std::numeric_limits<std::size_t>::max();
    const auto catalog = load_catalog_input(registry.directory);
    if (snapshot_label(catalog.manifest) != registry.provenance.value("snapshotId", string{}))
        fail("catalog_snapshot", "the local catalog snapshot changed while it was selected");
    auto found = query_catalog({catalog}, query).at("records");
    Json result = Json::array();
    for (auto &record : found) {
        const auto identity = record.value("identity", Json::object());
        bool matches = true;
        for (const char *key : {"revision", "variant"})
            if (chosen.contains(key) && (!identity.contains(key) || identity.at(key) != chosen.at(key)))
                matches = false;
        if (matches) result.push_back(std::move(record));
    }
    return result;
}

Json alternatives(const Json &observations) {
    Json result = Json::array();
    for (const auto &record : observations) {
        if (result.size() >= 64) break;
        result.push_back({{"id", record.value("id", string{})},
                          {"identity", record.value("identity", Json::object())}});
    }
    return result;
}

Json row_for(const Registry &registry, const Json &observations, const string &name,
             const string &requested_version) {
    if (observations.empty())
        selection_error("missing", "no catalog observation for " + registry.name + ":" + name +
                        (requested_version.empty() ? "" : "@" + requested_version), registry, Json::array());
    std::set<std::pair<string, string>> origins;
    Strings versions;
    for (const auto &record : observations) {
        const auto &identity = record.at("identity");
        origins.emplace(text(identity, "provider"), text(identity, "registry"));
        auto version = text(identity, "version");
        if (std::ranges::find(versions, version) == versions.end()) versions.push_back(std::move(version));
    }
    if (origins.size() != 1)
        selection_error("catalog_ambiguous", "select the original provider and registry for " + name,
                        registry, alternatives(observations));
    const auto &[provider, source_registry] = *origins.begin();
    Json row = {{"registry", registry.name}, {"provider", provider}, {"sourceRegistry", source_registry},
                {"name", name}, {"versions", versions}, {"catalogRecords", observations},
                {"latest_version", versions.size() == 1 ? versions.front() : string{}},
                {"dependenciesResolved", false}, {"consumptionAllowed", false}};
    if (!requested_version.empty()) row["requested_version"] = requested_version;
    if (observations.size() == 1) {
        row["identity"] = observations.front().at("identity");
        row["recordId"] = observations.front().value("id", string{});
        const auto package = observations.front().value("package", Json::object());
        for (const char *key : {"description", "homepage", "license", "exports", "dependencies", "revision", "variant"})
            if (package.contains(key)) row[key] = package.at(key);
    }
    return row;
}
}

Registry local_catalog_registry(const Project *project, const Options &options, const string &name,
                                const Json &specification) {
    const string location = text(specification, "path");
    if (location.empty() || location.contains("://"))
        fail("catalog_registry", "a catalog registry requires an explicit local path");
    if (specification.contains("git") || specification.contains("url") || specification.contains("ref"))
        fail("catalog_registry", "a local catalog cannot also declare a Git or HTTPS transport");
    const Path base = !options.registry_base.empty() ? options.registry_base
                      : project ? project->root : fs::current_path();
    const Path directory = fs::absolute(base / path(location)).lexically_normal();
    if (fs::is_symlink(directory)) fail("catalog_registry", "catalog input must not be a link: " + location);
    const auto catalog = upstream_native::load_catalog_input(directory);
    const auto snapshot = snapshot_label(catalog.manifest);
    const string pinned_snapshot = text(specification, "snapshot");
    if (!pinned_snapshot.empty() && snapshot != pinned_snapshot)
        fail("catalog_snapshot", "local catalog does not have the declared snapshot label for " + name);
    Json selection = Json::object();
    for (const char *key : {"provider", "registry"}) {
        const auto value = text(specification, key);
        if (!value.empty()) selection[key] = value;
    }
    Registry result{name, "catalog", directory};
    result.offline = true;
    result.dry = options.dry;
    result.provenance = {{"transport", "catalog"}, {"format", "catalog"},
                         {"path", location},
                         {"snapshotId", snapshot}, {"selection", selection},
                         {"recordCount", catalog.records.size()},
                         {"coverage", catalog.coverage}, {"consumptionAllowed", false}};
    for (const char *key : {"adapter", "nativeIndex", "native-index"})
        if (specification.contains(key)) result.provenance[key] = text(specification, key);
    return result;
}

Json catalog_record_context(const Registry &registry, const Json &record) {
    return {{"registry", registry.name}, {"snapshotId", registry.provenance.value("snapshotId", string{})},
            {"selection", registry.provenance.value("selection", Json::object())},
            {"coverage", registry.provenance.value("coverage", Json::object())},
            {"id", record.value("id", string{})}, {"identity", record.at("identity")},
            {"observation", record}, {"consumptionAllowed", false}};
}

Json select_catalog_record(const Registry &registry, const string &name, const string &version,
                            const Json &settings) {
    if (version.empty())
        fail("catalog_exact_version", "catalog dependencies require an exact observed version: " + registry.name + ":" + name);
    auto found = records(registry, name, version, settings);
    if (found.size() != 1)
        selection_error(found.empty() ? "missing" : "catalog_ambiguous",
                        found.empty() ? "no exact catalog candidate for " + name + "@" + version
                                      : "select one provider, registry, revision and variant for " + name + "@" + version,
                        registry, alternatives(found));
    return std::move(found.front());
}

Json normalize_catalog_package(const Registry &registry, const Json &row) {
    const auto observations = row.value("catalogRecords", Json::array());
    if (observations.empty()) fail("catalog_record", "catalog row has no preserved observation");
    Json package = observations.size() == 1 ? observations.front().value("package", Json::object()) : Json::object();
    if (!package.is_object()) fail("catalog_record", "catalog package observation must be an object");
    package["format"] = "cx-package/1";
    package["registry"] = row.at("sourceRegistry");
    package["catalogRegistry"] = registry.name;
    package["provider"] = row.at("provider");
    package["name"] = row.at("name");
    package["version"] = row.value("requested_version", row.value("latest_version", string{}));
    package["locator"] = registry.name + ":" + row.at("name").get<string>() +
        (package.at("version").get<string>().empty() ? "" : "@" + package.at("version").get<string>());
    package["provenance"] = registry.provenance;
    package["metadataOnly"] = true;
    package["consumptionAllowed"] = false;
    package["observations"] = observations;
    package["releases"] = Json::array();
    for (const auto &record : observations)
        package["releases"].push_back({{"version", record.at("identity").at("version")},
                                       {"identity", record.at("identity")},
                                       {"recordId", record.value("id", string{})}});
    if (!package.contains("source")) package["source"] = nullptr;
    if (!package.contains("dependencies")) package["dependencies"] = Json::array();
    return package;
}

Json catalog_registry_detail(const Registry &registry, const string &name, const string &version,
                             const Json &settings) {
    auto row = row_for(registry, records(registry, name, version, settings), name, version);
    row["package"] = normalize_catalog_package(registry, row);
    Json observations=Json::array();
    for(const auto& record:row.at("catalogRecords")) {
        auto package=record.value("package",Json::object());
        package["name"]=record.at("identity").at("name");
        observations.push_back(std::move(package));
    }
    Json dependencies=Json::array();
    for(std::size_t i=0;i<observations.size();++i) dependencies.push_back({
        {"identity",row.at("catalogRecords").at(i).at("identity")},
        {"edges",catalog_dependency_component_projection(observations.at(i),observations)}});
    row["dependencyUsage"]={{"presenceScope","selected-observations"},{"records",std::move(dependencies)}};
    return row;
}

Json catalog_registry_listing(const Registry &registry, const string &query) {
    Json result = Json::array();
    for (const auto &record : records(registry, {}, {}, Json::object(), query)) {
        const auto name = text(record.at("identity"), "name");
        auto row = row_for(registry, Json::array({record}), name, {});
        row["package"] = normalize_catalog_package(registry, row);
        result.push_back(std::move(row));
    }
    return result;
}
}
