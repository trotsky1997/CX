// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_cps_usage.hpp"

#include <cassert>

int main() {
    // A complete CPS interface package, parsed through the production API.
    const cx::Json descriptor = {
        {"cps_version", "0.15"},
        {"cps_path", "@prefix@/local"},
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

    auto valid_metadata = metadata;
    valid_metadata["name"] = "Example";
    valid_metadata["version"] = "1.0";
    valid_metadata["identity"] = {{"name", "Example"}, {"version", "1.0"}};
    const auto valid = cx::catalog_cps_usage(*package, *registry, valid_metadata);
    assert(valid && (*valid)["material"] == metadata["material"] && (*valid)["abi"] == metadata["abi"]);

    const auto rejects = [&](const cx::Json& reg, const cx::Json& catalog) {
        const auto result = cx::catalog_cps_usage(*package, reg, catalog);
        assert(!result && result.error().code == "catalog-cps-record");
    };
    auto wrong_version = *registry;
    wrong_version["version"] = "1.0.0"; // compatible spelling is not the same coordinate
    rejects(wrong_version, valid_metadata);
    wrong_version["version"] = 1;
    rejects(wrong_version, valid_metadata);
    auto bad_catalog = valid_metadata;
    bad_catalog["name"] = "Different";
    rejects(*registry, bad_catalog);
    bad_catalog = valid_metadata;
    bad_catalog["version"] = "2.0";
    rejects(*registry, bad_catalog);
    bad_catalog = valid_metadata;
    bad_catalog["identity"]["version"] = "2.0";
    rejects(*registry, bad_catalog);
    bad_catalog["identity"] = nullptr;
    rejects(*registry, bad_catalog);
    bad_catalog = valid_metadata;
    bad_catalog["identity"]["name"] = false;
    rejects(*registry, bad_catalog);

    auto descriptor_metadata = valid_metadata;
    descriptor_metadata["variant"] = {{"descriptor", cx::u8(package->descriptor)}};
    descriptor_metadata["identity"]["variant"] = descriptor_metadata["variant"];
    const auto matched_descriptor = cx::catalog_cps_usage(*package, *registry, descriptor_metadata);
    assert(matched_descriptor && (*matched_descriptor)["material"] == metadata["material"]);
    auto wrong_descriptor = *registry;
    wrong_descriptor["provenance"]["descriptor"] = "other/Example.cps";
    rejects(wrong_descriptor, descriptor_metadata);
    wrong_descriptor = *registry;
    wrong_descriptor["provenance"]["source"]["descriptor"] = "other/Example.cps";
    rejects(wrong_descriptor, descriptor_metadata);
    wrong_descriptor = *registry;
    wrong_descriptor["provenance"]["descriptor"] = nullptr;
    rejects(wrong_descriptor, descriptor_metadata);
    auto bad_descriptor = descriptor_metadata;
    bad_descriptor["variant"]["descriptor"] = "other/Example.cps";
    rejects(*registry, bad_descriptor);
    bad_descriptor = descriptor_metadata;
    bad_descriptor["identity"]["variant"]["descriptor"] = "other/Example.cps";
    rejects(*registry, bad_descriptor);
    bad_descriptor = descriptor_metadata;
    bad_descriptor["variant"]["descriptor"] = 42;
    rejects(*registry, bad_descriptor);

    auto conditional = *package;
    conditional.configurations = {"Debug", "Release"};
    conditional.components["headers"]["x_cx_conditional_usage"] = cx::Json::array({
        cx::Json{{"when", {{"configuration", "Debug"}, {"platform", {{"kernel", "linux"}}}}},
                 {"usage", {{"definitions", {{"*", {{"DEBUG_LINUX", nullptr}}}}}}}},
        cx::Json{{"when", {{"language", "c"}}}, {"usage", {{"compile_flags", cx::Json::array({"-DLOCAL_C"})}}}}
    });
    cx::CatalogCpsUsageOptions selected;
    selected.component = "headers";
    selected.configuration = "Debug";
    selected.target = {{"kernel", "linux"}};
    auto match = cx::catalog_cps_usage(conditional, *registry, valid_metadata, selected);
    assert(match && (*match)["material"] == metadata["material"]);
    const auto& debug_usage = (*match)["components"][0]["usage"];
    assert(debug_usage["definitions"] == cx::Json::array({"DEBUG_LINUX", "EXAMPLE_ENABLED"}));

    selected.configuration = "Release";
    auto release = cx::catalog_cps_usage(conditional, *registry, valid_metadata, selected);
    assert(release && (*release)["components"][0]["usage"]["definitions"] == cx::Json::array({"EXAMPLE_ENABLED"}));
    selected.configuration = "Debug";
    selected.target = {{"kernel", "windows"}};
    auto other = cx::catalog_cps_usage(conditional, *registry, valid_metadata, selected);
    assert(other && (*other)["components"][0]["usage"]["definitions"] == cx::Json::array({"EXAMPLE_ENABLED"}));
    selected.target = {{"kernel", "linux"}};
    selected.language = "c";
    auto c_usage = cx::catalog_cps_usage(conditional, *registry, valid_metadata, selected);
    assert(c_usage && (*c_usage)["components"][0]["usage"]["compile_flags"] == cx::Json::array({"-DLOCAL_C"}));
    assert((*c_usage)["components"][0]["usage"]["definitions"] == cx::Json::array({"DEBUG_LINUX"}));

    selected.target = cx::Json::object();
    const auto missing_platform = cx::catalog_cps_usage(conditional, *registry, valid_metadata, selected);
    assert(!missing_platform && missing_platform.error().code == "platform.target_missing");
    conditional.components["headers"]["x_cx_conditional_usage"][1]["usage"]["type"] = "archive";
    selected.configuration = "Release"; selected.language = "cpp";
    const auto malformed = cx::catalog_cps_usage(conditional, *registry, valid_metadata, selected);
    assert(!malformed && malformed.error().code == "cps-conditional");
}
