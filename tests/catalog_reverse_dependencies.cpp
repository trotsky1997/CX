// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_reverse_dependencies.hpp"
#include <cassert>

using cx::Json;
using cx::upstream_native::ReverseDependencyQuery;
using cx::upstream_native::query_catalog_reverse_dependencies;

namespace {
Json record(const char *id, const char *name, const char *version,
            const char *provider = "local", const char *registry = "test") {
    return {{"id", id}, {"identity", {{"name", name}, {"version", version},
                                        {"provider", provider}, {"registry", registry}}}};
}

Json fixture() {
    return {{"records", Json::array({record("lib", "lib", "1"),
                                     record("app-a", "app-a", "1"),
                                     record("app-b", "app-b", "2"),
                                     record("tool", "tool", "3", "other", "mirror")})},
            {"edges", Json::array({{{"from", "app-a"}, {"to", "lib"}},
                                   {{"from", "app-b"}, {"to", "lib"}},
                                   {{"from", "tool"}, {"to", "app-a"}},
                                   {{"from", "lib"}, {"to", "tool"}}})}};
}
}

int main() {
    const auto catalog = fixture();
    ReverseDependencyQuery direct;
    direct.upstream = "lib";
    auto found = query_catalog_reverse_dependencies(catalog, direct);
    assert(found.at("total") == 2);
    assert(found.at("records").size() == 2);
    assert(found.at("records").at(0).at("id") == "app-a");
    assert(found.at("records").at(1).at("id") == "app-b");

    direct.package = "app-b";
    direct.version = "2";
    found = query_catalog_reverse_dependencies(catalog, direct);
    assert(found.at("total") == 1);
    assert(found.at("records").at(0).at("id") == "app-b");

    ReverseDependencyQuery transitive;
    transitive.upstream = "lib";
    transitive.transitive = true;
    found = query_catalog_reverse_dependencies(catalog, transitive);
    assert(found.at("total") == 3);
    assert(found.at("records").at(2).at("id") == "tool");
    assert(found.at("records").at(2).at("depth") == 2);

    transitive.offset = 1;
    transitive.limit = 1;
    found = query_catalog_reverse_dependencies(catalog, transitive);
    assert(found.at("records").size() == 1);
    assert(found.at("records").at(0).at("id") == "app-b");
    assert(found.at("total") == 3);

    transitive.provider = "other";
    transitive.registry = "mirror";
    found = query_catalog_reverse_dependencies(catalog, transitive);
    assert(found.at("total") == 1);
    assert(found.at("records").at(0).at("id") == "tool");
}
