// SPDX-License-Identifier: Apache-2.0
#include "catalog_resolution.hpp"
#include "catalog_flow_dispatch.hpp"

namespace cx {
namespace {
[[noreturn]] void cannot_consume(const Registry &registry, const Json &record, const string &reason) {
    internal::Failure error("catalog_material_required", reason);
    error.evidence = catalog_record_context(registry, record);
    error.evidence["adapter"] = registry.provenance.value("adapter", string{});
    throw error;
}

Path native_directory(const Project &project, const Options &options, const Registry &registry) {
    const string configured = registry.provenance.value("nativeIndex",
        registry.provenance.value("native-index", string{}));
    if (!configured.empty()) {
        if (configured.contains("://")) fail("catalog_native_index", "native-index must be an explicit local directory");
        const Path base = options.registry_base.empty() ? project.root : options.registry_base;
        auto resolved = fs::absolute(base / path(configured)).lexically_normal();
        if (fs::is_symlink(resolved))
            fail("catalog_native_index", "native-index must not be a link");
        if (fs::is_regular_file(resolved) && resolved.filename() == "index.json") resolved = resolved.parent_path();
        if (!fs::is_directory(resolved) || fs::is_symlink(resolved))
            fail("catalog_native_index", "native-index must name an ordinary local index directory");
        return resolved;
    }
    const auto catalog = upstream_native::load_catalog_input(registry.directory);
    if (catalog.manifest.value("format", string{}) != "cx-index/1" || catalog.manifest.value("viewOnly", false))
        return {};
    const auto candidate = fs::is_directory(registry.directory) ? registry.directory
        : registry.directory.filename() == "index.json" ? registry.directory.parent_path() : Path{};
    if (!candidate.empty() && fs::is_regular_file(candidate / "index.json") && !fs::is_symlink(candidate / "index.json"))
        return candidate;
    return {};
}
}

CatalogResolution resolve_catalog_dependency(const Project &project, const Options &options,
                                              const Registry &registry, const Coordinate &request,
                                              const Json &settings, const Json &locked) {
    const auto record = select_catalog_record(registry, request.name, request.version, settings);
    const auto &identity = record.at("identity");
    const auto package = record.value("package", Json::object());
    if (record.value("withdrawn", false) || record.value("yanked", false) ||
        record.value("observed", Json::object()).value("yanked", false) || package.value("yanked", false))
        cannot_consume(registry, record, "the selected catalog observation is withdrawn");
    auto observation = catalog_record_context(registry, record);
    const auto version = identity.at("version").get<string>();
    if (identity.at("name") != request.name || version != request.version)
        cannot_consume(registry, record, "catalog candidate differs from the exact requested coordinate");
    CatalogResolution result;
    result.coordinate = request;
    result.observation = std::move(observation);
    const string adapter = registry.provenance.value("adapter", string{});
    const string explicit_native = registry.provenance.value("nativeIndex",
        registry.provenance.value("native-index", string{}));
    if (!adapter.empty() && !explicit_native.empty())
        cannot_consume(registry, record, "choose one explicit adapter or native-index for a catalog registry");
    const auto native = adapter.empty() ? native_directory(project, options, registry) : Path{};
    if (!adapter.empty()) {
        if (adapter == registry.name) cannot_consume(registry, record, "a catalog cannot adapt to itself");
        const auto commit = locked.is_null() ? string{}
            : locked.value("upstream", Json::object()).value("provenance", Json::object()).value("commit", string{});
        result.source = open_registry(&project, options, adapter, commit);
        if (result.source.format == "catalog")
            cannot_consume(registry, record, "catalog adapter chains require an explicit material registry");
        result.coordinate.registry = result.source.name;
        result.observation["adapter"] = {{"registry", result.source.name}, {"format", result.source.format},
                                         {"name", request.name}, {"version", version}};
    } else if (!native.empty()) {
        if (identity.value("provider", string{}) != "cx")
            cannot_consume(registry, record, "native-index consumption requires an observed CX native identity");
        result.source = Registry{registry.name, "cx-index", native,
            {{"transport", "snapshot"}, {"format", "cx-index"}}};
        result.source.offline = options.offline;
        result.source.dry = options.dry;
        result.observation["adapter"] = {{"registry", registry.name}, {"format", "cx-index"},
                                         {"name", request.name}, {"version", version}};
    } else {
        cannot_consume(registry, record,
            "catalog metadata has no consumable recipe or source binding; declare an explicit adapter or native-index");
    }
    if (!locked.is_null()) {
        const auto previous = locked.value("upstream", Json::object()).value("catalog", Json::object());
        if (previous != result.observation)
            cannot_consume(registry, record, "catalog observation or snapshot differs from the retained lock selection");
    }
    return result;
}

void match_catalog_material(const Json &selection, const Json &material) {
    if (selection.is_null()) return;
    const auto &identity = selection.at("identity");
    auto reject = [&](const string &field) -> void {
        internal::Failure error("catalog_material_identity",
            "the material adapter cannot establish the selected catalog " + field + "; use an exact original adapter coordinate");
        error.evidence = {{"selection", selection}, {"field", field}, {"material", material},
                          {"consumptionAllowed", false}};
        throw error;
    };
    if (!material.is_object() || !material.contains("version") || material.at("version") != identity.at("version"))
        reject("version");
    if (material.contains("name") && material.at("name") != identity.at("name")) reject("name");
    const auto observed = selection.at("observation").value("package", Json::object());
    const auto actual_identity = material.value("identity", Json::object());
    for (const char *field : {"revision", "variant"}) {
        if (!identity.contains(field) || identity.at(field).is_null() || identity.at(field).empty()) continue;
        const auto &expected = identity.at(field);
        if (actual_identity.contains(field) && actual_identity.at(field) == expected) continue;
        if (material.contains(field) && material.at(field) == expected) continue;
        // A provider may expose a richer revision object than its display label.
        // Only exact observed provider facts can establish that representation.
        if (observed.contains(field) && material.contains(field) && observed.at(field) == material.at(field)) continue;
        reject(field);
    }
}
}
