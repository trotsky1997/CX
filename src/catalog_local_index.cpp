// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow.hpp"
#include "catalog_index_identity.hpp"

#include <sqlite3.h>

#include <array>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string_view>
#include <utility>

namespace cx::upstream_native {
namespace {

constexpr const char* format = "cx-local-catalog-index/1";
using string_view = std::string_view;

struct CloseDb {
    void operator()(sqlite3* db) const noexcept {
        if (db) sqlite3_close_v2(db);
    }
};
struct Finalize {
    void operator()(sqlite3_stmt* stmt) const noexcept {
        if (stmt) sqlite3_finalize(stmt);
    }
};
using Db = std::unique_ptr<sqlite3, CloseDb>;
using Statement = std::unique_ptr<sqlite3_stmt, Finalize>;

[[noreturn]] void sql_failure(sqlite3* db, int rc, const string& action) {
    const int primary = rc & 0xff;
    const char* code = primary == SQLITE_NOTADB || primary == SQLITE_CORRUPT
                           ? "catalog.index.invalid_database" : "catalog.index.sqlite_error";
    cx::fail(code, action + ": " + (db ? sqlite3_errmsg(db) : sqlite3_errstr(rc)));
}

void execute(sqlite3* db, const char* sql) {
    const int rc = sqlite3_exec(db, sql, nullptr, nullptr, nullptr);
    if (rc != SQLITE_OK) sql_failure(db, rc, "SQLite execution failed");
}

Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    const int rc = sqlite3_prepare_v2(db, sql, -1, &raw, nullptr);
    Statement stmt(raw);
    if (rc != SQLITE_OK) sql_failure(db, rc, "SQLite preparation failed");
    return stmt;
}

int step(sqlite3* db, sqlite3_stmt* stmt) {
    const int rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW && rc != SQLITE_DONE) sql_failure(db, rc, "SQLite step failed");
    return rc;
}

void bind_text(sqlite3* db, sqlite3_stmt* stmt, int index, string_view value) {
    if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        cx::fail("catalog.index.too_large", "SQLite text exceeds supported size");
    const int rc = sqlite3_bind_text(stmt, index, value.empty() ? "" : value.data(),
                                     static_cast<int>(value.size()), SQLITE_TRANSIENT);
    if (rc != SQLITE_OK) sql_failure(db, rc, "SQLite binding failed");
}

void reset(sqlite3* db, sqlite3_stmt* stmt) {
    int rc = sqlite3_reset(stmt);
    if (rc != SQLITE_OK) sql_failure(db, rc, "SQLite reset failed");
    rc = sqlite3_clear_bindings(stmt);
    if (rc != SQLITE_OK) sql_failure(db, rc, "SQLite clear bindings failed");
}

string column_text(sqlite3_stmt* stmt, int column) {
    if (sqlite3_column_type(stmt, column) != SQLITE_TEXT)
        cx::fail("catalog.index.invalid_record", "expected SQLite TEXT column");
    const auto* text = sqlite3_column_text(stmt, column);
    const int bytes = sqlite3_column_bytes(stmt, column);
    if (!text) cx::fail("catalog.index.sqlite_error", "SQLite text conversion failed");
    return string(reinterpret_cast<const char*>(text), static_cast<std::size_t>(bytes));
}

class Transaction {
    sqlite3* db_;
    bool active_ = true;
public:
    explicit Transaction(sqlite3* db) : db_(db) { execute(db_, "BEGIN IMMEDIATE"); }
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    ~Transaction() {
        if (active_) sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
    }
    void commit() {
        execute(db_, "COMMIT");
        active_ = false;
    }
};

