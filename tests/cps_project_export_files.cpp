// SPDX-License-Identifier: Apache-2.0
#include "cps_project_export_files.hpp"

#include <cassert>

namespace cx::cps::tests {

// Source-only fixture record. This function is intentionally not a runner;
// the repository test harness can invoke it without requiring a build here.
void cps_project_export_files_fixture() {
    const Json manifest = Json::object();
    const Json installation = Json::object();
    const Json report = Json{{"format", "cx-build-artifacts/1"},
                             {"command", "build"},
                             {"status", "produced"},
                             {"ok", true},
                             {"artifacts", Json::array()}};
    const Json description = Json{{"artifactMappings", Json::array()},
                                  {"components", Json::object()}};

    // The supplied fixture interfaces do not define a valid normalized
    // manifest schema, so assert the exact validation boundary rather than
    // fabricating a manifest or installation API.
    const auto result = project_export_files(manifest, installation, report, description);
    assert(!result);
}

} // namespace cx::cps::tests
