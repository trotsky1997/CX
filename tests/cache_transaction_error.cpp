// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include <sqlite3.h>
#include <cassert>
#include <memory>

int main() {
    using namespace cx;
    // Use a private, tiny database and inject statement failures through
    // ordinary SQLite triggers rather than exhausting filesystem capacity.
    Temp temporary;
    const auto& root = temporary.dir;
    save_snapshot(root, "build", Json{{"id", 1}});
    save_snapshot(root, "build", Json{{"id", 2}});
    const auto db_file = root / ".cx" / "cache.sqlite3";
    auto sql = [&](const string& statement) {
        sqlite3* raw = nullptr;
        const auto opened = sqlite3_open_v2(u8(db_file).c_str(), &raw, SQLITE_OPEN_READWRITE, nullptr);
        std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
        assert(opened == SQLITE_OK);
        assert(sqlite3_exec(db.get(), statement.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK);
    };
    auto exercise_failure = [&](const char* action, const char* message) {
        sql(string("CREATE TRIGGER fixture_error BEFORE INSERT ON records ") +
            "WHEN NEW.key='snapshot/build' BEGIN SELECT RAISE(" + action + ", '" + message + "'); END;");
        bool failed = false;
        try {
            save_snapshot(root, "build", Json{{"id", 99}});
        } catch (const internal::Failure& error) {
            failed = true;
            assert(error.code == "cache");
            assert(string(error.what()) == message);
        }
        assert(failed);
        // The first statement of store_build updates the previous snapshot.
        // Both records must retain their committed values after the failure.
        assert(load_snapshot(root, "build") == Json({{"id", 2}}));
        assert(load_snapshot(root, "build-previous") == Json({{"id", 1}}));
        sql("DROP TRIGGER fixture_error;");
    };
    exercise_failure("ROLLBACK", "fixture implicit rollback");
    exercise_failure("ABORT", "fixture active transaction");
    // A subsequent actual write on the cached connection must work.
    save_snapshot(root, "build", Json{{"id", 3}});
    assert(load_snapshot(root, "build") == Json({{"id", 3}}));
    assert(load_snapshot(root, "build-previous") == Json({{"id", 2}}));
}
