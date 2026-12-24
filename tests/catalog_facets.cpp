// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_facets.hpp"

#include <cassert>
#include <string>
#include <vector>

namespace {
using namespace cx::upstream_native;

Json record(const std::string& id, const std::string& provider,
            const std::string& registry, const std::string& name,
            const std::string& version) {
    Json identity{{"provider", provider}, {"registry", registry},
                  {"name", name}, {"version", version}};
    return Json{{"id", id}, {"identity", identity}, {"package", identity}};
}

Catalog catalog(Json records) {
    Catalog result;
    result.records = std::move(records);
    return result;
}

void mixed_sources() {
    Json a = record("a", "vcpkg", "central", "Native_Name", "1");
    a["availability"] = "available";
    a["material"] = "metadata";
    Json b = record("b", "vcpkg", "central", "Native_Name", "2");
    b["availability"] = "available";
    b["material"] = "metadata";
    Json c = record("c", "conan", "central", "Native_Name", "1");
    Json d = record("d", "vcpkg", "other", "Native_Name", "1");
    std::vector<Catalog> sources{catalog(Json::array({a, c})), catalog(Json::array({b, d}))};
    Query q;
    q.limit = 20;
    const Json report = catalog_facets(sources, q);
    assert(report.at("matchedRecords") == 4);
    assert(report.at("total") == 3);
    assert(report.at("consumptionAllowed") == false);
    bool found = false;
    for (const auto& facet : report.at("facets")) {
        const auto& identity = facet.at("identity");
        if (identity.at("provider").at("value") == "vcpkg" &&
            identity.at("registry").at("value") == "central") {
            found = true;
            assert(identity.at("name").at("value") == "Native_Name");
            assert(facet.at("versionCount") == 2);
            assert(facet.at("classifications").size() == 1);
            assert(facet.at("classifications").at(0).at("recordCount") == 2);
        }
    }
    assert(found);
    std::swap(sources[0], sources[1]);
    assert(catalog_facets(sources, q) == report);
    q.provider = "vcpkg";
    q.registry = "central";
    q.name = "Native_Name";
    q.version = "2";
    const Json filtered = catalog_facets(sources, q);
    assert(filtered.at("matchedRecords") == 1);
    assert(filtered.at("facets").at(0).at("versionCount") == 1);
}

void missing_metadata() {
    Json a = record("a", "p", "r", "pkg", "1");
    Json b = record("b", "p", "r", "pkg", "2");
    Json c = record("c", "p", "r", "pkg", "3");
    Json d = record("d", "p", "r", "pkg", "4");
    b["identity"]["variant"] = nullptr;
    c["identity"]["variant"] = "";
    d["identity"]["variant"] = Json{{"arch", "arm64"}};
    d["identity"]["platform"] = "linux";
    a["identity"].erase("version");
    a.erase("package");
    const Json report = catalog_facets({catalog(Json::array({a, b, c, d}))}, Query{});
    assert(report.at("total") == 4);
    bool missing = false;
    bool null_variant = false;
    bool empty = false;
    bool explicit_variant = false;
    for (const auto& facet : report.at("facets")) {
        const auto& identity = facet.at("identity");
        const auto& state = identity.at("variant").at("state");
        if (state == "missing") {
            missing = true;
            assert(facet.at("versionCount") == 0);
            assert(facet.at("unknownVersionRecords") == 1);
            assert(facet.at("classifications").at(0).at("availability").at("state") == "missing");
        } else if (state == "null") null_variant = true;
        else if (state == "empty") empty = true;
        else if (state == "known") {
            explicit_variant = true;
            assert(identity.at("platform").at("value") == "linux");
        }
    }
    assert(missing && null_variant && empty && explicit_variant);
}

void group_limit() {
    const Catalog source = catalog(Json::array({record("a", "p", "r", "a", "1"),
                                                record("b", "p", "r", "a", "2"),
                                                record("c", "p", "r", "b", "1")}));
    Query q;
    q.limit = 1;
    const Json report = catalog_facets({source}, q);
    assert(report.at("matchedRecords") == 3);
    assert(report.at("total") == 2);
    assert(report.at("returned") == 1);
    assert(report.at("truncated") == true);
    q.limit = 0;
    assert(catalog_facets({source}, q).at("facets").empty());
}

} // namespace

int main() {
    mixed_sources();
    missing_metadata();
    group_limit();
}
