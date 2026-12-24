// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect_adapters.hpp"
#include "catalog_vcpkg_version_history.hpp"
#include "catalog_vcpkg_feature_records.hpp"
#include "catalog_xmake_version_coordinates.hpp"
#include "catalog_homebrew_cask_coordinates.hpp"
#include "catalog_homebrew_formula_sources.hpp"
#include "catalog_conda_multi_platform.hpp"
#include "catalog_bcr_source_versions.hpp"
#include "catalog_bcr_module_deps.hpp"
#include "catalog_conda_removed_versions.hpp"
#include "catalog_brew_formula_aliases.hpp"
#include "catalog_winget_manifest_family.hpp"
#include "catalog_conan_package_revisions.hpp"
#include "catalog_conan_variant_coordinates.hpp"
#include "catalog_scoop_arch_manifest.hpp"
#include "catalog_chocolatey_nuspec_metadata.hpp"
#include "choco_xml.hpp"
#include <set>
namespace cx::upstream_native {
namespace {
void issues(CollectionBuilder& builder, const Json& items, const string& source = {}) {
    for (const auto& item : items) builder.issue(item.value("source", item.value("path", source)),
        item.value("code", string("incomplete-metadata")), item.value("message", string("explicit metadata is incomplete")));
}
CollectionResult bcr(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "bcr", bounds); std::set<string> names;
    for (const auto& [file, bytes] : input.documents) {
        (void)bytes;
        if (file.starts_with("modules/") && file.ends_with("/metadata.json")) {
            const auto name = file.substr(8, file.size() - 8 - 14);
            if (!name.empty() && name.find('/') == string::npos) names.insert(name);
        }
    }
    if (names.empty()) builder.issue("", "missing-module-metadata", "explicit BCR root needs modules/<name>/metadata.json");
    for (const auto& name : names) {
        const auto parsed = parse_bcr_source_versions(input, name); issues(builder, parsed.issues);
        for (const auto& row : parsed.records) {
            const auto version = row.at("version").get<string>(), file = row.at("source_path").get<string>();
            auto metadata = row.at("metadata"); auto revision = row.at("revision"); auto dependencies = row.at("dependencies");
            if (metadata.contains("source_manifest") && metadata.at("source_manifest").is_object())
                for (const char* key : {"integrity", "sha256", "commit", "tag", "strip_prefix"})
                    if (metadata.at("source_manifest").contains(key)) revision[key] = metadata.at("source_manifest").at(key);
            const auto module = "modules/" + name + "/" + version + "/MODULE.bazel";
            if (const auto found = input.documents.find(module); found != input.documents.end()) {
                const auto declared = parse_bcr_module_deps(found->second, module); dependencies = declared.dependencies;
                issues(builder, declared.issues, module); metadata["moduleDependencyIssues"] = declared.issues;
            } else metadata["moduleDependenciesAvailable"] = false;
            builder.add(name, version, row.at("native_id").get<string>(), revision,
                {{"yanked", metadata.value("yanked", false)}}, dependencies, metadata, file);
        }
    }
    return builder.finish("explicit BCR listed source versions", true);
}
CollectionResult conda(const CollectionInput& input, const Json& options, const Bounds& bounds) {
    CollectionBuilder builder(input, "conda", bounds); Json removed = Json::array();
    for (const auto& [file, bytes] : input.documents) {
        (void)bytes; if (!file.ends_with("repodata.json")) continue;
        auto document = builder.json_document(file); if (!document.is_object()) continue;
        string subdir = options.value("subdir", string{});
        if (subdir.empty() && document.contains("info") && document.at("info").is_object()) subdir = document.at("info").value("subdir", string{});
        if (subdir.empty()) { const auto slash = file.rfind('/'); if (slash != string::npos) { const auto parent = file.substr(0, slash); const auto previous = parent.rfind('/'); subdir = previous == string::npos ? parent : parent.substr(previous + 1); } }
        if (subdir.empty()) { builder.issue(file, "missing-subdir", "supply native subdir in repodata.info, its logical parent, or adapter request subdir"); continue; }
        if (!document.contains("packages")) document["packages"] = Json::object();
        if (!document.contains("packages.conda")) document["packages.conda"] = Json::object();
        try {
            const auto parsed = catalog_conda_removed_versions(document, subdir);
            for (auto evidence : parsed.at("removed")) { evidence["sourcePath"] = file; removed.push_back(std::move(evidence)); }
            for (const auto& row : parsed.at("records")) {
                Json dependencies = Json::array();
                for (const auto& value : row.value("depends", Json::array())) if (value.is_string()) {
                    const auto text = value.get<string>(); const auto at = text.find_first_of(" \t");
                    dependencies.push_back({{"name", text.substr(0, at)}, {"requirement", at == string::npos ? string{} : trim(text.substr(at + 1))}, {"role", "runtime"}, {"native", text}});
                }
                const auto filename = row.at("filename").get<string>();
                builder.add(row.at("name").get<string>(), row.at("version").get<string>(), subdir + "/" + filename,
                    {{"build", row.at("build")}, {"build_number", row.value("build_number", Json{})}, {"filename", filename}},
                    {{"subdir", subdir}, {"format", row.at("package_format")}}, dependencies, row, file);
            }
        } catch (const std::exception& failure) { builder.issue(file, "invalid-repodata", failure.what()); }
    }
    auto result = builder.finish("explicit repodata and removed filename evidence");
    result.coverage["removedEvidence"] = std::move(removed); result.coverage["withdrawalsInferred"] = false; return result;
}
CollectionResult brew(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "homebrew", bounds); std::vector<BrewFormulaDocument> documents;
    for (const auto& [file, bytes] : input.documents) {
        (void)bytes; if (!file.ends_with(".json")) continue;
        const auto value = builder.json_document(file);
        if (value.is_array()) for (const auto& formula : value) documents.push_back({file, formula});
        else if (value.is_object() && value.contains("formulae") && value.at("formulae").is_array())
            for (const auto& formula : value.at("formulae")) documents.push_back({file, formula});
        else if (value.is_object()) documents.push_back({file, value});
    }
    const auto imported = import_brew_formulas(input.registry, documents); issues(builder, imported.issues);
    for (const auto& formula : imported.formulas) for (const auto& native : formula.variants) {
        Json metadata{{"sourcePath", formula.source}, {"versioned_formulae", formula.versioned_formulae}, {"aliasesImplicitlySelected", false}};
        builder.add(formula.coordinate.package, native.version, formula.source + "#" + Json::array({formula.coordinate.package, native.version, native.platform, native.revision, native.rebuild}).dump(), native.revision,
            {{"platform", native.platform}, {"bottleRebuild", native.rebuild}}, native.dependencies, metadata, formula.source);
    }
    auto result = builder.finish("explicit formula aliases and separate versioned formulae");
    result.coverage["aliases"] = describe_catalog_aliases(imported.aliases); return result;
}
CollectionResult casks(const CollectionInput& input, const Json& options, const Bounds& bounds) {
    CollectionBuilder builder(input, "homebrew", bounds);
    std::vector<HomebrewCaskDocument> documents;
    for (const auto& [file, bytes] : input.documents) {
        (void)bytes;
        if (!file.ends_with(".json")) continue;
        auto value = builder.json_document(file);
        if (value.is_object() && value.contains("casks"))
            value = Json(value.at("casks"));
        if (value.is_array()) {
            for (const auto& cask : value) documents.push_back({file, cask});
        } else if (value.is_object() && (value.contains("token") || value.contains("name"))) {
            documents.push_back({file, std::move(value)});
        }
    }
    auto imported = import_homebrew_casks(input.registry, documents,
        options.value("historyLimit", std::size_t(0)));
    issues(builder, imported.issues);
    for (const auto& release : imported.releases) {
        const auto id = "cask:" + release.coordinate.package + "@" + release.version;
        Json metadata{{"token", release.token}, {"status", release.status}, {"source", release.fields}};
        if (release.variants.empty()) {
            builder.add(release.coordinate.package, release.version, id, release.revision,
                {{"kind", "cask"}}, release.dependencies, metadata, release.source);
        } else {
            std::size_t ordinal = 0;
            for (const auto& variant : release.variants) {
                auto details = metadata;
                details["releaseVariant"] = variant.fields;
                builder.add(release.coordinate.package, release.version, id + "/" + std::to_string(ordinal++),
                    release.revision, {{"kind", "cask"}, {"os", variant.os}, {"arch", variant.arch}},
                    release.dependencies, std::move(details), release.source);
            }
        }
    }
    auto result = builder.finish("explicit Homebrew cask current and bounded supplied history",
                                 imported.history_limit != 0);
    result.coverage["historyLimit"] = imported.history_limit;
    result.coverage["historyTruncated"] = imported.history_truncated;
    return result;
}

