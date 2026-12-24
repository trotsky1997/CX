// SPDX-License-Identifier: Apache-2.0
#include "catalog_scoop_arch_manifest.hpp"

#include <cassert>
#include <string>

using namespace cx;
using namespace cx::upstream_native;

int main() {
    CollectionInput input;
    input.registry = "local-scoop";
    input.snapshot = "fixture";
    input.documents.emplace("bucket/apps/tool.json", R"({
      "version": "2.4.1",
      "homepage": "https://example.test/tool",
      "url": "https://example.test/tool-default.zip",
      "hash": "default-hash",
      "depends": ["runtime-a", "runtime-b"],
      "architecture": {
        "32bit": {"url": "https://example.test/tool-x86.zip", "hash": "x86-hash"},
        "64bit": {"url": "https://example.test/tool-x64.zip"},
        "arm64": {"url": "https://example.test/tool-arm64.zip", "hash": "arm-hash"}
      },
      "bin": "tool.exe"
    })");

    const auto result = collect_scoop_arch_manifest(input);
    assert(result.records.is_array());
    assert(result.records.size() == 3);
    bool saw32 = false, saw64 = false, sawarm = false;
    for (const auto& row : result.records) {
        const auto variant = row.at("identity").value("variant", Json::object());
        const string arch = variant.value("architecture", string{});
        const auto revision = row.at("identity").value("revision", Json::object());
        const string url = revision.value("url", string{});
        const auto metadata = row.at("package").value("metadata", Json::object());
        const auto material = metadata.value("source_material", Json::object());
        assert(row.at("identity").value("name", string{}) == "tool");
        assert(row.at("identity").value("version", string{}) == "2.4.1");
        assert(row.at("package").value("dependencies", Json::array()).size() == 2);
        assert(material.value("downloaded", true) == false);
        assert(material.value("executed", true) == false);
        if (arch == "32bit") {
            saw32 = true;
            assert(url == "https://example.test/tool-x86.zip");
            assert(revision.value("declared_hash", string{}) == "x86-hash");
        } else if (arch == "64bit") {
            saw64 = true;
            assert(url == "https://example.test/tool-x64.zip");
            assert(revision.value("declared_hash", string{}) == "default-hash");
        } else if (arch == "arm64") {
            sawarm = true;
            assert(url == "https://example.test/tool-arm64.zip");
            assert(revision.value("declared_hash", string{}) == "arm-hash");
        }
    }
    assert(saw32 && saw64 && sawarm);

    CollectionInput inherited;
    inherited.registry = "local-scoop";
    inherited.snapshot = "inherited";
    inherited.documents.emplace("bucket/main/inherited.json", R"({
      "version": "1.0",
      "url": ["https://example.test/inherited.zip", "https://mirror.test/inherited.zip"],
      "hash": "shared-hash"
    })");
    const auto defaults = collect_scoop_arch_manifest(inherited);
    assert(defaults.records.size() == 3);
    for (const auto& row : defaults.records) {
        assert(row.at("identity").value("revision", Json::object()).value("url", string{}) ==
               "https://example.test/inherited.zip");
        assert(row.at("identity").value("revision", Json::object()).value("declared_hash", string{}) == "shared-hash");
    }
}
