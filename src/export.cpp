#include "manifest.hpp"
#include "cx.hpp"
#include "output.hpp"
#include <algorithm>
#include <regex>
#include <sstream>

namespace cx {
namespace {
string alias_for(string name) {
    for (auto &ch : name) {
        if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '_')
            ch = '-';
        else
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    if (name.empty() || !std::isalpha(static_cast<unsigned char>(name[0])))
        name = "pkg-" + name;
    if (name.size() > 55)
        name = name.substr(0, 43) + "-" + hash(name).substr(0, 10);
    return name;
}
Json custom_package(const Json &notes, const string &target) {
    const auto &rules = notes.at("rules");
    if (!rules.contains("package") || !rules.at("package").contains(target))
        return Json::object();
    return rules.at("package").at(target);
}
string selected_alias(const Json &notes, const string &target) {
    auto item = custom_package(notes, target);
    return item.value("alias", alias_for(target));
}
void block(const string &name, const string &cause) {
    fail("migration-blocked",
         name + ": " + cause + ". Select a smaller --target closure or a single --config.");
}
string normalize_dir(const string &raw) {
    string result = u8(path(raw).lexically_normal());
    if (result.size() > 1 && result.ends_with("/"))
        result.pop_back();
    return result;
}
Strings parts(const string &name, const string &text) {
    if (text.find_first_of("\"'\\$;`@") != string::npos)
        block(name, "quoted, expanded or response-file options require review");
    std::istringstream line(text);
    string part;
    Strings result;
    while (line >> part)
        result.push_back(part);
    return result;
}
Json flags_for(const Json &group, const string &name, int &cpp, bool &gnu, const Json &obs,
               Json &notes) {
    bool explicit_flag = false;
    if (group.at("language") != "CXX")
        block(name, "only C++ source groups can be exported automatically");
    Json opts = Json::object();
    if (group.contains("standard"))
        cpp = std::stoi(group.at("standard").get<string>());
    bool system = false;
    for (auto &item : group.at("includes")) {
        auto inc = normalize_dir(item.at("path"));
        if (inc.starts_with("$") || inc.starts_with("..") || path(inc).is_absolute())
            block(name, "external include " + inc);
        if (item.at("system") == true)
            system = true;
        else if (system)
            block(name, "interleaved search paths");
        opts[item.at("system") == true ? "systemIncludes" : "includes"].push_back(inc);
    }
    for (auto &d : group.at("defines")) {
        if (d.at("value") == "[redacted]")
            block(name, "private macro requires a local override");
        opts["defines"].push_back(d.at("value"));
    }
    static const std::regex mode(R"(-std=(gnu|c)\+\+(11|14|17|20|23|26|29|2b|2c|2d))");
    for (auto &piece : group.at("flags"))
        for (auto &a : parts(name, piece)) {
            std::smatch m;
            if (std::regex_match(a, m, mode)) {
                explicit_flag = true;
                gnu = m[1].str() == "gnu";
                int stdver = m[2].str() == "2b"   ? 23
                             : m[2].str() == "2c" ? 26
                             : m[2].str() == "2d" ? 29
                                                  : std::stoi(m[2].str());
                if (cpp && stdver != cpp)
                    block(name, "conflicting C++ standards");
                cpp = stdver;
            } else if (a.starts_with("-D") && a.size() > 2)
                opts["defines"].push_back(a.substr(2));
            else {
                validate_native_option(a, false);
                opts["flags"].push_back(a);
            }
        }
    if (!explicit_flag && obs.contains("compilerDefault")) {
        const auto &mode = obs.at("compilerDefault");
        int recorded = mode.at("cpp");
        if (cpp > recorded)
            block(name, "CMake requires a higher C++ standard than the recorded compiler default");
        cpp = recorded;
        gnu = mode.at("gnu");
        notes["compilerDefaults"][name] = mode;
    }
    if (cpp != 11 && cpp != 14 && cpp != 17 && cpp != 20 && cpp != 23 && cpp != 26 && cpp != 29)
        block(name, "missing supported standard flag and matching compiler default probe");
    return opts;
}
using Targets = std::map<string, Json>;
Targets lower_ir(const Json &graph, Json &notes, const string &version) {
    Targets result;
    const string profile = graph.at("name");
    for (auto &t : graph.at("targets")) {
        string name = t.at("name"), alias = selected_alias(notes, name);
        if (result.contains(alias))
            block(name, "target name collision after normalization");
        auto rule = custom_package(notes, name);
        auto config = t.at("config");
        auto &native = config.at("native");
        config["name"] = rule.value("name", alias);
        config["version"] = rule.value("version", version);
        Json dependencies = Json::object();
        Strings order, order_only;
        for (auto &dep : t.at("dependencies").get<Strings>())
            dependencies[selected_alias(notes, dep)] = "workspace";
        auto &imports = t.at("imports");
        for (auto &[key, spec] : imports.items()) {
            if (dependencies.contains(key) || key == alias)
                block(name, "import alias collides with " + key);
            dependencies[key] = spec.at("dependency");
            if (spec.contains("adapter"))
                config["adapters"][key] = spec.at("adapter");
            notes["imports"][key] = spec;
        }
        for (auto &dep : t.at("linkOrder").get<Strings>())
            order.push_back(imports.contains(dep) ? dep : selected_alias(notes, dep));
        for (auto &dep : t.at("orderOnly").get<Strings>()) {
            string id = selected_alias(notes, dep);
            if (dependencies.contains(id))
                block(name, "ambiguous order-only dependency");
            dependencies[id] = "workspace";
            order_only.push_back(id);
        }
        if (!dependencies.empty()) {
            config["dependencies"] = dependencies;
            native["linkOrder"] = order;
        }
        if (!order_only.empty())
            native["orderOnly"] = order_only;
        auto &origin = notes["origins"][alias];
        if (origin.is_null()) {
            origin = {{"target", name},
                      {"output", native.at("output")},
                      {"artifacts", t.at("artifacts")},
                      {"install", t.at("install")},
                      {"location", t.at("origin")},
                      {"auxiliary", t.at("auxiliary")}};
        } else if (origin.at("target") != name || origin.at("install") != t.at("install") ||
                   origin.at("auxiliary") != t.at("auxiliary"))
            block(name, "incompatible target or installation metadata");
        origin["profiles"][profile] = {{"output", native.at("output")},
                                       {"artifacts", t.at("artifacts")},
                                       {"sources", t.at("sources")},
                                       {"uses", t.at("uses")}};
        auto &cases = t.at("tests");
        for (auto &test : cases) {
            string key = cases.size() > 1 ? alias + "/" + test.at("name").get<string>() : alias;
            if (notes["tests"].contains(key) && notes["tests"].at(key) != test)
                block(name, "test contract changes between configurations");
            notes["tests"][key] = test;
        }
        result[alias] = std::move(config);
    }
    return result;
}
Targets convert(const Json &config, const Json &obs, Json &notes, const string &version) {
    if (obs.contains("frontend"))
        return lower_ir(config, notes, version);
    Targets result;
    std::map<string, string> byArtifact, byId, names;
    auto family = obs.value("compiler", "");
    if (!family.empty() && family != "GNU" && family != "Clang")
        block("toolchain", "unrecognized C++ compiler");
    for (auto &t : config.at("targets")) {
        string type = t.at("type"), name = t.at("name");
        if (type == "UTILITY") {
            notes["retainedUtilities"].push_back(name);
            continue;
        }
        if (type != "EXECUTABLE" && type != "STATIC_LIBRARY" && type != "SHARED_LIBRARY")
            block(name, "unsupported target type " + type);
        auto alias = selected_alias(notes, name);
        if (!names.emplace(alias, name).second)
            block(name, "target name collision after normalization");
        byId[t.at("id").get<string>()] = alias;
        for (auto &artifact : t.value("artifacts", Strings{}))
            if (!byArtifact.emplace(artifact, alias).second)
                block(name, "ambiguous artifact " + artifact);
    }
    for (auto &t : config.at("targets")) {
        if (t.at("type") == "UTILITY")
            continue;
        string name = t.at("name"), alias = byId.at(t.at("id").get<string>());
        auto output = t.value("output", name);
        auto type = t.at("type").get<string>();
        Json native = {{"kind", type == "STATIC_LIBRARY"   ? "static"
                                : type == "SHARED_LIBRARY" ? "shared"
                                                           : "app"},
                       {"output", output},
                       {"sources", Json::array()}};
        if (t.at("compileGroups").empty())
            block(name, "no compile groups");
        int cpp = 0;
        bool gnu = false;
        std::vector<Json> options;
        for (auto &g : t.at("compileGroups")) {
            int standard = 0;
            bool ext = false;
            options.push_back(flags_for(g, name, standard, ext, obs, notes));
            if (cpp && (standard != cpp || ext != gnu))
                block(name, "different C++ modes within a target");
            cpp = standard;
            gnu = ext;
        }
        if (gnu)
            native["gnu"] = true;
        native["common"] = options.size() == 1 ? options.front() : Json::object();
        for (auto &s : t.at("sources")) {
            if (s.at("generated") == true)
                block(name, "generated source " + s.at("path").get<string>());
            if (!s.contains("compileGroup"))
                continue;
            string file = s.at("path");
            if (file.starts_with("$"))
                block(name, "source outside the tree");
            native["sources"].push_back(file);
            if (options.size() > 1)
                native["perFile"][file] = options.at(s.at("compileGroup").get<size_t>());
        }
        if (native["sources"].empty())
            block(name, "empty source set");
        for (auto &test : obs.at("tests"))
            if (test.value("program", "") == output) {
                if (native.at("kind") != "app")
                    block(name, "more than one test command maps to an artifact");
                if (test.value("argc", 0) != 1 || test.value("DISABLED", false) ||
                    test.value("WILL_FAIL", false) || test.contains("unmapped"))
                    block(name, "test command has unsupported arguments or properties");
                native["kind"] = "test";
                native["label"] = test.at("name");
                if (test.contains("TIMEOUT")) {
                    double timeout = test.at("TIMEOUT");
                    if (timeout < 1 || timeout > 86400 || timeout != static_cast<int>(timeout))
                        block(name, "nonintegral timeout");
                    native["timeout"] = static_cast<int>(timeout);
                }
                notes["tests"][alias] = test;
            }
        Json dependencies = Json::object();
        for (auto &ref : t.at("dependencies").get<Strings>()) {
            if (!byId.contains(ref))
                block(name, "unknown dependency or utility task " + ref);
            dependencies[byId.at(ref)] = "workspace";
        }
        Strings order, link;
        bool external = false;
        for (auto &part : t.at("link")) {
            auto role = part.at("role").get<string>();
            if (part.at("value").get<string>().empty())
                continue;
            if (role != "libraries" && role != "flags")
                block(name, "unmapped link role " + role);
            if (role == "libraries" && byArtifact.contains(part.at("value").get<string>())) {
                auto target = byArtifact.at(part.at("value").get<string>());
                if (external)
                    block(name, "mixed internal and external link groups");
                dependencies[target] = "workspace";
                order.push_back(target);
                continue;
            }
            for (auto &flag : parts(name, part.at("value"))) {
                if (flag.starts_with("-D"))
                    continue;
                if (flag.starts_with("-l"))
                    external = true;
                validate_native_option(flag, true);
                link.push_back(flag);
            }
        }
        if (type != "STATIC_LIBRARY" && !dependencies.empty()) {
            for (auto &[dep, _] : dependencies.items())
                if (std::find(order.begin(), order.end(), dep) == order.end())
                    block(name,
                          "a build-order dependency cannot be treated as a link dependency: " +
                              dep);
            native["linkOrder"] = order;
        }
        if (!link.empty())
            native["link"] = link;
        auto rule = custom_package(notes, name);
        Json cfg = {{"name", rule.value("name", alias)},
                    {"cpp", cpp},
                    {"version", rule.value("version", version)},
                    {"native", native}};
        if (!family.empty())
            cfg["toolchain"] = {{"compiler", family == "GNU" ? "gcc" : "clang"}};
        if (!dependencies.empty())
            cfg["dependencies"] = dependencies;
        notes["origins"][alias] = {{"target", name},
                                   {"output", output},
                                   {"install", t.at("install")},
                                   {"artifacts", t.value("artifacts", Json::array())}};
        result[alias] = cfg;
    }
    return result;
}
void merge(Targets &targets, const Targets &release, bool source) {
    if (targets.size() != release.size())
        block("matrix", "different target sets");
    for (auto &[alias, spec] : targets) {
        if (!release.contains(alias))
            block(alias, "missing in a configuration");
        auto prod = release.at(alias);
        auto &a = spec.at("native");
        auto &b = prod.at("native");
        auto debug = a.at("common");
        auto optimized = b.at("common");
        a.erase("common");
        b.erase("common");
        // Configuration-specific driver-only -g / -O flags are carried into the
        // link action through their profile. Preserve all library flags in order.
        auto split = [](Json &n, Json &options) {
            Strings common;
            for (auto &f : n.value("link", Strings{})) {
                if (f.starts_with("-g") || f.starts_with("-O")) {
                    auto v = options.value("flags", Strings{});
                    if (std::find(v.begin(), v.end(), f) == v.end())
                        fail("cmake", "link profile differs from compiler profile");
                    continue;
                }
                common.push_back(f);
            }
            n.erase("link");
            if (!common.empty())
                n["link"] = common;
        };
        if (source) {
            if (a.at("sources") != b.at("sources")) {
                // Keep the complete sequence, including replacements and moves.
                // A mode used by only one side is irrelevant on the other one.
                auto has_c_filename = [](const Json &n) {
                    for (const auto &file : n.at("sources"))
                        if (file.get_ref<const string &>().ends_with(".c"))
                            return true;
                    return false;
                };
                if (has_c_filename(a) != has_c_filename(b)) {
                    auto &with_c = has_c_filename(a) ? a : b;
                    auto &without_c = has_c_filename(a) ? b : a;
                    for (auto key : {"cStandard", "gnuC", "cxxForC"})
                        if (with_c.contains(key))
                            without_c[key] = with_c.at(key);
                }
                a["sourcesRelease"] = b.at("sources");
                b["sourcesRelease"] = b.at("sources");
                b["sources"] = a.at("sources");
            }
            for (string key : {"perFile", "link", "output", "generators"}) {
                if (!a.contains(key) && !b.contains(key))
                    continue;
                if (a.contains(key) && b.contains(key) && a.at(key) == b.at(key))
                    continue;
                if (a.contains(key)) {
                    auto value = a.at(key);
                    a.erase(key);
                    a[key + "Dev"] = value;
                    b[key + "Dev"] = value;
                }
                if (b.contains(key)) {
                    auto value = b.at(key);
                    b.erase(key);
                    a[key + "Release"] = value;
                    b[key + "Release"] = value;
                }
                if (key == "output") {
                    a[key] = a.at("outputDev");
                    b[key] = a.at("outputDev");
                }
            }
        } else {
            split(a, debug);
            split(b, optimized);
        }
        if (spec != prod)
            block(alias, "different source groups, test contracts or dependency order");
        a["dev"] = debug;
        a["release"] = optimized;
    }
}
void persist(const Path &dir, const string &relative, const string &contents, Json &manifest,
             const string &section) {
    auto file = local(dir, relative, "migration path");
    if (fs::exists(file))
        fail("cmake", "export collision: " + relative);
    write(file, contents);
    manifest[section][relative] = hash(contents);
}
} // namespace
int generate_candidate(const Path &source, const Json &findings, const Options &opt) {
    auto dest = fs::weakly_canonical(fs::absolute(path(opt.out)));
    if (fs::exists(dest) || fs::is_symlink(dest) || inside(source, dest) ||
        !fs::is_directory(dest.parent_path()))
        fail("cmake",
             "--out must name a new directory outside the original tree, with an existing parent");
    Json notes = {{"schema", 1},
                  {"format", "cx-migration-candidate/1"},
                  {"state", "candidate"},
                  {"files", Json::object()},
                  {"inputs", Json::object()},
                  {"configurations", Json::array()},
                  {"origins", Json::object()},
                  {"tests", Json::object()},
                  {"sourceId", hash(u8(source))},
                  {"built", false},
                  {"selected", opt.migration_targets},
                  {"rules", opt.migration_rules},
                  {"version", opt.with.empty() ? "0.0.0" : opt.with}};
    if (!std::regex_match(notes.at("version").get<string>(),
                          std::regex(R"([0-9]+\.[0-9]+\.[0-9]+)")))
        fail("cmake", "--version-of-project needs a three-part numeric version");
    bool direct = findings.at("mode") == "source";
    if (direct) {
        notes["frontend"] = findings.at("language");
        if (findings.contains("configurePresets"))
            notes["configurePresets"] = findings.at("configurePresets");
        notes["entry"] = findings.at("entry");
        notes["profile"] = findings.at("profile");
        notes["requested"] = findings.at("requested");
        notes["defines"] = findings.at("defines");
        notes["versionOverride"] = findings.at("versionOverride");
        notes["sourceInputs"] = findings.at("inputs");
        notes["buildInputs"] = findings.at("buildInputs");
        notes["globs"] = findings.at("globs");
        notes["probes"] = findings.at("probes");
        notes["notes"] = findings.at("notes");
        notes["generatorConstraints"] = findings.value("generatorConstraints", Json::array());
        notes["ir"] = findings.at("schema");
        notes["generated"] = findings.value("generated", Json::object());
        if (!notes.at("buildInputs").empty())
            notes["buildId"] = hash(u8(fs::canonical(path(opt.from_builds.at(0)))));
    } else
        notes["cmakeInputs"]["CMakeLists.txt"] = file_hash(source / "CMakeLists.txt");
    std::map<string, Targets> choices;
    for (auto &observation : findings.at("builds"))
        for (auto &cfg : observation.at("configs")) {
            string profile = cfg.at("name");
            if (choices.contains(profile))
                block("matrix", "duplicate configuration " + profile);
            notes["configurations"].push_back(profile);
            notes["compiler"] = observation.value("compiler", "");
            notes["compilerVersion"] = observation.value("compilerVersion", "");
            choices[profile] = convert(cfg, observation, notes, notes.at("version"));
        }
    if (choices.empty() || choices.begin()->second.empty())
        fail("cmake", "no migratable targets in this selection");
    auto targets = choices.begin()->second;
    if (choices.size() != 1) {
        if (choices.size() != 2 || !choices.contains("Debug") || !choices.contains("Release"))
            block("matrix",
                  "use --config to select a configuration, or supply the Debug/Release pair");
        targets = choices.at("Debug");
        merge(targets, choices.at("Release"), direct);
    }
    std::set<string> inputs, include_dirs, action_outputs;
    for (const auto &[_, target] : targets) {
        const auto &native = target.at("native");
        for (const char *field : {"generators", "generatorsDev", "generatorsRelease"})
            if (native.contains(field))
                for (const auto &action : native.at(field).at("actions"))
                    for (const auto &output : action.at("outputs")) action_outputs.insert(output.get<string>());
    }
    auto collect_dirs = [&](const Json &usage) {
        for (auto key : {"includes", "systemIncludes"})
            for (const auto &dir : usage.value(key, Strings{}))
                if (!dir.empty() && dir != ".")
                    include_dirs.insert(dir);
    };
    Json members = Json::object();
    string default_member;
    for (auto &[alias, t] : targets) {
        auto &n = t.at("native");
        if (default_member.empty() ||
            (n.at("kind") == "app" && targets.at(default_member).at("native").at("kind") != "app"))
            default_member = alias;
        members[alias] = "cx-members/" + alias;
        for (auto key : {"sources", "sourcesRelease"})
            for (const auto &file : n.value(key, Strings{}))
                if (!action_outputs.contains(file) && (!direct || !notes.at("generated").contains(file)))
                    inputs.insert(file);
        if (direct) {
            for (auto &file : notes.at("origins").at(alias).at("auxiliary").get<Strings>())
                if (!action_outputs.contains(file) && !notes.at("generated").contains(file))
                    inputs.insert(file);
            for (const char *field : {"generators", "generatorsDev", "generatorsRelease"})
                if (n.contains(field))
                    for (const auto &action : n.at(field).at("actions"))
                        for (const auto &file : action.at("inputs")) {
                            const auto name = file.get<string>();
                            if (!action_outputs.contains(name) && !notes.at("generated").contains(name)) inputs.insert(name);
                        }
            for (auto key : {"common", "dev", "release"})
                if (n.contains(key))
                    collect_dirs(n.at(key));
            for (auto key : {"perFile", "perFileDev", "perFileRelease"})
                if (n.contains(key))
                    for (auto &[file, usage] : n.at(key).items())
                        collect_dirs(usage);
        }
    }
    if (opt.migration_rules.contains("package"))
        for (auto &[target, _] : opt.migration_rules.at("package").items()) {
            auto alias = selected_alias(notes, target);
            if (!notes.at("origins").contains(alias) ||
                notes.at("origins").at(alias).at("target") != target)
                fail("migration", "package rule selected an unknown or excluded target " + target);
        }
    if (!opt.migration_targets.empty())
        default_member = selected_alias(notes, opt.migration_targets.front());
    if (opt.migration_rules.contains("default-target")) {
        auto target = opt.migration_rules.at("default-target").get<string>();
        default_member = selected_alias(notes, target);
        if (!notes.at("origins").contains(default_member) ||
            notes.at("origins").at(default_member).at("target") != target)
            fail("migration", "unknown default-target " + target);
    }
    if (!members.contains(default_member))
        block("workspace", "the selected root is not exportable");
    std::set<Path> ignored;
    for (auto &f : opt.from_builds)
        ignored.insert(fs::canonical(path(f)));
    std::set<string> omit = {".git",         ".cx", ".cache", "_deps",     "CMakeFiles",
                             "node_modules", "out", "build",  "cx-members"};
    std::set<string> headers = {".h",   ".hpp", ".hxx", ".hh",  ".inc", ".inl",
                                ".ipp", ".tcc", ".tpp", ".def", ".cuh"};
    for (auto i = fs::recursive_directory_iterator(source); i != fs::recursive_directory_iterator();
         ++i) {
        auto &file = i->path();
        if (fs::is_symlink(i->path()) || omit.contains(u8(file.filename())) ||
            ignored.contains(file)) {
            i.disable_recursion_pending();
            continue;
        }
        if (!i->is_regular_file())
            continue;
        string filename = u8(file.filename());
        if (action_outputs.contains(u8(file.lexically_relative(source)))) continue;
        if (headers.contains(u8(file.extension())) || filename == "LICENSE" ||
            filename == "NOTICE" || filename == "COPYING")
            inputs.insert(u8(file.lexically_relative(source)));
    }
    auto stage = dest.parent_path() / path(".cx-import-" + nonce());
    if (!fs::create_directory(stage))
        fail("cmake", "cannot reserve export directory");
    try {
        size_t total = 0;
        for (auto &relative : inputs) {
            auto f = local(source, relative, "source file");
            if (fs::is_symlink(source / path(relative)) || !fs::is_regular_file(f) ||
                f != source / path(relative))
                fail("cmake", "unsupported source link or file: " + relative);
            total += fs::file_size(f);
            if (total > 512 * 1024 * 1024 || inputs.size() > 100000)
                fail("cmake", "export exceeds snapshot limits");
            persist(stage, relative, read(f), notes, "inputs");
        }
        if (direct) {
            for (auto &[file, body] : findings.at("generatedContents").items()) {
                if (!file.starts_with("cx-generated/") ||
                    hash(body.get<string>()) != notes.at("generated").at(file).get<string>())
                    fail("migration", "invalid generated file");
                persist(stage, file, body.get<string>(), notes, "files");
            }
        }
        // An empty but valid search path still has to exist in a standalone
        // candidate. Do not copy unrelated files merely to create a directory.
        for (auto &relative : include_dirs) {
            auto dir = local(stage, relative, "include directory");
            if (fs::is_directory(dir))
                continue;
            auto original = local(source, relative, "source include directory");
            const bool generated_directory = std::any_of(action_outputs.begin(), action_outputs.end(),
                [&](const string &output) { return output.starts_with(relative + "/"); });
            if (generated_directory) {
                fs::create_directories(dir);
                continue;
            }
            if (original != source / path(relative) || !fs::is_directory(original))
                fail("migration", "missing include directory " + relative);
            fs::create_directories(dir);
            notes["probes"][relative]["directory"] = true;
        }
        Json workspace = {{"workspace", {{"default", default_member}, {"members", members}}}};
        if (opt.migration_rules.contains("registries"))
            workspace["registries"] = opt.migration_rules.at("registries");
        persist(stage, "cx.toml", emit_toml(manifest_document(workspace, true)), notes, "files");
        for (auto &[alias, spec] : targets)
            persist(stage, "cx-members/" + alias + "/cx.toml", emit_toml(manifest_document(spec)),
                    notes, "files");
        // Export is source translation. Validate the same workspace graph
        // and input paths as cx plan, without a child process or a local
        // toolchain. The explicit verify phase will enforce the toolchain.
        Project project(stage);
        Options preview;
        preview.command = "plan";
        preview.workspace = preview.offline = true;
        auto resolved = plans(project, preview);
        for (bool release : {false, true}) {
            if (release && choices.size() < 2)
                break;
            preview.release = release;
            auto plan = plan_preview(resolved.at(0), preview, ToolDiscovery::deferred);
            for (auto &issue : plan.at("blockers").get<Strings>()) {
                if (!notes.contains("imports") ||
                    !issue.starts_with("run cx fetch to resolve or restore "))
                    fail("migration", "the generated plan is blocked: " + issue);
                auto &pending = notes["pendingFetch"];
                if (std::find(pending.begin(), pending.end(), issue) == pending.end())
                    pending.push_back(issue);
            }
        }
        if (notes.contains("imports")) {
            for (auto &[key, _] : notes.at("imports").items())
                if (members.contains(key))
                    block(key, "dependency alias has the same name as a member");
        }
        notes["plan"] = hash(notes.dump());
        write(stage / ".cx-migration.json", notes.dump(2) + "\n");
        if (fs::exists(dest) || fs::is_symlink(dest))
            fail("cmake", "destination appeared during export");
        fs::rename(stage, dest);
    } catch (...) {
        std::error_code ec;
        fs::remove_all(stage, ec);
        throw;
    }
    if (opt.json)
        cout << notes.dump(2) << "\n";
    else {
        cout << "Candidate " << u8(dest) << "\n  " << targets.size() << " targets, "
             << inputs.size() << " source files\n  Plan  " << notes.at("plan").get<string>()
             << (notes.contains("pendingFetch") ? "\n  Fetch mapped dependencies inside the "
                                                  "candidate first with cx fetch --workspace"
                                                : "")
             << "\n";
        if (!notes.value("generatorConstraints", Json::array()).empty())
            cout << "  Review only: manifest producer freshness is unverified. "
                    "migrate verify/apply cannot approve this partial graph.\n";
        else
            cout << "  Verify with cx migrate verify " << u8(dest)
                 << " --allow-build --allow-tests\n";
    }
    return 0;
}
} // namespace cx
