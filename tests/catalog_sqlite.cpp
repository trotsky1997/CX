// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow.hpp"

#include <sqlite3.h>

#include <cassert>
#include <filesystem>
#include <string>

namespace {
using namespace cx;
using namespace cx::upstream_native;

struct TestDirectory {
    Path path;
    TestDirectory() : path(fs::temp_directory_path() / ("cx-catalog-sqlite-" + nonce())) {
        fs::create_directories(path);
    }
    ~TestDirectory() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void expect_failure(const string& expected_code, const auto& action) {
    bool caught = false;
    try {
        action();
    } catch (const cx::internal::Failure& failure) {
        caught = true;
        assert(failure.code == expected_code);
    }
    assert(caught);
}

void set_index_format(const Path& database, const char* format) {
    sqlite3* db = nullptr;
    assert(sqlite3_open_v2(u8(database).c_str(), &db, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK);
    char* error = nullptr;
    const string sql = "UPDATE metadata SET value='" + string(format) + "' WHERE key='format'";
    const int rc = sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &error);
    if (error) sqlite3_free(error);
    assert(rc == SQLITE_OK);
    assert(sqlite3_close(db) == SQLITE_OK);
}

Json make_record(const string& id, const string& provider, const string& registry,
                 const string& version) {
    return Json{{"id", id}, {"provider", provider}, {"registry", registry},
                {"name", "shared-name"}, {"version", version},
                {"identity", {{"provider", provider}, {"registry", registry},
                              {"name", "shared-name"}, {"version", version}}},
                {"package", {{"name", "shared-name"}, {"version", version}}}};
}
} // namespace

int main() {
    TestDirectory temp;
    const Path database = temp.path / "catalog.sqlite";

    Catalog catalog;
    catalog.root = temp.path / "offline-source";
    catalog.manifest = Json{{"snapshotId", "snapshot-42"},
                            {"source", {{"root", u8(catalog.root)}}},
                            {"sources", Json::array({
                                Json{{"id", "source-a"}, {"provider", "alpha"},
                                     {"registry", "https://alpha.invalid"},
                                     {"snapshot", {{"id", "snap-a"}}},
                                     {"coverage", {{"offline", true}}}}})}};
    catalog.coverage = Json{{"offline", true}, {"status", "complete"}};
    catalog.records = Json::array({
        make_record("alpha-one", "alpha", "https://alpha.invalid", "1.0"),
        make_record("beta-one", "beta", "https://beta.invalid", "1.0"),
        make_record("alpha-two", "alpha", "https://alpha.invalid", "2.0")});

    const Json indexed = index_catalog(catalog, database);
    assert(indexed.at("ok").get<bool>());
    assert(indexed.at("record_count").get<std::size_t>() == 3);

    Query exact;
    exact.operation = "search";
    exact.provider = "alpha";
    exact.registry = "https://alpha.invalid";
    exact.name = "shared-name";
    exact.version = "2.0";
    exact.include_package = true;
    const Json exact_result = query_catalog_index(database, exact);
    assert(exact_result.at("total").get<std::size_t>() == 1);
    assert(exact_result.at("records").size() == 1);
    assert(exact_result.at("records").at(0).at("id") == "alpha-two");
    assert(exact_result.at("records").at(0).contains("package"));

    Query duplicate_names;
    duplicate_names.name = "shared-name";
    const Json duplicate_result = query_catalog_index(database, duplicate_names);
    assert(duplicate_result.at("total").get<std::size_t>() == 3);
    assert(duplicate_result.at("records").size() == 3);

    Query limited;
    limited.name = "shared-name";
    limited.limit = 2;
    const Json limited_result = query_catalog_index(database, limited);
    assert(limited_result.at("records").size() == 2);
    assert(limited_result.at("returned").get<std::size_t>() == 2);
    assert(limited_result.at("total").get<std::size_t>() == 3);
    assert(limited_result.at("truncated").get<bool>());

    const Json& sources = exact_result.at("sources");
    assert(sources.size() == 1);
    assert(sources.at(0).at("root") == u8(catalog.root));
    assert(sources.at(0).at("snapshotId") == "snapshot-42");
    assert(sources.at(0).at("snapshots").at(0).at("id") == "source-a");
    assert(sources.at(0).at("snapshots").at(0).at("snapshot").at("id") == "snap-a");
    assert(sources.at(0).at("snapshots").at(0).at("coverage").at("offline").get<bool>());

    const Path missing = temp.path / "missing.sqlite";
    expect_failure("catalog.index.missing", [&] { query_catalog_index(missing, Query{}); });

    set_index_format(database, "unsupported-test-format");
    expect_failure("catalog.index.unsupported_format",
                   [&] { query_catalog_index(database, Query{}); });

    // Query connections must be released when returning and when throwing.
    assert(fs::remove(database));
    return 0;
}
