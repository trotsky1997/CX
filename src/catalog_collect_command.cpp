// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"
#include "catalog_collect_adapters.hpp"
#include "catalog_metadata_input.hpp"

#include <algorithm>
#include <fstream>
#include <map>

namespace cx::upstream_native {
namespace {
using Collector = CollectionResult (*)(const CollectionInput&, const Bounds&);

string required(const Json& input, const char* key) {
    const auto value = input.value(key, string{});
    if (value.empty()) fail("catalog-collect", string("collection requires ") + key);
    return value;
}

bool metadata_path(const string& provider, const string& name, const string& adapter) {
    if (adapter == "homebrew-formula-sources") return name.starts_with("Formula/") && name.ends_with(".rb");
    if (adapter == "conda-multi-platform") return name.ends_with("repodata.json") || name.ends_with(".patch.json");
    if (adapter == "vcpkg-feature-records" && name.starts_with("feature-snapshots/")) return name.ends_with(".json");
    if (adapter == "vcpkg-version-history") return name.ends_with(".json") && (name == "baseline.json" || name.starts_with("versions/") ||
        (name.size() > 3 && name[1] == '-' && name[2] == '/'));
    if (adapter == "winget-manifest-family" || adapter == "conan-package-revisions" || adapter == "conan-variant-coordinates") return name.ends_with(".json");
    if (provider == "vcpkg")
        return (name.starts_with("versions/") && name.ends_with(".json")) ||
               (name.ends_with("/vcpkg.json") && (adapter.empty() || name.starts_with("ports/")));
    if (provider == "bcr")
        return name.starts_with("modules/") && (name.ends_with(".json") || name.ends_with("/MODULE.bazel") ||
               (adapter.empty() && name.find("/patches/") != string::npos));
    if (provider == "xmake")
        return name.starts_with("packages/") && name.ends_with("/xmake.lua");
    if (provider == "winget")
        return name.starts_with("manifests/") && (name.ends_with(".yaml") || name.ends_with(".yml"));
    if (provider == "conan")
        return name.ends_with("config.yml") || name.ends_with("config.yaml") || name.ends_with("conandata.yml") ||
               name.ends_with("conandata.yaml") || name.ends_with("/conanfile.py") || name.ends_with(".json");
    if (provider == "conda")
        return name.ends_with("repodata.json") || name.ends_with("current_repodata.json");
    if (provider == "chocolatey")
        return name.ends_with(".json") || name.ends_with(".nuspec");
    return name.ends_with(".json");
}

[[maybe_unused]] string read_metadata(const Path& file, std::size_t maximum) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec || size > maximum) fail("catalog-collect", "metadata input exceeds the byte limit: " + u8(file));
    std::ifstream stream(file, std::ios::binary);
    if (!stream) fail("catalog-collect", "cannot open source metadata: " + u8(file));
    string bytes;
    bytes.reserve(static_cast<std::size_t>(size));
    char buffer[64 * 1024];
    while (stream) {
        stream.read(buffer, sizeof(buffer));
        const auto count = static_cast<std::size_t>(stream.gcount());
        if (count > maximum - bytes.size())
            fail("catalog-collect", "metadata input exceeds the byte limit: " + u8(file));
        bytes.append(buffer, count);
    }
    if (stream.bad()) fail("catalog-collect", "failed to read source metadata: " + u8(file));
    return bytes;
}

