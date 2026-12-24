// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace fs = std::filesystem;
using cx::Json;
using cx::upstream_native::collect_catalog_snapshot;

namespace {

std::string utf8_path(const fs::path& path) {
    const auto bytes = path.generic_u8string();
    return std::string(bytes.begin(), bytes.end());
}

class TemporarySourceDirectory {
    fs::path root_;
public:
    TemporarySourceDirectory() {
        const auto base = fs::temp_directory_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned int i = 0; i < 1024; ++i) {
            auto candidate = base / ("cx-catalog-source-" + std::to_string(stamp) + "-" + std::to_string(i));
            std::error_code ec;
            if (fs::create_directory(candidate, ec)) {
                root_ = std::move(candidate);
                return;
            }
            if (ec && ec != std::errc::file_exists)
                throw fs::filesystem_error("create temporary catalog directory", candidate, ec);
        }
        throw std::runtime_error("cannot create temporary catalog directory");
    }

    TemporarySourceDirectory(const TemporarySourceDirectory&) = delete;
    TemporarySourceDirectory& operator=(const TemporarySourceDirectory&) = delete;

    ~TemporarySourceDirectory() {
        std::error_code ec;
        if (!root_.empty()) fs::remove_all(root_, ec);
    }

    const fs::path& path() const noexcept { return root_; }

    void write(const fs::path& relative, const std::string& bytes) const {
        const auto destination = root_ / relative;
        fs::create_directories(destination.parent_path());
        std::ofstream stream(destination, std::ios::binary);
        if (!stream) throw std::runtime_error("cannot open fixture file");
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        stream.close();
        if (!stream) throw std::runtime_error("cannot write fixture file");
    }
};

Json collect_directory(const TemporarySourceDirectory& directory,
                       const std::string& provider,
                       const std::string& registry,
                       const std::string& snapshot) {
    return collect_catalog_snapshot(Json{
        {"provider", provider},
        {"source", utf8_path(directory.path())},
        {"registry", registry},
        {"snapshot", snapshot}
    });
}

void assert_source_metadata(const Json& coverage, const std::string& path) {
    bool found = false;
    for (const auto& input : coverage.at("metadataInputs")) {
        if (input.at("sourcePath") == path) {
            assert(input.at("logicalPath") == path);
            assert(input.at("compression") == "none");
            assert(input.at("storedBytes").get<std::size_t>() > 0);
            assert(input.at("storedBytes") == input.at("expandedBytes"));
            found = true;
        }
    }
    assert(found);
}

void test_winget_directory() {
    TemporarySourceDirectory directory;
    const std::string prefix = "manifests/a/Acme/Tools/Editor/1.2.0/";
    const auto version = prefix + "Acme.Tools.Editor.yaml";
    const auto installer = prefix + "Acme.Tools.Editor.installer.yaml";
    const auto locale = prefix + "Acme.Tools.Editor.locale.en-US.yaml";
    directory.write(version,
        "PackageIdentifier: Acme.Tools.Editor\n"
        "PackageVersion: 1.2.0\n"
        "DefaultLocale: en-US\n"
        "ManifestType: version\n"
        "ManifestVersion: 1.6.0\n");
    directory.write(installer,
        "PackageIdentifier: Acme.Tools.Editor\n"
        "PackageVersion: 1.2.0\n"
        "InstallerType: portable\n"
        "Installers:\n"
        "  - Architecture: x64\n"
        "    InstallerUrl: https://example.invalid/editor.zip\n"
        "ManifestType: installer\n"
        "ManifestVersion: 1.6.0\n");
    directory.write(locale,
        "PackageIdentifier: Acme.Tools.Editor\n"
        "PackageVersion: 1.2.0\n"
        "PackageLocale: en-US\n"
        "PackageName: Acme Editor\n"
        "ShortDescription: Local fixture\n"
        "ManifestType: defaultLocale\n"
        "ManifestVersion: 1.6.0\n");
    directory.write("README.md", "Unrelated fixture documentation\n");
    directory.write("unrelated.yaml", "PackageIdentifier: Other.Unrelated\nPackageVersion: 9.0\n");

    const auto result = collect_directory(directory, "winget", "local-winget", "winget-fixture");
    const auto& coverage = result.at("coverage");
    assert(coverage.at("provider") == "winget");
    assert(coverage.at("registry") == "local-winget");
    assert(coverage.at("snapshot") == "winget-fixture");
    assert(coverage.at("documents") == 3);
    assert(coverage.at("records") == 1);
    assert(coverage.at("inputScopeOnly") == true);
    assert(coverage.at("completeForInput") == true);
    assert(coverage.at("metadataInputs").size() == 3);
    assert_source_metadata(coverage, version);
    assert_source_metadata(coverage, installer);
    assert_source_metadata(coverage, locale);
    assert(result.at("issues").empty());
    assert(result.at("records").size() == 1);

    const auto& record = result.at("records").at(0);
    const auto& identity = record.at("identity");
    assert(identity.at("provider") == "winget");
    assert(identity.at("registry") == "local-winget");
    assert(identity.at("name") == "Acme.Tools.Editor");
    assert(identity.at("version") == "1.2.0");
    const auto& observed = record.at("observed");
    assert(observed.at("snapshot") == "winget-fixture");
    assert(observed.at("metadataOnly") == true);
    assert(observed.at("resolverAuthorized") == false);
    const auto source = observed.at("sourcePath").get<std::string>();
    assert(source == version || source == installer || source == locale);
    const auto& metadata = record.at("package").at("metadata");
    assert(metadata.at("packageIdentifier") == "Acme.Tools.Editor");
    assert(metadata.at("packageVersion") == "1.2.0");
    assert(metadata.at("installers").size() == 1);
    assert(metadata.at("localeManifests").size() == 1);
    assert(metadata.at("localeManifests").at(0).at("locale") == "en-US");
}

