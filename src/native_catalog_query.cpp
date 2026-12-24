// SPDX-License-Identifier: Apache-2.0
#include "native_catalog.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

std::string ascii_lower(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (unsigned char ch : value) {
        result.push_back(static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch));
    }
    return result;
}

bool has_ascii_substring(std::string_view value, std::string_view needle) {
    if (needle.empty()) return true;
    return ascii_lower(value).find(ascii_lower(needle)) != std::string::npos;
}

std::string string_field(const Json &value, const char *key) {
    if (!value.is_object()) return {};
    const auto it = value.find(key);
    return it != value.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

Json identity_of(const Json &record) {
    if (record.is_object()) {
        const auto it = record.find("identity");
        if (it != record.end() && it->is_object()) return *it;
    }
    return Json::object();
}

std::string identity_part(const Json &record, const char *key) {
    return string_field(identity_of(record), key);
}

std::string revision_part(const Json &record) {
    const Json identity = identity_of(record);
    const auto it = identity.find("revision");
    if (it == identity.end() || it->is_null()) return {};
    return it->is_string() ? it->get<std::string>() : it->dump();
}

std::string variant_part(const Json &record) {
    const Json identity = identity_of(record);
    const auto it = identity.find("variant");
    if (it == identity.end()) return "null";
    return it->dump();
}

bool record_less(const Json &a, const Json &b) {
    const auto ka = std::make_tuple(identity_part(a, "provider"), identity_part(a, "registry"),
                                    identity_part(a, "name"), identity_part(a, "version"),
                                    revision_part(a), variant_part(a), string_field(a, "id"));
    const auto kb = std::make_tuple(identity_part(b, "provider"), identity_part(b, "registry"),
                                    identity_part(b, "name"), identity_part(b, "version"),
                                    revision_part(b), variant_part(b), string_field(b, "id"));
    return ka < kb;
}

bool matches_exact(const Query &query, const Json &record) {
    const Json identity = identity_of(record);
    const Json package = record.is_object() && record.contains("package") && record["package"].is_object()
                             ? record["package"] : Json::object();
    const auto matches = [](const std::string &wanted, const Json &object, const char *key) {
        if (wanted.empty()) return true;
        const auto it = object.find(key);
        return it != object.end() && it->is_string() && it->get<std::string>() == wanted;
    };
    return matches(query.name, identity, "name") && matches(query.provider, identity, "provider") &&
           matches(query.registry, identity, "registry") && matches(query.version, identity, "version") &&
           matches(query.id, record, "id") && matches(query.role, record, "role") &&
           (query.name.empty() || matches(query.name, package, "name")) &&
           (query.version.empty() || matches(query.version, package, "version"));
}

bool matches_text(const Query &query, const Json &record) {
    if (query.text.empty()) return true;
    return has_ascii_substring(record.dump(), query.text);
}

Json source_context(const std::vector<Catalog> &catalogs) {
    Json sources = Json::array();
    for (const auto &catalog : catalogs) {
        Json item = Json::object();
        item["root"] = u8(catalog.root);
        item["snapshotId"] = string_field(catalog.manifest, "snapshotId");
        item["coverage"] = catalog.coverage;
        item["issues"] = !catalog.issues.empty() ? catalog.issues : catalog.manifest.is_object() ? catalog.manifest.value("collectionIssues", Json::array()) : Json::array();
        Json snapshots = Json::array();
        const auto found = catalog.manifest.is_object() ? catalog.manifest.find("sources") : Json::const_iterator{};
        if (catalog.manifest.is_object() && found != catalog.manifest.end() && found->is_array()) {
            for (const auto &source : *found) {
                Json snapshot = Json::object();
                snapshot["id"] = string_field(source, "id");
                snapshot["provider"] = string_field(source, "provider");
                snapshot["registry"] = string_field(source, "registry");
                snapshot["snapshot"] = source.is_object() && source.contains("snapshot") ? source["snapshot"] : Json::object();
                snapshot["coverage"] = source.is_object() && source.contains("coverage") ? source["coverage"] : Json::object();
                snapshots.push_back(std::move(snapshot));
            }
        }
        item["snapshots"] = std::move(snapshots);
        sources.push_back(std::move(item));
    }
    return sources;
}

Json package_of(const Json &record) {
    return record.is_object() && record.contains("package") ? record["package"] : Json::object();
}

} // namespace

Json query_catalog(const std::vector<Catalog> &catalogs, const Query &query) {
    if (query.operation != "search" && query.operation != "show" &&
        query.operation != "versions" && query.operation != "dependencies") {
        fail("unknown_operation", "unsupported native catalog query operation");
    }

    std::vector<Json> selected;
    for (const auto &catalog : catalogs) {
        if (!catalog.records.is_array()) fail("invalid_catalog", "catalog records must be an array");
        for (const auto &record : catalog.records) {
            if (!record.is_object()) fail("invalid_record", "catalog record must be an object");
            if (matches_exact(query, record) && matches_text(query, record)) selected.push_back(record);
        }
    }
    std::sort(selected.begin(), selected.end(), record_less);

    const std::size_t total = selected.size();
    const std::size_t returned = std::min(total, query.limit);
    const bool truncated = returned < total;
    Json results = Json::array();

    if (query.operation == "dependencies") {
        for (std::size_t i = 0; i < returned; ++i) {
            const Json package = package_of(selected[i]);
            const Json deps = package.is_object() && package.contains("dependencies") ? package["dependencies"] : Json::array();
            Json observation = Json::object();
            observation["recordId"] = string_field(selected[i], "id");
            observation["identity"] = identity_of(selected[i]);
            observation["dependencies"] = deps;
            observation["consumptionAllowed"] = false;
            results.push_back(std::move(observation));
        }
    } else if (query.operation == "versions") {
        for (std::size_t i = 0; i < returned; ++i) {
            Json group = Json::object();
            group["identity"] = identity_of(selected[i]);
            group["recordId"] = string_field(selected[i], "id");
            results.push_back(std::move(group));
        }
    } else {
        for (std::size_t i = 0; i < returned; ++i) {
            Json record = selected[i];
            if (!query.include_package) record.erase("package");
            results.push_back(std::move(record));
        }
    }

    Json output = Json::object();
    output["format"] = "cx-native-catalog-query/1";
    output["operation"] = query.operation;
    output["sources"] = source_context(catalogs);
    output["total"] = total;
    output["returned"] = returned;
    output["truncated"] = truncated;
    output["completeness"] = truncated ? "limited" : "complete_for_loaded_catalogs";
    output["records"] = std::move(results);
    output["consumptionAllowed"] = false;
    return output;
}

} // namespace cx::upstream_native
