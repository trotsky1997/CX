// SPDX-License-Identifier: Apache-2.0
#include "catalog_flow.hpp"
#include "catalog_index_identity.hpp"

#include <sqlite3.h>

#include <cstddef>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace cx::upstream_native {
namespace {

struct DbCloser {
    void operator()(sqlite3* db) const noexcept {
        if (db != nullptr) {
            sqlite3_close_v2(db);
        }
    }
};
using DbPtr = std::unique_ptr<sqlite3, DbCloser>;

struct StmtFinalizer {
    void operator()(sqlite3_stmt* stmt) const noexcept {
        if (stmt != nullptr) {
            sqlite3_finalize(stmt);
        }
    }
};
using StmtPtr = std::unique_ptr<sqlite3_stmt, StmtFinalizer>;

[[noreturn]] void fail_sqlite(const string& code, sqlite3* db, int rc, std::string_view action) {
    const char* errmsg = (db != nullptr) ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
    cx::fail(code, string(action) + ": " + (errmsg != nullptr ? errmsg : "unknown SQLite error"));
}

string sqlite_error_code(int rc) {
    if (rc == SQLITE_NOTADB || rc == SQLITE_CORRUPT) {
        return "catalog.index.invalid_database";
    }
    return "catalog.index.sqlite_error";
}

StmtPtr prepare_stmt(sqlite3* db, std::string_view sql) {
    if (sql.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        cx::fail("catalog.index.invalid_query", "SQL statement exceeds maximum length");
    }
    sqlite3_stmt* raw_stmt = nullptr;
    const int rc = sqlite3_prepare_v2(db, sql.data(), static_cast<int>(sql.size()), &raw_stmt, nullptr);
    StmtPtr stmt(raw_stmt);
    if (rc != SQLITE_OK) {
        fail_sqlite(sqlite_error_code(rc), db, rc, "failed to prepare SQLite statement");
    }
    return stmt;
}

int step_stmt(sqlite3* db, sqlite3_stmt* stmt) {
    const int rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
        fail_sqlite(sqlite_error_code(rc), db, rc, "failed to step SQLite statement");
    }
    return rc;
}

void exec_pragma(sqlite3* db, std::string_view sql) {
    StmtPtr stmt = prepare_stmt(db, sql);
    while (step_stmt(db, stmt.get()) == SQLITE_ROW) {
    }
}

std::optional<std::string_view> read_optional_text(sqlite3_stmt* stmt, int col, const char* context) {
    const int col_type = sqlite3_column_type(stmt, col);
    if (col_type == SQLITE_NULL) {
        return std::nullopt;
    }
    if (col_type != SQLITE_TEXT) {
        cx::fail("catalog.index.invalid_record", string(context) + " must be TEXT");
    }
    const auto* raw = sqlite3_column_text(stmt, col);
    const int byte_count = sqlite3_column_bytes(stmt, col);
    if (byte_count < 0) {
        cx::fail("catalog.index.sqlite_error", string(context) + " returned negative byte count");
    }
    if (raw == nullptr) {
        if (byte_count == 0) {
            return std::string_view{};
        }
        cx::fail("catalog.index.sqlite_error", string(context) + " returned null text pointer");
    }
    return std::string_view(reinterpret_cast<const char*>(raw), static_cast<std::size_t>(byte_count));
}

std::string_view read_required_text(sqlite3_stmt* stmt, int col, const char* context) {
    const auto text = read_optional_text(stmt, col, context);
    if (!text.has_value()) {
        cx::fail("catalog.index.invalid_record", string(context) + " must not be NULL");
    }
    return *text;
}

std::size_t json_nesting_depth(std::string_view text) {
    std::size_t depth = 0;
    std::size_t max_depth = 0;
    bool in_string = false;
    bool escaped = false;
    for (const char ch : text) {
        if (in_string) {
            if (escaped) {
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                in_string = false;
            }
            continue;
        }
        if (ch == '"') {
            in_string = true;
        } else if (ch == '{' || ch == '[') {
            ++depth;
            if (depth > max_depth) {
                max_depth = depth;
            }
        } else if (ch == '}' || ch == ']') {
            if (depth > 0) {
                --depth;
            }
        }
    }
    return max_depth;
}

