#include "cx.hpp"
#include <algorithm>
#include <regex>

namespace cx {
namespace {
void print_report(const Json &data) { cout << data.dump(2) << "\n"; }
Json read_receipt(const Path &candidate) {
    auto f = candidate / ".cx-migration.json";
    if (!fs::is_regular_file(f) || fs::is_symlink(f) || fs::file_size(f) > 32 * 1024 * 1024)
        fail("migration", "expected an exported CX candidate with .cx-migration.json");
    auto doc = Json::parse(read(f));
    auto digest = doc.at("plan").get<string>();
    doc.erase("plan");
    if (doc.at("schema") != 1 || digest != hash(doc.dump()))
        fail("migration", "changed or invalid plan");
    doc["plan"] = digest;
    if (!doc.at("files").contains("cx.toml") || doc.at("inputs").empty())
        fail("migration", "incomplete plan");
    return doc;
}
Path managed(const Path &root, const string &file) {
    static const std::regex manifest(R"((cx\.toml|cx-members/[a-z][a-zA-Z0-9_-]*/cx\.toml))");
    if (!std::regex_match(file, manifest))
        fail("migration", "invalid managed path " + file);
    auto p = local(root, file, "managed path");
    if (p != root / path(file) || fs::is_symlink(root / path(file)))
        fail("migration", "unsafe path " + file);
    return p;
}
bool same(const Path &file, const string &expected) {
    return fs::is_regular_file(file) && !fs::is_symlink(file) && file_hash(file) == expected;
}
Json differences(const Json &doc, const Path &original, const Path &candidate) {
    Json changes = Json::array();
    for (auto &[file, digest] : doc.at("inputs").items()) {
        if (!same(local(candidate, file, "candidate source"), digest))
            changes.push_back("candidate/" + file);
        if (!same(local(original, file, "original source"), digest))
            changes.push_back("source/" + file);
    }
    if (doc.contains("cmakeInputs"))
        for (auto &[file, digest] : doc.at("cmakeInputs").items())
            if (!same(local(original, file, "CMake input"), digest))
                changes.push_back("source/" + file);
    for (auto &[file, digest] : doc.at("files").items())
        if (!same(managed(candidate, file), digest))
            changes.push_back("candidate/" + file);
    return changes;
}
Json verify(const Path &candidate, const Json &doc, const Options &opt) {
    if (!opt.allow_build)
        fail("permission",
             "verification runs the candidate compiler. Supply --allow-build to authorize it");
    Json result = {{"schema", 1},
                   {"plan", doc.at("plan")},
                   {"profiles", Json::object()},
                   {"scope", "candidate build and selected test contracts only"},
                   {"abiVerified", false},
                   {"installationVerified", false}};
    std::set<string> expected;
    for (auto &[_, t] : doc.at("tests").items())
        expected.insert(t.at("name").get<string>());
    for (auto &name : doc.at("configurations").get<Strings>()) {
        Strings flags = {"--workspace"};
        if (name == "Release" && doc.at("configurations").size() > 1)
            flags.emplace_back("--release");
        if (opt.jobs)
            flags.insert(flags.end(), {"-j", std::to_string(opt.jobs)});
        auto args = flags;
        args.insert(args.begin(), "build");
        auto build = run_process(this_exe(), args, candidate);
        if (build.status)
            fail("migration", "candidate build failed for " + name + "\n" + build.err);
        auto &profile = result["profiles"][name];
        profile["build"] = "pass";
        profile["baseline"] = "not-run";
        auto snapshot = load_snapshot(candidate, "build");
        if (snapshot.at("outputs").size() != doc.at("origins").size())
            fail("migration", "target count changed");
        for (auto &[alias, t] : doc.at("origins").items()) {
            auto output = path(snapshot.at("outputs").at(alias));
            if (!inside(candidate, output) ||
                u8(output.filename()) != t.at("output").get<string>() ||
                !fs::is_regular_file(output))
                fail("migration", "missing output for " + alias);
            profile["outputs"][alias] = {{"name", t.at("output")}, {"sha256", file_hash(output)}};
        }
        profile["tests"] = expected.empty() ? "none" : "not-run";
        if (opt.allow_tests && !expected.empty()) {
            args = flags;
            args.insert(args.begin(), "test");
            args.push_back("--json");
            auto test = run_process(this_exe(), args, candidate);
            if (test.status)
                fail("migration", "candidate tests failed\n" + test.err);
            auto report = Json::parse(test.out);
            std::set<string> actual;
            for (auto &[id, event] : report.at("cases").items()) {
                if (event.at("status") != 0)
                    fail("migration", "failed test " + id);
                actual.insert(id.substr(id.find('/') + 1));
            }
            if (actual != expected || report.at("passed").get<size_t>() != doc.at("tests").size())
                fail("migration", "different test inventory");
            profile["tests"] = "pass";
            profile["testNames"] = actual;
        }
        for (auto &dir : opt.from_builds) {
            auto base = fs::canonical(path(dir));
            if (!fs::is_directory(base))
                fail("migration", "missing baseline build");
            auto cache = base / "CMakeCache.txt";
            if (!fs::is_regular_file(cache) || fs::is_symlink(cache))
                fail("migration", "missing baseline cache");
            auto config = read(cache);
            config.erase(std::remove(config.begin(), config.end(), '\r'), config.end());
            constexpr std::string_view marker = "CMAKE_HOME_DIRECTORY:INTERNAL=";
            auto pos = config.find(marker);
            auto offset = pos == string::npos ? string::npos : pos + marker.size();
            auto home = offset == string::npos
                            ? Path{}
                            : path(config.substr(offset, config.find('\n', offset) - offset));
            std::error_code ec;
            if (!home.is_absolute() || !fs::equivalent(home, fs::current_path(), ec) || ec)
                fail("migration", "baseline source root differs from the selected project");
            if (!config.contains("CMAKE_BUILD_TYPE:STRING=" + name + "\n") &&
                !config.contains("CMAKE_CONFIGURATION_TYPES:"))
                continue;
            Strings baseline = {"--build", u8(base), "--config", name, "--target"};
            for (auto &[_, origin] : doc.at("origins").items())
                baseline.emplace_back(origin.at("target").get<string>());
            if (opt.jobs)
                baseline.insert(baseline.end(), {"--parallel", std::to_string(opt.jobs)});
            auto rebuilt = run_process(tool("cmake"), baseline, base);
            if (rebuilt.status)
                fail("migration", "baseline build failed\n" + rebuilt.err + rebuilt.out);
            profile["baseline"] = "built";
            if (opt.allow_tests && !expected.empty()) {
                Strings names;
                for (auto &test : expected) {
                    if (!std::regex_match(test, std::regex("^[A-Za-z0-9_.+-]+$")))
                        fail("migration", "complex CTest name needs manual review");
                    names.push_back(std::regex_replace(test, std::regex(R"(([.+]))"), R"(\$1)"));
                }
                Strings options = {
                    "--test-dir",      u8(base), "-C", name, "-R", "^(" + join(names, "|") + ")$",
                    "--no-tests=error"};
                auto list = options;
                list.push_back("--show-only=json-v1");
                auto json = Json::parse(invoke(tool("ctest"), list, base, "CTest inventory"));
                std::set<string> names_found;
                for (auto &entry : json.at("tests"))
                    names_found.insert(entry.at("name").get<string>());
                if (names_found != expected)
                    fail("migration", "baseline test inventory differs");
                options.push_back("--output-on-failure");
                invoke(tool("ctest"), options, base, "baseline CTest");
                profile["baseline"] = "build-and-tests-passed";
            }
            for (auto &[alias, t] : doc.at("origins").items()) {
                for (auto &file : t.at("artifacts").get<Strings>()) {
                    auto old = local(base, file, "baseline artifact");
                    if (fs::is_regular_file(old) &&
                        u8(old.filename()) == t.at("output").get<string>()) {
                        profile["outputs"][alias]["sameBytes"] =
                            file_hash(old) == profile["outputs"][alias].at("sha256").get<string>();
                        break;
                    }
                }
            }
            break;
        }
        if (!opt.from_builds.empty() && profile.at("baseline") == "not-run")
            fail("migration", "no baseline for " + name);
    }
    result["testsRequired"] = !expected.empty();
    result["canStage"] = expected.empty() || opt.allow_tests;
    write(local(candidate, ".cx/verified-migration.json", "verification record"),
          result.dump(2) + "\n");
    return result;
}
Path journal(const Path &root, const string &key) {
    if (!std::regex_match(key, std::regex("^[a-f0-9]{64}$")))
        fail("migration", "expected a full plan digest");
    return local(root, ".cx/migrations/" + key + ".json", "migration receipt");
}
void rollback(const Path &original, const Json &doc) {
    for (auto &[name, digest] : doc.at("files").items()) {
        auto f = managed(original, name);
        if (fs::exists(f) && !same(f, digest))
            fail("migration", "preserving edits to " + name + ". Review before rollback.");
    }
    for (auto &[name, digest] : doc.at("files").items()) {
        auto f = managed(original, name);
        if (same(f, digest))
            fs::remove(f);
    }
}
} // namespace
int migration_action(const Options &opt) {
    auto root = fs::canonical(fs::current_path());
    if (!fs::is_regular_file(root / "CMakeLists.txt"))
        fail("migration", "run this action from the original CMake source root");
    if (opt.arg == "rollback") {
        auto file = journal(root, opt.source);
        if (!fs::is_regular_file(file) || fs::is_symlink(file))
            fail("migration", "missing migration receipt");
        Lock lock(local(root, ".cx/build.lock", "lock"));
        auto doc = Json::parse(read(file));
        auto version = doc.at("plan");
        doc.erase("plan");
        if (hash(doc.dump()) != opt.source || version != opt.source ||
            doc.at("sourceId") != hash(u8(root)))
            fail("migration", "invalid rollback receipt");
        rollback(root, doc);
        fs::remove(file);
        print_report({{"rolledBack", opt.source}});
        return 0;
    }
    if (opt.source.empty())
        fail("migration", "specify the exported candidate directory");
    auto candidate = fs::canonical(path(opt.source));
    auto doc = read_receipt(candidate);
    if (doc.at("sourceId") != hash(u8(root)))
        fail("migration", "the source directory identity differs");
    auto changes = differences(doc, root, candidate);
    if (opt.arg == "diff") {
        print_report({{"plan", doc.at("plan")}, {"changed", changes}});
        return changes.empty() ? 0 : 1;
    }
    if (opt.arg == "refresh") {
        if (opt.out.empty() || opt.from_builds.empty())
            fail("migration", "refresh needs --from-build and a new --out directory");
        for (auto &[file, digest] : doc.at("files").items())
            if (!same(managed(candidate, file), digest))
                fail("migration", "candidate manifests were edited. Merge them before refreshing.");
        Options next = opt;
        next.arg = "cmake";
        next.source = u8(root);
        if (opt.rules_file.empty()) {
            next.migration_rules = doc.value("rules", Json::object());
            if (next.migration_targets.empty())
                next.migration_targets = doc.at("selected").get<Strings>();
            if (next.with.empty())
                next.with = doc.at("version");
        }
        return migrate_cmake(next);
    }
    if (!changes.empty())
        fail("migration", "input changed since export: " + changes.dump());
    if (opt.arg == "verify") {
        auto result = verify(candidate, doc, opt);
        print_report(result);
        return 0;
    }
    auto report = local(candidate, ".cx/verified-migration.json", "verification record");
    if (!fs::is_regular_file(report))
        fail("migration", "verify this candidate first");
    auto verification = Json::parse(read(report));
    if (verification.at("plan") != doc.at("plan") || !verification.at("canStage").get<bool>())
        fail("migration", "verification incomplete or belongs to another candidate");
    if (opt.arg == "finalize") {
        if (!opt.format_check)
            fail("migration", "finalization is read only. Use finalize <candidate> --check");
        Json outstanding = Json::array();
        for (auto &[name, digest] : doc.at("files").items())
            if (!same(managed(root, name), digest))
                outstanding.push_back(name);
        for (auto &[name, config] : verification.at("profiles").items())
            if (config.at("baseline") == "not-run")
                outstanding.push_back(name + " baseline");
        if (doc.contains("retainedUtilities"))
            outstanding.push_back("review retained CMake utilities");
        for (auto &[name, origin] : doc.at("origins").items())
            if (!origin.at("install").empty())
                outstanding.push_back(name + " installation");
        print_report({{"review", outstanding},
                      {"scope", "selected build and test targets only"},
                      {"cmakeDeleted", false}});
        return outstanding.empty() ? 0 : 1;
    }
    if (opt.arg != "apply" || doc.at("plan") != opt.baseline)
        fail("migration", "--plan must match the exported candidate digest");
    auto file = journal(root, opt.baseline);
    fs::create_directories(file.parent_path());
    Lock lock(local(root, ".cx/build.lock", "lock"));
    if (fs::exists(file) || fs::is_symlink(file))
        fail("migration", "plan already staged");
    for (auto &[name, _] : doc.at("files").items()) {
        auto f = managed(root, name);
        if (fs::exists(f) || fs::is_symlink(f))
            fail("migration", "will not overwrite " + name);
    }
    write(file, doc.dump(2) + "\n");
    try {
        for (auto &[name, digest] : doc.at("files").items()) {
            auto f = managed(root, name);
            auto body = read(managed(candidate, name));
            if (hash(body) != digest.get<string>() || fs::exists(f))
                fail("migration", "concurrent edit for " + name);
            write(f, body);
        }
    } catch (...) {
        rollback(root, doc);
        fs::remove(file);
        throw;
    }
    print_report(
        {{"applied", opt.baseline}, {"cmakeDeleted", false}, {"files", doc.at("files").size()}});
    return 0;
}
} // namespace cx
