// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_bcr_source_versions.hpp"

#include <cassert>

using namespace cx;
using namespace cx::upstream_native;

int main() {
    CollectionInput input;
    input.registry = "bcr-local";
    input.snapshot = "fixture";
    input.documents["modules/example/metadata.json"] = R"({
        "versions": ["1.0.0", "2.0.0"],
        "yanked_versions": {"1.0.0": "Incorrect archive"},
        "platforms": ["linux", "macos"],
        "extra": {"preserved": true}
    })";
    input.documents["modules/example/1.0.0/source.json"] = R"({
        "url": "https://example.invalid/one.tar.gz",
        "integrity": "sha256-abc", "strip_prefix": "example-1.0.0",
        "patches": {"fix.patch": "sha256-def"}, "patch_strip": 1,
        "platform_compatibility": {"os": ["linux"]}
    })";
    input.documents["modules/example/2.0.0/source.json"] = R"({
        "url": "https://example.invalid/two.tar.gz", "patches": {}
    })";
    auto parsed = parse_bcr_source_versions(input, "example");
    assert(parsed.issues.empty());
    assert(parsed.records.size() == 2);
    const auto& first = parsed.records.at(0);
    const auto& second = parsed.records.at(1);
    assert(first.at("native_id") == "example@1.0.0");
    assert(first.at("metadata").at("registry") == "bcr-local");
    assert(first.at("metadata").at("yanked") == true);
    assert(first.at("metadata").at("yank_reason") == "Incorrect archive");
    assert(first.at("metadata").at("patches").at("fix.patch") == "sha256-def");
    assert(first.at("metadata").at("patch_strip") == 1);
    assert(first.at("metadata").at("platform_compatibility").at("os").at(0) == "linux");
    assert(first.at("metadata").at("module_metadata").at("extra").at("preserved") == true);
    assert(second.at("metadata").at("yanked") == false);
    assert(second.at("metadata").at("yank_reason").is_null());
    assert(second.at("metadata").at("platforms").size() == 2);

    // A missing source remains a version coordinate with an explicit reason.
    input.documents.erase("modules/example/2.0.0/source.json");
    parsed = parse_bcr_source_versions(input, "example");
    assert(parsed.records.size() == 2);
    assert(parsed.records.at(1).at("metadata").at("source_manifest").is_null());
    assert(parsed.records.at(1).at("metadata").at("missing_material_reason") == "document not supplied");
    assert(parsed.issues.at(0).at("code") == "missing_document");

    input.documents["modules/example/2.0.0/source.json"] = "{";
    parsed = parse_bcr_source_versions(input, "example");
    assert(parsed.issues.at(0).at("code") == "invalid_document");
    assert(parsed.records.at(1).at("metadata").at("missing_material_reason") == "document is not a valid JSON object");

    input.documents["modules/example/metadata.json"] = R"({
        "versions": ["2.0.0", "2.0.0", "../escape", 7],
        "yanked_versions": {"1.0.0": "Withdrawn"}
    })";
    parsed = parse_bcr_source_versions(input, "example");
    assert(parsed.records.size() == 2);
    assert(parsed.records.at(1).at("version") == "1.0.0");
    assert(parsed.records.at(1).at("metadata").at("yank_reason") == "Withdrawn");
    parsed = parse_bcr_source_versions(input, "../example");
    assert(parsed.records.empty());
    assert(parsed.issues.at(0).at("code") == "invalid_name");
}
