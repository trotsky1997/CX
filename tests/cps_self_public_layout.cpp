// SPDX-License-Identifier: Apache-2.0
#include "cps_self_public_layout.hpp"

#include <cassert>
#include <stdexcept>

using namespace cx::cps;

int main() {
    // A package mapping must be explicit; missing package mappings cannot
    // result in guessed installed paths or fabricated layout output.
    const std::map<string, Json> manifests{{
        "cx-core", Json{{"package", Json{{"name", "cx-core"}, {"version", "0.1.0"}}}}
    }};
    bool rejected_missing_mapping = false;
    try {
        (void)plan_self_public_layout(manifests,
            Json{{"packages", Json::object()}}, Json::object());
    } catch (const std::invalid_argument&) {
        rejected_missing_mapping = true;
    }
    assert(rejected_missing_mapping);

    bool rejected_bad_package_map = false;
    try {
        (void)plan_self_public_layout(manifests,
            Json{{"packages", "not-an-object"}}, Json::object());
    } catch (const std::invalid_argument&) {
        rejected_bad_package_map = true;
    }
    assert(rejected_bad_package_map);
}
