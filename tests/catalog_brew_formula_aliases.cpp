// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_brew_formula_aliases.hpp"

#include <cassert>

using namespace cx;
using namespace cx::upstream_native;

int main() {
    const Json first = Json::parse(R"({
        "name":"alpha", "full_name":"alpha", "versions":{"stable":"1.2"},
        "aliases":["a", "shared", "a"], "versioned_formulae":["alpha@1"],
        "dependencies":["runtime-lib"], "build_dependencies":["compiler"],
        "bottle":{"stable":{"rebuild":2,"files":{"arm64_sonoma":{},"x86_64_linux":{}}}},
        "variations":{"x86_64_linux":{"dependencies":["linux-lib"]}}
    })");
    const Json second = Json::parse(R"({
        "name":"beta", "full_name":"beta", "versions":{"stable":"3"},
        "aliases":["b", "shared"], "versioned_formulae":[]
    })");
    const auto imported = import_brew_formulas("homebrew/core", {{"alpha.json", first}, {"beta.json", second}});
    assert(imported.issues.empty());
    assert(imported.formulas.size() == 2);
    assert(imported.formulas[0].coordinate.package == "alpha");
    assert(imported.formulas[0].versioned_formulae.size() == 1);
    assert(imported.formulas[0].versioned_formulae[0] == "alpha@1");
    assert(imported.formulas[0].variants.size() == 2);
    bool saw_linux = false;
    bool saw_macos = false;
    for (const auto& variant : imported.formulas[0].variants) {
        assert(variant.rebuild == 2);
        if (variant.platform == "x86_64_linux") {
            saw_linux = true;
            assert(variant.dependencies[0].at("name") == "linux-lib");
            assert(variant.dependencies[1].at("role") == "build_dependencies");
        } else if (variant.platform == "arm64_sonoma") {
            saw_macos = true;
            assert(variant.dependencies[0].at("name") == "runtime-lib");
        }
    }
    assert(saw_linux && saw_macos);
    const auto a = resolve_brew_formula_alias(imported, "homebrew/core", "a");
    assert(a.error == AliasError::none && a.coordinate);
    assert(a.coordinate->package == "alpha" && a.coordinate->version == "1.2");
    const auto b = resolve_brew_formula_alias(imported, "homebrew/core", "b");
    assert(b.error == AliasError::none && b.coordinate && b.coordinate->package == "beta");
    const auto shared = resolve_brew_formula_alias(imported, "homebrew/core", "shared");
    assert(shared.error == AliasError::ambiguous && !shared.coordinate);
    assert(resolve_brew_formula_alias(imported, "homebrew/core", "alpha@1").error == AliasError::missing);
    assert(resolve_brew_formula_alias(imported, "other", "a").error == AliasError::scope_mismatch);

    const Json old = Json::parse(R"({"name":"alpha@1","versions":{"stable":"1"}})");
    const auto with_old = import_brew_formulas("homebrew/core", {{"alpha.json", first}, {"old.json", old}});
    assert(with_old.formulas.size() == 2);
    assert(with_old.formulas[1].coordinate.package == "alpha@1");
    assert(resolve_brew_formula_alias(with_old, "homebrew/core", "alpha@1").error == AliasError::missing);

    const auto invalid = import_brew_formulas("homebrew/core", {{"bad.json", Json::array()}, {"empty.json", Json::object()}});
    assert(invalid.formulas.empty() && invalid.aliases.aliases.empty());
    assert(invalid.issues.size() == 2);
    assert(import_brew_formulas("", {{"alpha.json", first}}).formulas.empty());
}
