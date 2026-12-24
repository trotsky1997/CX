// SPDX-License-Identifier: Apache-2.0
#include "catalog_homebrew_cask_coordinates.hpp"

#include <cassert>

using namespace cx::upstream_native;

int main() {
    const Json cask = Json{
        {"token", "sample-app"}, {"version", "4.2.0"}, {"revision", 1},
        {"url", "https://example.invalid/sample.zip"}, {"sha256", "abc"},
        {"disabled", "no longer maintained"}, {"deprecated", false},
        {"depends_on", {{"macos", ">= :monterey"}, {"formula", "helper"}}},
        {"variations", {
            {"arm64_monterey", {{"arch", "arm64"}, {"os", "macos"}, {"url", "arm.zip"}}},
            {"x86_64_monterey", {{"arch", "x86_64"}, {"os", "macos"}, {"url", "intel.zip"}}},
            {"linux", {{"arch", "x86_64"}, {"os", "linux"}, {"url", "linux.tar.gz"}}}
        }},
        {"versions", Json::array({"4.1.0", "4.0.0"})}
    };
    const auto imported = import_homebrew_casks("homebrew/cask", {{"casks/sample-app.json", cask}}, 1);
    assert(imported.releases.size() == 2);
    assert(imported.releases[0].token == "sample-app");
    assert(imported.releases[0].version == "4.2.0");
    assert(imported.releases[0].variants.size() == 3);
    assert(imported.releases[0].dependencies.size() == 2);
    assert(imported.releases[0].status.contains("disabled"));
    assert(imported.releases[1].version == "4.1.0");
    assert(imported.history_limit == 1);
    assert(imported.history_truncated);
    assert(normalize_homebrew_cask_arch("aarch64") == "arm64");
    assert(normalize_homebrew_cask_arch("intel") == "x86_64");
    assert(normalize_homebrew_cask_os("Darwin") == "macos");
}