CollectionResult conda_platforms(const CollectionInput& input, const Json& options, const Bounds& bounds) {
    CollectionBuilder builder(input, "conda", bounds);
    CondaMultiPlatformCatalog catalog;
    const auto subdir = [](const string& file, const Json& doc) {
        if (doc.is_object() && doc.contains("info") && doc.at("info").is_object()) {
            const auto declared = doc.at("info").value("subdir", string{});
            if (!declared.empty()) return declared;
        }
        const auto slash = file.rfind('/');
        if (slash == string::npos) return string{};
        const auto parent = file.substr(0, slash);
        const auto before = parent.rfind('/');
        return before == string::npos ? parent : parent.substr(before + 1);
    };
    std::set<string> supplied;
    for (const auto& [file, bytes] : input.documents) {
        (void)bytes;
        if (!file.ends_with("repodata.json")) continue;
        auto doc = builder.json_document(file);
        try {
            const auto platform = subdir(file, doc);
            if (!supplied.insert(platform).second)
                throw std::invalid_argument("more than one repodata for the same subdir");
            if (!doc.contains("packages")) doc["packages"] = Json::object();
            if (!doc.contains("packages.conda")) doc["packages.conda"] = Json::object();
            catalog.set_repodata(platform, doc);
        } catch (const std::exception& error) {
            builder.issue(file, "invalid-repodata", error.what());
        }
    }
    for (const auto& patch : options.value("patches", Json::array())) {
        const auto file = patch.value("document", string{});
        try {
            catalog.apply_incremental(patch.at("subdir").get<string>(), builder.json_document(file));
        } catch (const std::exception& error) {
            builder.issue(file, "invalid-conda-patch", error.what());
        }
    }
    auto result = catalog.collect(input.registry, input.snapshot, bounds);
    auto original = builder.finish("explicit multi-platform Conda repodata");
    for (auto& issue : original.issues) result.issues.push_back(std::move(issue));
    result.coverage["removedEvidence"] = catalog.removed();
    result.coverage["metadataInputs"] = input.metadata_inputs;
    result.coverage["issues"] = result.issues.size();
    result.coverage["completeForInput"] = result.issues.empty();
    return result;
}

