// SPDX-License-Identifier: Apache-2.0
#include "catalog_vcpkg_version_rules.hpp"

#include <cassert>

using cx::upstream_native::Json;
using cx::upstream_native::VcpkgVersion;
using cx::upstream_native::normalize_vcpkg_version;
using cx::upstream_native::vcpkg_revision;
using cx::upstream_native::vcpkg_version_scheme;

int main() {
    {
        const Json record = {{"version", "1.2.3"}, {"port-version", 4},
                             {"git-tree", "0123456789abcdef"}};
        VcpkgVersion version;
        assert(normalize_vcpkg_version(record, version));
        assert(version.scheme == "version");
        assert(version.value == "1.2.3");
        assert(version.port_version == 4);
        assert(vcpkg_version_scheme(record) == "version");
        const Json revision = vcpkg_revision(record);
        assert(revision.at("git-tree") == "0123456789abcdef");
        assert(revision.at("port-version") == 4);
    }
    {
        const Json records[] = {
            {{"version-semver", "2.4.0-alpha.1"}},
            {{"version-date", "2026-12-23"}},
            {{"version-string", "release-candidate"}}
        };
        const char* expected[] = {"version-semver", "version-date", "version-string"};
        for (std::size_t i = 0; i < 3; ++i) {
            VcpkgVersion version;
            assert(normalize_vcpkg_version(records[i], version));
            assert(version.scheme == expected[i]);
            assert(version.port_version == 0);
            assert(vcpkg_revision(records[i]).at("port-version") == 0);
        }
    }
    {
        // If multiple schemes occur, preserve the established collector order.
        const Json record = {{"version", "1"}, {"version-semver", "2.0.0"},
                             {"version-string", "fallback"}};
        VcpkgVersion version;
        assert(normalize_vcpkg_version(record, version));
        assert(version.scheme == "version-string");
        assert(version.value == "fallback");
    }
    {
        const Json invalid[] = {
            Json::object(),
            {{"version", ""}},
            {{"version", 12}},
            {{"version", "1.0"}, {"port-version", -1}},
            {{"version", "1.0"}, {"port-version", "2"}},
            Json::array({"1.0"})
        };
        for (const auto& record : invalid) {
            VcpkgVersion version;
            assert(!normalize_vcpkg_version(record, version));
            assert(vcpkg_version_scheme(record).empty() ||
                   record.is_object() && record.contains("version"));
        }
    }
    {
        const Json record = {{"version-date", "2024-02-29"},
                             {"port-version", 0}, {"git-tree", "tree"}};
        const Json revision = vcpkg_revision(record);
        assert(revision.size() == 2);
        assert(revision.at("git-tree") == "tree");
        assert(revision.at("port-version") == 0);
    }
    return 0;
}