Json parse_json_bounded(std::string_view text,
                        std::size_t max_bytes,
                        std::size_t max_depth,
                        const char* context,
                        const string& error_code) {
    if (text.size() > max_bytes) {
        cx::fail("catalog.index.too_large", string(context) + " exceeds maximum JSON byte limit");
    }
    if (json_nesting_depth(text) > max_depth) {
        cx::fail(error_code, string(context) + " exceeds maximum JSON nesting depth");
    }
    Json parsed = Json::parse(text.begin(), text.end(), nullptr, false);
    if (parsed.is_discarded()) {
        cx::fail(error_code, string(context) + " contains invalid JSON");
    }
    return parsed;
}

DbPtr open_readonly_db(const Path& database, const Bounds& bounds) {
    if (database.empty()) {
        cx::fail("catalog.index.invalid_path", "catalog index database path is empty");
    }
    std::error_code ec;
    if (!fs::exists(database, ec) || ec) {
        cx::fail("catalog.index.missing",
                 "catalog index database does not exist: " + u8(database));
    }
    if (fs::is_directory(database, ec) || ec) {
        cx::fail("catalog.index.invalid_path",
                 "catalog index database path is a directory: " + u8(database));
    }
    const auto file_size = fs::file_size(database, ec);
    if (!ec && file_size > bounds.max_total_bytes) {
        cx::fail("catalog.index.too_large",
                 "catalog index database exceeds max_total_bytes: " + u8(database));
    }

    const string db_utf8 = u8(database);
    if (db_utf8.find('\0') != string::npos) {
        cx::fail("catalog.index.invalid_path", "catalog index database path contains NUL byte");
    }

    sqlite3* raw_db = nullptr;
    const int open_rc = sqlite3_open_v2(db_utf8.c_str(), &raw_db, SQLITE_OPEN_READONLY, nullptr);
    DbPtr db(raw_db);
    if (open_rc != SQLITE_OK || !db) {
        fail_sqlite("catalog.index.open_failed", db.get(), open_rc,
                    "failed to open catalog index database '" + db_utf8 + "'");
    }
    if (sqlite3_db_readonly(db.get(), "main") != 1) {
        cx::fail("catalog.index.not_readonly",
                 "catalog index database is not read-only: " + db_utf8);
    }
    exec_pragma(db.get(), "PRAGMA query_only = ON;");
    return db;
}

void verify_table_columns(sqlite3* db,
                          const char* table_name,
                          const char* table_info_pragma,
                          const std::vector<const char*>& required_columns) {
    {
        StmtPtr exists_stmt = prepare_stmt(
            db, "SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = ? LIMIT 1");
        const int bind_rc = sqlite3_bind_text(exists_stmt.get(), 1, table_name, -1, SQLITE_STATIC);
        if (bind_rc != SQLITE_OK) {
            fail_sqlite("catalog.index.sqlite_error", db, bind_rc,
                        "failed to bind table check parameter");
        }
        if (step_stmt(db, exists_stmt.get()) != SQLITE_ROW) {
            cx::fail("catalog.index.invalid_schema",
                     string("catalog index missing required table '") + table_name + "'");
        }
    }

    std::set<string> columns;
    StmtPtr info_stmt = prepare_stmt(db, table_info_pragma);
    while (step_stmt(db, info_stmt.get()) == SQLITE_ROW) {
        const auto col_name = read_optional_text(info_stmt.get(), 1, "pragma.table_info.name");
        if (col_name.has_value()) {
            columns.emplace(*col_name);
        }
    }
    for (const char* required : required_columns) {
        if (!columns.contains(string(required))) {
            cx::fail("catalog.index.invalid_schema",
                     string("catalog index table '") + table_name +
                         "' missing required column '" + required + "'");
        }
    }
}

void verify_schema(sqlite3* db) {
    verify_table_columns(db, "metadata", "PRAGMA table_info(metadata)", {"key", "value"});
    verify_table_columns(db, "records", "PRAGMA table_info(records)",
                         {"id", "provider", "registry", "name", "version", "capability", "record"});
}

struct IndexMetadata {
    Json snapshot;
    Json coverage;
    Json manifest;
    bool legacy_columns = true;
};

