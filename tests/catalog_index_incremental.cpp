// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow.hpp"

#include <sqlite3.h>

#include <cassert>
#include <memory>
#include <string>
#include <system_error>

namespace {
using namespace cx;
using namespace cx::upstream_native;

struct TestDirectory {
    Path root;
    TestDirectory() : root(fs::temp_directory_path() / ("cx-incremental-index-" + nonce())) {
        const bool created = fs::create_directory(root);
        if (!created) cx::fail("test.directory", "temporary directory already exists");
    }
    ~TestDirectory() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

struct CloseDb {
    void operator()(sqlite3* db) const noexcept { if (db) sqlite3_close_v2(db); }
};
struct Finalize {
    void operator()(sqlite3_stmt* stmt) const noexcept { if (stmt) sqlite3_finalize(stmt); }
};
using Db = std::unique_ptr<sqlite3, CloseDb>;
using Statement = std::unique_ptr<sqlite3_stmt, Finalize>;

Db open_db(const Path& file, int flags) {
    sqlite3* raw = nullptr;
    const int rc = sqlite3_open_v2(u8(file).c_str(), &raw, flags, nullptr);
    Db db(raw);
    if (rc != SQLITE_OK) cx::fail("test.sqlite", "cannot open temporary database");
    return db;
}

void execute(sqlite3* db, const char* sql) {
    const int rc = sqlite3_exec(db, sql, nullptr, nullptr, nullptr);
    if (rc != SQLITE_OK) cx::fail("test.sqlite", sqlite3_errmsg(db));
}

sqlite3_int64 row_id(const Path& file, const char* id) {
    auto db = open_db(file, SQLITE_OPEN_READONLY);
    sqlite3_stmt* raw = nullptr;
    const int rc = sqlite3_prepare_v2(db.get(), "SELECT rowid FROM records WHERE id=?", -1, &raw, nullptr);
    Statement stmt(raw);
    if (rc != SQLITE_OK || sqlite3_bind_text(stmt.get(), 1, id, -1, SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_step(stmt.get()) != SQLITE_ROW)
        cx::fail("test.sqlite", "cannot read record rowid");
    return sqlite3_column_int64(stmt.get(), 0);
}

Json record(const char* id, const char* name, const char* version) {
    return Json{{"id", id}, {"provider", "fixture"}, {"registry", "local"},
                {"name", name}, {"version", version}, {"capability", "package"},
                {"package", {{"name", name}, {"version", version}}}};
}

Catalog fixture(const Path& root, const char* snapshot) {
    Catalog catalog;
    catalog.root = root;
    catalog.manifest = Json{{"snapshotId", snapshot}, {"source", {{"root", u8(root)}}}};
    catalog.coverage = Json{{"snapshot", snapshot}, {"status", "complete"}};
    return catalog;
}

void expect_failure(const string& code, const auto& action) {
    bool caught = false;
    try {
        action();
    } catch (const cx::internal::Failure& failure) {
        caught = true;
        assert(failure.code == code);
    }
    assert(caught);
}

void incremental_changes(const Path& root) {
    const Path database = root / "incremental.sqlite";
    Catalog first = fixture(root, "snapshot-1");
    first.records = Json::array({record("keep", "shared", "1"), record("change", "shared", "2"),
                                 record("remove", "old", "1")});
    const Json initial = index_catalog_incremental(first, database);
    assert(initial.at("ok") == true);
    assert(initial.at("initial") == true);
    assert(initial.at("added") == 3);
    assert(initial.at("snapshot_id") == "snapshot-1");
    const auto keep_rowid = row_id(database, "keep");
    const auto changed_rowid = row_id(database, "change");

    Catalog next = fixture(root, "snapshot-2");
    next.records = Json::array({record("new", "fresh", "1"), record("change", "shared", "3"),
                                record("keep", "shared", "1")});
    const Json result = index_catalog_incremental(next, database);
    assert(result.at("ok") == true);
    assert(result.at("initial") == false);
    assert(result.at("added") == 1);
    assert(result.at("changed") == 1);
    assert(result.at("removed") == 1);
    assert(result.at("unchanged") == 1);
    assert(result.at("record_count") == 3);
    assert(result.at("snapshot_id") == "snapshot-2");
    assert(row_id(database, "keep") == keep_rowid);
    assert(row_id(database, "change") == changed_rowid);

    Query query;
    query.id = "change";
    query.include_package = true;
    const Json changed = query_catalog_index(database, query);
    assert(changed.at("total") == 1);
    assert(changed.at("records").at(0).at("version") == "3");
    assert(changed.at("snapshot").at("id") == "snapshot-2");
    assert(changed.at("coverage").at("snapshot") == "snapshot-2");
    query.id = "remove";
    const Json removed = query_catalog_index(database, query);
    assert(removed.at("total") == 0);
    query.id = "new";
    const Json added = query_catalog_index(database, query);
    assert(added.at("total") == 1);

    const Json repeat = index_catalog_incremental(next, database);
    assert(repeat.at("added") == 0);
    assert(repeat.at("changed") == 0);
    assert(repeat.at("removed") == 0);
    assert(repeat.at("unchanged") == 3);

    Catalog empty = fixture(root, "snapshot-3");
    const Json cleared = index_catalog_incremental(empty, database);
    assert(cleared.at("removed") == 3);
    assert(cleared.at("record_count") == 0);
    const Json after = query_catalog_index(database, Query{});
    assert(after.at("total") == 0);
    assert(after.at("snapshot").at("id") == "snapshot-3");
}

void full_route_and_rejections(const Path& root) {
    const Path database = root / "full.sqlite";
    Catalog first = fixture(root, "full-1");
    first.records = Json::array({record("a", "first", "1")});
    const Json full = index_catalog(first, database);
    assert(full.at("record_count") == 1);
    Catalog invalid = first;
    invalid.records.push_back(record("a", "duplicate", "2"));
    expect_failure("catalog.index.duplicate_id", [&] { index_catalog_incremental(invalid, database); });
    invalid = first;
    invalid.manifest = Json{{"snapshotId", "one"}, {"snapshot", "two"}};
    expect_failure("catalog.index.invalid_snapshot", [&] { index_catalog_incremental(invalid, database); });
    const Json original = query_catalog_index(database, Query{});
    assert(original.at("total") == 1);
    assert(original.at("snapshot").at("id") == "full-1");

    {
        auto db = open_db(database, SQLITE_OPEN_READWRITE);
        execute(db.get(), "UPDATE metadata SET value='future-format' WHERE key='format'");
    }
    Catalog next = fixture(root, "full-2");
    expect_failure("catalog.index.unsupported_format", [&] { index_catalog_incremental(next, database); });
    {
        auto db = open_db(database, SQLITE_OPEN_READWRITE);
        execute(db.get(), "UPDATE metadata SET value='cx-local-catalog-index/1' WHERE key='format'");
    }
    const Json preserved = query_catalog_index(database, Query{});
    assert(preserved.at("total") == 1);
    assert(preserved.at("snapshot").at("id") == "full-1");

    const Path other = root / "unrelated.sqlite";
    {
        auto db = open_db(other, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
        execute(db.get(), "CREATE TABLE unrelated(value TEXT); INSERT INTO unrelated VALUES('preserved')");
    }
    expect_failure("catalog.index.invalid_schema", [&] { index_catalog_incremental(next, other); });
    {
        auto db = open_db(other, SQLITE_OPEN_READONLY);
        execute(db.get(), "SELECT value FROM unrelated");
    }
}

} // namespace

int main() {
    TestDirectory temp;
    incremental_changes(temp.root);
    full_route_and_rejections(temp.root);
    return 0;
}
