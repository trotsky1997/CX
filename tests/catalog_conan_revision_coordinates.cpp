// SPDX-License-Identifier: Apache-2.0
#include "catalog_conan_revision_coordinates.hpp"

#include <cassert>

using cx::upstream_native::ConanRevisionCoordinates;
using cx::upstream_native::parse_conan_revision_coordinates;

int main() {
    ConanRevisionCoordinates parsed;
    const Json settings = Json{{"os", "Windows"}, {"arch", "x86_64"}, {"compiler", "msvc"}};
    const Json options = Json{{"shared", true}};

    assert(parse_conan_revision_coordinates(
        "zlib/1.2.13@conan/stable#Rcp-A:pkg_id_01#Pkg-Rev-B", settings, options, parsed));
    assert(parsed.name == "zlib");
    assert(parsed.version == "1.2.13");
    assert(parsed.user == "conan");
    assert(parsed.channel == "stable");
    assert(parsed.recipe_revision == "Rcp-A");
    assert(parsed.package_id == "pkg_id_01");
    assert(parsed.package_revision == "Pkg-Rev-B");
    assert(parsed.platforms.size() == 2);
    assert(parsed.platforms[0]["type"] == "os");
    assert(parsed.platforms[0]["value"] == "Windows");
    assert(parsed.variants["settings"] == settings);
    assert(parsed.variants["options"] == options);

    // Version and revision spelling are preserved exactly.
    assert(parse_conan_revision_coordinates(
        "lib/01.0-RC@user/channel#AbC-09:ID-X#Rev-Z", Json(), Json(), parsed));
    assert(parsed.version == "01.0-RC");
    assert(parsed.recipe_revision == "AbC-09");
    assert(parsed.package_revision == "Rev-Z");
    assert(parsed.platforms.empty());
    assert(parsed.variants.empty());

    // Reject incomplete and structurally malformed references without
    // overwriting the last successful result.
    const auto prior_name = parsed.name;
    assert(!parse_conan_revision_coordinates("zlib/1@user/channel#r:pid", Json(), Json(), parsed));
    assert(!parse_conan_revision_coordinates("zlib/1@user#r:pid#p", Json(), Json(), parsed));
    assert(!parse_conan_revision_coordinates("zlib/1@user/channel#r:pid#p:extra", Json(), Json(), parsed));
    assert(parsed.name == prior_name);
}
