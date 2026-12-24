// SPDX-License-Identifier: Apache-2.0
#include "catalog_vcpkg_feature_records.hpp"
#include "catalog_vcpkg_version_rules.hpp"

#include <limits>
#include <map>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace cx::upstream_native {
namespace {

using VersionKey = std::tuple<string, string, int>;

void require_object(const Json& value, const char* message) {
    if (!value.is_object()) throw std::invalid_argument(message);
}

string required_string(const Json& object, const char* field) {
    const auto it = object.find(field);
    if (it == object.end() || !it->is_string() || it->get<string>().empty())
        throw std::invalid_argument(string("Missing or invalid ") + field);
    return it->get<string>();
}

Json version_identity(const Json& record) {
    VcpkgVersion version;
    if (!normalize_vcpkg_version(record, version))
        throw std::invalid_argument("Invalid vcpkg version or port-version");
    return Json{{"scheme", version.scheme}, {"value", version.value},
                {"port-version", version.port_version}};
}

VersionKey version_key(const Json& record) {
    VcpkgVersion version;
    if (!normalize_vcpkg_version(record, version))
        throw std::invalid_argument("Invalid vcpkg version or port-version");
    return {version.scheme, version.value, version.port_version};
}

Json normalize_feature_names(const Json& names) {
    if (!names.is_array()) throw std::invalid_argument("Expected feature array");
    Json result = Json::array();
    for (const auto& item : names) {
        Json feature = Json::object();
        if (item.is_string()) {
            const auto name = item.get<string>();
            if (name.empty()) throw std::invalid_argument("Empty feature name");
            feature["name"] = name;
        } else {
            require_object(item, "Expected feature name or object");
            feature = item;
            feature["name"] = required_string(item, "name");
            const auto platform = item.find("platform");
            if (platform != item.end() && !platform->is_string())
                throw std::invalid_argument("Invalid feature platform");
        }
        result.push_back(std::move(feature));
    }
    return result;
}

Json normalize_dependencies(const Json& dependencies) {
    if (!dependencies.is_array()) throw std::invalid_argument("Expected dependencies array");
    Json result = Json::array();
    for (const auto& item : dependencies) {
        Json dependency = Json::object();
        if (item.is_string()) {
            const auto name = item.get<string>();
            if (name.empty()) throw std::invalid_argument("Empty dependency name");
            dependency["name"] = name;
        } else {
            require_object(item, "Expected dependency name or object");
            dependency = item;
            dependency["name"] = required_string(item, "name");
            const auto defaults = item.find("default-features");
            if (defaults != item.end() && !defaults->is_boolean())
                throw std::invalid_argument("Invalid dependency default-features");
            const auto platform = item.find("platform");
            if (platform != item.end() && !platform->is_string())
                throw std::invalid_argument("Invalid dependency platform");
            const auto features = item.find("features");
            if (features != item.end()) dependency["features"] = normalize_feature_names(*features);
        }
        if (!dependency.contains("default-features")) dependency["default-features"] = true;
        if (!dependency.contains("features")) dependency["features"] = Json::array();
        result.push_back(std::move(dependency));
    }
    return result;
}

void normalize_dependency_field(const Json& source, Json& target) {
    const auto deps = source.find("dependencies");
    target["dependencies"] = deps == source.end() ? Json(nullptr) : normalize_dependencies(*deps);
}

// A version database may include a tree token. Keep it in the matching key
// whenever supplied so that two different trees cannot share feature metadata.
using SnapshotKey = std::pair<VersionKey, string>;
string tree_token(const Json& record) {
    const auto it = record.find("git-tree");
    if (it == record.end()) return {};
    if (!it->is_string() || it->get<string>().empty())
        throw std::invalid_argument("Invalid git-tree");
    return it->get<string>();
}

} // namespace

Json normalize_vcpkg_feature_manifest(const Json& manifest) {
    require_object(manifest, "Expected vcpkg manifest object");
    Json result = Json::object();
    result["name"] = required_string(manifest, "name");
    result["version"] = version_identity(manifest);
    result["source"] = manifest;
    normalize_dependency_field(manifest, result);

    const auto defaults = manifest.find("default-features");
    result["default-features"] = defaults == manifest.end()
        ? Json(nullptr) : normalize_feature_names(*defaults);

    const auto features = manifest.find("features");
    if (features == manifest.end()) {
        result["features"] = nullptr;
    } else {
        require_object(*features, "Expected features object");
        Json normalized = Json::object();
        for (auto it = features->begin(); it != features->end(); ++it) {
            if (it.key().empty()) throw std::invalid_argument("Empty feature name");
            require_object(it.value(), "Expected feature definition object");
            Json feature = it.value();
            normalize_dependency_field(it.value(), feature);
            normalized[it.key()] = std::move(feature);
        }
        result["features"] = std::move(normalized);
    }
    return result;
}

Json normalize_vcpkg_feature_versions(
    const string& port, const Json& database,
    const std::vector<VcpkgFeatureSnapshot>& snapshots) {
    if (port.empty()) throw std::invalid_argument("Empty port name");
    require_object(database, "Expected vcpkg version database object");
    const auto entries = database.find("versions");
    if (entries == database.end() || !entries->is_array())
        throw std::invalid_argument("Expected versions array");

    std::map<SnapshotKey, Json> supplied;
    for (const auto& snapshot : snapshots) {
        require_object(snapshot.version, "Expected snapshot version object");
        Json manifest = normalize_vcpkg_feature_manifest(snapshot.manifest);
        if (manifest.at("name") != port)
            throw std::invalid_argument("Snapshot port name mismatch");
        if (version_key(snapshot.version) != version_key(snapshot.manifest))
            throw std::invalid_argument("Snapshot version mismatch");
        SnapshotKey key{version_key(snapshot.version), tree_token(snapshot.version)};
        const auto inserted = supplied.emplace(std::move(key), manifest);
        if (!inserted.second && inserted.first->second != manifest)
            throw std::invalid_argument("Conflicting vcpkg feature snapshots");
    }

    Json result = Json::array();
    for (const auto& entry : *entries) {
        require_object(entry, "Expected version entry object");
        const auto key = version_key(entry);
        const auto tree = tree_token(entry);
        Json record = Json::object();
        record["name"] = port;
        record["version"] = version_identity(entry);
        record["source"] = entry;
        const auto found = supplied.find(SnapshotKey{key, tree});
        record["featureMetadata"] = found == supplied.end() ? Json(nullptr) : found->second;
        result.push_back(std::move(record));
    }
    return result;
}

} // namespace cx::upstream_native
