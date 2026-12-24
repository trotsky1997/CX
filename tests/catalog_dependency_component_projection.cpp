// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_dependency_component_projection.hpp"

#include <cassert>

// Source-only fixture. The parent test runner can call this function.
void test_catalog_dependency_component_projection() {
    using cx::Json;
    using cx::catalog_dependency_component_projection;

    const Json package = Json::parse(R"json({
        "name": "example",
        "components": {
            "core": {"dependencies": [
                {"name": "zlib", "version": ">=1.2,<2", "platform": "linux", "optional": false},
                {"name": "missing", "version": "^3", "platform": "windows", "optional": true}
            ]},
            "tools": {"dependencies": {"helper": "1.0", "zlib": {"version": "~1.3", "required": false}}},
            "empty": {}
        }
    })json");
    const Json loaded = Json::parse(R"json([
        {"name": "zlib", "version": "1.3"},
        {"name": "helper"}
    ])json");
    const Json edges = catalog_dependency_component_projection(package, loaded);
    assert(edges.size() == 4);
    bool saw_required = false, saw_missing = false, saw_helper = false, saw_optional = false;
    for (const auto &edge : edges) {
        if (edge.at("component") == "core" && edge.at("name") == "zlib") {
            saw_required = true;
            assert(edge.at("version") == ">=1.2,<2");
            assert(edge.at("platform") == "linux");
            assert(edge.at("required") == true);
            assert(edge.at("unresolved") == false);
        } else if (edge.at("name") == "missing") {
            saw_missing = true;
            assert(edge.at("version") == "^3");
            assert(edge.at("platform") == "windows");
            assert(edge.at("optional") == true);
            assert(edge.at("unresolved") == true);
        } else if (edge.at("name") == "helper") {
            saw_helper = true;
            assert(edge.at("version") == "1.0");
            assert(edge.at("platform").is_null());
            assert(edge.at("unresolved") == false);
        } else if (edge.at("component") == "tools" && edge.at("name") == "zlib") {
            saw_optional = true;
            assert(edge.at("optional") == true);
            assert(edge.at("constraint").at("required") == false);
        }
    }
    assert(saw_required && saw_missing && saw_helper && saw_optional);
    assert(catalog_dependency_component_projection(Json(nullptr), loaded).empty());
    assert(catalog_dependency_component_projection(Json::parse(R"({"name":"empty"})"), loaded).empty());
}

int main() { test_catalog_dependency_component_projection(); }
