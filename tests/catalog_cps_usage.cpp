// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_cps_usage.hpp"

#include <cassert>

int main() {
    // A complete CPS interface package, parsed through the production API.
    const cx::Json descriptor = {
        {"cps_version", "0.15"},
        {"name", "Example"},
        {"version", "1.0"},
        {"compat_version", "1.0"},
        {"default_components", {"headers"}},
        {"components", {
            {"headers", {{"type", "interface"}, {"definitions", {{"cpp", {{"EXAMPLE_ENABLED", nullptr}}}}}}},
            {"extra", {{"type", "interface"}, {"definitions", {{"cpp", {{"EXAMPLE_EXTRA", nullptr}}}}}}}
        }}
    };
    auto package = cx::cps::parse_package(descriptor, cx::Path("local/Example.cps"));
    assert(package);
    auto registry = cx::cps::registry_package(*package);
    assert(registry);

    const cx::Json metadata = {
        {"material", {{"status", "missing"}}},
        {"abi", "example-1"}
    };
    auto usage = cx::catalog_cps_usage(*package, *registry, metadata);
    assert(usage);
    assert((*usage)["material"] == metadata["material"]);
    assert((*usage)["abi"] == metadata["abi"]);
    assert((*usage)["descriptor"] == package->descriptor.generic_string());
    assert((*usage)["components"].size() == 1);
    assert((*usage)["components"][0]["name"] == "headers");
    assert((*usage)["components"][0]["usage"] ==
           cx::cps::usage_json(*cx::cps::component_usage(
               *package, *cx::cps::select_component(*package, "headers", {}), "cpp")));

    cx::CatalogCpsUsageOptions options;
    options.component = "extra";
    auto extra = cx::catalog_cps_usage(*package, *registry, cx::Json::object(), options);
    assert(extra);
    assert((*extra)["components"][0]["name"] == "extra");
    assert((*extra)["abi"].is_null());
    assert((*extra)["material"].is_null());

    options.component = "absent";
    assert(!cx::catalog_cps_usage(*package, *registry, metadata, options));
    assert(!cx::catalog_cps_usage(*package, cx::Json(nullptr), metadata));

    auto wrong_registry = *registry;
    wrong_registry["name"] = "Different";
    assert(!cx::catalog_cps_usage(*package, wrong_registry, metadata));
}
