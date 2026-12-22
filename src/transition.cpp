#include "cx.hpp"
#include "migration_ir.hpp"
#include "migration_install.hpp"
#include "migration_reference.hpp"
#include <algorithm>
#include <regex>
#include <sstream>

namespace cx {
namespace {
void print_report(const string &action, Json data) {
    data["format"] = "cx-migration-action/1";
    data["schema"] = 1;
    data["command"] = "migrate";
    data["action"] = action;
    cout << data.dump(2) << "\n";
}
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
    if (!doc.at("files").contains("cx.toml") ||
        (doc.at("inputs").empty() && doc.value("generated", Json::object()).empty()))
        fail("migration", "incomplete plan");
    return doc;
}
Path managed(const Path &root, const string &file, bool staging = false) {
    static const std::regex manifest(R"((cx\.toml|cx-members/[a-z][a-zA-Z0-9_-]*/cx\.toml))");
    if (!(staging && file == "cx.lock") && !std::regex_match(file, manifest) &&
        !file.starts_with("cx-generated/"))
        fail("migration", "invalid managed path " + file);
    auto p = local(root, file, "managed path");
    if (p != root / path(file) || fs::is_symlink(root / path(file)))
        fail("migration", "unsafe path " + file);
    return p;
}
bool same(const Path &file, const string &expected) {
    return fs::is_regular_file(file) && !fs::is_symlink(file) && file_hash(file) == expected;
}
Json differences(const Json &doc, const Path &original, const Path &candidate, const Options &opt) {
    Json changes = Json::array();
    for (auto &[file, digest] : doc.at("inputs").items()) {
        if (!same(local(candidate, file, "candidate source"), digest))
            changes.push_back("candidate/" + file);
        if (!same(local(original, file, "original source"), digest))
            changes.push_back("source/" + file);
    }
    if (doc.contains("frontend")) {
        for (auto &[file, digest] : doc.at("sourceInputs").items())
            if (!same(local(original, file, "source input"), digest))
                changes.push_back("source/" + file);
        Path graph;
        if (!doc.at("buildInputs").empty()) {
            if (opt.from_builds.size() != 1)
                fail("migration", "this candidate needs its original Ninja --from-build directory");
            graph = fs::canonical(path(opt.from_builds.at(0)));
            if (hash(u8(graph)) != doc.at("buildId").get<string>())
                fail("migration", "Ninja build tree identity differs");
            for (auto &[file, digest] : doc.at("buildInputs").items())
                if (!same(local(graph, file, "Ninja input"), digest))
                    changes.push_back("build/" + file);
        }
        for (auto &[file, kind] : doc.at("probes").items()) {
            for (auto &[type, expected] : kind.items()) {
                const bool external = type == "build-entry";
                const auto &base = external ? graph : original;
                if (base.empty())
                    fail("migration", "missing Ninja tree for a build probe");
                auto f = local(base, file, "migration probe");
                bool found = type == "directory" ? fs::is_directory(f)
                             : type == "entry" || external ? fs::exists(f)
                                                          : fs::is_regular_file(f);
                if (found != expected.get<bool>() || f != base / path(file) || fs::is_symlink(f))
                    changes.push_back((external ? "build-probe/" : "probe/") + file);
            }
        }
        for (auto &rule : doc.at("globs")) {
            auto &at = rule.at("origin");
            migration::Location origin{at.at("file"), at.at("line"), at.at("column")};
            auto names = doc.at("frontend") == "xmake"
                             ? migration::xmake_glob(original, rule.at("pattern"),
                                                     rule.at("directories"), origin)
                             : migration::glob(original, rule.at("pattern"), rule.at("recursive"),
                                               rule.at("directories"), origin);
            if (Json(names) != rule.at("matches"))
                changes.push_back("glob/" + rule.at("pattern").get<string>());
        }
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
Path verification_file(const Path &candidate) {
    auto f = local(candidate, ".cx/verified-migration.json", "verification record");
    if (f != candidate / ".cx/verified-migration.json" || fs::is_symlink(f))
        fail("migration", "unsafe candidate verification record");
    return f;
}
Json generator_constraints(const Path &root, const Json &doc, const Options &opt,
                           const Json &changes) {
    auto constraints = doc.value("generatorConstraints", Json::array());
    if (!constraints.is_array())
        fail("migration", "invalid generator constraint record");
    // Re-read the declared Ninja manifests before execution approval, including
    // legacy receipts which predate this field. This is static interpretation;
    // no producer program or undeclared external input is evaluated.
    if (doc.value("frontend", "") == "ninja" && changes.empty()) {
        Options selected = opt;
        selected.arg = "ninja";
        selected.migration_entry = doc.at("entry");
        selected.profile = doc.at("profile");
        selected.migration_targets = doc.at("requested").get<Strings>();
        selected.migration_rules = doc.at("rules");
        migration::Context context(root, selected);
        constraints = migration::generator_constraints(migration::parse_ninja(context));
    }
    std::set<string> changed;
    for (const auto &item : changes)
        changed.insert(item.get<string>());
    const auto differs = [&](const string &logical) {
        const bool build = logical.starts_with("$build/");
        const auto name = build ? logical.substr(7) : logical;
        return changed.contains((build ? "build/" : "source/") + name) ||
               changed.contains((build ? "build-probe/" : "probe/") + name);
    };
    for (auto &constraint : constraints) {
        bool drift = false;
        for (const auto &[file, _] : constraint.at("manifestInputs").items())
            drift |= differs(file);
        for (const auto &input : constraint.at("inputs"))
            if (input.at("boundary") != "outside")
                drift |= differs(input.at("path").get<string>());
        constraint["freshness"] = drift ? "changed" : "unverified";
    }
    return constraints;
}
void reject_generators(const Path &candidate, const Json &doc, const Options &opt,
                       const Json &constraints) {
    if (constraints.empty())
        return;
    if (opt.arg == "verify") {
        const auto record = verification_file(candidate);
        if (fs::exists(record))
            write(record, Json{{"plan", doc.at("plan")}, {"canStage", false},
                               {"reason", "unverified-manifest-regeneration"}}.dump() + "\n");
    }
    const auto &first = constraints.front();
    const auto &at = first.at("origin");
    migration::Location origin{at.at("file"), at.at("line"), at.at("column")};
    try {
        origin.error("migrate " + opt.arg + " cannot approve manifest regeneration rule " +
                     first.at("rule").get<string>() + "; producer freshness is " +
                     first.at("freshness").get<string>() + ". This is a partial graph, not a "
                     "verified executable configuration. CX does not run the upstream producer; "
                     "a supported, verified producer contract is required.", "generator");
    } catch (internal::Failure &error) {
        error.evidence["generatorConstraints"] = constraints;
        error.evidence["generatorFreshnessVerified"] = false;
        error.evidence["canStage"] = false;
        error.evidence["upstreamExecuted"] = false;
        throw;
    }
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
    auto frontend = doc.value("frontend", "cmake");
    if (frontend != "cmake" && frontend != "ninja" && frontend != "xmake")
        fail("migration", "unknown source language in receipt");
    if (frontend == "xmake" && !opt.from_builds.empty())
        fail("migration", "xmake.lua verification uses the candidate only. Omit --from-build.");
    const auto profiles = doc.at("configurations").get<Strings>();
    auto record = verification_file(candidate);
    if (!opt.input_files.empty()) {
        if (frontend == "cmake" && !opt.from_builds.empty())
            fail("migration", "choose read-only --reference-commands or a CMake --from-build run");
        for (auto spec : opt.input_files) {
            for (const auto &profile : profiles)
                if (spec.starts_with(profile + "=")) {
                    spec.erase(0, profile.size() + 1);
                    break;
                }
            if (!spec.empty()) {
                auto database = fs::weakly_canonical(fs::absolute(path(spec)));
                if (inside(candidate / ".cx", database) || database == candidate / "cx.lock")
                    fail("migration", "keep reference records outside the candidate build state");
            }
        }
        result["scope"] = "candidate build, selected tests and recorded compile settings only";
    }
    // A failed or interrupted verification must not leave an earlier
    // approval for this candidate in effect.
    if (fs::exists(record))
        write(record, Json{{"plan", doc.at("plan")}, {"canStage", false}}.dump() + "\n");
    auto databases = migration::read_command_databases(opt.input_files, profiles);
    for (const auto &name : profiles) {
        Strings flags = {"--workspace"};
        if (doc.contains("imports")) {
            if (!fs::is_regular_file(candidate / "cx.lock") ||
                fs::is_symlink(candidate / "cx.lock"))
                fail("migration", "run cx fetch --workspace in the candidate to lock the mapped "
                                  "dependencies first");
            flags.emplace_back("--offline");
            flags.emplace_back("--locked");
            result["dependencies"] = "offline";
        }
        if (name == "Release" && (doc.at("configurations").size() > 1 || doc.contains("frontend")))
            flags.emplace_back("--release");
        if (opt.jobs)
            flags.insert(flags.end(), {"-j", std::to_string(opt.jobs)});
        auto args = flags;
        args.insert(args.begin(), "build");
        auto build = run_process(this_exe(), args, candidate);
        if (build.status)
            fail("migration", "candidate build failed for " + name + "\n" + build.err);
        auto &profile = result["profiles"][name];
        string preset_generator;
        if (doc.contains("configurePresets"))
            for (const auto &preset : doc.at("configurePresets").at("selected"))
                if (preset.at("configuration") == name) {
                    profile["configurePreset"] = preset.at("name");
                    preset_generator = preset.at("generator");
                }
        profile["build"] = "pass";
        profile["baseline"] = "not-run";
        auto snapshot = load_snapshot(candidate, "build");
        for (auto &[id, _] : snapshot.at("outputs").items()) {
            if (doc.at("origins").contains(id))
                continue;
            const auto &node = snapshot.at("plan").at("packages").at(id);
            if (!doc.contains("imports") || !node.at("registry").contains("model"))
                fail("migration", "unexpected build output " + id);
            profile["dependencyOutputs"].push_back(id);
        }
        if (snapshot.at("outputs").size() < doc.at("origins").size())
            fail("migration", "incomplete build outputs");
        for (auto &[alias, t] : doc.at("origins").items()) {
            auto output = path(snapshot.at("outputs").at(alias));
            const auto &product = t.contains("profiles") ? t.at("profiles").at(name) : t;
            if (!inside(candidate, output) ||
                u8(output.filename()) != product.at("output").get<string>() ||
                !fs::is_regular_file(output))
                fail("migration", "missing output for " + alias);
            profile["outputs"][alias] = {{"name", product.at("output")},
                                         {"sha256", file_hash(output)}};
        }
        if (!databases.empty())
            profile["referenceCommands"] = migration::compare_commands(
                databases, name, fs::canonical(fs::current_path()), candidate, doc, snapshot);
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
        if (frontend != "cmake")
            continue;
        for (auto &dir : opt.from_builds) {
            auto base = fs::canonical(path(dir));
            if (!fs::is_directory(base))
                fail("migration", "missing baseline build");
            auto cache = base / "CMakeCache.txt";
            if (!fs::is_regular_file(cache) || fs::is_symlink(cache))
                fail("migration", "missing baseline cache");
            constexpr std::string_view marker = "CMAKE_HOME_DIRECTORY:INTERNAL=";
            constexpr std::string_view multi = "CMAKE_CONFIGURATION_TYPES:";
            Path home;
            string generator;
            bool found_home = false, supports = false;
            std::istringstream entries(read(cache));
            for (string line; std::getline(entries, line);) {
                if (line.ends_with('\r'))
                    line.pop_back();
                if (line.starts_with(marker)) {
                    if (found_home)
                        fail("migration", "ambiguous baseline source directory");
                    home = path(line.substr(marker.size()));
                    found_home = true;
                } else if (line.starts_with("CMAKE_GENERATOR:INTERNAL=")) {
                    if (!generator.empty())
                        fail("migration", "ambiguous baseline generator");
                    generator = line.substr(line.find('=') + 1);
                } else if (line == "CMAKE_BUILD_TYPE:STRING=" + name) {
                    supports = true;
                } else if (line.starts_with(multi) && line.contains('=')) {
                    auto modes = migration::split(line.substr(line.find('=') + 1));
                    if (std::ranges::find(modes, name) != modes.end())
                        supports = true;
                }
            }
            auto selected = fs::canonical(fs::current_path());
            if (doc.contains("frontend")) {
                // A nested --file selects CMake's home directory without
                // reducing the source boundary recorded in the receipt.
                selected = local(selected, doc.at("entry"), "CMake entry").parent_path();
            }
            std::error_code ec;
            if (!home.is_absolute() || !fs::equivalent(home, selected, ec) || ec)
                fail("migration", "baseline source root differs from the selected project");
            if (!supports)
                continue;
            if (!preset_generator.empty() && generator != preset_generator)
                fail("migration", "baseline generator differs from the selected preset");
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
                const auto &product = t.contains("profiles") ? t.at("profiles").at(name) : t;
                for (auto &file : product.at("artifacts").get<Strings>()) {
                    auto old = local(base, file, "baseline artifact");
                    if (fs::is_regular_file(old) &&
                        u8(old.filename()) == product.at("output").get<string>()) {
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
    if (doc.contains("imports"))
        result["lock"] = file_hash(local(candidate, "cx.lock", "candidate lock"));
    result["testsRequired"] = !expected.empty();
    result["canStage"] = expected.empty() || opt.allow_tests;
    if (!databases.empty())
        migration::recheck_command_databases(databases, result);
    write(verification_file(candidate), result.dump(2) + "\n");
    return result;
}
Path journal(const Path &root, const string &key) {
    if (!std::regex_match(key, std::regex("^[a-f0-9]{64}$")))
        fail("migration", "expected a full plan digest");
    return local(root, ".cx/migrations/" + key + ".json", "migration receipt");
}
Json staged_files(const Json &doc) {
    auto files = doc.at("files");
    if (files.contains("cx.lock"))
        fail("migration", "a package lock must be created by fetch and verified before staging");
    if (doc.contains("stagedLock")) {
        if (!doc.contains("imports"))
            fail("migration", "unexpected lock receipt");
        files["cx.lock"] = doc.at("stagedLock");
    }
    return files;
}
void rollback(const Path &original, const Json &doc) {
    auto files = staged_files(doc);
    for (auto &[name, digest] : files.items()) {
        auto f = managed(original, name, true);
        if (fs::exists(f) && !same(f, digest))
            fail("migration", "preserving edits to " + name + ". Review before rollback.");
    }
    for (auto &[name, digest] : files.items()) {
        auto f = managed(original, name, true);
        if (same(f, digest))
            fs::remove(f);
    }
}
} // namespace
int migration::install_check(const Options &opt, const InstallInputs &inputs) {
    if (opt.source.empty() || inputs.reference_prefix.empty() || inputs.candidate_prefix.empty())
        fail("arguments", "use migrate install-check CANDIDATE --reference-prefix DIR "
                          "--candidate-prefix DIR");
    if (opt.allow_build || opt.allow_tests || opt.format_check || !opt.out.empty() ||
        !opt.baseline.empty() || !opt.migration_entry.empty() || !opt.migration_defines.empty() ||
        !opt.migration_targets.empty() || !opt.candidates.empty() || !opt.input_files.empty() ||
        !opt.rules_file.empty() || !opt.with.empty() || opt.jobs)
        fail("arguments", "install-check only reads a candidate and pre-staged files");
    auto root = fs::canonical(fs::current_path());
    auto candidate = install_directory(opt.source);
    auto doc = read_receipt(candidate);
    if (doc.at("sourceId") != hash(u8(root)))
        fail("migration", "run install-check from the original source directory");
    if (!opt.from_builds.empty() && doc.value("buildInputs", Json::object()).empty())
        fail("arguments", "only an external Ninja graph needs --from-build for install-check");
    const auto profiles = doc.at("configurations").get<Strings>();
    string selected;
    for (const auto &profile : profiles)
        if (lower(profile) == lower(opt.profile) || (opt.profile.empty() && profiles.size() == 1))
            selected = profile;
    if (selected.empty())
        fail("arguments", "choose one of the candidate configurations with --config");
    if (!differences(doc, root, candidate, opt).empty())
        fail("migration", "source or candidate changed. Inspect migrate diff first");
    auto report = compare_installations(inputs, doc, selected, verification_file(candidate));
    if (read_receipt(candidate) != doc || !differences(doc, root, candidate, opt).empty())
        fail("migration", "source or candidate changed during install-check");
    if (opt.json) {
        cout << report.dump(2) << "\n";
    } else {
        cout << "Staged files (" << selected << "): " << report.at("status").get<string>() << "\n";
        auto &counts = report.at("counts");
        cout << counts.at("identical") << " identical, " << counts.at("changed") << " changed, "
             << counts.at("missing") << " missing, " << counts.at("extra") << " extra, "
             << counts.at("absent") << " absent on both sides, " << counts.at("uncovered")
             << " uncovered, " << counts.at("manifestIssues") << " manifest issues\n";
        for (const auto &item : report.at("files"))
            if (item.at("status") != "identical" || !item.at("issues").empty())
                cout << item.at("status").get<string>() << " " << item.at("path").get<string>()
                     << " " << join(item.at("issues").get<Strings>(), ", ") << "\n";
        if (report.at("omitted") != 0)
            cout << report.at("omitted") << " additional entries omitted\n";
        cout << "Compared pre-staged files only. ABI, installation and downstream use remain "
                "unverified. Use --json for digests and product evidence.\n";
    }
    return report.at("status") == "match" ? 0 : 1;
}

int migration_action(const Options &opt) {
    auto root = fs::canonical(fs::current_path());
    if (opt.arg == "rollback") {
        auto file = journal(root, opt.source);
        if (!fs::is_regular_file(file) || fs::is_symlink(file))
            fail("migration", "missing migration receipt");
        Lock lock(local(root, ".cx/build.lock", "lock"));
        auto doc = Json::parse(read(file));
        Json lock_hash;
        if (doc.contains("stagedLock")) {
            auto receipt = doc.at("receipt");
            doc.erase("receipt");
            if (receipt != hash(doc.dump()))
                fail("migration", "changed staged lock receipt");
            lock_hash = doc.at("stagedLock");
            doc.erase("stagedLock");
        }
        auto version = doc.at("plan");
        doc.erase("plan");
        if (hash(doc.dump()) != opt.source || version != opt.source ||
            doc.at("sourceId") != hash(u8(root)))
            fail("migration", "invalid rollback receipt");
        if (!lock_hash.is_null())
            doc["stagedLock"] = lock_hash;
        rollback(root, doc);
        fs::remove(file);
        print_report(opt.arg, {{"rolledBack", opt.source}});
        return 0;
    }
    if (opt.source.empty())
        fail("migration", "specify the exported candidate directory");
    auto candidate = fs::canonical(path(opt.source));
    auto doc = read_receipt(candidate);
    if (doc.at("sourceId") != hash(u8(root)))
        fail("migration", "the source directory identity differs");
    auto changes = differences(doc, root, candidate, opt);
    if (opt.arg == "diff") {
        auto constraints = generator_constraints(root, doc, opt, changes);
        print_report(opt.arg, {{"plan", doc.at("plan")}, {"changed", changes},
                               {"generatorConstraints", constraints}});
        return changes.empty() ? 0 : 1;
    }
    if (opt.arg == "refresh") {
        if (opt.out.empty() || (!doc.contains("frontend") && opt.from_builds.empty()))
            fail("migration", "refresh needs a new --out directory and the original graph inputs");
        if (doc.contains("frontend") && doc.at("frontend") != "ninja" && !opt.from_builds.empty())
            fail("migration", "refresh a source-based candidate without --from-build");
        for (auto &[file, digest] : doc.at("files").items())
            if (!same(managed(candidate, file), digest))
                fail("migration", "candidate manifests were edited. Merge them before refreshing.");
        Options next = opt;
        next.arg = doc.value("frontend", "cmake");
        if (doc.contains("frontend")) {
            if (next.migration_entry.empty())
                next.migration_entry = doc.at("entry");
            if (next.migration_defines.empty())
                next.migration_defines = doc.at("defines").get<Strings>();
            if (next.profile.empty() && opt.rules_file.empty() && opt.candidates.empty())
                next.profile = doc.at("profile");
            if (next.candidates.empty() && doc.contains("configurePresets"))
                for (const auto &preset : doc.at("configurePresets").at("selected"))
                    next.candidates.push_back(preset.at("name").get<string>());
        }
        next.source = u8(root);
        if (opt.rules_file.empty()) {
            next.migration_rules = doc.value("rules", Json::object());
            if (next.migration_targets.empty())
                next.migration_targets =
                    doc.at(doc.contains("frontend") ? "requested" : "selected").get<Strings>();
            if (next.with.empty())
                next.with = doc.at(doc.contains("frontend") ? "versionOverride" : "version");
        }
        return migrate_cmake(next);
    }
    reject_generators(candidate, doc, opt, generator_constraints(root, doc, opt, changes));
    if (!changes.empty())
        fail("migration", "input changed since export: " + changes.dump());
    if (opt.arg == "verify") {
        auto result = verify(candidate, doc, opt);
        const bool compared = result.value("referenceCommandsPassed", true);
        print_report(opt.arg, std::move(result));
        return compared ? 0 : 1;
    }
    auto report = verification_file(candidate);
    if (!fs::is_regular_file(report))
        fail("migration", "verify this candidate first");
    auto verification = Json::parse(read(report));
    if (verification.at("plan") != doc.at("plan") || !verification.at("canStage").get<bool>())
        fail("migration", "verification incomplete or belongs to another candidate");
    if (doc.contains("imports") &&
        (!verification.contains("lock") || !same(candidate / "cx.lock", verification.at("lock"))))
        fail("migration", "the candidate dependency lock changed. Verify again.");
    if (doc.contains("stagedLock") || doc.contains("receipt"))
        fail("migration", "unexpected staging data in candidate");
    if (doc.contains("imports")) {
        doc["stagedLock"] = verification.at("lock");
        doc["receipt"] = hash(doc.dump());
    }
    auto files = staged_files(doc);
    if (opt.arg == "finalize") {
        if (!opt.format_check)
            fail("migration", "finalization is read only. Use finalize <candidate> --check");
        Json outstanding = Json::array();
        for (auto &[name, digest] : files.items())
            if (!same(managed(root, name, true), digest))
                outstanding.push_back(name);
        for (auto &[name, config] : verification.at("profiles").items())
            if (config.at("baseline") == "not-run")
                outstanding.push_back(name + " baseline");
        if (doc.contains("frontend") && !doc.at("notes").empty())
            outstanding.push_back("review source interpretation assumptions");
        if (doc.contains("retainedUtilities"))
            outstanding.push_back("review retained CMake utilities");
        for (auto &[name, origin] : doc.at("origins").items())
            if (!origin.at("install").empty())
                outstanding.push_back(name + " installation");
        print_report(opt.arg, {{"review", outstanding},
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
    for (auto &[name, _] : files.items()) {
        auto f = managed(root, name, true);
        if (fs::exists(f) || fs::is_symlink(f))
            fail("migration", "will not overwrite " + name);
    }
    write(file, doc.dump(2) + "\n");
    try {
        for (auto &[name, digest] : files.items()) {
            auto f = managed(root, name, true);
            auto body = read(managed(candidate, name, true));
            if (hash(body) != digest.get<string>() || fs::exists(f) || fs::is_symlink(f))
                fail("migration", "concurrent edit for " + name);
            write(f, body);
        }
    } catch (...) {
        rollback(root, doc);
        fs::remove(file);
        throw;
    }
    print_report(opt.arg,
                 {{"applied", opt.baseline}, {"cmakeDeleted", false}, {"files", files.size()}});
    return 0;
}
} // namespace cx
