// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <cassert>
#include <string_view>

using cx::cps::parse_component;

int main() {
    {
        const auto ref = parse_component("fmt");
        assert(ref && ref->package == "fmt" && ref->component.empty());
    }
    {
        const auto ref = parse_component(":core:headers", "fmt");
        assert(ref && ref->package == "fmt" && ref->component == "core:headers");
    }
    {
        const auto ref = parse_component("fmt:core@debug:asan");
        assert(ref && ref->configuration == "debug:asan");
    }
    {
        const auto ref = parse_component("fmt:core@@", "", "release");
        assert(ref && ref->configuration == "release" && ref->same_configuration);
    }
    {
        const auto ref = parse_component("fmt@debug");
        assert(ref && ref->component.empty() && ref->configuration == "debug");
    }

    for (const auto spelling : {"", ":core", "bad.name", "fmt:", "fmt:core@",
                                "fmt:core@@debug", "fmt:core@debug@extra",
                                "fmt/name:core", "fmt:core/name", "fmt:core@debug/name",
                                "fmt:bad name", "fmt:bad.name", "fmt:core@bad name", "fmt:core@bad.name"}) {
        assert(!parse_component(spelling, "", "release"));
    }
    assert(!parse_component("fmt:core@@"));
    assert(parse_component(":core").error().code == "cps.missing-current-package");
    assert(parse_component("fmt:core@@").error().code == "cps.missing-current-configuration");
}
