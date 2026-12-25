// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <cassert>
#include <string_view>

using namespace cx::cps;

int main() {
    auto cmp = [](std::string_view a, std::string_view b) {
        auto result = compare_version(a, b);
        assert(result);
        return *result;
    };

    assert(cmp("1.2", "1.2.0") == 0);
    assert(cmp("01.002.0", "1.2") == 0);
    assert(cmp("1.2.10", "1.2.9") > 0);
    assert(cmp("999999999999999999999999999999", "1000000000000000000000000000000") < 0);
    assert(cmp("1.2-alpha", "1.2") == 0);
    assert(cmp("1.2+build.900", "1.2.0") == 0);
    assert(cmp("1.0", "1.0.1") < 0);
    assert(cmp("0.0", "0") == 0);
    assert(compare_version("1..2", "1.2" ).error().code == "invalid-version");

    auto semver = compare_version("2.0.0-rc1", "2.0", "semver");
    assert(semver && *semver == 0);
    assert(!compare_version("1", "2", "rpm"));
    assert(!compare_version("1", "2", "dpkg"));
    assert(!compare_version("one", "one", "custom"));

    Package package;
    package.version = "2.4.0";
    package.compat_version = "2.1";
    assert(version_matches(package, "2.1" ).value());
    assert(version_matches(package, "2.3").value());
    assert(!version_matches(package, "2.0").value());
    assert(!version_matches(package, "2.5").value());
    assert(version_matches(package, "2.4.0", true).value());
    assert(version_matches(package, "02.004", true).value());
    assert(!version_matches(package, "2.3", true).value());

    Package reversed = package;
    reversed.descriptor = cx::Path("fixture/Library.cps");
    reversed.compat_version = "2.5";
    for (const auto request : {"2.0", "2.4", "2.5", "3.0"}) {
        const auto result = version_matches(reversed, request);
        assert(!result && result.error().code == "invalid-compat-version");
        assert(result.error().source == reversed.descriptor);
    }
    reversed.compat_version = "not-a-version";
    const auto malformed = version_matches(reversed, "9.0");
    assert(!malformed && malformed.error().code == "invalid-version");
    assert(malformed.error().source == reversed.descriptor);
    // Exact and unconstrained requests do not consult the compatibility bound.
    assert(version_matches(reversed, "2.4", true).value());
    assert(version_matches(reversed, "").value());

    Package equal_bound = package;
    equal_bound.compat_version = "02.004";
    assert(version_matches(equal_bound, "2.4").value());
    assert(!version_matches(equal_bound, "2.3").value());
    assert(!version_matches(equal_bound, "2.5").value());
    equal_bound.compat_version.clear();
    assert(version_matches(equal_bound, "2.4").value());

    Package no_version;
    assert(version_matches(no_version, "").value());
    assert(!version_matches(no_version, "1.0").value());

    Package custom;
    custom.version_schema = "custom";
    custom.version = "release-A";
    custom.compat_version = "release-A";
    assert(version_matches(custom, "release-A", true).value());
    assert(!version_matches(custom, "release-B", true).value());
    assert(!version_matches(custom, "release-A", false));
    return 0;
}
