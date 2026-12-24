// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_xmake_version_coordinates.hpp"
#include <cassert>

using namespace cx;
using namespace cx::upstream_native;

int main() {
    CollectionInput input{"local-registry", "local-snapshot", {
        {"packages/z/zlib/xmake.lua", R"lua(
package("zlib")
    add_versions("1.3.1", "hash-one")
    add_versions("1.2.13", "hash-two")
    add_deps("cmake")
    add_configs("shared", {description = "shared build", default = false})
    includes("checks.lua")
    if is_plat("windows") then
        add_includedirs("include/windows")
    end
    -- add_versions("fake", "fake")
)lua"},
        {"packages/l/libpng/xmake.lua", R"lua(
package("libpng")
    add_versions("1.6.43", "png-hash")
    add_options("zlib")
    set_arch("x86_64", "arm64")
    --[=[ includes("ignored.lua") ]=]
    set_description("add_options('ignored')")
)lua"}
    }};
    const auto result = collect_xmake_version_coordinates(input);
    assert(result.records.size() == 3);
    assert(result.coverage.at("xmake_version_coordinates").at("manifests") == 2);
    assert(result.coverage.at("xmake_version_coordinates").at("lua_executed") == false);
    bool saw_zlib = false, saw_png = false;
    for (const auto& row : result.records) {
        assert(row.at("identity").at("provider") == "xmake");
        assert(row.at("identity").at("registry") == input.registry);
        assert(row.at("observed").at("resolverAuthorized") == false);
        const auto& source = row.at("package").at("metadata").at("xmake_source_declarations");
        bool conditional = false, include = false, options = false, arch = false;
        for (const auto& declaration : source.at("declarations")) {
            const auto call = declaration.at("call");
            if (call == "add_includedirs") conditional = declaration.at("conditional") == true;
            if (call == "includes") include = declaration.at("arguments").at(0) == "checks.lua";
            if (call == "add_options") options = declaration.at("arguments").at(0) == "zlib";
            if (call == "set_arch") arch = declaration.at("arguments").size() == 2;
        }
        if (row.at("identity").at("name") == "zlib") {
            saw_zlib = true;
            assert(conditional && include);
        } else if (row.at("identity").at("name") == "libpng") {
            saw_png = true;
            assert(options && arch && !include);
        } else assert(false);
    }
    assert(saw_zlib && saw_png);

    CollectionInput dynamic{"local-registry", "dynamic", {
        {"packages/a/alpha/xmake.lua", "package('alpha')\nadd_versions(version, hash)\n"}
    }};
    const auto missing = collect_xmake_version_coordinates(dynamic);
    assert(missing.records.empty());
    assert(!missing.issues.empty());
    assert(missing.coverage.at("xmake_version_coordinates").at("dynamic_declarations") == 1);

    CollectionInput structured{"local-registry", "structured", {}};
    XmakeVersionCoordinate first;
    first.name = "alpha";
    first.version = "1.0";
    first.native_id = "alpha/1.0/linux";
    first.variant = {{"platform", "linux"}};
    first.source_path = "supplied.json";
    XmakeVersionCoordinate second = first;
    second.native_id = "alpha/1.0/windows";
    second.variant = {{"platform", "windows"}};
    const auto normalized = collect_xmake_version_coordinates(structured, {first, second});
    assert(normalized.records.size() == 2);
    assert(normalized.records[0].at("id") != normalized.records[1].at("id"));
    assert(normalized.records[0].at("identity").at("variant") != normalized.records[1].at("identity").at("variant"));
    const auto incomplete = collect_xmake_version_coordinates(structured, {XmakeVersionCoordinate{}});
    assert(incomplete.records.empty() && !incomplete.issues.empty());
}
