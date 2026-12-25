// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_homebrew_bottle_variants.hpp"

#include <stdexcept>

using namespace cx::upstream_native;
using cx::Json;
using cx::string;

namespace {

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

const HomebrewBottleVariant& find_platform(const std::vector<HomebrewBottleVariant>& variants,
                                          const string& platform) {
    for (const auto& variant : variants)
        if (variant.platform == platform) return variant;
    throw std::runtime_error("Missing platform");
}

void test_platform_variations() {
    const Json formula = Json::parse(R"json({
      "name": "example",
      "versions": {"stable": "2.4.1"},
      "revision": 3,
      "bottle": {"stable": {"rebuild": 2, "files": {
        "arm64_sonoma": {"url": "unused", "sha256": "unused"},
        "ventura": {"url": "unused", "sha256": "unused"}
      }}},
      "dependencies": ["libbase"],
      "build_dependencies": ["cmake"],
      "recommended_dependencies": ["recommended"],
      "optional_dependencies": ["optional"],
      "test_dependencies": ["testlib"],
      "uses_from_macos": ["zlib"],
      "uses_from_macos_bounds": [{"since": "ventura"}],
      "variations": {
        "arm64_sonoma": {"dependencies": ["libarm", {"name": "libv", "version": "1.2"}],
                         "build_dependencies": []}
      }
    })json");
    const auto variants = homebrew_bottle_variants(formula);
    check(variants.size() == 2, "Expected two platforms");
    const auto& arm = find_platform(variants, "arm64_sonoma");
    const auto& intel = find_platform(variants, "ventura");
    check(arm.name == "example" && arm.version == "2.4.1", "Identity lost");
    check(arm.revision == 3 && intel.revision == 3, "Revision lost");
    check(arm.rebuild == 2 && intel.rebuild == 2, "Rebuild lost");
    check(arm.dependencies.size() == 6, "Platform dependency replacement failed");
    check(arm.dependencies[0].at("name") == "libarm", "Wrong platform dependency");
    check(arm.dependencies[1].at("requirement") == "1.2", "Requirement lost");
    check(intel.dependencies.size() == 6, "Base dependencies lost");
    check(intel.dependencies[1].at("role") == "build_dependencies", "Build role lost");
    check(intel.dependencies[2].at("role") == "recommended_dependencies", "Recommended role lost");
    check(intel.dependencies[3].at("role") == "optional_dependencies", "Optional role lost");
    check(intel.dependencies[4].at("role") == "test_dependencies", "Test role lost");
    check(intel.dependencies[5].at("role") == "uses_from_macos", "macOS role lost");
    check(intel.dependencies[5].at("bounds").at("since") == "ventura", "macOS bounds lost");
}

void test_unbottled_and_malformed() {
    const Json formula = Json::parse(R"json({
      "full_name": "tap/tool", "version": "1.0",
      "dependencies": [null, "", {"libfoo": "2"}, {"name": "libbar", "version": "3"}]
    })json");
    const auto variants = homebrew_bottle_variants(formula);
    check(variants.size() == 1, "Expected unbottled variant");
    check(variants[0].platform.empty(), "Unexpected platform");
    check(variants[0].name == "tap/tool" && variants[0].version == "1.0", "Fallback identity failed");
    check(variants[0].revision == 0 && variants[0].rebuild == 0, "Incorrect defaults");
    check(variants[0].dependencies.size() == 2, "Malformed dependencies not skipped");
    check(variants[0].dependencies[0].at("name") == "libfoo", "Object dependency lost");
    check(homebrew_bottle_variants(Json::array()).empty(), "Array accepted as formula");
    check(homebrew_bottle_variants(Json::object()).empty(), "Missing identity accepted");
}

void test_positional_bounds_replacement() {
    const Json formula = Json::parse(R"json({
      "name":"tool","version":"1",
      "uses_from_macos":["zlib"],"uses_from_macos_bounds":[{"since":"ventura"}],
      "variations":{
        "arm":{"uses_from_macos":["other"],"uses_from_macos_bounds":[{"since":"sonoma"}]},
        "linux":{"uses_from_macos":["other"]},
        "inherited":{}
      }
    })json");
    const auto variants = homebrew_bottle_variants(formula);
    check(variants.size() == 3, "Missing variation");
    const auto& arm = find_platform(variants, "arm");
    const auto& linux = find_platform(variants, "linux");
    const auto& inherited = find_platform(variants, "inherited");
    check(arm.dependencies[0]["bounds"]["since"] == "sonoma", "Replacement bounds lost");
    check(linux.dependencies[0]["name"] == "other" && !linux.dependencies[0].contains("bounds"),
          "Prior list bounds borrowed");
    check(inherited.dependencies[0]["name"] == "zlib" && inherited.dependencies[0]["bounds"]["since"] == "ventura",
          "Base bounds not inherited");
}

void test_variation_without_bottle() {
    const Json formula = Json::parse(R"json({
      "name": "tool", "version": "1", "dependencies": ["base"],
      "variations": {"arm64_sequoia": {"dependencies": []}}
    })json");
    const auto variants = homebrew_bottle_variants(formula);
    check(variants.size() == 1 && variants[0].platform == "arm64_sequoia", "Variation missing");
    check(variants[0].dependencies.empty(), "Empty override ignored");
}

} // namespace

int main() {
    test_platform_variations();
    test_unbottled_and_malformed();
    test_variation_without_bottle();
    test_positional_bounds_replacement();
    return 0;
}