void test_conan_center_directory() {
    TemporarySourceDirectory directory;
    const std::string config = "recipes/example/config.yaml";
    const std::string data = "recipes/example/all/conandata.yaml";
    const std::string recipe = "recipes/example/all/conanfile.py";
    directory.write(config,
        "versions:\n"
        "  '1.0':\n"
        "    folder: all\n");
    directory.write(data,
        "sources:\n"
        "  '1.0':\n"
        "    url: https://example.invalid/example-1.0.tar.gz\n"
        "    sha256: '001abc'\n");
    // This file is inspected as source bytes only. It must never be executed.
    directory.write(recipe, "raise RuntimeError('recipe must never execute')\n");
    directory.write("recipes/example/all/README.md", "Unrelated fixture documentation\n");
    directory.write("notes.txt", "Unrelated fixture bytes\n");

    const auto result = collect_directory(directory, "conan", "local-conancenter", "conan-fixture");
    const auto& coverage = result.at("coverage");
    assert(coverage.at("provider") == "conan");
    assert(coverage.at("registry") == "local-conancenter");
    assert(coverage.at("snapshot") == "conan-fixture");
    assert(coverage.at("documents") == 3);
    assert(coverage.at("records") == 1);
    assert(coverage.at("inputScopeOnly") == true);
    assert(coverage.at("completeForInput") == true);
    assert(coverage.at("metadataInputs").size() == 3);
    assert_source_metadata(coverage, config);
    assert_source_metadata(coverage, data);
    assert_source_metadata(coverage, recipe);
    assert(result.at("issues").empty());
    assert(result.at("records").size() == 1);

    const auto& record = result.at("records").at(0);
    const auto& identity = record.at("identity");
    assert(identity.at("provider") == "conan");
    assert(identity.at("registry") == "local-conancenter");
    assert(identity.at("name") == "example");
    assert(identity.at("version") == "1.0");
    const auto& observed = record.at("observed");
    assert(observed.at("snapshot") == "conan-fixture");
    assert(observed.at("metadataOnly") == true);
    assert(observed.at("resolverAuthorized") == false);
    const auto source = observed.at("sourcePath").get<std::string>();
    assert(source == config || source == data || source == recipe);
    const auto& metadata = record.at("package").at("metadata");
    assert(metadata.at("folder") == "all");
    assert(metadata.at("recipe_folder_available") == true);
    assert(metadata.at("source_data_available") == true);
    assert(metadata.at("sources").at("1.0").at("url") == "https://example.invalid/example-1.0.tar.gz");
}

} // namespace

int main() {
    test_winget_directory();
    test_conan_center_directory();
    return 0;
}