IndexMetadata read_index_metadata(sqlite3* db, const Bounds& bounds) {
    constexpr std::size_t kMaxMetadataRows = 1024;
    StmtPtr stmt = prepare_stmt(db, "SELECT key, value FROM metadata");

    bool has_format = false;
    bool has_snapshot = false;
    bool has_coverage = false;
    bool has_manifest = false;
    std::set<string> seen_keys;

    IndexMetadata meta;
    std::size_t row_count = 0;
    std::size_t total_bytes = 0;

    while (step_stmt(db, stmt.get()) == SQLITE_ROW) {
        if (++row_count > kMaxMetadataRows) {
            cx::fail("catalog.index.too_large", "catalog index metadata exceeds row bound");
        }
        const std::string_view key = read_required_text(stmt.get(), 0, "metadata.key");
        const std::string_view value = read_required_text(stmt.get(), 1, "metadata.value");

        if (key.size() > bounds.max_manifest_bytes || value.size() > bounds.max_manifest_bytes) {
            cx::fail("catalog.index.too_large",
                     "catalog index metadata entry exceeds max_manifest_bytes");
        }
        total_bytes += key.size() + value.size();
        if (total_bytes > bounds.max_shard_bytes) {
            cx::fail("catalog.index.too_large",
                     "catalog index metadata exceeds max_shard_bytes");
        }
        if (!seen_keys.emplace(key).second) {
            cx::fail("catalog.index.invalid_metadata",
                     "duplicate metadata key in catalog index: " + string(key));
        }

        if (key == "format") {
            if (value != "cx-local-catalog-index/1") {
                cx::fail("catalog.index.unsupported_format",
                         "unsupported catalog index format: " + string(value));
            }
            has_format = true;
        } else if (key == "identityProjection") {
            if (value != catalog_index_projection)
                cx::fail("catalog.index.unsupported_format", "unsupported index identity projection");
            meta.legacy_columns = false;
        } else if (key == "snapshot") {
            meta.snapshot = parse_json_bounded(value, bounds.max_manifest_bytes, bounds.max_depth,
                                               "metadata.snapshot", "catalog.index.invalid_metadata");
            has_snapshot = true;
        } else if (key == "coverage") {
            meta.coverage = parse_json_bounded(value, bounds.max_manifest_bytes, bounds.max_depth,
                                               "metadata.coverage", "catalog.index.invalid_metadata");
            if (!meta.coverage.is_object() && !meta.coverage.is_null()) {
                cx::fail("catalog.index.invalid_metadata", "metadata.coverage must be a JSON object");
            }
            if (meta.coverage.is_null()) {
                meta.coverage = Json::object();
            }
            has_coverage = true;
        } else if (key == "manifest") {
            meta.manifest = parse_json_bounded(value, bounds.max_manifest_bytes, bounds.max_depth,
                                               "metadata.manifest", "catalog.index.invalid_metadata");
            if (!meta.manifest.is_object() && !meta.manifest.is_null()) {
                cx::fail("catalog.index.invalid_metadata", "metadata.manifest must be a JSON object");
            }
            if (meta.manifest.is_null()) {
                meta.manifest = Json::object();
            }
            has_manifest = true;
        }
    }

    if (!has_format) {
        cx::fail("catalog.index.unsupported_format",
                 "catalog index metadata missing required 'format' key");
    }
    if (!has_snapshot || !has_coverage || !has_manifest) {
        cx::fail("catalog.index.invalid_metadata",
                 "catalog index metadata missing required keys (snapshot, coverage, manifest)");
    }
    return meta;
}

std::optional<Path> extract_source_path(const Json& object) {
    if (!object.is_object()) {
        return std::nullopt;
    }
    for (const char* field : {"root", "catalog_root", "source"}) {
        const auto it = object.find(field);
        if (it == object.end()) {
            continue;
        }
        if (it->is_string()) {
            const auto& val = it->get_ref<const string&>();
            if (!val.empty()) {
                return cx::path(val);
            }
        } else if (it->is_object()) {
            for (const char* nested : {"root", "path", "uri"}) {
                const auto nested_it = it->find(nested);
                if (nested_it != it->end() && nested_it->is_string()) {
                    const auto& val = nested_it->get_ref<const string&>();
                    if (!val.empty()) {
                        return cx::path(val);
                    }
                }
            }
        }
    }
    return std::nullopt;
}

Path resolve_catalog_root(const Path& database, const Json& snapshot, const Json& manifest) {
    if (const auto from_snapshot = extract_source_path(snapshot); from_snapshot.has_value()) {
        return *from_snapshot;
    }
    if (const auto from_manifest = extract_source_path(manifest); from_manifest.has_value()) {
        return *from_manifest;
    }
    return database;
}

