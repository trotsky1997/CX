// SPDX-License-Identifier: Apache-2.0
#include "catalog_winget_yaml_document.hpp"

#include <cassert>
#include <stdexcept>
#include <string_view>

namespace {
using cx::Json;
using namespace cx::upstream_native;

template<class Exception>
void expect_error(std::string_view text, const Bounds& bounds = {}) {
    bool caught = false;
    try {
        (void)parse_winget_manifest_document(text, bounds);
    } catch (const Exception&) {
        caught = true;
    }
    assert(caught);
}

void test_manifest() {
    constexpr std::string_view manifest = R"yaml(
# Installer manifest
PackageIdentifier: Acme.App
PackageVersion: 1.10
InstallerType: portable
Installers:
  - Architecture: x64
    InstallerUrl: "https://example.invalid/app.zip?version=1.10&x=2#download"
    InstallerSha256: abcdef
    Dependencies:
      PackageDependencies:
        - PackageIdentifier: Acme.Runtime
          MinimumVersion: 2.00
        - PackageIdentifier: Acme.Tools
          MinimumVersion: '3.10'
  - Architecture: arm64
    InstallerUrl: https://example.invalid/arm64.zip # comment
ManifestType: installer
ManifestVersion: 1.6.0
)yaml";
    const Json doc = parse_winget_manifest_document(manifest, {});
    assert(doc.at("PackageVersion") == "1.10");
    assert(doc.at("ManifestVersion") == "1.6.0");
    const auto& installers = doc.at("Installers");
    assert(installers.size() == 2);
    assert(installers.at(0).at("InstallerUrl") ==
           "https://example.invalid/app.zip?version=1.10&x=2#download");
    const auto& deps = installers.at(0).at("Dependencies").at("PackageDependencies");
    assert(deps.size() == 2);
    assert(deps.at(0).at("MinimumVersion") == "2.00");
    assert(deps.at(1).at("PackageIdentifier") == "Acme.Tools");
    assert(installers.at(1).at("InstallerUrl") == "https://example.invalid/arm64.zip");
    const Json scalars = parse_winget_manifest_document("a: true\nb: null\nc: 001\n", {});
    assert(scalars.at("a") == "true");
    assert(scalars.at("b") == "null");
    assert(scalars.at("c") == "001");
}

void test_json() {
    const Json doc = parse_winget_manifest_document(
        R"({"PackageVersion":"1.10","enabled":true,"count":2,"value":null})", {});
    assert(doc.at("PackageVersion") == "1.10");
    assert(doc.at("enabled") == true);
    assert(doc.at("count") == 2);
    assert(doc.at("value").is_null());
    expect_error<std::invalid_argument>(R"({"a":1,"a":2})");
}

void test_invalid() {
    expect_error<std::invalid_argument>("");
    expect_error<std::invalid_argument>("a: [unterminated");
    expect_error<std::invalid_argument>("a: one\na: two\n");
    expect_error<std::invalid_argument>("? [a, b]\n: value\n");
    expect_error<std::invalid_argument>("a: 1\n---\nb: 2\n");
    expect_error<std::invalid_argument>("a: &loop [*loop]\n");
    expect_error<std::invalid_argument>("a: &loop {child: *loop}\n");
    const Json aliases = parse_winget_manifest_document("a: &x [one, two]\nb: *x\n", {});
    assert(aliases.at("a") == aliases.at("b"));
}

void test_bounds() {
    Bounds bounds;
    bounds.max_shard_bytes = 3;
    expect_error<std::length_error>("a: value", bounds);
    bounds = {};
    bounds.max_depth = 1;
    expect_error<std::length_error>("a: [one]\n", bounds);
    bounds = {};
    bounds.max_records = 4;
    expect_error<std::length_error>("a: [one, two]\n", bounds);
    bounds.max_records = 8;
    expect_error<std::length_error>("a: &x [one, two]\nb: [*x, *x]\n", bounds);
}
} // namespace

int main() {
    test_manifest();
    test_json();
    test_invalid();
    test_bounds();
}
