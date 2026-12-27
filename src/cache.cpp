#include "build_state.hpp"
#include <iostream>
#include "service.hpp"
#include "inputs.hpp"
#include "module_cache.hpp"
#include <algorithm>
#include <charconv>
#include <limits>
#include <memory>
#include <sqlite3.h>
#include <mutex>
#include <regex>

namespace cx {
namespace {
std::mutex writers;
class Database {
    sqlite3 *db = nullptr;
    Path stable_file;
    string stable_identity;
    mutable bool usable = true;
    void exec(const char *sql) const {
        if (sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK)
            fail("cache", sqlite3_errmsg(db));
    }

    // SQLite may implicitly roll back a transaction on an error. Cleanup
    // must not overwrite that primary failure with a secondary SQL error.
    void rollback() const noexcept {
        if (!sqlite3_get_autocommit(db) &&
            sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, nullptr) != SQLITE_OK)
            usable = false;
    }

    static bool journal(const Path &file, const string &suffix) {
        auto sidecar = file;
        sidecar += suffix;
        if (fs::is_symlink(sidecar) || (fs::exists(sidecar) && !fs::is_regular_file(sidecar)))
            fail("cache", "unexpected SQLite sidecar in the project cache");
        return fs::is_regular_file(sidecar) && fs::file_size(sidecar);
    }
    // A normal SQLite WAL reader can create -wal and -shm even when opened
    // read-only. When there is no journal, address only this checkpoint and
    // discard it if a writer appeared in the meantime. Live WAL readers must
    // use SQLite's ordinary reader locks to see committed frames.
    string readonly_location(const Path &file, int &mode) {
        if (fs::is_symlink(file) || !fs::is_regular_file(file))
            fail("cache", "expected a regular evidence database");
        auto identity = file_identity(file);
        if (journal(file, "-journal"))
            fail("busy", "the project evidence database needs a recovery checkpoint");
        const bool shared = journal(file, "-shm");
        if (journal(file, "-wal")) {
            if (!shared)
                fail("busy", "the evidence database has a pending unindexed journal");
            return u8(file);
        }
        if (identity.empty() || identity == "-")
            fail("cache", "cannot identify the local evidence database");
        stable_file = file;
        stable_identity = identity;
        mode |= SQLITE_OPEN_URI;
        string uri = "file:";
        auto full = u8(fs::absolute(file));
        if (!full.starts_with('/'))
            uri += '/';
        for (char c : full) {
            if (c == '%' || c == '?' || c == '#') {
                uri += c == '%' ? "%25" : c == '?' ? "%3F" : "%23";
            } else
                uri += c;
        }
        return uri + "?immutable=1";
    }
    void stable() const {
        if (!stable_file.empty() && (journal(stable_file, "-wal") ||
            journal(stable_file, "-journal") || file_identity(stable_file) != stable_identity))
            fail("stale", "the project evidence database changed during this query");
    }

