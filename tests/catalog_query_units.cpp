// SPDX-License-Identifier: Apache-2.0
#include "native_catalog.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using cx::Json;
using cx::upstream_native::Catalog;
using cx::upstream_native::Query;
using cx::upstream_native::query_catalog;

void require(bool condition, const std::string &message) {
    if (!condition) throw std::runtime_error(message);
}

Json make_record(const std::string &id, const std::string &provider,
                 const std::string &registry, const std::string &name,
                 const std::string &version, Json dependencies = Json::array()) {
    return Json{
        {"id", id},
        {"role", "library"},
        {"identity", {{"provider", provider}, {"registry", registry},
                       {"name", name}, {"version", version},
                       {"revision", nullptr}, {"variant", nullptr}}},
        {"package", {{"name", name}, {"version", version},
                      {"description", "test package " + id},
                      {"dependencies", std::move(dependencies)}}}};
}

Catalog make_catalog(const std::string &root, const std::string &snapshot_id,
                     Json records, Json coverage) {
    Catalog catalog;
    catalog.root = cx::path(root);
    catalog.manifest = {
        {"snapshotId", snapshot_id},
        {"sources", Json::array({Json{
            {"id", "source-" + snapshot_id},
            {"provider", "provider-a"},
            {"registry", "registry-a"},
            {"snapshot", {{"revision", "rev-" + snapshot_id}}},
            {"coverage", {{"state", "observed"}}}}})}};
    catalog.records = std::move(records);
    catalog.coverage = std::move(coverage);
    return catalog;
}

const Json &record_at(const Json &result, std::size_t index) {
    return result.at("records").at(index);
}

void test_source_qualified_identity_and_ordering() {
    Catalog catalog = make_catalog(
        "catalog-root", "snap-one",
        Json::array({
            make_record("zeta", "provider-b", "registry-a", "alpha", "1.0"),
            make_record("alpha-v2", "provider-a", "registry-a", "alpha", "2.0"),
            make_record("alpha-v1", "provider-a", "registry-a", "alpha", "1.0"),
            make_record("other-registry", "provider-a", "registry-b", "alpha", "1.0")}),
        {{"state", "complete"}, {"records", 4}});

    Query query;
    query.name = "alpha";
    query.provider = "provider-a";
    query.registry = "registry-a";
    Json result = query_catalog({catalog}, query);
    require(result.at("total") == 2, "provider and registry must qualify identity matches");
    require(record_at(result, 0).at("id") == "alpha-v1", "records must sort by identity version");
    require(record_at(result, 1).at("id") == "alpha-v2", "version ordering must be stable");
    require(result.at("completeness") == "complete_for_loaded_catalogs",
            "unlimited results must report loaded-catalog completeness");
}

void test_limit_and_include_package() {
    Catalog catalog = make_catalog(
        "catalog-root", "snap-two",
        Json::array({make_record("c", "p", "r", "pkg", "3"),
                     make_record("a", "p", "r", "pkg", "1"),
                     make_record("b", "p", "r", "pkg", "2")}),
        {{"state", "partial"}});

    Query query;
    query.name = "pkg";
    query.limit = 2;
    Json result = query_catalog({catalog}, query);
    require(result.at("total") == 3 && result.at("returned") == 2,
            "limit must preserve the total match count and cap returned records");
    require(result.at("truncated") == true && result.at("completeness") == "limited",
            "limited results must be marked truncated");
    require(record_at(result, 0).at("id") == "a" && record_at(result, 1).at("id") == "b",
            "limited records must be selected after deterministic sorting");
    require(!record_at(result, 0).contains("package"),
            "search must omit package data by default");

    query.operation = "show";
    query.id = "a";
    query.include_package = true;
    result = query_catalog({catalog}, query);
    require(result.at("returned") == 1 && record_at(result, 0).contains("package"),
            "show with include_package must return the matching package payload");
    require(record_at(result, 0).at("package").at("name") == "pkg",
            "included package must retain its original fields");
}

void test_versions_dependencies_and_no_match() {
    Catalog catalog = make_catalog(
        "catalog-root", "snap-three",
        Json::array({make_record("rec-2", "p", "r", "lib", "2",
                                 Json::array({Json{{"name", "dep"}, {"constraint", ">=1"}}})),
                     make_record("rec-1", "p", "r", "lib", "1",
                                 Json::array({Json{{"name", "base"}}}))}),
        {{"state", "complete"}});

    Query query;
    query.operation = "versions";
    query.name = "lib";
    Json result = query_catalog({catalog}, query);
    require(result.at("returned") == 2, "versions must return matching record versions");
    require(record_at(result, 0).at("identity").at("version") == "1" &&
                record_at(result, 1).at("identity").at("version") == "2",
            "versions must follow deterministic record ordering");
    require(!record_at(result, 0).contains("package"), "versions output must be a summary");

    query.operation = "dependencies";
    query.version = "2";
    result = query_catalog({catalog}, query);
    require(result.at("returned") == 1, "dependency query must honor exact version selection");
    require(record_at(result, 0).at("recordId") == "rec-2" &&
                record_at(result, 0).at("dependencies").size() == 1,
            "dependencies output must identify the record and expose its dependencies");
    require(record_at(result, 0).at("consumptionAllowed") == false &&
                result.at("consumptionAllowed") == false,
            "dependency observations must not authorize consumption");

    query.name = "missing";
    query.version.clear();
    result = query_catalog({catalog}, query);
    require(result.at("total") == 0 && result.at("returned") == 0 &&
                result.at("records").empty() && result.at("truncated") == false,
            "a no-match query must succeed with an empty complete result");
}

void test_source_snapshot_coverage_and_unsupported_operation() {
    Catalog first = make_catalog("root-one", "snapshot-one", Json::array(),
                                 {{"state", "partial"}, {"reason", "filtered"}});
    Catalog second = make_catalog("root-two", "snapshot-two", Json::array(),
                                  {{"state", "complete"}});
    Query query;
    Json result = query_catalog({first, second}, query);
    require(result.at("sources").size() == 2, "source context must include every loaded catalog");
    require(result.at("sources").at(0).at("snapshotId") == "snapshot-one" &&
                result.at("sources").at(1).at("snapshotId") == "snapshot-two",
            "source context must report each catalog snapshot id");
    require(result.at("sources").at(0).at("coverage").at("reason") == "filtered",
            "source context must preserve catalog coverage details");
    require(result.at("sources").at(0).at("snapshots").at(0).at("id") == "source-snapshot-one" &&
                result.at("sources").at(0).at("snapshots").at(0).at("snapshot").at("revision") ==
                    "rev-snapshot-one" &&
                result.at("sources").at(0).at("snapshots").at(0).at("coverage").at("state") ==
                    "observed",
            "source context must include manifest source snapshot and coverage fields");

    query.operation = "publish";
    try {
        (void)query_catalog({first}, query);
        throw std::runtime_error("unsupported operation should throw internal::Failure");
    } catch (const cx::internal::Failure &failure) {
        require(failure.code == "unknown_operation", "unsupported operation must use unknown_operation code");
    }
}
} // namespace

int main() {
    try {
        test_source_qualified_identity_and_ordering();
        test_limit_and_include_package();
        test_versions_dependencies_and_no_match();
        test_source_snapshot_coverage_and_unsupported_operation();
    } catch (const std::exception &error) {
        std::cerr << "catalog_query_units: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
