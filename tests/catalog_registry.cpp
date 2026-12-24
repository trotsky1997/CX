// SPDX-License-Identifier: Apache-2.0
// Product-function unit tests. Link the normal CX implementation objects
// without src/main.cpp; pass tests/fixtures/catalog-registry as argv[1].
#include "catalog_registry.hpp"
#include "catalog_resolution.hpp"
#include <algorithm>
#include <functional>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
using namespace cx;
void require(bool value, const char *message) {
    if (!value) throw std::runtime_error(message);
}
template<class Action>
internal::Failure failure(const char *code, Action &&action) {
    try { action(); }
    catch (const internal::Failure &error) {
        if (error.code != code)
            throw std::runtime_error("expected " + string(code) + ", received " + error.code);
        return error;
    }
    throw std::runtime_error("expected failure " + string(code));
}
}

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: cx-catalog-registry-unit FIXTURE_DIRECTORY\n";
        return 2;
    }
    using namespace cx;
    const Path fixtures = fs::absolute(path(argv[1])).lexically_normal();
    Temp workspace;
    write(workspace.dir / "cx.toml", read(fixtures / "project/cx.toml"));
    Options options;
    options.registry_base = fixtures / "project";
    options.index_dir = u8(fixtures / "native");
    options.offline = true;
    Project project(workspace.dir);
    const Json base_spec = {{"format", "catalog"}, {"path", "../mixed-view.json"}};
    const Json ports_spec = {{"format", "catalog"}, {"path", "../mixed-view.json"},
                             {"provider", "vcpkg"}, {"registry", "ports-a"}};
    const auto mixed = local_catalog_registry(&project, options, "mixed", base_spec);
    const auto ports = local_catalog_registry(&project, options, "ports", ports_spec);
    const Json x64 = {{"catalog", {{"variant", {{"arch", "x86_64"}}}}}};
    const Json demo_spec = {{"format", "catalog"}, {"path", "../mixed-view.json"},
                            {"provider", "cx"}, {"registry", "native-a"}};
    int failed = 0;
    auto test = [&](const char *name, const std::function<void()> &action) {
        try { action(); }
        catch (const std::exception &error) {
            ++failed;
            std::cerr << name << ": " << error.what() << '\n';
        }
    };
    test("same names retain provider and registry identities", [&] {
        const auto rows = catalog_registry_listing(mixed, "widget");
        require(rows.size() == 5, "listing merged package versions or variants");
        std::set<std::pair<string, string>> origins;
        for (const auto &row : rows) {
            origins.emplace(row.at("provider"), row.at("sourceRegistry"));
            require(!row.at("package").at("consumptionAllowed").get<bool>(), "metadata granted consumption");
        }
        require(origins.size() == 3, "provider and source registry were conflated");
        const auto error = failure("catalog_ambiguous", [&] { catalog_registry_detail(mixed, "widget", "1.0.0"); });
        require(error.evidence.at("alternatives").size() == 4, "ambiguity omitted source alternatives");
    });
    test("versions are observations rather than a cross-source latest", [&] {
        const auto row = catalog_registry_detail(ports, "widget", "");
        require(row.at("versions").size() == 2, "version observations were discarded");
        require(row.at("latest_version") == "", "catalog invented a latest version");
        require(row.at("catalogRecords").size() == 3, "variant observations were merged");
    });
    test("exact version and variant choose the original record", [&] {
        failure("catalog_ambiguous", [&] { select_catalog_record(ports, "widget", "1.0.0"); });
        const auto selected = select_catalog_record(ports, "widget", "1.0.0", x64);
        require(selected.at("id") == "ports-a/widget/1.0.0/x64", "selected another variant");
        require(selected.at("package").at("dependencies").at(0).at("condition") == "linux", "conditional dependency facts were lost");
        failure("missing", [&] { select_catalog_record(ports, "widget", "9.0.0", x64); });
        failure("catalog_exact_version", [&] { select_catalog_record(ports, "widget", "", x64); });
    });
    test("revision and record filters are exact and scope cannot be widened", [&] {
        const Json by_id = {{"catalog", {{"id", "ports-a/widget/1.0.0/arm64"},
                                          {"revision", {{"portVersion", 2}}}}}};
        require(select_catalog_record(ports, "widget", "1.0.0", by_id).at("identity").at("variant").at("arch") == "aarch64", "record filter was ignored");
        failure("missing", [&] {
            select_catalog_record(ports, "widget", "1.0.0", {{"catalog", {{"revision", {{"portVersion", 99}}}}}});
        });
        failure("catalog_selection", [&] {
            select_catalog_record(ports, "widget", "1.0.0", {{"catalog", {{"registry", "ports-b"}}}});
        });
    });
    test("metadata and observed index paths do not authorize consumption", [&] {
        const auto registry = local_catalog_registry(&project, options, "demo_metadata", demo_spec);
        failure("catalog_material_required", [&] {
            resolve_catalog_dependency(project, options, registry, {"demo_metadata", "demo", "0.4.0"}, Json::object());
        });
        failure("catalog_material_required", [&] {
            upstream_package(registry, "demo", "0.4.0", true);
        });
    });
    test("an explicit adapter returns the existing material registry", [&] {
        auto spec = demo_spec;
        spec["adapter"] = "cx-index";
        const auto registry = local_catalog_registry(&project, options, "demo_adapter", spec);
        const auto selected = resolve_catalog_dependency(project, options, registry,
            {"demo_adapter", "demo", "0.4.0"}, Json::object());
        require(selected.source.format == "cx-index" && selected.source.name == "cx-index", "adapter was not delegated");
        require(selected.coordinate.registry == "cx-index", "transitive material registry was lost");
        require(selected.observation.at("identity").at("registry") == "native-a", "original registry was overwritten");
        require(!selected.observation.at("consumptionAllowed").get<bool>(), "metadata was reclassified as authority");
    });
    test("native-index is an explicit original source binding", [&] {
        auto spec = demo_spec;
        spec["nativeIndex"] = "../native";
        const auto registry = local_catalog_registry(&project, options, "demo_native", spec);
        const auto selected = resolve_catalog_dependency(project, options, registry,
            {"demo_native", "demo", "0.4.0"}, Json::object());
        require(selected.source.format == "cx-index", "native index did not use the original consumer");
        require(selected.source.directory == fixtures / "native", "native source binding changed");
        require(selected.source.name == "demo_native", "configured catalog alias was discarded");
    });
    test("original native index input and old open_registry remain available", [&] {
        auto raw = local_catalog_registry(&project, options, "raw_native",
            {{"format", "catalog"}, {"path", "../native"}});
        const auto selected = resolve_catalog_dependency(project, options, raw,
            {"raw_native", "demo", "0.4.0"}, Json::object());
        require(selected.source.format == "cx-index", "raw native input was demoted to a recipe observation");
        const auto old = open_registry(&project, options, "cx-index");
        require(old.format == "cx-index" && old.directory == fixtures / "native", "old native selection changed");
        const auto registered = open_registry(&project, options, "snapshot");
        require(registered.format == "catalog", "declared local catalog did not reach open_registry");
    });
    test("material identity cannot silently choose another revision or variant", [&] {
        const auto selected = select_catalog_record(ports, "widget", "1.0.0", x64);
        const auto context = catalog_record_context(ports, selected);
        auto material = selected.at("package");
        match_catalog_material(context, material);
        material["version"] = "2.0.0";
        failure("catalog_material_identity", [&] { match_catalog_material(context, material); });
        material = selected.at("package");
        material["variant"]["arch"] = "aarch64";
        failure("catalog_material_identity", [&] { match_catalog_material(context, material); });
    });
    test("retained catalog lock selection preserves the fixed snapshot", [&] {
        auto spec = demo_spec;
        spec["adapter"] = "cx-index";
        const auto registry = local_catalog_registry(&project, options, "fixed", spec);
        const Coordinate request{"fixed", "demo", "0.4.0"};
        const auto selected = resolve_catalog_dependency(project, options, registry, request, Json::object());
        Json locked = {{"upstream", {{"catalog", selected.observation}, {"provenance", Json::object()}}}};
        resolve_catalog_dependency(project, options, registry, request, Json::object(), locked);
        locked["upstream"]["catalog"]["snapshotId"] = "another-snapshot";
        failure("catalog_material_required", [&] {
            resolve_catalog_dependency(project, options, registry, request, Json::object(), locked);
        });
    });
    return failed ? 1 : 0;
}