  public:
    explicit Database(const Path &root, bool readonly = false) {
        auto file = artifact(root, "cache.sqlite3", "cache database");
        if (!readonly)
            fs::create_directories(file.parent_path());
        int mode = readonly ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
        auto name = readonly ? readonly_location(file, mode) : u8(file);
        if (sqlite3_open_v2(name.c_str(), &db, mode | SQLITE_OPEN_NOFOLLOW, nullptr) !=
            SQLITE_OK) {
            string why = db ? sqlite3_errmsg(db) : "cannot open cache";
            if (db)
                sqlite3_close(db);
            fail("cache", why);
        }
        try {
            sqlite3_busy_timeout(db, 4000);
            if (readonly)
                exec("PRAGMA trusted_schema=OFF; PRAGMA query_only=ON;");
            else
                exec("PRAGMA trusted_schema=OFF; PRAGMA journal_mode=WAL;"
                     "CREATE TABLE IF NOT EXISTS records (key TEXT PRIMARY KEY, value TEXT NOT "
                     "NULL);");
        } catch (...) {
            sqlite3_close(db);
            throw;
        }
    }
    Database(const Database &) = delete;
    bool reusable() const noexcept { return usable; }
    Json actions() const {
        Json result = Json::object();
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(db,
                               "SELECT key,value FROM records WHERE key GLOB 'action/*' OR key "
                               "GLOB 'inputs/*' ORDER BY key",
                               -1, &stmt, nullptr) != SQLITE_OK)
            fail("cache", sqlite3_errmsg(db));
        std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> owner(stmt, sqlite3_finalize);
        int code;
        while ((code = sqlite3_step(stmt)) == SQLITE_ROW) {
            auto key = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
            auto value = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
            if (!key || !value)
                fail("cache", "invalid cache row");
            auto row = Json::parse(value, nullptr, false);
            result[key] = row.is_discarded() ? Json(nullptr) : std::move(row);
        }
        if (code != SQLITE_DONE)
            fail("cache", sqlite3_errmsg(db));
        return result;
    }
    void transaction(const Json &records, bool replace = false) const {
        exec("BEGIN IMMEDIATE;");
        try {
            if (replace)
                exec("DELETE FROM records WHERE key GLOB 'action/*' OR key GLOB 'inputs/*';");
            for (auto &[key, row] : records.items())
                query(key, &row);
            exec("COMMIT;");
        } catch (...) {
            rollback();
            throw;
        }
    }
    void store_build(const Json &value) const {
        // Keep a bounded pair atomically. Failed builds never enter this transaction.
        exec("BEGIN IMMEDIATE;");
        try {
            exec("INSERT OR REPLACE INTO records(key,value) "
                 "SELECT 'snapshot/build-previous',value FROM records WHERE key='snapshot/build';");
            query("snapshot/build", &value);
            exec("COMMIT;");
        } catch (...) {
            rollback();
            throw;
        }
    }
    Json build_pair() const {
        exec("BEGIN;");
        try {
            Json pair = Json::array({query("snapshot/build-previous"), query("snapshot/build")});
            exec("COMMIT;");
            return pair;
        } catch (...) {
            rollback();
            throw;
        }
    }
    ~Database() { sqlite3_close(db); }
    Json query(const string &key, const Json *value = nullptr) const {
        sqlite3_stmt *stmt = nullptr;
        const char *sql = value ? "INSERT OR REPLACE INTO records(key,value) VALUES(?1,?2)"
                                : "SELECT value FROM records WHERE key=?1";
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
            fail("cache", sqlite3_errmsg(db));
        std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> owner(stmt, sqlite3_finalize);
        sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
        if (value) {
            auto payload = value->dump();
            sqlite3_bind_text(stmt, 2, payload.c_str(), static_cast<int>(payload.size()),
                              SQLITE_TRANSIENT);
        }
        auto result = sqlite3_step(stmt);
        stable();
        if (result == SQLITE_DONE)
            return nullptr;
        if (result != SQLITE_ROW)
            fail("cache", sqlite3_errmsg(db));
        const auto *s = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
        return s ? Json::parse(s, nullptr, false) : Json(nullptr);
    }
};
Database &session(const Path &root) {
    // A process can concurrently compare several independent workspaces.
    // A connection per worker avoids re-opening SQLite for every object.
    thread_local Path folder;
    thread_local std::unique_ptr<Database> db;
    if (!db || !db->reusable() || folder != root || !fs::exists(artifact_root(root) / "cache.sqlite3")) {
        db.reset();
        db = std::make_unique<Database>(root);
        folder = root;
    }
    return *db;
}
void put(const Path &root, const string &key, const Json &record) {
    std::scoped_lock lock(writers);
    session(root).query(key, &record);
}
Json get(const Path &root, const string &key) {
    std::scoped_lock lock(writers);
    return session(root).query(key);
}
Path object(const Path &root, const string &digest) {
    static const std::regex valid("^[a-f0-9]{64}$");
    if (!std::regex_match(digest, valid))
        fail("cache", "invalid content id");
    return artifact(root, "objects/" + digest.substr(0, 2) + "/" + digest.substr(2),
                    "cache object");
}
} // namespace
bool restore_action(const Path &root, const string &key, const std::vector<Path> &files) {
    auto ids = get(root, "action/" + key);
    if (!ids.is_array() || ids.size() != files.size())
        return false;
    std::vector<Path> inputs;
    for (const auto &id : ids) {
        if (!id.is_string())
            return false;
        auto p = object(root, id);
        if (!fs::is_regular_file(p) || file_hash(p) != id.get<string>())
            return false;
        inputs.push_back(p);
    }
    for (size_t i = 0; i < files.size(); ++i)
        write(files[i], read(inputs[i]));
    return true;
}
void store_action(const Path &root, const string &key, const std::vector<Path> &files) {
    Json ids = Json::array();
    for (const auto &f : files) {
        auto digest = file_hash(f);
        auto path = object(root, digest);
        if (!fs::is_regular_file(path) || file_hash(path) != digest)
            write(path, read(f));
        ids.push_back(digest);
    }
    put(root, "action/" + key, ids);
}
void Receipt::share(const Path &root) const {
    put(root, "inputs/" + hash(id + dirs),
        {{"id", id}, {"dirs", dirs}, {"key", key}, {"output", output}, {"deps", deps}});
}
Receipt Receipt::shared(const Path &root, const string &identity, const string &search) {
    auto meta = get(root, "inputs/" + hash(identity + search));
    if (!meta.is_object() || !meta.contains("id") || meta.at("id") != identity ||
        !meta.contains("dirs") || meta.at("dirs") != search)
        return {};
    for (auto k : {"key", "output", "deps"})
        if (!meta.contains(k) || !meta.at(k).is_string())
            return {};
    return {identity, search, meta.at("key"), meta.at("output"), meta.at("deps")};
}
void save_snapshot(const Path &root, const string &name, const Json &value) {
    if (name == "build") {
        std::scoped_lock lock(writers);
        session(root).store_build(value);
    } else
        put(root, "snapshot/" + name, value);
}
Json read_build_pair(const Path &root) {
    if (!fs::is_regular_file(artifact_root(root) / "cache.sqlite3"))
        return Json::array({nullptr, nullptr});
    return Database(root, true).build_pair();
}
Json read_evidence(const Path &root, const string &name) {
    if (!fs::is_regular_file(artifact_root(root) / "cache.sqlite3"))
        return nullptr;
    return Database(root, true).query("snapshot/" + name);
}
Json load_snapshot(const Path &root, const string &name) { return get(root, "snapshot/" + name); }
namespace {
bool digest_id(const string &id) {
    return id.size() == 64 && id.find_first_not_of("0123456789abcdef") == string::npos;
}
struct Inventory {
    Json valid = Json::object();
    std::set<string> referenced;
    Strings incomplete;
    size_t count = 0, receipts = 0;
    explicit Inventory(const Json &rows) {
        if (!rows.is_object())
            fail("cache", "expected action map");
        for (const auto &[key, value] : rows.items()) {
            if (key.starts_with("inputs/"))
                continue;
            if (!key.starts_with("action/") || !digest_id(key.substr(7)) || !value.is_array() ||
                value.empty() || value.size() > 4096)
                fail("cache", "invalid action record " + key);
            for (const auto &item : value) {
                if (!item.is_string() || !digest_id(item.get<string>()))
                    fail("cache", "invalid object reference");
                referenced.insert(item.get<string>());
            }
            valid[key] = value;
            ++count;
        }
        for (const auto &[key, value] : rows.items())
            if (key.starts_with("inputs/")) {
                if (!value.is_object() || !value.contains("deps") || !value.at("deps").is_string())
                    fail("cache", "invalid dependency record");
                for (auto k : {"key", "output", "id", "dirs"})
                    if (!value.contains(k) || !value.at(k).is_string() ||
                        !digest_id(value.at(k).get<string>()))
                        fail("cache", "invalid input receipt");
                auto action = "action/" + value.at("key").get<string>();
                if (key !=
                    "inputs/" + hash(value.at("id").get<string>() + value.at("dirs").get<string>()))
                    fail("cache", "input identity mismatch");
                if (!rows.contains(action) ||
                    rows.at(action) != Json::array({value.at("output")})) {
                    incomplete.push_back(key);
                    continue;
                }
                valid[key] = value;
                ++receipts;
            }
    }
};
std::map<string, Path> stored(const Path &root) {
    std::map<string, Path> result;
    auto objects = root / ".cx/objects";
    if (fs::is_symlink(objects))
        fail("cache", "refusing to traverse a symlinked object directory");
    if (!fs::is_directory(objects))
        return result;
    for (auto &prefix : fs::directory_iterator(objects)) {
        if (fs::is_symlink(prefix.path()))
            fail("cache", "unexpected symlink in cache");
        if (!prefix.is_directory())
            continue;
        auto first = u8(prefix.path().filename());
        if (first.size() != 2)
            continue;
        for (auto &entry : fs::directory_iterator(prefix)) {
            if (fs::is_symlink(entry.path()))
                fail("cache", "unexpected object symlink");
            auto key = first + u8(entry.path().filename());
            if (digest_id(key) && entry.is_regular_file())
                result.emplace(key, entry.path());
        }
    }
    return result;
}
Json receive(const Path &root, const Options &opt, Database &db, const Json &local_rows) {
    if (opt.source.empty() || !digest_id(opt.expected))
        fail("cache",
             "provide a trusted cache directory via --from and its cache.json digest via --sha256");
    const auto source = fs::canonical(path(opt.source));
    auto index = source / "cache.json";
    if (fs::is_symlink(index) || !fs::is_regular_file(index) ||
        fs::file_size(index) > 512 * 1024 * 1024)
        fail("cache", "invalid cache.json");
    auto bytes = read(index);
    if (hash(bytes) != opt.expected)
        fail("integrity", "unexpected cache manifest digest");
    auto doc = Json::parse(bytes);
    if (doc.at("format") != "cx-cache/1" || doc.at("host") != host().id ||
        doc.at("workspace") != hash(u8(root)))
        fail("cache", "the host and absolute workspace must match the original compile paths");
    Inventory incoming(doc.at("records"));
    if (!incoming.incomplete.empty())
        fail("cache", "bundle contains incomplete input maps");
    Json conflicts = Json::array();
    for (auto &[key, row] : incoming.valid.items()) {
        if (key.starts_with("action/") && local_rows.contains(key) && local_rows.at(key) != row)
            conflicts.push_back(key);
    }
    if (!conflicts.empty()) {
        if (!opt.dry)
            write(root / ".cx/quarantine" / ("conflict-" + opt.expected + ".json"),
                  Json{{"remote", opt.expected}, {"keys", conflicts}}.dump(2) + "\n");
        fail("cache", "conflicting outputs for " + conflicts.at(0).get<string>() +
                          ". Import refused. Rebuild with --rebuild.");
    }
    uintmax_t bytes_read = 0;
    auto blob = [&](const string &id) {
        auto p = source / "objects" / id;
        if (fs::is_symlink(p) || !fs::is_regular_file(p) || fs::canonical(p) != p)
            fail("integrity", "missing or redirected object " + id);
        return p;
    };
    for (auto &id : incoming.referenced) {
        auto p = blob(id);
        if (file_hash(p) != id)
            fail("integrity", "corrupt cache object " + id);
        bytes_read += fs::file_size(p);
    }
    if (!opt.dry) {
        for (auto &id : incoming.referenced) {
            auto data = read(blob(id));
            if (hash(data) != id)
                fail("integrity", "object changed during import " + id);
            auto dst = object(root, id);
            if (!fs::is_regular_file(dst) || file_hash(dst) != id)
                write(dst, data);
        }
        db.transaction(incoming.valid);
    }
    return {{"bytes", bytes_read},
            {"actions", incoming.count},
            {"objects", incoming.referenced.size()},
            {"inputMaps", incoming.receipts},
            {"sha256", opt.expected}};
}
Json transmit(const Path &root, const Options &opt, const Inventory &inv) {
    if (opt.out.empty())
        fail("cache", "provide a new directory via --out");
    auto dest = fs::absolute(path(opt.out)).lexically_normal();
    if (fs::exists(dest) || fs::is_symlink(dest) || inside(root / ".cx", dest))
        fail("cache", "choose a new export directory outside .cx");
    auto manifest = Json{{"format", "cx-cache/1"},
                         {"host", host().id},
                         {"workspace", hash(u8(root))},
                         {"records", inv.valid}}
                        .dump() +
                    "\n";
    if (!opt.dry) {
        fs::create_directories(dest.parent_path());
        auto stage = dest.parent_path() / (".cx-export-" + nonce());
        if (!fs::create_directory(stage))
            fail("cache", "cannot create cache export");
        try {
            for (auto &id : inv.referenced) {
                auto data = read(object(root, id));
                if (hash(data) != id)
                    fail("cache", "object changed during export " + id);
                write(stage / "objects" / id, data);
            }
            write(stage / "cache.json", manifest);
            fs::rename(stage, dest);
        } catch (...) {
            std::error_code e;
            fs::remove_all(stage, e);
            throw;
        }
    }
    return {{"path", u8(dest)}, {"sha256", hash(manifest)}};
}

uintmax_t cache_limit(const string &input) {
    auto number = input;
    uintmax_t factor = 1;
    for (auto unit : {"KiB", "MiB", "GiB", "TiB"}) {
        factor *= 1024;
        if (input.ends_with(unit)) {
            number.resize(input.size() - 3);
            break;
        }
    }
    if (input == number)
        factor = 1;
    uintmax_t amount = 0;
    auto limit = std::numeric_limits<uintmax_t>::max() / factor;
    auto [end, err] = std::from_chars(number.data(), number.data() + number.size(), amount);
    if (number.empty() || err != std::errc{} || end != number.data() + number.size() ||
        amount > limit)
        fail("cache",
             "--max-bytes expects an unsigned number with an optional KiB, MiB, GiB or TiB suffix");
    return amount * factor;
}

// A module action can own several outputs. Retain it in full or discard it in full.
// A shared blob consumes the budget only once. File times influence retention only.
void enforce_limit(Json &actions, const std::map<string, Path> &objects, uintmax_t budget) {
    struct Entry {
        fs::file_time_type newest;
        string name;
    };
    std::vector<Entry> order;
    std::map<string, uintmax_t> sizes;
    for (auto &[name, row] : actions.items()) {
        auto age = fs::file_time_type::min();
        for (auto &id : row) {
            auto digest = id.get<string>();
            auto &file = objects.at(digest);
            if (!sizes.contains(digest))
                sizes[digest] = fs::file_size(file);
            age = std::max(age, fs::last_write_time(file));
        }
        order.push_back({age, name});
    }
    std::sort(order.begin(), order.end(), [](const Entry &x, const Entry &y) {
        if (x.newest != y.newest)
            return x.newest > y.newest;
        return x.name < y.name;
    });
    std::set<string> kept;
    for (auto &entry : order) {
        const auto &row = actions.at(entry.name);
        std::set<string> fresh;
        uintmax_t bytes = 0;
        bool fits = true;
        for (auto &item : row) {
            auto id = item.get<string>();
            if (kept.contains(id) || !fresh.insert(id).second)
                continue;
            if (sizes.at(id) > budget - bytes) {
                fits = false;
                break;
            }
            bytes += sizes.at(id);
        }
        if (!fits) {
            actions.erase(entry.name);
            continue;
        }
        kept.insert(fresh.begin(), fresh.end());
        budget -= bytes;
    }
}
Json manage(const Path &root, const Options &opt, const string &action) {
    auto limit = opt.arg.empty() ? 0 : cache_limit(opt.arg);
    auto base = root / ".cx";
    if (fs::is_symlink(base) || !inside(root, base))
        fail("cache", "refusing an external .cx directory");
    if (!fs::exists(base) && action != "import" && action != "export")
        return {{"objects", 0}, {"actions", 0}, {"bytes", 0}};
    fs::create_directories(base);
    Lock guard(base / "build.lock");
    if (action == "clean") {
        Json products = Json::array();
        for (auto name :
             {"b", "native", "generated", "driver", "search", "eval", "compile_commands.json"}) {
            auto p = base / name;
            if (!fs::exists(p) && !fs::is_symlink(p))
                continue;
            if (fs::is_symlink(p) || !inside(base, p))
                fail("path", "unexpected path " + u8(p));
            products.push_back(name);
        }
        if (!opt.dry)
            for (auto &item : products)
                fs::remove_all(base / item.get<string>());
        return {{"paths", products},
                {"preserved", {"cx.lock", "packages", "objects", "scenarios", "snapshots"}}};
    }
    Database db(root);
    auto rows = db.actions();
    if (action == "import")
        return receive(root, opt, db, rows);
    Inventory inv(rows);
    auto objects = stored(root);
    uintmax_t bytes = 0, discard = 0;
    std::set<string> bad;
    Strings orphans;
    auto deep = action == "verify" || action == "export";
    for (auto &[id, file] : objects) {
        auto size = fs::file_size(file);
        bytes += size;
        if (deep && file_hash(file) != id)
            bad.insert(id);
        if (!inv.referenced.contains(id))
            orphans.push_back(id);
    }
    for (auto &id : inv.referenced)
        if (!objects.contains(id))
            bad.insert(id);
    Json result = {{"objects", objects.size()},
                   {"bytes", bytes},
                   {"actions", inv.count},
                   {"inputMaps", inv.receipts},
                   {"orphans", orphans.size()},
                   {"invalid", bad},
                   {"staleMaps", inv.incomplete.size()},
                   {"checkedContent", deep}};
    if (action == "export") {
        if (!bad.empty())
            fail("cache", "run cx cache verify --repair before exporting damaged objects");
        result.update(transmit(root, opt, inv));
    }
    if (action == "prune" || action == "clear" || (action == "verify" && opt.apply)) {
        bool clear = action == "clear";
        Json retained = Json::object();
        auto quarantine = base / "quarantine";
        if (fs::is_symlink(quarantine))
            fail("path", "invalid quarantine directory");
        if (!clear)
            for (auto &[key, row] : inv.valid.items()) {
                if (!key.starts_with("action/"))
                    continue;
                if (std::none_of(row.begin(), row.end(),
                                 [&](const Json &id) { return bad.contains(id.get<string>()); }))
                    retained[key] = row;
            }
        if (!opt.arg.empty()) {
            result["maxBytes"] = limit;
            result["retention"] = "newest stored objects first";
            enforce_limit(retained, objects, limit);
        }
        if (!clear)
            for (auto &[key, row] : inv.valid.items())
                if (key.starts_with("inputs/") &&
                    retained.contains("action/" + row.at("key").get<string>()))
                    retained[key] = row;
        if (!opt.dry)
            db.transaction(retained, true);
        Inventory keep(retained);
        result["discardedRecords"] = rows.size() - retained.size();
        result["remainingActions"] = keep.count;
        for (auto &[id, file] : objects) {
            if (keep.referenced.contains(id))
                continue;
            if (!clear && action == "verify" && !bad.contains(id))
                continue;
            discard += fs::file_size(file);
            if (!opt.dry) {
                if (bad.contains(id) && !clear) {
                    fs::create_directories(quarantine);
                    fs::rename(file, quarantine / (id + "-" + nonce()));
                } else
                    fs::remove(file);
            }
        }
        result["detachedBytes"] = discard;
        result["remainingBytes"] = bytes - discard;
        result["repair"] = opt.apply && !opt.dry;
    }
    return result;
}
} // namespace
int cache_command(const Path &root, const Options &opt) {
    auto action = opt.command == "clean" ? "clean" : opt.action.empty() ? "stats" : opt.action;
    if (opt.apply && action != "verify")
        fail("cache", "--repair is only meaningful with verify");
    if (!opt.arg.empty() && action != "prune")
        fail("cache", "--max-bytes requires cache prune");
    if ((!opt.source.empty() || !opt.expected.empty()) && action != "import")
        fail("cache", "use --from and --sha256 with import");
    if (!opt.out.empty() && action != "export")
        fail("cache", "use --out with export");
    auto result = action == "modules" ? module_cache_stats(root) : manage(root, opt, action);
    result["schema"] = 1;
    result["action"] = action;
    result["dryRun"] = opt.dry;
    if (opt.json)
        std::cout << result.dump(2) << "\n";
    else {
        std::cout << (opt.dry ? "Preview  " : "Cache    ") << action << "\n";
        for (auto &[key, value] : result.items()) {
            if (key == "schema" || key == "action" || key == "dryRun")
                continue;
            std::cout << "  " << key << "  " << (value.is_string() ? value.get<string>() : value.dump())
                 << "\n";
        }
    }
    return action == "verify" && result.contains("invalid") && !result.at("invalid").empty() &&
                   (!opt.apply || opt.dry)
               ? 1
               : 0;
}
} // namespace cx