CollectionResult vcpkg_features(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "vcpkg", bounds);
    std::map<string, std::vector<VcpkgFeatureSnapshot>> snapshots;
    for (const auto& [file, bytes] : input.documents) {
        (void)bytes;
        if (!file.starts_with("feature-snapshots/") || !file.ends_with(".json")) continue;
        auto doc = builder.json_document(file);
        try {
            auto manifest = doc.at("manifest");
            auto name = manifest.at("name").get<string>();
            snapshots[name].push_back({doc.at("version"), std::move(manifest)});
        } catch (const std::exception& error) {
            builder.issue(file, "invalid-feature-snapshot", error.what());
        }
    }
    bool saw_history = false;
    for (const auto& [file, bytes] : input.documents) {
        (void)bytes;
        if (!file.ends_with(".json")) continue;
        if (file.starts_with("versions/")) {
            if (file.ends_with("/baseline.json")) continue;
            const auto slash = file.rfind('/');
            const auto name = file.substr(slash + 1, file.size() - slash - 6);
            try {
                auto rows = normalize_vcpkg_feature_versions(name, builder.json_document(file), snapshots[name]);
                std::size_t ordinal = 0;
                for (const auto& row : rows) {
                    const auto& revision = row.at("version");
                    const auto& features = row.at("featureMetadata");
                    auto deps = features.is_object() ? features.value("dependencies", Json::array()) : Json::array();
                    if (!deps.is_array()) deps = Json::array();
                    builder.add(name, revision.at("value").get<string>(), file + "#" + std::to_string(ordinal++),
                        revision, Json::object(), std::move(deps), row, file);
                }
                saw_history = true;
            } catch (const std::exception& error) {
                builder.issue(file, "invalid-feature-history", error.what());
            }
        } else if (file.starts_with("ports/") && file.ends_with("/vcpkg.json")) {
            try {
                auto metadata = normalize_vcpkg_feature_manifest(builder.json_document(file));
                auto revision = metadata.at("version");
                auto deps = metadata.at("dependencies");
                if (!deps.is_array()) deps = Json::array();
                builder.add(metadata.at("name").get<string>(), revision.at("value").get<string>(),
                    file + "#current", revision, Json::object(), std::move(deps), metadata, file);
            } catch (const std::exception& error) {
                builder.issue(file, "invalid-feature-manifest", error.what());
            }
        }
    }
    return builder.finish("explicit version-scoped vcpkg feature manifests", saw_history);
}

