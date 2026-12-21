// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <sqlite3.h>

namespace cx {
// Large aggregate catalogs can exceed a hundred megabytes. Use SQLite's
// built-in JSON reader to project a few columns, one row at a time. Only
// individual records selected for inspection become full JSON objects.
class CatalogQuery {
    string input;
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db{nullptr, sqlite3_close};
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt{nullptr, sqlite3_finalize};
    size_t count = 0;
    [[noreturn]] void error() const {
        fail("catalog", "invalid aggregate metadata: " +
                            string(db ? sqlite3_errmsg(db.get()) : "SQLite is unavailable"));
    }

  public:
    CatalogQuery(string data, const char *sql, const string &key = {}) : input(std::move(data)) {
        sqlite3 *connection = nullptr;
        auto status = sqlite3_open_v2(
            ":memory:", &connection,
            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr);
        db.reset(connection);
        if (status != SQLITE_OK)
            error();
        sqlite3_stmt *query = nullptr;
        status = sqlite3_prepare_v2(db.get(), sql, -1, &query, nullptr);
        stmt.reset(query);
        if (status != SQLITE_OK || !sqlite3_stmt_readonly(query) ||
            sqlite3_bind_text(query, 1, input.data(), static_cast<int>(input.size()),
                              SQLITE_STATIC) != SQLITE_OK)
            error();
        if (sqlite3_bind_parameter_count(query) > 1 &&
            sqlite3_bind_text(query, 2, key.data(), static_cast<int>(key.size()),
                              SQLITE_TRANSIENT) != SQLITE_OK)
            error();
    }
    CatalogQuery(const CatalogQuery &) = delete;
    bool next() {
        auto result = sqlite3_step(stmt.get());
        if (result == SQLITE_DONE)
            return false;
        if (result != SQLITE_ROW)
            error();
        if (++count > 1500000)
            fail("catalog", "too many package records");
        return true;
    }
    string text(int column, size_t limit = 1024 * 1024) const {
        auto ptr = reinterpret_cast<const char *>(sqlite3_column_text(stmt.get(), column));
        auto n = static_cast<size_t>(sqlite3_column_bytes(stmt.get(), column));
        if (n > limit)
            fail("catalog", "oversized package metadata field");
        return ptr ? string(ptr, n) : string{};
    }
    int number(int column) const { return sqlite3_column_int(stmt.get(), column); }
};
} // namespace cx