CollectionInput input_documents(const Path& source, string provider, string registry,
                                string snapshot, const Bounds& bounds, const string& adapter) {
    CollectionInput result{std::move(registry), std::move(snapshot), {}};
    const auto status = fs::symlink_status(source);
    std::size_t total = 0;
    auto append = [&](const Path& file, const Path& relative) {
        string name = u8(relative);
        std::replace(name.begin(), name.end(), '\\', '/');
        const bool gzip = name.ends_with(".json.gz");
        const auto logical_name = gzip ? name.substr(0, name.size() - 3) : name;
        if (status.type() == fs::file_type::directory && !metadata_path(provider, logical_name, adapter)) return;
        if (result.documents.size() >= bounds.max_records)
            fail("catalog-collect", "metadata document limit exceeded");
        auto selected = bounds;
        selected.max_shard_bytes = std::min(bounds.max_shard_bytes, bounds.max_total_bytes - total);
        selected.max_expanded_bytes = std::min(bounds.max_expanded_bytes, bounds.max_total_bytes - total);
        auto decoded = read_catalog_metadata(file, name, selected);
        total += decoded.bytes.size();
        result.metadata_inputs.push_back({{"sourcePath", name}, {"logicalPath", decoded.logical_name}, {"compression", gzip ? "gzip" : "none"},
            {"storedBytes", fs::file_size(file)}, {"expandedBytes", decoded.bytes.size()}});
        if (!result.documents.emplace(std::move(decoded.logical_name), std::move(decoded.bytes)).second)
            fail("catalog-collect", "multiple physical files declare the same logical metadata path");
    };
    if (fs::is_regular_file(status)) {
        append(source, source.filename());
    } else if (fs::is_directory(status)) {
        for (fs::recursive_directory_iterator it(source), end; it != end; ++it) {
            const auto entry = it->symlink_status();
            if (fs::is_symlink(entry)) {
                it.disable_recursion_pending();
                continue;
            }
            if (fs::is_directory(entry)) {
                if (it->path().filename() == ".git" || it.depth() >= static_cast<int>(bounds.max_depth))
                    it.disable_recursion_pending();
            } else if (fs::is_regular_file(entry)) {
                append(it->path(), it->path().lexically_relative(source));
            }
        }
    } else {
        fail("catalog-collect", "source must be an explicitly supplied ordinary file or directory");
    }
    if (result.documents.empty()) fail("catalog-collect", "source contains no supported metadata documents");
    return result;
}
} // namespace

Json collect_catalog_snapshot(const Json& request) {
    static const std::map<string, Collector> providers{
        {"vcpkg", collect_vcpkg}, {"bcr", collect_bcr}, {"xmake", collect_xmake},
        {"conan", collect_conan}, {"homebrew", collect_homebrew}, {"conda", collect_conda},
        {"winget", collect_winget}, {"chocolatey", collect_chocolatey},
        {"scoop", collect_scoop}, {"git", collect_git}
    };
    const auto provider = required(request, "provider");
    const auto adapter = request.value("adapter", string{});
    if (!adapter.empty() && catalog_adapter_provider(adapter) != provider)
        fail("catalog_adapter", "explicit adapter does not belong to the selected canonical provider");
    const auto found = providers.find(provider);
    if (found == providers.end()) fail("catalog-collect", "unsupported collection provider: " + provider);
    const auto source = fs::absolute(path(required(request, "source"))).lexically_normal();
    const auto registry = required(request, "registry");
    const auto snapshot = required(request, "snapshot");
    Bounds bounds;
    auto input = input_documents(source, provider, registry, snapshot, bounds, adapter);
    auto collected = adapter.empty() ? found->second(input, bounds) : collect_catalog_adapter(adapter, input, request, bounds);
    Json manifest{{"format", "cx-upstream-catalog/1"}, {"snapshotId", snapshot}, {"viewOnly", true},
        {"sources", Json::array({{{"id", provider + "-" + registry}, {"provider", provider},
            {"registry", registry}, {"snapshot", {{"identity", snapshot}}},
            {"coverage", collected.coverage}}})}};
    if (!adapter.empty()) manifest["sources"][0]["adapter"] = adapter;
    if (collected.coverage.contains("aliases")) manifest["aliases"] = collected.coverage.at("aliases");
    return {{"format", "cx-catalog-view/1"}, {"manifest", std::move(manifest)},
            {"coverage", std::move(collected.coverage)}, {"issues", std::move(collected.issues)},
            {"records", std::move(collected.records)}, {"materialized", false},
            {"consumptionAllowed", false}};
}

} // namespace cx::upstream_native
