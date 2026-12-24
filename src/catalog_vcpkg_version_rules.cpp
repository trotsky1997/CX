// SPDX-License-Identifier: Apache-2.0
#include "catalog_vcpkg_version_rules.hpp"

namespace cx::upstream_native {
namespace {

const char* const kSchemes[] = {
    "version-string",
    "version-date",
    "version-semver",
    "version"
};

const Json* find_value(const Json& record, const char* key) {
    if (!record.is_object()) return nullptr;
    const auto it = record.find(key);
    return it == record.end() ? nullptr : &*it;
}

bool read_port_version(const Json& record, int& result) {
    const Json* value = find_value(record, "port-version");
    if (value == nullptr) {
        result = 0;
        return true;
    }
    if (!value->is_number_integer()) return false;
    const auto parsed = value->get<long long>();
    if (parsed < 0 || parsed > 2147483647LL) return false;
    result = static_cast<int>(parsed);
    return true;
}

} // namespace

string vcpkg_version_scheme(const Json& record) {
    for (const char* scheme : kSchemes) {
        const Json* value = find_value(record, scheme);
        if (value != nullptr && value->is_string() && !value->get<string>().empty())
            return scheme;
    }
    return {};
}

bool normalize_vcpkg_version(const Json& record, VcpkgVersion& output) {
    const string scheme = vcpkg_version_scheme(record);
    if (scheme.empty()) return false;
    const Json* value = find_value(record, scheme.c_str());
    if (value == nullptr || !value->is_string()) return false;

    int port_version = 0;
    if (!read_port_version(record, port_version)) return false;

    VcpkgVersion normalized;
    normalized.scheme = scheme;
    normalized.value = value->get<string>();
    normalized.port_version = port_version;
    output = std::move(normalized);
    return true;
}

Json vcpkg_revision(const Json& record) {
    Json revision = Json::object();
    const Json* tree = find_value(record, "git-tree");
    if (tree != nullptr && tree->is_string()) revision["git-tree"] = *tree;

    int port_version = 0;
    if (read_port_version(record, port_version)) revision["port-version"] = port_version;
    else revision["port-version"] = 0;
    return revision;
}

} // namespace cx::upstream_native
