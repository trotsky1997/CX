// SPDX-License-Identifier: Apache-2.0
#include "cps_catalog.hpp"

#include <cassert>
#include <string>
#include <vector>

using namespace cx;
using namespace cx::cps;

int main() {
    Package package;
    package.descriptor = Path{"local/demo.cps"};
    package.prefix = Path{"local"};
    package.name = "demo";
    package.version = "1.2.3";
    package.default_components = {"core"};
    package.configurations = {"Debug", "Release"};
    package.components = Json::object();
    package.components["core"] = Json{{"type", "interface"},
        {"requires", Json::array({"base >= 1"})},
        {"dependencies", Json::array({"shared"})},
        {"abi", "cxx20"},
        {"configurations", {
            {"Debug", {{"requires", Json::array({"debug >= 2"})}}},
            {"Release", {{"requires", Json::array()}, {"dependencies", Json::array({"release"})}}}
        }}};

    auto result = collect_catalog({package}, "workspace", "snapshot-1");
    assert(result.has_value());
    assert(result->size() == 2);
    const auto& first = result->at(0);
    assert(first.at("schema") == "cx-upstream-record/1");
    assert(first.at("provider") == "cps");
    assert(first.at("metadata").at("package_schema") == "cx-package/1");
    assert(first.at("variant").at("declaration_kind") == "metadata-only");
    assert(first.at("variant").at("component") == "core");
    assert(first.at("variant").at("configuration") == "Debug");
    assert(first.at("dependencies") == Json::array({"debug >= 2", "shared"}));
    const auto& second = result->at(1);
    assert(second.at("variant").at("configuration") == "Release");
    assert(second.at("dependencies") == Json::array({"release"}));
    for (const auto& record : *result) {
        const auto& variant = record.at("variant");
        const auto& mapped = record.at("metadata").at("registry_package");
        assert(variant.at("component_data") == mapped.at("component").at("attributes"));
        assert(!variant.at("component_data").contains("configurations"));
        assert(variant.at("cps").at("components").at("core") == package.components.at("core"));
        assert(variant.at("material_declaration") == false);
        assert(variant.at("declaration_kind") == "metadata-only");
        assert(mapped.at("provenance").at("material").at("available") == false);
    }
    Package invalid = package;
    invalid.components["core"]["configurations"]["Release"] = Json::array();
    const auto rejected = collect_catalog({invalid}, "workspace", "snapshot-1");
    assert(!rejected && rejected.error().code == "invalid-configuration");
    assert(first.at("variant").at("native_identity") == first.at("native_id"));
    assert(result->at(0).at("id") != result->at(1).at("id"));

    auto empty = collect_catalog({}, "workspace", "snapshot-1");
    assert(empty && empty->empty());
}
