// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_union_delta.hpp"
#include <cassert>
using namespace cx;
using namespace cx::upstream_native;
namespace {
Json row(const char* id, int value = 1) {
    return {{"id", id}, {"identity", {{"provider", "p"}, {"registry", "Registry"}}}, {"value", value}};
}
CollectionResult source(const char* registry, bool complete, Json records, Json issues = Json::array()) {
    return {std::move(records), {{"provider", "p"}, {"registry", registry}, {"scope", "explicit-scope"},
                                {"snapshot", "caller-snapshot"}, {"complete", complete}}, std::move(issues)};
}
Json conda_row(const char* id, const char* registry, const char* filename) {
    return {{"format", "cx-upstream-record/1"}, {"id", id},
            {"identity", {{"provider", "conda"}, {"registry", registry},
                          {"revision", {{"subdir", "linux-64"}, {"filename", filename}}}}}};
}
CollectionResult conda_source(const char* registry, Json records, Json removed = Json::array()) {
    return {std::move(records), {{"provider", "conda"}, {"registry", registry}, {"scope", "linux-64"},
                                {"complete", false}, {"removed", std::move(removed)}}, Json::array()};
}
}
int main() {
    const auto before = source("Registry", true, Json::array({row("alpha"), row("beta")}));
    const auto partial = source("Registry", false, Json::array({row("alpha")}));
    auto delta = catalog_union_delta(std::vector<CollectionResult>{before}, std::vector<CollectionResult>{partial});
    assert(delta.at("withdrawn").empty() && delta.at("unchanged").size() == 1);
    const auto complete = source("Registry", true, Json::array({row("alpha")}));
    delta = catalog_union_delta(std::vector<CollectionResult>{before}, std::vector<CollectionResult>{complete});
    assert(delta.at("withdrawn").size() == 1);
    const auto different_registry = source("registry", true, Json::array({row("alpha")}));
    delta = catalog_union_delta(std::vector<CollectionResult>{before}, std::vector<CollectionResult>{different_registry});
    assert(delta.at("groups").size() == 2 && delta.at("withdrawn").empty());
    const auto issue = source("Registry", true, Json::array({row("alpha")}), Json::array({{{"code", "incomplete-input"}}}));
    delta = catalog_union_delta(std::vector<CollectionResult>{before}, std::vector<CollectionResult>{issue});
    assert(delta.at("withdrawn").empty() && !delta.at("issues").empty());
    const auto conflicting = source("Registry", true, Json::array({row("alpha", 2)}));
    delta = catalog_union_delta(std::vector<CollectionResult>{before}, std::vector<CollectionResult>{complete, conflicting});
    assert(delta.at("withdrawn").empty() && !delta.at("errors").empty());
    assert(canonical_scope_key("p", "Registry", "Scope") != canonical_scope_key("p", "registry", "scope"));

    const auto old_a = conda_source("RegistryA", Json::array({
        conda_row("a-removed", "RegistryA", "pkg-1-0.tar.bz2"),
        conda_row("a-unobserved", "RegistryA", "pkg-2-0.conda")}));
    const auto old_b = conda_source("RegistryB", Json::array({
        conda_row("b-unobserved", "RegistryB", "pkg-1-0.tar.bz2")}));
    const auto new_a = conda_source("RegistryA", Json::array(), Json::array({{{"subdir", "linux-64"}, {"filename", "pkg-1-0.tar.bz2"}}}));
    const auto new_b = conda_source("RegistryB", Json::array());
    delta = catalog_union_delta(std::vector<CollectionResult>{old_a, old_b},
                                std::vector<CollectionResult>{new_a, new_b});
    assert(delta.at("groups").size() == 2);
    assert(delta.at("removed") == Json::array({"a-removed"}));
    assert(delta.at("withdrawn").empty());
    assert(delta.at("coverage").at("counts").at("removed") == 1);
    for (const Json& group : delta.at("groups")) {
        if (group.at("coverage").at("registry") == "RegistryA") {
            assert(group.at("removed") == Json::array({"a-removed"}));
            assert(group.at("retained") == Json::array({"a-unobserved"}));
            assert(group.at("coverage").at("current").at("removed") == Json::array({{{"subdir", "linux-64"}, {"filename", "pkg-1-0.tar.bz2"}}}));
        } else {
            assert(group.at("removed").empty());
            assert(group.at("retained") == Json::array({"b-unobserved"}));
        }
    }
}