Db open_database(const Path& database, bool& existed) {
    if (database.empty()) cx::fail("catalog.index.invalid_path", "database path is empty");
    const string filename = u8(database);
    if (filename.find('\0') != string::npos)
        cx::fail("catalog.index.invalid_path", "database path contains NUL");
    std::error_code ec;
    const auto status = fs::symlink_status(database, ec);
    if (ec && ec != std::errc::no_such_file_or_directory)
        cx::fail("catalog.index.invalid_path", "cannot inspect database path: " + filename);
    existed = fs::exists(status);
    if (existed && !fs::is_regular_file(status))
        cx::fail("catalog.index.invalid_path", "database must be an ordinary file");
    sqlite3* raw = nullptr;
    const int flags = SQLITE_OPEN_READWRITE | (existed ? 0 : SQLITE_OPEN_CREATE);
    const int rc = sqlite3_open_v2(filename.c_str(), &raw, flags, nullptr);
    Db db(raw);
    if (rc != SQLITE_OK || !db) sql_failure(db.get(), rc, "opening catalog index failed");
    if (sqlite3_db_readonly(db.get(), "main") != 0)
        cx::fail("catalog.index.open_failed", "catalog index is not writable");
    return db;
}

string snapshot_id(const Json& manifest) {
    if (!manifest.is_object()) cx::fail("catalog.index.invalid_snapshot", "manifest must be an object");
    string id;
    for (const char* key : {"snapshotId", "snapshot_id", "snapshot"}) {
        if (!manifest.contains(key)) continue;
        const Json& value = manifest.at(key);
        const Json* candidate = &value;
        if (value.is_object() && value.contains("id")) candidate = &value.at("id");
        if (!candidate->is_string())
            cx::fail("catalog.index.invalid_snapshot", "snapshot identifier must be a string");
        const string current = candidate->get<string>();
        if (current.find_first_not_of(" \t\r\n\f\v") == string::npos || current.find('\0') != string::npos)
            cx::fail("catalog.index.invalid_snapshot", "snapshot identifier must be nonempty");
        if (!id.empty() && id != current)
            cx::fail("catalog.index.invalid_snapshot", "conflicting snapshot identifiers");
        id = current;
    }
    if (id.empty()) cx::fail("catalog.index.invalid_snapshot", "manifest requires a snapshot identifier");
    return id;
}

string field(const Json& record, const char* key) {
    if (!record.contains(key) || record.at(key).is_null()) return {};
    if (!record.at(key).is_string())
        cx::fail("catalog.index.invalid_record", string("record field must be a string: ") + key);
    return record.at(key).get<string>();
}

using Row = std::array<string, 7>;
using Rows = std::map<string, Row>;

Rows normalize(const Catalog& catalog) {
    const Bounds bounds;
    if (!catalog.records.is_array() || catalog.records.size() > bounds.max_records)
        cx::fail("catalog.index.invalid_record", "records must be a bounded array");
    Rows rows;
    std::size_t bytes = 0;
    for (const Json& record : catalog.records) {
        if (!record.is_object()) cx::fail("catalog.index.invalid_record", "record must be an object");
        const auto id_fields = catalog_index_identity(record);
        Row row{field(record, "id"), id_fields[0], id_fields[1],
                id_fields[2], id_fields[3], field(record, "capability"), record.dump()};
        if (row[0].find_first_not_of(" \t\r\n\f\v") == string::npos || row[0].find('\0') != string::npos)
            cx::fail("catalog.index.invalid_record", "record requires a nonempty stable id");
        if (row[6].size() > bounds.max_shard_bytes || row[6].size() > bounds.max_expanded_bytes - bytes)
            cx::fail("catalog.index.too_large", "catalog records exceed size bounds");
        bytes += row[6].size();
        const string id = row[0];
        if (!rows.emplace(id, std::move(row)).second)
            cx::fail("catalog.index.duplicate_id", "duplicate catalog id: " + id);
    }
    return rows;
}

void create_schema(sqlite3* db) {
    execute(db, "CREATE TABLE metadata(key TEXT NOT NULL PRIMARY KEY, value TEXT NOT NULL);"
                "CREATE TABLE records(id TEXT NOT NULL PRIMARY KEY, provider TEXT NOT NULL,"
                "registry TEXT NOT NULL, name TEXT NOT NULL, version TEXT NOT NULL,"
                "capability TEXT NOT NULL, record TEXT NOT NULL);");
}

