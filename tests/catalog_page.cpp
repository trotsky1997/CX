// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_page.hpp"

#include <cassert>
#include <exception>
#include <optional>
#include <string>
#include <vector>

namespace {
using namespace cx::upstream_native;
using cx::Json;

Json record(const std::string& provider, const std::string& registry,
            const std::string& name, const std::string& id) {
    Json value = Json::object();
    value["id"] = id;
    value["role"] = "package";
    value["identity"] = Json::object();
    value["identity"]["provider"] = provider;
    value["identity"]["registry"] = registry;
    value["identity"]["name"] = name;
    value["identity"]["version"] = "1";
    value["package"] = Json::object();
    value["package"]["name"] = name;
    value["package"]["version"] = "1";
    value["package"]["dependencies"] = Json::array();
    return value;
}

Catalog catalog(const std::string& snapshot) {
    Catalog result;
    result.manifest = Json::object();
    result.manifest["snapshotId"] = snapshot;
    result.manifest["sources"] = Json::array();
    result.records = Json::array();
    return result;
}

CatalogPageCursor cursor_from(const Json& value) {
    CatalogPageCursor result;
    result.provider = value.at("provider").get<std::string>();
    result.registry = value.at("registry").get<std::string>();
    result.native_id = value.at("nativeId").get<std::string>();
    result.catalog_index = value.at("catalogIndex").get<std::size_t>();
    result.record_index = value.at("recordIndex").get<std::size_t>();
    result.snapshot_identity = value.at("snapshotIdentity").get<std::string>();
    result.query_identity = value.at("queryIdentity").get<std::string>();
    return result;
}

template<class F>
void expect_failure(F action) {
    bool failed = false;
    try {
        action();
    } catch (const std::exception&) {
        failed = true;
    }
    assert(failed);
}
} // namespace

int main() {
    using namespace cx::upstream_native;
    Catalog first = catalog("snapshot-a");
    Catalog second = catalog("snapshot-b");
    first.records.push_back(record("p", "r", "same", "id"));
    first.records.push_back(record("p", "r", "alpha", "a"));
    first.records.push_back(record("p", "r", "same", "id"));
    second.records.push_back(record("p", "r", "same", "id"));
    second.records.push_back(record("q", "r", "same", "id"));
    std::vector<Catalog> catalogs{first, second};

    Query query;
    query.limit = 2;
    const Json first_page = query_catalog_page(catalogs, query);
    assert(first_page.at("total") == 5);
    assert(first_page.at("returned") == 2);
    assert(!first_page.at("records")[0].contains("package"));
    assert(first_page.at("records")[0].at("id") == "a");
    const auto cursor = cursor_from(first_page.at("nextCursor"));
    const Json second_page = query_catalog_page(catalogs, query, cursor);
    assert(second_page.at("returned") == 2);
    const auto cursor2 = cursor_from(second_page.at("nextCursor"));
    assert(cursor2.catalog_index == 1);
    const Json third_page = query_catalog_page(catalogs, query, cursor2);
    assert(third_page.at("returned") == 1);
    assert(third_page.at("nextCursor").is_null());
    assert(third_page.at("records")[0].at("identity").at("provider") == "q");

    auto changed = catalogs;
    changed[1].manifest["snapshotId"] = "snapshot-c";
    expect_failure([&] { query_catalog_page(changed, query, cursor); });
    Query changed_query = query;
    changed_query.name = "same";
    expect_failure([&] { query_catalog_page(catalogs, changed_query, cursor); });
    auto invalid = cursor;
    invalid.native_id = "missing";
    expect_failure([&] { query_catalog_page(catalogs, query, invalid); });

    Query filtered;
    filtered.limit = 10;
    filtered.name = "same";
    filtered.provider = "p";
    filtered.text = "SAME";
    filtered.include_package = true;
    const Json matches = query_catalog_page(catalogs, filtered);
    assert(matches.at("total") == 3);
    assert(matches.at("records")[0].contains("package"));
    filtered.id = "absent";
    const Json missing = query_catalog_page(catalogs, filtered);
    assert(missing.at("total") == 0);
    assert(missing.at("records").empty());
    assert(missing.at("nextCursor").is_null());

    filtered.id.clear();
    filtered.operation = "versions";
    const Json versions = query_catalog_page(catalogs, filtered);
    assert(versions.at("records")[0].contains("recordId"));
    assert(!versions.at("records")[0].contains("package"));
    filtered.operation = "dependencies";
    const Json dependencies = query_catalog_page(catalogs, filtered);
    assert(dependencies.at("records")[0].at("dependencies").is_array());
    assert(dependencies.at("records")[0].at("consumptionAllowed") == false);

    Query limits;
    limits.limit = 0;
    expect_failure([&] { query_catalog_page(catalogs, limits); });
    limits.limit = catalog_page_max_limit + 1;
    expect_failure([&] { query_catalog_page(catalogs, limits); });
    limits.limit = catalog_page_max_limit;
    assert(query_catalog_page(catalogs, limits).at("returned") == 5);
    limits.operation = "unknown";
    expect_failure([&] { query_catalog_page(catalogs, limits); });
    return 0;
}