CollectionResult winget(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "winget", bounds);
    for (const auto& [file, bytes] : input.documents) {
        (void)bytes; if (!file.ends_with(".json")) continue;
        const auto raw = builder.json_document(file); if (!raw.is_object()) continue;
        const auto family = normalize_winget_manifest_family(raw); issues(builder, family.at("missing"), file);
        std::size_t ordinal = 0;
        for (const auto& variant : family.at("variants")) {
            builder.add(family.at("packageIdentifier").get<string>(), family.at("packageVersion").get<string>(), file + "#installer-" + std::to_string(ordinal++),
                {{"packageVersion", family.at("packageVersion")}},
                {{"architecture", variant.at("architecture")}, {"scope", variant.at("scope")}, {"platform", variant.at("platform")}, {"installerType", variant.at("installerType")}},
                variant.at("dependencies"), {{"family", family}, {"installer", variant.at("installer")}}, file);
        }
    }
    return builder.finish("explicit parsed WinGet manifest families");
}
NuspecDependencyKind dependency_kind(const string& value) {
    if (value == "package") return NuspecDependencyKind::package;
    if (value == "framework-assembly") return NuspecDependencyKind::framework_assembly;
    if (value == "prerequisite") return NuspecDependencyKind::prerequisite;
    throw std::invalid_argument("unsupported explicit nuspec dependency kind");
}
CollectionResult chocolatey(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "chocolatey", bounds);
    for (const auto& [file, bytes] : input.documents) try {
        ChocolateyNuspecMetadata metadata; metadata.artifact_coordinate = file;
        if (file.ends_with(".nuspec")) {
            const auto document = winfeed::ChocoXml(bytes).read();
            if (document.name != "package") throw std::invalid_argument("expected local nuspec package document");
            const auto& native = document.child("metadata");
            metadata.id = native.value("id"); metadata.version = native.value("version"); metadata.description = native.value("description");
            NuspecDependencyGroup common;
            for (const auto& member : native.child("dependencies").children) {
                if (member.name == "dependency") common.dependencies.push_back({member.attr("id"), member.attr("version")});
                else if (member.name == "group") {
                    NuspecDependencyGroup group; const auto framework = member.attr("targetFramework");
                    if (!framework.empty()) group.target_framework = framework;
                    for (const auto& dependency : member.children) if (dependency.name == "dependency") group.dependencies.push_back({dependency.attr("id"), dependency.attr("version")});
                    metadata.dependency_groups.push_back(std::move(group));
                }
            }
            if (!common.dependencies.empty()) metadata.dependency_groups.insert(metadata.dependency_groups.begin(), std::move(common));
            for (const auto& assembly : native.child("frameworkAssemblies").children) if (assembly.name == "frameworkAssembly") {
                NuspecDependencyGroup group; const auto framework = assembly.attr("targetFramework");
                if (!framework.empty()) { group.target_framework = framework; metadata.target_frameworks.push_back(framework); }
                group.dependencies.push_back({assembly.attr("assemblyName"), {}, NuspecDependencyKind::framework_assembly});
                metadata.dependency_groups.push_back(std::move(group));
            }
        } else if (file.ends_with(".json")) {
            const auto native = builder.json_document(file);
            if (!native.is_object() || native.value("format", string{}) != "cx-chocolatey-nuspec-metadata/1") throw std::invalid_argument("expected explicit parsed nuspec metadata JSON");
            metadata.id = native.value("id", string{}); metadata.version = native.value("version", string{}); metadata.description = native.value("description", string{});
            metadata.artifact_coordinate = native.value("artifactCoordinate", file); metadata.target_frameworks = native.value("targetFrameworks", Strings{});
            for (const auto& row : native.value("dependencyGroups", Json::array())) {
                NuspecDependencyGroup group;
                if (row.contains("targetFramework") && !row.at("targetFramework").is_null()) group.target_framework = row.at("targetFramework").get<string>();
                for (const auto& dep : row.value("dependencies", Json::array())) group.dependencies.push_back({dep.at("id").get<string>(), dep.value("range", string{}), dependency_kind(dep.value("kind", string("package")))});
                metadata.dependency_groups.push_back(std::move(group));
            }
        } else continue;
        collect_chocolatey_nuspec_metadata(builder, metadata, file);
    } catch (const std::exception& failure) { builder.issue(file, "invalid-nuspec-metadata", failure.what()); }
    return builder.finish("explicit local nuspec metadata");
}
}
string catalog_adapter_provider(const string& adapter) {
    static const std::map<string, string> providers{{"vcpkg-version-history", "vcpkg"}, {"bcr-source-versions", "bcr"},
        {"conda-removed-versions", "conda"}, {"conda-multi-platform", "conda"}, {"vcpkg-feature-records", "vcpkg"}, {"xmake-version-coordinates", "xmake"}, {"homebrew-cask-coordinates", "homebrew"}, {"homebrew-formula-sources", "homebrew"}, {"brew-formula-aliases", "homebrew"}, {"winget-manifest-family", "winget"},
        {"conan-package-revisions", "conan"}, {"conan-variant-coordinates", "conan"}, {"scoop-arch-manifest", "scoop"}, {"chocolatey-nuspec-metadata", "chocolatey"}};
    const auto found = providers.find(adapter);
    if (found == providers.end()) fail("catalog_adapter", "unknown explicit local catalog adapter: " + adapter);
    return found->second;
}
CollectionResult collect_catalog_adapter(const string& adapter, const CollectionInput& input, const Json& options, const Bounds& bounds) {
    static_cast<void>(catalog_adapter_provider(adapter)); CollectionResult result;
    if (adapter == "vcpkg-version-history") result = collect_vcpkg_version_history(input, bounds);
    else if (adapter == "vcpkg-feature-records") result = vcpkg_features(input, bounds);
    else if (adapter == "xmake-version-coordinates") result = collect_xmake_version_coordinates(input, bounds);
    else if (adapter == "homebrew-cask-coordinates") result = casks(input, options, bounds);
    else if (adapter == "homebrew-formula-sources") result = collect_homebrew_formula_sources(input, bounds);
    else if (adapter == "conda-multi-platform") result = conda_platforms(input, options, bounds);
    else if (adapter == "bcr-source-versions") result = bcr(input, bounds);
    else if (adapter == "conda-removed-versions") result = conda(input, options, bounds);
    else if (adapter == "brew-formula-aliases") result = brew(input, bounds);
    else if (adapter == "winget-manifest-family") result = winget(input, bounds);
    else if (adapter == "conan-package-revisions") result = collect_conan_package_revisions(input, bounds);
    else if (adapter == "conan-variant-coordinates") result = collect_conan_variant_coordinates(input, bounds);
    else if (adapter == "scoop-arch-manifest") result = collect_scoop_arch_manifest(input, bounds);
    else result = chocolatey(input, bounds);
    result.coverage["adapter"] = adapter; return result;
}
}