void verify_schema(sqlite3* db) {
    const auto check = [&](const char* sql, const std::set<string>& required) {
        auto stmt = prepare(db, sql);
        std::set<string> found;
        bool primary = false;
        while (step(db, stmt.get()) == SQLITE_ROW) {
            const string name = column_text(stmt.get(), 1);
            const string type = column_text(stmt.get(), 2);
            if (required.contains(name)) {
                if (type != "TEXT") cx::fail("catalog.index.invalid_schema", "required column must be TEXT");
                found.insert(name);
                if ((name == "id" || name == "key") && sqlite3_column_int(stmt.get(), 5) == 1)
                    primary = true;
            }
        }
        if (found != required || !primary)
            cx::fail("catalog.index.invalid_schema", "missing required columns or primary key");
    };
    auto objects = prepare(db, "SELECT type, name FROM sqlite_master WHERE name IN ('metadata','records') OR (type='trigger' AND tbl_name IN ('metadata','records'))");
    std::set<string> tables;
    while (step(db, objects.get()) == SQLITE_ROW) {
        if (column_text(objects.get(), 0) != "table")
            cx::fail("catalog.index.invalid_schema", "unexpected index schema object");
        tables.insert(column_text(objects.get(), 1));
    }
    if (tables != std::set<string>{"metadata", "records"})
        cx::fail("catalog.index.invalid_schema", "required index tables are missing");
    check("PRAGMA table_info(metadata)", {"key", "value"});
    check("PRAGMA table_info(records)", {"id", "provider", "registry", "name", "version", "capability", "record"});
}

bool check_metadata(sqlite3* db) {
    auto stmt = prepare(db, "SELECT key,value FROM metadata");
    std::map<string, string> meta;
    while (step(db, stmt.get()) == SQLITE_ROW) {
        if (meta.size() >= 1024 || !meta.emplace(column_text(stmt.get(), 0), column_text(stmt.get(), 1)).second)
            cx::fail("catalog.index.invalid_metadata", "invalid index metadata");
    }
    if (!meta.contains("format") || meta.at("format") != format)
        cx::fail("catalog.index.unsupported_format", "unsupported catalog index format");
    if (!meta.contains("snapshot") || !meta.contains("manifest") || !meta.contains("coverage"))
        cx::fail("catalog.index.invalid_metadata", "required index metadata is missing");
    const Json snapshot = Json::parse(meta.at("snapshot"), nullptr, false);
    const Json manifest = Json::parse(meta.at("manifest"), nullptr, false);
    const Json coverage = Json::parse(meta.at("coverage"), nullptr, false);
    if (!snapshot.is_object() || !manifest.is_object() || !coverage.is_object() ||
        !snapshot.contains("id") || !snapshot.at("id").is_string() ||
        snapshot.at("id").get<string>() != snapshot_id(manifest))
        cx::fail("catalog.index.invalid_metadata", "inconsistent index snapshot metadata");
    if (!meta.contains("identityProjection")) return true;
    if (meta.at("identityProjection") != catalog_index_projection)
        cx::fail("catalog.index.unsupported_format", "unsupported index identity projection");
    return false;
}

Rows read_rows(sqlite3* db, bool legacy_columns) {
    const Bounds bounds;
    auto stmt = prepare(db, "SELECT id,provider,registry,name,version,capability,record FROM records");
    Rows rows;
    std::size_t bytes = 0;
    while (step(db, stmt.get()) == SQLITE_ROW) {
        if (rows.size() >= bounds.max_records)
            cx::fail("catalog.index.too_many_records", "index exceeds record bound");
        Row row;
        for (int i = 0; i < 7; ++i) row[static_cast<std::size_t>(i)] = column_text(stmt.get(), i);
        if (row[6].size() > bounds.max_shard_bytes || row[6].size() > bounds.max_expanded_bytes - bytes)
            cx::fail("catalog.index.too_large", "index records exceed size bounds");
        bytes += row[6].size();
        const Json record = Json::parse(row[6], nullptr, false);
        const auto id_fields = catalog_index_identity(record, legacy_columns);
        if (!record.is_object() || field(record, "id") != row[0] || row[0].empty() ||
            id_fields[0] != row[1] || id_fields[1] != row[2] ||
            id_fields[2] != row[3] || id_fields[3] != row[4] ||
            field(record, "capability") != row[5])
            cx::fail("catalog.index.invalid_record", "stored record and index columns disagree");
        const string id = row[0];
        if (!rows.emplace(id, std::move(row)).second)
            cx::fail("catalog.index.invalid_record", "duplicate stored id");
    }
    return rows;
}

