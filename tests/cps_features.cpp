// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_features.hpp"

#include <cassert>

using namespace cx::cps;

int main() {
    FeatureRegistry registry{
        {"cxx_constexpr", {"c++", {"-DCX_CONSTEXPR=1"}, {}}},
        {"threads", {"", {}, {"-pthread"}}},
        {"unsupported_for_msvc", {"c++", {"-fconcepts"}, {}}}
    };
    Usage usage;
    usage.compile_features = {"cxx_std_20", "cxx_constexpr"};
    usage.link_features = {"threads"};
    auto translated = translate_features(usage, {"gnu", "c++", registry});
    assert(translated);
    assert(translated->compile_flags.size() == 2);
    assert(translated->compile_flags[0] == "-DCX_CONSTEXPR=1" || translated->compile_flags[1] == "-DCX_CONSTEXPR=1");
    assert(std::find(translated->compile_flags.begin(), translated->compile_flags.end(), "-std=c++20") != translated->compile_flags.end());
    assert(translated->link_flags == Strings{"-pthread"});

    usage.compile_features = {"+cxx_constexpr", "-cxx_constexpr"};
    assert(!translate_features(usage, {"gnu", "c++", registry}));
    usage.compile_features = {"cxx_future_magic"};
    assert(!translate_features(usage, {"gnu", "c++", registry}));
    usage.compile_features = {"cxx_std_20"};
    assert(!translate_features(usage, {"msvc", "c++", registry}));
    usage.compile_features = {"c_std_17"};
    assert(!translate_features(usage, {"gnu", "c++", registry}));
    usage.compile_features.clear();
    usage.link_features = {"unsupported_for_msvc"};
    auto msvc = translate_features(usage, {"msvc", "c++", registry});
    assert(msvc && msvc->link_flags == Strings{"-fconcepts"});
    return 0;
}
