#include "manifest.hpp"
#include <iostream>
#include "migration_ir.hpp"
#include "migration_json.hpp"
#include "upstream.hpp"
#include <algorithm>
#include <optional>
#include <regex>
#include <sstream>

namespace cx {
namespace {
constexpr auto reply_dir = ".cmake/api/v1/reply";
// A reply is untrusted data. Never run commands, read project-specified scripts or
// follow a jsonFile outside the selected build's reply directory.
struct Reader {
    Path build, reply, root;
    size_t remaining = 128 * 1024 * 1024, files = 0;
    Json json(const Path &dir, const string &name) {
        if (name.empty() || name.size() > 255 || name.find('\0') != string::npos ||
            path(name).filename() != path(name) || !name.ends_with(".json"))
            fail("cmake", "unsafe reply reference");
        auto file = local(dir, name, "CMake JSON");
        if (fs::is_symlink(dir / path(name)) || !fs::is_regular_file(file))
            fail("cmake", "missing or linked " + name);
        auto n = fs::file_size(file);
        if (++files > 30000 || n > 32 * 1024 * 1024 || n > remaining)
            fail("cmake", "reply exceeds analysis limits");
        remaining -= n;
        auto body = read(file);
        try {
            return migration::parse_migration_json(
                body, {migration::JsonRoot::object, 100000, 96, 3000000});
        } catch (migration::JsonIssue issue) {
            if (issue == migration::JsonIssue::duplicate)
                fail("cmake", "duplicate key in CMake reply");
            if (issue == migration::JsonIssue::limit)
                fail("cmake", "reply exceeds parser limits");
            fail("cmake", "invalid CMake reply JSON object");
        }
    }
    Json load(const Json &ref) { return json(reply, ref.at("jsonFile").get<string>()); }
    Json current() {
        if (!inside(build, reply) || !fs::is_directory(reply))
            fail("cmake", "no File API reply under " + u8(build) +
                              ". Request codemodel-v2 in a separate build tree first.");
        string latest, stamp;
        int count = 0;
        for (const auto &e : fs::directory_iterator(reply)) {
            if (++count > 80000)
                fail("cmake", "too many reply files");
            string name = u8(e.path().filename());
            if (!name.ends_with(".json") ||
                (!name.starts_with("index-") && !name.starts_with("error-")))
                continue;
            if (name.substr(6) > stamp || (name.substr(6) == stamp && name.starts_with("error-"))) {
                stamp = name.substr(6);
                latest = name;
            }
        }
        if (latest.empty())
            fail("cmake", "no File API index under " + u8(build));
        if (latest.starts_with("error-"))
            fail("cmake",
                 "latest CMake generation failed (" + latest + "). Old evidence was ignored.");
        return json(reply, latest);
    }
    string display(const string &file) const {
        auto p = path(file);
        if (!p.is_absolute())
            return u8(p.lexically_normal());
        auto rel = p.lexically_relative(root);
        auto generated = p.lexically_relative(build);
        if (!generated.empty() && *generated.begin() != "..")
            return "$build/" + u8(generated);
        if (!rel.empty() && *rel.begin() != "..")
            return u8(rel);
        return "$external/" + u8(p.filename());
    }
    Json origin(const Json &target, const Json &field) const {
        if (!target.contains("backtraceGraph") || !field.contains("backtrace"))
            return nullptr;
        auto &graph = target.at("backtraceGraph");
        auto &bt = graph.at("nodes").at(field.at("backtrace").get<size_t>());
        Json data = {
            {"file", display(graph.at("files").at(bt.at("file").get<size_t>()).get<string>())},
            {"line", bt.value("line", 0)}};
        if (bt.contains("command"))
            data["command"] = graph.at("commands").at(bt.at("command").get<size_t>());
        return data;
    }
    static string protect(const string &raw) {
        static const std::regex secret("password|passwd|pwd|token|secret|api[_-]?key|credential|"
                                       "private[_-]?key|authorization|bearer|://",
                                       std::regex_constants::icase);
        if (std::regex_search(raw, secret))
            return "[redacted]";
        return raw;
    }
    Json describe(const Json &obj) const {
        string type = obj.at("type");
        Json row = {{"name", obj.at("name")},
                    {"id", obj.at("id")},
                    {"type", type},
                    {"origin", origin(obj, obj)},
                    {"sources", Json::array()},
                    {"dependencies", Json::array()},
                    {"compileGroups", Json::array()},
                    {"link", Json::array()},
                    {"install", Json::array()},
                    {"review", Json::array()}};
        row["candidate"] = type == "EXECUTABLE"          ? "app-or-test"
                           : type == "STATIC_LIBRARY"    ? "static"
                           : type == "SHARED_LIBRARY"    ? "shared"
                           : type == "OBJECT_LIBRARY"    ? "objects"
                           : type == "INTERFACE_LIBRARY" ? "interface"
                                                         : "retain-cmake";
        if (row["candidate"] != "app-or-test")
            row["review"].push_back("check visible usage requirements and delivery contract");
        for (auto &dep : obj.value("dependencies", Json::array()))
            row["dependencies"].push_back(dep.at("id"));
        for (auto &s : obj.value("sources", Json::array())) {
            Json source = {{"path", display(s.at("path"))},
                           {"generated", s.value("isGenerated", false)}};
            if (s.contains("compileGroupIndex"))
                source["compileGroup"] = s.at("compileGroupIndex");
            if (s.contains("fileSetIndex"))
                source["fileSet"] = s.at("fileSetIndex");
            if (s.contains("fileSetIndexes"))
                source["fileSets"] = s.at("fileSetIndexes");
            row["sources"].push_back(source);
            if (s.value("isGenerated", false))
                row["review"].push_back("generated input: verify host tool and byproducts");
        }
        for (auto &group : obj.value("compileGroups", Json::array())) {
            Json g = {{"language", group.at("language")},
                      {"defines", Json::array()},
                      {"includes", Json::array()},
                      {"flags", Json::array()},
                      {"sources", group.value("sourceIndexes", Json::array())}};
            if (group.contains("languageStandard"))
                g["standard"] = group.at("languageStandard").at("standard");
            if (g.at("language") != "CXX" ||
                (g.value("standard", "") != "23" && g.value("standard", "") != "26" &&
                 g.value("standard", "") != "29"))
                row["review"].push_back("language mode requires review");
            for (auto &d : group.value("defines", Json::array()))
                g["defines"].push_back(
                    {{"value", protect(d.at("define"))}, {"origin", origin(obj, d)}});
            for (auto &i : group.value("includes", Json::array()))
                g["includes"].push_back({{"path", display(i.at("path"))},
                                         {"system", i.value("isSystem", false)},
                                         {"origin", origin(obj, i)}});
            for (auto &a : group.value("compileCommandFragments", Json::array())) {
                auto value = protect(a.at("fragment"));
                g["flags"].push_back(value);
                if (value.find("-O3") != string::npos)
                    row["review"].push_back("observed -O3 differs from the CX -O2 release default");
                if (value.find("gnu++") != string::npos)
                    row["review"].push_back("GNU language extensions");
            }
            row["compileGroups"].push_back(g);
        }
        if (obj.contains("link"))
            for (auto &f : obj.at("link").value("commandFragments", Json::array()))
                row["link"].push_back(
                    {{"role", f.at("role")}, {"value", protect(f.at("fragment"))}});
        if (obj.contains("install"))
            for (auto &d : obj.at("install").at("destinations"))
                row["install"].push_back(display(d.at("path")));
        return row;
    }
    Json report(const Strings &selected, const string &filter) {
        auto index = current();
        Json ref = nullptr;
        for (const auto &object : index.at("objects")) {
            if (object.at("kind") != "codemodel" || object.at("version").at("major") != 2)
                continue;
            if (ref.is_null() || ref.at("version").at("minor") < object.at("version").at("minor"))
                ref = object;
        }
        if (ref.is_null())
            fail("cmake", "File API index does not include codemodel v2");
        auto cm = load(ref);
        auto check = [&](const string &key, const Path &actual) {
            auto claimed = path(cm.at("paths").at(key));
            if (!claimed.is_absolute() || claimed.lexically_normal() != actual.lexically_normal())
                fail("cmake", "File API " + key + " path does not match selected directory");
        };
        check("source", root);
        check("build", build);
        Json result = {{"build", u8(build.filename())},
                       {"codemodel", cm.at("version")},
                       {"generator", index.at("cmake").at("generator").at("name")},
                       {"configs", Json::array()},
                       {"tests", Json::array()},
                       {"testDiscovery", "not-collected"}};
        for (auto &object : index.at("objects"))
            if (object.at("kind") == "toolchains" && object.at("version").at("major") == 1) {
                auto toolchains = load(object);
                for (const auto &tc : toolchains.at("toolchains"))
                    if (tc.at("language") == "CXX" && tc.contains("compiler")) {
                        result["compiler"] = tc.at("compiler").value("id", "");
                        result["compilerVersion"] = tc.at("compiler").value("version", "");
                    }
            }
        // When CMake omits -std, the mode that actually compiled the sources
        // comes from the compiler probe in this build tree. Read only literal
        // assignments, never evaluate CMake code or consult another compiler.
        auto version = index.at("cmake").value("version", Json::object()).value("string", "");
        if (std::regex_match(version, std::regex("[0-9]+[.][0-9]+[.][0-9]+([.-][A-Za-z0-9-]+)*"))) {
            auto probe = build / "CMakeFiles" / version / "CMakeCXXCompiler.cmake";
            if (fs::is_regular_file(probe) && !fs::is_symlink(probe) && inside(build, probe) &&
                fs::file_size(probe) < 1024 * 1024) {
                auto data = read(probe);
                std::istringstream lines(data);
                static const std::regex assignment(
                    R"cx(^set\(CMAKE_CXX_(COMPILER_ID|COMPILER_VERSION|STANDARD_COMPUTED_DEFAULT|EXTENSIONS_COMPUTED_DEFAULT) "([A-Za-z0-9.+_-]+)"\)\r?$)cx");
                std::map<string, string> fields;
                bool unique = true;
                for (string row; std::getline(lines, row);) {
                    std::smatch match;
                    if (std::regex_match(row, match, assignment) &&
                        !fields.emplace(match[1].str(), match[2].str()).second)
                        unique = false;
                }
                auto mode = fields["STANDARD_COMPUTED_DEFAULT"],
                     ext = fields["EXTENSIONS_COMPUTED_DEFAULT"];
                if (unique && !fields["COMPILER_ID"].empty() &&
                    !fields["COMPILER_VERSION"].empty() &&
                    result.value("compiler", "") == fields["COMPILER_ID"] &&
                    result.value("compilerVersion", "") == fields["COMPILER_VERSION"] &&
                    std::regex_match(mode, std::regex("11|14|17|20|23|26|29")) &&
                    (ext == "ON" || ext == "OFF"))
                    result["compilerDefault"] = {{"cpp", std::stoi(mode)},
                                                 {"gnu", ext == "ON"},
                                                 {"evidence", "CMakeCXXCompiler.cmake"}};
            }
        }
        for (auto &config : cm.at("configurations")) {
            if (!filter.empty() && config.value("name", "") != filter)
                continue;
            std::set<string> matched;
            Json targets = Json::array();
            std::map<string, Json> ids;
            Strings pending;
            size_t utilities = 0;
            for (auto &t : config.at("targets")) {
                string id = t.at("id");
                if (!ids.emplace(id, t).second)
                    fail("cmake", "duplicate target ID");
                if (selected.empty() || std::find(selected.begin(), selected.end(),
                                                  t.at("name").get<string>()) != selected.end()) {
                    pending.push_back(id);
                    matched.insert(t.at("name").get<string>());
                }
            }
            for (auto &name : selected)
                if (!matched.contains(name))
                    fail("cmake", "target " + name + " not found in " + config.value("name", ""));
            std::set<string> visited;
            for (size_t i = 0; i < pending.size(); i++) {
                auto id = pending[i];
                if (!visited.insert(id).second)
                    continue;
                if (!ids.contains(id))
                    fail("cmake", "unresolved dependency: " + id);
                auto obj = load(ids.at(id));
                if (obj.at("id") != id || obj.at("name") != ids.at(id).at("name"))
                    fail("cmake", "target identity mismatch");
                if (obj.at("type") == "UTILITY" && obj.value("isGeneratorProvided", false)) {
                    ++utilities;
                    continue;
                }
                auto row = describe(obj);
                if (obj.contains("artifacts"))
                    for (auto &artifact : obj.at("artifacts"))
                        row["artifacts"].push_back(display(artifact.at("path")));
                if (obj.contains("nameOnDisk"))
                    row["output"] = obj.at("nameOnDisk");
                for (auto &dep : row["dependencies"])
                    if (ids.contains(dep.get<string>()))
                        pending.push_back(dep.get<string>());
                targets.push_back(std::move(row));
            }
            result["configs"].push_back(
                {{"name", config.value("name", "")},
                 {"targets", targets},
                 {"generatorUtilities", utilities},
                 {"abstractTargetCount", config.value("abstractTargets", Json::array()).size()}});
        }
        if (result.at("configs").empty())
            fail("cmake", "no requested configuration in " + u8(build));
        if (fs::exists(build / "ctest.json")) {
            auto ctest = json(build, "ctest.json");
            if (ctest.at("version").at("major") != 1 || ctest.at("kind") != "ctestInfo")
                fail("cmake", "expected CTest JSON v1");
            result["testDiscovery"] = "tree-inventory";
            for (auto &test : ctest.at("tests")) {
                Json t = {{"name", test.at("name")}};
                if (test.contains("command") && !test.at("command").empty())
                    t["program"] = u8(path(test.at("command")[0]).filename());
                if (test.contains("command"))
                    t["argc"] = test.at("command").size();
                for (auto &attr : test.value("properties", Json::array())) {
                    string key = attr.at("name");
                    if (key == "LABELS" || key == "TIMEOUT" || key == "DISABLED" ||
                        key == "WILL_FAIL")
                        t[key] = attr.at("value");
                    else if (key != "WORKING_DIRECTORY")
                        t["unmapped"].push_back(key);
                }
                result["tests"].push_back(t);
            }
        }
        return result;
    }
};
} // namespace
static void configure_migration(Options &opt) {
    if (!opt.rules_file.empty()) {
        auto file = fs::absolute(path(opt.rules_file));
        if (!fs::is_regular_file(file) || fs::is_symlink(file) || fs::file_size(file) > 1024 * 1024)
            fail("migration", "expected a TOML rules file under 1 MiB");
        opt.migration_rules = parse_toml(read(file), u8(file));
    }
    auto &cfg = opt.migration_rules;
    auto fields = [](const Json &object, const std::set<string> &names, const string &context) {
        if (!object.is_object())
            fail("migration", context + " must be a table");
        for (auto &[key, _] : object.items())
            if (!names.contains(key))
                fail("migration", "unknown " + context + " field " + key);
    };
    fields(cfg, {"select", "package", "default-target", "version", "imports", "registries", "embed"},
           "migration");
    auto string_field = [](const Json &table, const string &key) {
        if (!table.contains(key))
            return string{};
        auto &x = table.at(key);
        if (!x.is_string() || x.get_ref<const string &>().empty() ||
            x.get_ref<const string &>().find_first_of("\r\n") != string::npos)
            fail("migration", key + " must be a nonempty string");
        return x.get<string>();
    };
    if (cfg.contains("embed")) {
        const auto &rules = cfg.at("embed");
        if (opt.arg != "ninja" || !rules.is_object() || rules.empty() || rules.size() > 128)
            fail("migration", "embed requires a table of reviewed Ninja rule names");
        static const std::regex id("[A-Za-z0-9_.-]{1,128}"), digest("[0-9a-f]{64}");
        for (const auto &[name, rule] : rules.items()) {
            fields(rule, {"format", "script", "sha256"}, "embed." + name);
            auto script = string_field(rule, "script");
            if (!std::regex_match(name, id) || name == "phony" ||
                string_field(rule, "format") != "c-hex-string" || script.empty() ||
                script.contains('\0') || path(script).has_root_path() ||
                u8(path(script).lexically_normal()) != script || script.starts_with("../") ||
                script == ".." || script == "." || script.find_first_of("\\:") != string::npos ||
                !std::regex_match(string_field(rule, "sha256"), digest))
                fail("migration", "embed rules need a local script, SHA-256 and c-hex-string format");
        }
    }
    if (cfg.contains("imports")) {
        if (!cfg.at("imports").is_object())
            fail("migration", "imports must map aliases to packages");
        std::set<string> targets;
        Json sample = {{"name", "importer"}, {"dependencies", Json::object()}};
        for (auto &[name, spec] : cfg.at("imports").items()) {
            if (!std::regex_match(name, std::regex("[a-z][A-Za-z0-9_-]{0,62}")))
                fail("migration", "invalid dependency alias");
            fields(spec, {"target", "package", "dependency", "adapter"}, "imports." + name);
            auto target = string_field(spec, "target"), pkg = string_field(spec, "package");
            if (target.empty() || !targets.insert(target).second ||
                (opt.arg == "cmake" && pkg.empty()))
                fail("migration", "imports need a unique target and a CMake package name");
            auto coordinate_text = string_field(spec, "dependency");
            auto locator = coordinate(coordinate_text);
            if (locator.registry.empty() || locator.version.empty())
                fail("migration", "imports." + name + " needs a registry-qualified version");
            sample["dependencies"][name] = coordinate_text;
            if (spec.contains("adapter"))
                sample["adapters"][name] = spec.at("adapter");
            if (migration::credential(spec.dump()))
                fail("migration-private", "sensitive import rule");
        }
        (void)manifest_document(sample);
    }
    if (cfg.contains("registries")) {
        if (!cfg.contains("imports"))
            fail("migration", "registries require explicit import rules");
        for (auto &[id, record] : cfg.at("registries").items()) {
            if (record.contains("git")) {
                auto git = string_field(record, "git");
                if (git.find_first_of("@?#") != string::npos || !git.starts_with("https://"))
                    fail("migration", "migration registry URLs require credential-free HTTPS");
            }
        }
        (void)manifest_document({{"workspace", {{"default", "app"}, {"members", {{"app", "app"}}}}},
                                 {"registries", cfg.at("registries")}},
                                true);
    }
    string_field(cfg, "default-target");
    if (opt.with.empty())
        opt.with = string_field(cfg, "version");
    if (cfg.contains("select")) {
        auto &select = cfg.at("select");
        fields(select, {"roots", "config"}, "select");
        if (select.contains("roots")) {
            auto &roots = select.at("roots");
            if (!roots.is_array() || roots.empty())
                fail("migration", "select.roots must be a nonempty array");
            for (auto &root : roots)
                if (!root.is_string() || root == "" || root.get<string>().starts_with('-'))
                    fail("migration", "invalid select.roots entry");
            if (opt.migration_targets.empty())
                opt.migration_targets = roots.get<Strings>();
        }
        if (opt.profile.empty())
            opt.profile = string_field(select, "config");
    }
    if (cfg.contains("package")) {
        if (!cfg.at("package").is_object())
            fail("migration", "package must be a table of target names");
        for (auto &[target, item] : cfg.at("package").items()) {
            if (target.empty())
                fail("migration", "empty target name");
            fields(item, {"name", "alias", "version"}, "package." + target);
            for (auto field : {"name", "alias"})
                if (item.contains(field)) {
                    auto name = string_field(item, field);
                    if (!std::regex_match(name, std::regex("[a-z][A-Za-z0-9_-]{0,62}")))
                        fail("migration", "invalid " + string(field) + " for " + target);
                }
            string_field(item, "version");
        }
    }
}
int migrate_cmake(const Options &settings) {
    if (!settings.candidates.empty() &&
        ((settings.arg != "cmake" && settings.arg != "refresh") || !settings.from_builds.empty()))
        fail("migration", "--preset requires direct CMake source interpretation or refresh");
    if (!settings.input_files.empty() && settings.arg != "verify")
        fail("migration", "--reference-commands is only valid with migrate verify");
    if (settings.arg != "cmake" && settings.arg != "ninja" && settings.arg != "xmake") {
        if (!settings.rules_file.empty() && settings.arg != "refresh")
            fail("migration", "use --rules when creating or refreshing a candidate");
        return migration_action(settings);
    }
    Options o = settings;
    configure_migration(o);
    auto source = o.source.empty() ? fs::current_path() : fs::canonical(path(o.source));
    if (o.arg == "xmake" && !o.from_builds.empty())
        migration::Location{o.migration_entry.empty() ? "xmake.lua" : o.migration_entry}.error(
            "xmake.lua is a source language. Omit --from-build.", "config");
    if (o.arg == "ninja" || o.from_builds.empty()) {
        if (fs::is_regular_file(source)) {
            if (!o.migration_entry.empty())
                fail("migration", "choose the positional entry file or --file");
            o.migration_entry = u8(source.filename());
            source = source.parent_path();
        }
        return migration::compile(source, o);
    }
    if (o.migration_rules.contains("imports"))
        fail("migration", "imports require direct interpretation. Omit --from-build for CMake");
    if (!o.migration_defines.empty() || !o.migration_entry.empty())
        fail("migration",
             "--file and -D require source interpretation. Omit --from-build for CMake.");
    if (!fs::is_regular_file(source / "CMakeLists.txt"))
        fail("cmake", "CMakeLists.txt missing at " + u8(source));
    std::set<Path> builds;
    for (auto &name : o.from_builds)
        builds.insert(fs::canonical(path(name)));
    Json result = {{"schema", 1},
                   {"format", "cx-migration-observation/1"},
                   {"mode", "read-only"},
                   {"verification", "not-run"},
                   {"builds", Json::array()},
                   {"scope", "observed build trees only; CTest inventories are per build tree, not "
                             "filtered by target"}};
    for (const auto &build : builds) {
        Reader reader{build, build / reply_dir, source};
        result["builds"].push_back(reader.report(o.migration_targets, o.profile));
    }
    result["rules"] = o.migration_rules;
    if (!o.out.empty())
        return generate_candidate(source, result, o);
    if (o.json) {
        std::cout << result.dump(2) << "\n";
        return 0;
    }
    for (auto &b : result["builds"]) {
        for (auto &c : b.at("configs")) {
            std::cout << b.at("build").get<string>() << " / " << c.at("name").get<string>() << "   "
                 << b.at("generator").get<string>() << "\n";
            size_t utility_count = 0;
            for (auto &t : c.at("targets")) {
                if (t.at("type") == "UTILITY" && o.migration_targets.empty()) {
                    ++utility_count;
                    continue;
                }
                std::cout << "  " << t.at("name").get<string>() << "  " << t.at("type").get<string>()
                     << "  →  " << t.at("candidate").get<string>() << "\n";
                for (auto &g : t.at("compileGroups")) {
                    std::cout << "    " << g.at("language").get<string>() << g.value("standard", "")
                         << "  " << join(g.at("flags").get<Strings>(), " ") << "\n";
                    for (auto &d : g.at("defines")) {
                        std::cout << "    " << d.at("value").get<string>();
                        if (!d.at("origin").is_null())
                            std::cout << "   " << d["origin"]["file"].get<string>() << ":"
                                 << d["origin"]["line"].dump();
                        std::cout << "\n";
                    }
                }
                for (auto &dest : t.at("install"))
                    std::cout << "    install → " << dest.get<string>() << "\n";
                for (auto &note : t.at("review"))
                    std::cout << "    review  " << note.get<string>() << "\n";
            }
            if (utility_count)
                std::cout << "  " << utility_count << " utility targets retained in --json\n";
        }
        if (b.at("testDiscovery") == "not-collected")
            std::cout << "  tests  not collected\n";
        for (auto &test : b.at("tests"))
            std::cout << "  test   " << test.at("name").get<string>() << "  "
                 << test.value("program", "") << "\n";
    }
    std::cout << "Read only. No project code executed. Build equivalence not checked.\n";
    return 0;
}
} // namespace cx
