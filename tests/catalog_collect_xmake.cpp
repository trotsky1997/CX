// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>

using namespace cx::upstream_native;
using cx::Json;
using cx::string;

namespace {
const Json& package_for(const CollectionResult& result, const string& name, const string& version) {
    for (const auto& record : result.records) {
        const auto& package = record.at("package");
        if (package.at("name") == name && package.at("version") == version) return package;
    }
    assert(false);
    return result.records.at(0).at("package");
}
const Json& dependency_named(const Json& package, const string& name) {
    for (const auto& dependency : package.at("dependencies"))
        if (dependency.at("name") == name) return dependency;
    assert(false);
    return package.at("dependencies").at(0);
}
bool has_issue(const CollectionResult& result, const string& code) {
    for (const auto& issue : result.issues) if (issue.at("code") == code) return true;
    return false;
}
}

int main() {
    CollectionInput input;
    input.registry = "xmake-repo";
    input.snapshot = "fixture";
    input.documents["packages/a/alpha/xmake.lua"] = R"lua(
set_description("Alpha library")
set_license("MIT")
add_urls("https://example.invalid/alpha.tar.gz")
add_versions("1.0", "opaque-hash-one")
if is_plat("windows") then
    add_versions("2.0", "opaque-hash-two")
    add_deps("win-sdk")
end
add_deps("base", {configs = {shared = true}})
)lua";
    input.documents["packages/b/beta/xmake.lua"] = "add_versions(version, hash)\n";
    input.documents["other/ignored/xmake.lua"] = "add_versions('9', 'x')\n";

    auto result = collect_xmake(input);
    assert(result.records.is_array());
    assert(result.records.size() == 2);
    assert(result.issues.is_array());
    assert(has_issue(result, "xmake_dynamic_version"));
    assert(has_issue(result, "xmake_dynamic_declaration"));
    assert(has_issue(result, "xmake_no_static_versions"));
    const auto& first = package_for(result, "alpha", "1.0");
    const auto& second = package_for(result, "alpha", "2.0");
    assert(first.at("variant").empty());
    assert(second.at("variant").at("condition") == "is_plat(\"windows\")");
    assert(first.at("metadata").at("urls").at(0) == "https://example.invalid/alpha.tar.gz");
    assert(second.at("metadata").at("conditional_declarations_present").get<bool>());
    assert(second.at("metadata").at("raw_unsupported").is_array());
    assert(dependency_named(first, "base").at("role") == "runtime");
    assert(!dependency_named(first, "base").contains("condition"));
    assert(dependency_named(first, "win-sdk").at("condition") == "is_plat(\"windows\")");
    assert(dependency_named(second, "win-sdk").at("condition") == "is_plat(\"windows\")");

    CollectionInput nested;
    nested.registry = "xmake-repo";
    nested.snapshot = "nested-fixture";
    nested.documents["packages/n/nested/xmake.lua"] = R"lua(
add_versions('1.0', 'base-hash')
add_deps('common')
if is_plat('windows', 'mingw') then
    add_urls('https://example.invalid/windows.zip')
    add_deps('windows-base')
    if is_plat('windows') then
        add_versions('2.0', 'windows-hash')
        add_deps('windows-only')
    else
        add_deps('mingw-only')
    end
elseif is_plat('linux') then
    add_versions('3.0', 'linux-hash')
    add_deps('linux-sdk')
else
    add_deps('other-sdk')
end
)lua";
    auto nested_result = collect_xmake(nested);
    assert(nested_result.issues.empty());
    assert(nested_result.records.size() == 3);
    const auto& nested_first = package_for(nested_result, "nested", "1.0");
    const auto& nested_second = package_for(nested_result, "nested", "2.0");
    const auto& nested_third = package_for(nested_result, "nested", "3.0");
    assert(!dependency_named(nested_first, "common").contains("condition"));
    assert(dependency_named(nested_first, "windows-only").at("condition") ==
           "(is_plat(\"windows\",\"mingw\")) and (is_plat(\"windows\"))");
    assert(dependency_named(nested_first, "mingw-only").at("condition").get<string>().find("not (") != string::npos);
    assert(nested_second.at("variant").at("condition") == dependency_named(nested_first, "windows-only").at("condition"));
    assert(nested_third.at("variant").at("condition") == dependency_named(nested_first, "linux-sdk").at("condition"));
    assert(dependency_named(nested_first, "other-sdk").at("condition").get<string>().find("not (") != string::npos);
    assert(nested_first.at("metadata").at("urls").empty());
    assert(nested_first.at("metadata").at("conditional_urls").at(0).at("url") == "https://example.invalid/windows.zip");

    CollectionInput ordinary;
    ordinary.registry = "xmake-repo";
    ordinary.snapshot = "ordinary-fixture";
    ordinary.documents["packages/o/ordinary/xmake.lua"] = R"lua(
-- add_deps('commented')
set_description('Ordinary library')
set_license('MIT')
add_urls('https://example.invalid/source.tar.gz')
add_versions('1.0', 'hash-one')
add_versions('1.1', 'hash-two')
add_deps('first', 'second')
)lua";
    auto ordinary_result = collect_xmake(ordinary);
    assert(ordinary_result.issues.empty());
    assert(ordinary_result.records.size() == 2);
    const auto& ordinary_package = package_for(ordinary_result, "ordinary", "1.1");
    assert(ordinary_package.at("dependencies").size() == 2);
    assert(ordinary_package.at("variant").empty());
    assert(ordinary_package.at("metadata").at("description") == "Ordinary library");
    assert(ordinary_package.at("metadata").at("license") == "MIT");
    assert(!ordinary_package.at("metadata").at("conditional_declarations_present").get<bool>());

    CollectionInput dynamic;
    dynamic.registry = "xmake-repo";
    dynamic.snapshot = "dynamic-fixture";
    dynamic.documents["packages/d/dynamic/xmake.lua"] = R"lua(
add_versions('1', 'opaque')
if custom_platform() then
    add_deps('unresolved')
    add_versions('2', 'unresolved-hash')
end
add_deps('literal', dependency_name)
add_versions(version, hash)
)lua";
    auto dynamic_result = collect_xmake(dynamic);
    assert(dynamic_result.records.size() == 1);
    assert(has_issue(dynamic_result, "xmake_dynamic_condition"));
    assert(has_issue(dynamic_result, "xmake_dynamic_declaration"));
    assert(has_issue(dynamic_result, "xmake_dynamic_version"));
    const auto& dynamic_package = package_for(dynamic_result, "dynamic", "1");
    assert(dynamic_package.at("dependencies").size() == 1);
    assert(dependency_named(dynamic_package, "literal").at("role") == "runtime");
}
