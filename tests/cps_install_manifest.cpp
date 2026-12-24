// SPDX-License-Identifier: Apache-2.0
#include "cps_install_manifest.hpp"

#include <cassert>
#include <string>

using cx::cps::InstallArtifact;
using cx::cps::InstallManifestOptions;
using cx::cps::installation_plan;
using cx::cps::owning_manifest;

int main() {
    InstallManifestOptions input;
    input.package = "sample";
    input.version = "2.1.0";
    input.prefix = "stage/prefix";
    input.artifacts = {
        {"stage/libsample.so", "lib/libsample.so", "link", "core"},
        {"stage/sample.cps", "share/cps/sample.cps", "base", ""},
        {"stage/include/sample.hpp", "include/sample.hpp", "component", "core"},
        {"stage/sample-runtime.dat", "share/sample/runtime.dat", "runtime", "core"},
        {"stage/sample.modules", "share/sample/modules.json", "module", "core"},
        {"stage/sample-extra.cps", "share/cps/sample-extra.cps", "appendix", ""}
    };

    auto plan = installation_plan(input);
    assert(plan);
    assert(plan->records.size() == input.artifacts.size());
    assert(plan->records.front().kind == "base");
    assert(plan->records[1].kind == "appendix");
    assert(plan->records[2].kind == "component");
    assert(plan->records[3].kind == "link");
    assert(plan->records[4].kind == "runtime");
    assert(plan->records[5].kind == "module");

    auto manifest = owning_manifest(*plan);
    assert(manifest);
    assert((*manifest)["package"] == "sample");
    assert((*manifest)["version"] == "2.1.0");
    assert((*manifest)["descriptor"] == "sample.cps");
    assert((*manifest)["files"].size() == 6);
    assert((*manifest)["files"][0]["destination"] == "share/cps/sample.cps");

    input.artifacts.push_back({"stage/other.so", "lib/libsample.so", "link", "other"});
    auto duplicate = installation_plan(input);
    assert(!duplicate);
    assert(duplicate.error().code == "duplicate-destination");

    input.artifacts = {{"stage/escape", "../outside", "runtime", "core"}};
    auto traversal = installation_plan(input);
    assert(!traversal);
    assert(traversal.error().code == "invalid-destination");
}
