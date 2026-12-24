// SPDX-License-Identifier: Apache-2.0
#include "cps_modules.hpp"

#include <cassert>

namespace {
using namespace cx;
using namespace cx::cps;
using namespace cx::cps::modules;

Identity identity(string configuration = "Release") {
    return Identity{"x86_64-pc-windows-msvc", "msvc", "v143", "MD", configuration};
}

Package package_with(Json attributes) {
    Package p;
    p.descriptor = Path("C:/pkg/share/demo/demo.cps");
    p.prefix = Path("C:/pkg");
    return p;
}

SelectedComponent component(Json attributes) {
    return SelectedComponent{"core", "Release", std::move(attributes)};
}

} // namespace

int main() {
    const Json declaration = {
        {"path", "share/demo/modules.json"},
        {"identity", {
            {"target", "x86_64-pc-windows-msvc"},
            {"compiler", "msvc"},
            {"toolset", "v143"},
            {"crt", "MD"},
            {"configuration", "Release"}
        }}
    };
    Package p = package_with(Json::object());

    auto matching = request(p, component({{"cpp_module_metadata", declaration}}), identity());
    assert(matching && matching->has_value());
    assert((*matching)->metadata_path == Path("C:/pkg/share/demo/modules.json"));
    assert((*matching)->identity.configuration == "Release");

    auto mismatched = request(p, component({{"cpp_module_metadata", declaration}}), identity("Debug"));
    assert(!mismatched);
    assert(mismatched.error().code == "cpp_module_identity_mismatch");
    assert(mismatched.error().source == Path("C:/pkg/share/demo/modules.json"));

    auto missing_identity = request(p, component({{"cpp_module_metadata", {
        {"path", "share/demo/modules.json"}
    }}}), identity());
    assert(!missing_identity);
    assert(missing_identity.error().code == "cpp_module_identity_missing");

    auto ordinary_package_component = request(p, component(Json::object()), identity());
    assert(ordinary_package_component && !ordinary_package_component->has_value());
}
