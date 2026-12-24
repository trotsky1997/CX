// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_dependency_choices.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

using namespace cx::upstream_native;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

CatalogDependencyCandidate candidate(const std::string& provider, const std::string& registry,
                                     const std::string& id, const std::string& name,
                                     const std::string& version) {
    return {{provider, registry, id, name}, version};
}
}

int main() {
    // In-memory catalog records exercise provider scope and version selection.
    std::vector<CatalogDependencyCandidate> records{
        candidate("conan", "central", "zlib/1", "zlib", "1.2.13"),
        candidate("conan", "central", "zlib/1", "zlib", "1.3.1"),
        candidate("vcpkg", "central", "zlib/1", "zlib", "1.3.1"),
        candidate("conan", "private", "zlib/1", "zlib", "2.0"),
        candidate("conan", "central", "zlib/1", "zlib", "1.3.1")
    };
    CatalogDependencyRule rule{"conan", "central", "zlib/1", DependencyKeyKind::native_id,
                               ">= 1.3, < 2"};
    auto result = catalog_dependency_choices(records, rule);
    check(result.status == DependencyChoiceStatus::available, "expected available");
    check(result.choices.size() == 1, "expected one scoped, deduplicated version");
    check(result.choices[0].label == "conan/central/zlib%2F1@1.3.1", "incorrect label");

    rule.version_expression = "*";
    auto first = catalog_dependency_choices(records, rule);
    std::reverse(records.begin(), records.end());
    auto reversed = catalog_dependency_choices(records, rule);
    check(first.choices.size() == 2 && reversed.choices.size() == 2, "expected two versions");
    for (std::size_t i = 0; i < first.choices.size(); ++i)
        check(first.choices[i].label == reversed.choices[i].label, "unstable ordering");

    rule.provider = "missing";
    result = catalog_dependency_choices(records, rule);
    check(result.status == DependencyChoiceStatus::missing && result.choices.empty(),
          "must not infer cross-provider equivalence");
    rule.provider = "conan";
    rule.version_expression = "> 9";
    result = catalog_dependency_choices(records, rule);
    check(result.status == DependencyChoiceStatus::missing && !result.explanation.empty(),
          "missing version needs explanation");

    records.push_back(candidate("conan", "central", "other", "zlib", "9"));
    rule.key = "zlib";
    rule.key_kind = DependencyKeyKind::name;
    rule.version_expression = "=1.3.1";
    result = catalog_dependency_choices(records, rule);
    check(result.status == DependencyChoiceStatus::ambiguous && !result.explanation.empty(),
          "ambiguous name needs explanation");
    check(result.choices.size() == 1, "version filtering must preserve ambiguity");

    rule.key = "zlib/1";
    rule.key_kind = DependencyKeyKind::native_id;
    rule.version_expression = ">=1.3,";
    check(catalog_dependency_choices(records, rule).status == DependencyChoiceStatus::invalid_rule,
          "trailing clause must be rejected");
    rule.version_expression = ">=abc";
    check(catalog_dependency_choices(records, rule).status == DependencyChoiceStatus::invalid_rule,
          "ordered nonnumeric version must be rejected");

    records.push_back(candidate("conan", "central", "zlib/1", "zlib", "1.3"));
    records.push_back(candidate("conan", "central", "zlib/1", "zlib", "1.3.0"));
    records.push_back(candidate("conan", "central", "zlib/1", "zlib", "1.3-rc1"));
    rule.version_expression = ">=1.3, <=1.3.0";
    result = catalog_dependency_choices(records, rule);
    check(result.choices.size() == 2, "numeric comparison must zero-pad components");
    rule.version_expression = "1.3-rc1";
    result = catalog_dependency_choices(records, rule);
    check(result.choices.size() == 1 && result.choices[0].candidate.version == "1.3-rc1",
          "opaque exact version must match verbatim");
    return 0;
}
