// SPDX-License-Identifier: Apache-2.0
#include "cps_project.hpp"

#include <cassert>

using namespace cx;
using namespace cx::cps::project;

int main() {
    const Path root = path("workspace/packages/app");
    const Json dependency = {
        {"cps", "Example"}, {"version", "2.1"},
        {"components", {"core", "tools"}}, {"configuration", "Release"},
        {"paths", {"vendor/cps", "/opt/cps"}},
        {"prefixes", {"deps/prefix"}}, {"exact", true},
        {"descriptor", "vendor/Example.cps.json"}
    };

    assert(is_cps_dependency(dependency));
    assert(!is_cps_dependency(Json{{"name", "Example"}}));
    auto parsed = parse_dependency(dependency, root, "Example");
    assert(parsed);
    assert(parsed->package == "Example");
    assert(parsed->version == "2.1");
    assert((parsed->components == Strings{"core", "tools"}));
    assert(parsed->preferred_configuration == "Release");
    assert(parsed->exact);
    assert(parsed->search.environment_paths.size() == 2);
    assert(parsed->search.environment_paths[0] == root / "vendor/cps");
    assert(parsed->search.environment_paths[1].is_absolute());
    assert(parsed->search.prefixes[0] == root / "deps/prefix");
    assert(parsed->descriptor && *parsed->descriptor == root / "vendor/Example.cps.json");

    auto overridden = parse_dependency(dependency, root, "Example", {"runtime"});
    assert(overridden && (overridden->components == Strings{"runtime"}));
    auto mismatch = parse_dependency(dependency, root, "Other");
    assert(!mismatch && mismatch.error().code == "cps-dependency-name");
    auto malformed = parse_dependency(Json{{"cps", "Example"}, {"exact", "yes"}}, root);
    assert(!malformed && malformed.error().code == "cps-dependency-type");
    auto implicit = parse_dependency(Json{{"name", "Example"}}, root);
    assert(!implicit && implicit.error().code == "cps-dependency-missing-cps");
    return 0;
}