void write_row(sqlite3* db, sqlite3_stmt* stmt, const Row& row, bool update) {
    if (update) {
        for (int i = 1; i < 7; ++i) bind_text(db, stmt, i, row[static_cast<std::size_t>(i)]);
        bind_text(db, stmt, 7, row[0]);
    } else {
        for (int i = 0; i < 7; ++i) bind_text(db, stmt, i + 1, row[static_cast<std::size_t>(i)]);
    }
    step(db, stmt);
    reset(db, stmt);
}

void write_metadata(sqlite3* db, const string& key, const string& value) {
    auto stmt = prepare(db, "INSERT INTO metadata(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value");
    bind_text(db, stmt.get(), 1, key);
    bind_text(db, stmt.get(), 2, value);
    step(db, stmt.get());
}

Json index_impl(const Catalog& catalog, const Path& database, bool incremental) {
    const string id = snapshot_id(catalog.manifest);
    if (!catalog.coverage.is_object() && !catalog.coverage.is_null())
        cx::fail("catalog.index.invalid_metadata", "coverage must be an object or null");
    const Rows target = normalize(catalog);
    const Json coverage = catalog.coverage.is_null() ? Json::object() : catalog.coverage;
    const Json snapshot{{"id", id}, {"root", u8(catalog.root)}};
    const string manifest_text = catalog.manifest.dump();
    const string coverage_text = coverage.dump();
    const Bounds bounds;
    if (manifest_text.size() > bounds.max_manifest_bytes || coverage_text.size() > bounds.max_manifest_bytes)
        cx::fail("catalog.index.too_large", "catalog metadata exceeds size bounds");

    bool existed = false;
    Db db = open_database(database, existed);
    Transaction transaction(db.get());
    Rows previous;
    if (existed) {
        verify_schema(db.get());
        const bool legacy_columns = check_metadata(db.get());
        previous = read_rows(db.get(), legacy_columns);
    } else {
        create_schema(db.get());
    }

    std::size_t added = 0, changed = 0, removed = 0, unchanged = 0;
    auto insert = prepare(db.get(), "INSERT INTO records(id,provider,registry,name,version,capability,record) VALUES(?,?,?,?,?,?,?)");
    auto update = prepare(db.get(), "UPDATE records SET provider=?,registry=?,name=?,version=?,capability=?,record=? WHERE id=?");
    auto erase = prepare(db.get(), "DELETE FROM records WHERE id=?");
    for (const auto& [key, row] : target) {
        const auto old = previous.find(key);
        if (old == previous.end()) {
            write_row(db.get(), insert.get(), row, false);
            ++added;
        } else if (old->second != row) {
            write_row(db.get(), update.get(), row, true);
            ++changed;
        } else {
            if (!incremental) write_row(db.get(), update.get(), row, true);
            ++unchanged;
        }
    }
    for (const auto& [key, row] : previous) {
        if (target.contains(key)) continue;
        bind_text(db.get(), erase.get(), 1, key);
        step(db.get(), erase.get());
        reset(db.get(), erase.get());
        ++removed;
    }
    write_metadata(db.get(), "format", format);
    write_metadata(db.get(), "identityProjection", catalog_index_projection);
    write_metadata(db.get(), "snapshot", snapshot.dump());
    write_metadata(db.get(), "manifest", manifest_text);
    write_metadata(db.get(), "coverage", coverage_text);
    transaction.commit();
    return Json{{"ok", true}, {"database", u8(database)}, {"snapshot_id", id},
                {"record_count", target.size()}, {"added", added}, {"changed", changed},
                {"removed", removed}, {"unchanged", unchanged}, {"initial", !existed}};
}

} // namespace

Json index_catalog(const Catalog& catalog, const Path& database) {
    return index_impl(catalog, database, false);
}

Json index_catalog_incremental(const Catalog& catalog, const Path& database) {
    return index_impl(catalog, database, true);
}

} // namespace cx::upstream_native
