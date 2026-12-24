// SPDX-License-Identifier: Apache-2.0
#include "cps_header_install_usage.hpp"
#include "cps.hpp"

#include <cassert>

using namespace cx;
using namespace cx::cps;

namespace {

NativePackageLayout make_headers() {
    NativePackageLayout layout;
    layout.package = "Geometry";
    layout.version = "1.0";
    layout.prefix = Path("/relocated");
    layout.descriptor = Path("lib/cps/Geometry/Geometry.cps");
    layout.description = Json::parse(R"({
        "cps_version": "0.15.0",
        "name": "Geometry",
        "version": "1.0",
        "default_components": ["Geometry"],
        "components": {
            "Geometry": {
                "type": "interface",
                "requires": ["Math:Math"],
                "definitions": ["GEOMETRY_PUBLIC"]
            }
        }
    })");
    return layout;
}

void interface_headers_relocate_and_resolve() {
    auto exported = export_header_install_usage(make_headers(), {
        {"Geometry", Path("source/include"), Path("include/geometry"),
         {Path("geometry/point.hpp"), Path("geometry/vector.hpp")}}
    });
    assert(exported);
    assert(exported->layout.configurations.empty());
    assert(exported->files.size() == 2);
    assert(exported->files[0].package == "Geometry");
    assert(exported->files[0].destination == Path("include/geometry/geometry/point.hpp"));
    const auto& component = exported->layout.description.at("components").at("Geometry");
    assert(component.at("includes") == Json::parse(R"(["@prefix@/include/geometry"])"));
    assert(component.at("requires") == Json::parse(R"(["Math:Math"])"));
    assert(component.at("definitions") == Json::parse(R"(["GEOMETRY_PUBLIC"])"));

    // Parsed packages are passed to the existing component resolver.
    Json math = Json::parse(R"({
        "cps_version": "0.15.0", "name": "Math", "version": "1.0",
        "default_components": ["Math"],
        "components": {"Math": {"type": "interface", "includes": ["@prefix@/include/math"]}}
    })");
    auto geometry_package = parse_package(exported->layout.description,
        Path("/relocated/lib/cps/Geometry/Geometry.cps"));
    auto math_package = parse_package(math, Path("/relocated/lib/cps/Math/Math.cps"));
    assert(geometry_package && math_package);
    auto resolution = resolve({*geometry_package, *math_package}, {"Geometry:Geometry"});
    assert(resolution);
    bool geometry_include = false;
    bool math_include = false;
    for (const auto& include : resolution->usage.includes) {
        const Path path(include);
        geometry_include |= path.lexically_normal() == Path("/relocated/include/geometry").lexically_normal();
        math_include |= path.lexically_normal() == Path("/relocated/include/math").lexically_normal();
    }
    assert(geometry_include && math_include);
}

void rejects_escaping_headers_and_destinations() {
    assert(!export_header_install_usage(make_headers(), {
        {"Geometry", Path("source/include"), Path("include"), {Path("../private.hpp")}}
    }));
    assert(!export_header_install_usage(make_headers(), {
        {"Geometry", Path("source/include"), Path("../include"), {Path("public.hpp")}}
    }));
    assert(!export_header_install_usage(make_headers(), {
        {"Missing", Path("source/include"), Path("include"), {Path("public.hpp")}}
    }));
}

void rejects_collisions_and_deduplicates() {
    auto duplicate = export_header_install_usage(make_headers(), {
        {"Geometry", Path("one"), Path("include"), {Path("public.hpp"), Path("public.hpp")}}
    });
    assert(duplicate && duplicate->files.size() == 1);
    assert(!export_header_install_usage(make_headers(), {
        {"Geometry", Path("one"), Path("include"), {Path("public.hpp")}},
        {"Geometry", Path("two"), Path("include"), {Path("public.hpp")}}
    }));
}

} // namespace

int main() {
    interface_headers_relocate_and_resolve();
    rejects_escaping_headers_and_destinations();
    rejects_collisions_and_deduplicates();
}