Json read_indexed_records(sqlite3* db, const Query& query, const Bounds& bounds, bool legacy_columns) {
    struct SqlFilter {
        const char* column;
        const string* value;
    };
    const SqlFilter filters[] = {
        {"id", &query.id},
        {"provider", &query.provider},
        {"registry", &query.registry},
        {"name", &query.name},
        {"version", &query.version},
    };

    // Validate all bounded rows before applying the canonical query core.
    // Filtering on stale legacy columns hid authoritative nested observations.
    for (const auto& filter : filters) {
        if (filter.value->find('\0') != string::npos)
            cx::fail("catalog.index.invalid_query", "query filter contains NUL");
        if (filter.value->size() > bounds.max_manifest_bytes)
            cx::fail("catalog.index.invalid_query", "query filter exceeds size limit");
    }
    StmtPtr stmt = prepare_stmt(db, "SELECT id, provider, registry, name, version, capability, record FROM records ORDER BY rowid ASC LIMIT ?");

    if (bounds.max_records >= static_cast<std::size_t>(std::numeric_limits<sqlite3_int64>::max())) {
        cx::fail("catalog.index.invalid_bounds", "max_records bound exceeds SQLite integer range");
    }
    const sqlite3_int64 row_limit = static_cast<sqlite3_int64>(bounds.max_records) + 1;
    const int limit_rc =
        sqlite3_bind_int64(stmt.get(), 1, row_limit);
    if (limit_rc != SQLITE_OK) {
        fail_sqlite("catalog.index.sqlite_error", db, limit_rc, "failed to bind row limit");
    }

    Json records = Json::array();
    std::size_t row_count = 0;
    std::size_t total_bytes = 0;

    while (step_stmt(db, stmt.get()) == SQLITE_ROW) {
        if (++row_count > bounds.max_records) {
            cx::fail("catalog.index.too_many_records",
                     "catalog index query exceeds max_records bound");
        }

        const std::string_view row_id = read_required_text(stmt.get(), 0, "records.id");
        const std::string_view record_text = read_required_text(stmt.get(), 6, "records.record");

        if (record_text.size() > bounds.max_shard_bytes) {
            cx::fail("catalog.index.too_large", "catalog index record exceeds max_shard_bytes");
        }
        total_bytes += row_id.size() + record_text.size();
        if (total_bytes > bounds.max_expanded_bytes) {
            cx::fail("catalog.index.too_large",
                     "catalog index records exceed max_expanded_bytes");
        }

        Json record = parse_json_bounded(record_text, bounds.max_shard_bytes, bounds.max_depth,
                                         "records.record", "catalog.index.invalid_record");
        if (!record.is_object()) {
            cx::fail("catalog.index.invalid_record", "records.record must be a JSON object");
        }
        if (const auto id_it = record.find("id"); id_it != record.end()) {
            if (!id_it->is_string() || id_it->get_ref<const string&>() != row_id) {
                cx::fail("catalog.index.invalid_record",
                         "records.id does not match records.record.id");
            }
        } else if (!row_id.empty()) {
            record["id"] = string(row_id);
        }
        const auto id_fields = catalog_index_identity(record, legacy_columns);
        for (std::size_t i=0; i<id_fields.size(); ++i) {
            const auto stored = read_optional_text(stmt.get(), static_cast<int>(i+1), "identity projection");
            if ((stored ? string(*stored) : string{}) != id_fields[i])
                cx::fail("catalog.index.invalid_record", "stored record and index identity columns disagree");
        }
        const auto stored_capability = read_optional_text(stmt.get(), 5, "capability projection");
        if ((stored_capability ? string(*stored_capability) : string{}) != catalog_index_text(record,"capability"))
            cx::fail("catalog.index.invalid_record", "stored record and index capability disagree");
        records.push_back(std::move(record));
    }

    return records;
}

} // namespace

Json query_catalog_index(const Path& database, const Query& query) {
    const Bounds bounds;
    DbPtr db = open_readonly_db(database, bounds);
    verify_schema(db.get());
    IndexMetadata meta = read_index_metadata(db.get(), bounds);

    Catalog catalog;
    catalog.root = resolve_catalog_root(database, meta.snapshot, meta.manifest);
    catalog.manifest = std::move(meta.manifest);
    catalog.coverage = std::move(meta.coverage);
    catalog.records = read_indexed_records(db.get(), query, bounds, meta.legacy_columns);

    Json result = query_catalog({catalog}, query);
    if (!result.is_object()) {
        cx::fail("catalog.index.query_failed", "query_catalog returned non-object JSON");
    }
    result["snapshot"] = std::move(meta.snapshot);
    result["identityProjection"] = meta.legacy_columns ? "legacy-read-through" : catalog_index_projection;
    result["coverage"] = catalog.coverage;
    return result;
}

} // namespace cx::upstream_native
