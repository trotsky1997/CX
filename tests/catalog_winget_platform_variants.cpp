// SPDX-License-Identifier: Apache-2.0
// Source-only fixture. No manifest download or installer execution is needed.
#include "../src/catalog_winget_platform_variants.hpp"

#include <cassert>

int main() {
    using cx::upstream_native::normalize_winget_platform_variants;
    using cx::upstream_native::Json;
    using cx::upstream_native::string;

    const Json installers = Json::array({
        {{"Architecture", "x64"}, {"Platform", Json::array({"Windows.Desktop"})},
         {"Scope", "machine"}, {"InstallerType", "msi"},
         {"Dependencies", {{"PackageDependencies", Json::array({
             {{"PackageIdentifier", "Vendor.Runtime"}, {"MinimumVersion", "2.4"}},
             {{"PackageIdentifier", "Vendor.Helper"}},
             {{"PackageIdentifier", ""}}
         })}}}},
        {{"Architecture", "arm64"}, {"Platform", "Windows.Universal"},
         {"Scope", "user"}, {"InstallerType", "msix"}}
    });

    const auto variants = normalize_winget_platform_variants(
        installers, string("Vendor.Product"), string("5.1.0"));
    assert(variants.is_array() && variants.size() == 2);
    assert(variants[0]["packageIdentifier"] == "Vendor.Product");
    assert(variants[0]["packageVersion"] == "5.1.0");
    assert(variants[0]["architecture"] == "x64");
    assert(variants[0]["platform"] == Json::array({"Windows.Desktop"}));
    assert(variants[0]["scope"] == "machine");
    assert(variants[0]["installerType"] == "msi");
    assert(variants[0]["dependencies"].size() == 2);
    assert(variants[0]["dependencies"][0]["name"] == "Vendor.Helper");
    assert(variants[0]["dependencies"][1]["version"] == ">=2.4");
    assert(variants[1]["architecture"] == "arm64");
    assert(variants[1]["dependencies"].empty());

    assert(normalize_winget_platform_variants(Json::object(), "id", "1").empty());
    return 0;
}
