// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include "cmake_presets.hpp"
#include "digest.hpp"
#include <charconv>
#include <cctype>
#include <regex>

namespace cx::migration {
Json Location::data() const { return {{"file", file}, {"line", line}, {"column", column}}; }
[[noreturn]] void Location::error(string message, string id) const {
    if (message.size() > 720)
        message.resize(720);
    internal::Failure e("migration-" + id, file + ":" + std::to_string(line) + ":" +
                                               std::to_string(column) + ": " + message);
    auto item = data();
    item["code"] = e.code;
    item["message"] = message;
    item["severity"] = "error";
    e.evidence = {{"schema", "cx.migration.diagnostics/1"}, {"diagnostics", Json::array({item})}};
    throw e;
}
string lower(string s) {
    for (char &c : s)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
string upper(string s) {
    for (char &c : s)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}
void unique_add(Strings &into, const string &v) {
    if (!v.empty() && std::find(into.begin(), into.end(), v) == into.end())
        into.push_back(v);
}
void extend(Strings &into, const Strings &more) {
    into.insert(into.end(), more.begin(), more.end());
}
Strings split(const string &s, char sep, bool empty) {
    Strings result;
    for (size_t b = 0;;) {
        auto i = s.find(sep, b);
        if (empty || b < std::min(i, s.size()))
            result.push_back(s.substr(b, i - b));
        if (i == string::npos)
            break;
        b = i + 1;
    }
    return result;
}
Strings words(std::string_view s, const Location &at, bool commands) {
    Strings out;
    string word;
    char q = 0;
    bool started = false;
    auto flush = [&] {
        if (started)
            out.push_back(word);
        word.clear();
        started = false;
    };
    for (size_t i = 0; i < s.size(); ++i) {
        auto ch = s[i];
        if (!ch)
            at.error("NUL in argument", "syntax");
        if (ch == '\\' && q != '\'') {
#ifdef _WIN32
            // MinGW tool names in Ninja files normally contain bare backslashes.
            if (commands && i + 1 < s.size() &&
                std::string_view("\\\"'$` \t").find(s[i + 1]) == std::string_view::npos) {
                word += ch;
                started = true;
                continue;
            }
#endif
            if (++i >= s.size())
                at.error("trailing escape", "syntax");
            if (q == '"' && s[i] != '"' && s[i] != '\\' && s[i] != '$')
                word += '\\';
            word += s[i];
            started = true;
        } else if (ch == q) {
            q = 0;
        } else if (!q && (ch == '\'' || ch == '"')) {
            q = ch;
            started = true;
        } else if (!q && std::isspace(static_cast<unsigned char>(ch)))
            flush();
        else if (commands && !q && ch == '&' && i + 1 < s.size() && s[i + 1] == '&') {
            flush();
            out.emplace_back("&&");
            ++i;
        } else {
            if ((!q && std::string_view("|;<> &()").find(ch) != std::string_view::npos) ||
                (q != '\'' && (ch == '$' || ch == 96)))
                at.error("shell expansion, substitution and redirection require a manual rule",
                         "command");
            word += ch;
            started = true;
        }
        if (out.size() > 200000)
            at.error("command has too many arguments", "limit");
    }
    if (q)
        at.error("unterminated quote", "syntax");
    flush();
    return out;
}
bool credential(const string &text) {
    auto s = lower(text);
    for (auto x :
         {"password", "passwd", "pwd=", "token=", "secret=", "api-key", "api_key", "apikey",
          "credential", "private_key", "private-key", "authorization", "bearer ", "://"})
        if (s.contains(x))
            return true;
    return false;
}
int number(const string &s, const Location &at, int minimum, int maximum) {
    int value = 0;
    auto end = s.data() + s.size();
    const auto [p, ec] = std::from_chars(s.data(), end, value);
    if (ec != std::errc{} || p != end || value < minimum || value > maximum)
        at.error("expected integer in " + std::to_string(minimum) + ".." + std::to_string(maximum),
                 "value");
    return value;
}
int standard(const string &s, const Location &at) {
    auto mode = lower(s);
    for (auto [alias, v] : std::map<string, int>{
             {"0x", 11}, {"1y", 14}, {"1z", 17}, {"2a", 20}, {"2b", 23}, {"2c", 26}, {"2d", 29}})
        if (mode == alias)
            return v;
    for (int i : {11, 14, 17, 20, 23, 26, 29})
        if (mode == std::to_string(i))
            return i;
    at.error("unsupported C++ standard " + s, "standard");
}
void option(const string &flag, bool link, const Location &at) {
    if (credential(flag))
        at.error("sensitive option requires a local override", "private");
    if (flag.size() > 512)
        at.error("oversized option", "limit");
    try {
        validate_native_option(flag, link);
    } catch (const internal::Failure &e) {
        at.error(e.what(), "option");
    }
}
void Usage::append(const Usage &other) {
    extend(flags, other.flags);
    for (auto &d : other.defines)
        unique_add(defines, d);
    for (auto &d : other.includes)
        unique_add(includes, d);
    for (auto &d : other.system)
        unique_add(system, d);
}
Json Usage::data() const {
    Json j = Json::object();
    if (!flags.empty())
        j["flags"] = flags;
    if (!defines.empty())
        j["defines"] = defines;
    if (!includes.empty())
        j["includes"] = includes;
    if (!system.empty())
        j["systemIncludes"] = system;
    return j;
}
Json GeneratorAction::data() const {
    Json result = {{"id", id}, {"program", program}, {"arguments", arguments},
                   {"directory", directory}, {"inputs", inputs}, {"outputs", outputs},
                   {"dependsOn", depends_on}, {"environment", environment},
                   {"origin", origin.data()}, {"always", always}};
    if (!depfile.empty()) result["depfile"] = depfile;
    if (!order_only.empty()) result["orderOnly"] = order_only;
    if (restat) result["restat"] = true;
    if (!provenance.empty()) result["provenance"] = provenance;
    return result;
}
Json Target::config() const {
    if (units.empty())
        origin.error("target " + name + " has no compilable source files", "empty");
    if (output.empty() || output == "." || output == ".." ||
        path(output).filename() != path(output) || output.find_first_of("\\:\r\n") != string::npos)
        origin.error("invalid output file name", "path");
    Json n = {
        {"kind", kind}, {"output", output}, {"sources", Json::array()}, {"common", common.data()}};
    if (!generators.empty()) {
        n["generators"] = {{"schema", "cx-generated-plan/1"}, {"actions", Json::array()}};
        for (const auto &action : generators) n["generators"]["actions"].push_back(action.data());
    }
    if (named_modules) {
        n["moduleInterfaces"] = module_interfaces;
        n["modules"] = true;
    }
    if (gnu)
        n["gnu"] = true;
    if (cpp_for_c)
        n["cxxForC"] = true;
    if (!link.empty())
        n["link"] = link;
    bool hasC = false;
    std::set<string> found;
    for (auto &u : units) {
        if (!found.insert(u.file).second)
            u.origin.error("duplicate translation unit " + u.file, "duplicate");
        n["sources"].push_back(u.file);
        if (u.options != Usage{})
            n["perFile"][u.file] = u.options.data();
        if (u.c)
            hasC = true;
    }
    if (hasC) {
        if (c != 17)
            n["cStandard"] = c;
        if (gnu_c)
            n["gnuC"] = true;
    }
    if (!tests.empty()) {
        if (kind != "app")
            origin.error("test must reference an executable", "test");
        n["kind"] = "test";
        for (auto &test : tests) {
            Json spec = {{"label", test.label}};
            if (!test.args.empty())
                spec["arguments"] = test.args;
            if (test.timeout)
                spec["timeout"] = test.timeout;
            if (tests.size() > 1)
                n["tests"].push_back(spec);
            else
                n.update(spec);
        }
    }
    return {{"cpp", cpp}, {"native", n}, {"safety", {{"mode", "legacy"}}}};
}
Json Target::data() const {
    Json details = Json::array(), cases = Json::array();
    for (auto &u : units)
        details.push_back(
            {{"file", u.file}, {"language", u.c ? "C" : "CXX"}, {"origin", u.origin.data()}});
    for (auto &test : tests)
        cases.push_back({{"name", test.label},
                         {"arguments", test.args},
                         {"timeout", test.timeout},
                         {"labels", test.labels},
                         {"origin", test.origin.data()}});
    return {{"name", name},
            {"config", config()},
            {"origin", origin.data()},
            {"sources", details},
            {"uses", provenance},
            {"dependencies", dependencies},
            {"imports", imports},
            {"orderOnly", build_only},
            {"auxiliary", auxiliary},
            {"linkOrder", order},
            {"tests", cases},
            {"install", install},
            {"artifacts", artifacts.empty() ? Strings{output} : artifacts}};
}
Json GeneratorInput::data() const {
    auto boundary_name = boundary == GeneratorBoundary::source ? "source"
                         : boundary == GeneratorBoundary::build ? "build" : "outside";
    auto observation_name = observation == GeneratorObservation::captured ? "captured"
                            : observation == GeneratorObservation::missing ? "missing"
                            : observation == GeneratorObservation::directory ? "directory"
                            : observation == GeneratorObservation::indirect ? "indirect"
                                                                           : "unobserved";
    auto relation_name = relation == GeneratorRelation::explicit_input ? "explicit"
                         : relation == GeneratorRelation::implicit_input ? "implicit"
                         : relation == GeneratorRelation::order_only ? "order-only" : "validation";
    Json result = {{"path", path}, {"boundary", boundary_name}, {"observation", observation_name},
                   {"relation", relation_name}, {"read", observation == GeneratorObservation::captured}};
    if (!sha256.empty())
        result["sha256"] = sha256;
    return result;
}
Json GeneratorConstraint::data() const {
    Json observed = Json::array();
    for (const auto &input : inputs)
        observed.push_back(input.data());
    return {{"kind", "manifest-regeneration"}, {"configuration", configuration},
            {"rule", rule}, {"origin", origin.data()}, {"ruleOrigin", rule_origin.data()},
            {"definitionSha256", definition}, {"manifestInputs", manifest_inputs},
            {"outputs", outputs}, {"inputs", observed},
            {"freshness", "unverified"}, {"represented", false}, {"executed", false}};
}
Json generator_constraints(const std::vector<Graph> &graphs) {
    Json result = Json::array();
    for (const auto &graph : graphs)
        for (const auto &constraint : graph.generator_constraints)
            result.push_back(constraint.data());
    return result;
}
Json generated_action_specification(const Graph &graph, const Json &overrides) {
    const Location fallback = graph.generators.empty() ? Location{"generator-actions"}
                                                       : graph.generators.front().origin;
    if (!graph.generator_constraints.empty())
        graph.generator_constraints.front().origin.error(
            "manifest regeneration has not been represented as a native action", "generator");
    if (!overrides.is_object() && !overrides.is_array())
        fallback.error("generator command overrides must be an object or an action array", "generator");
    const Json *entries = &overrides;
    if (overrides.is_object() && overrides.contains("actions")) entries = &overrides.at("actions");
    std::map<string, Json> commands;
    if (entries->is_array()) {
        for (const auto &entry : *entries) {
            if (!entry.is_object() || !entry.contains("id") || !entry.at("id").is_string())
                fallback.error("each command override requires its represented action id", "generator");
            if (!commands.emplace(entry.at("id").get<string>(), entry).second)
                fallback.error("duplicate command override id", "generator");
        }
    } else if (entries->is_object()) {
        for (const auto &[id, entry] : entries->items()) {
            if (!entry.is_object()) fallback.error("a command override must be an object", "generator");
            commands.emplace(id, entry);
        }
    } else fallback.error("actions must be an array", "generator");
    Json actions = Json::array();
    for (const auto &action : graph.generators) {
        Json value = action.data();
        auto command = commands.find(action.id);
        if (command == commands.end())
            for (const auto &output : action.outputs)
                if ((command = commands.find(output)) != commands.end()) break;
        if (command != commands.end()) {
            const auto &replacement = command->second;
            for (const char *field : {"program", "directory", "depfile"})
                if (replacement.contains(field)) {
                    if (!replacement.at(field).is_string())
                        action.origin.error(string(field) + " must be an explicit string", "generator");
                    value[field] = replacement.at(field);
                }
            if (replacement.contains("argv")) {
                const auto &argv = replacement.at("argv");
                if (!argv.is_array() || argv.empty() ||
                    !std::all_of(argv.begin(), argv.end(), [](const Json &v) { return v.is_string(); }))
                    action.origin.error("argv requires an executable and explicit string arguments", "generator");
                value["program"] = argv.front();
                value["arguments"] = Json::array();
                for (size_t i = 1; i < argv.size(); ++i) value["arguments"].push_back(argv[i]);
            } else if (replacement.contains("arguments")) {
                const auto &arguments = replacement.at("arguments");
                if (!arguments.is_array() ||
                    !std::all_of(arguments.begin(), arguments.end(), [](const Json &v) { return v.is_string(); }))
                    action.origin.error("arguments must contain explicit strings", "generator");
                value["arguments"] = arguments;
            }
            if (replacement.contains("outputs") && replacement.at("outputs") != value.at("outputs"))
                action.origin.error("a command override cannot change the represented outputs", "generator");
            if (replacement.contains("environment")) value["environment"] = replacement.at("environment");
            commands.erase(command);
        }
        actions.push_back(std::move(value));
    }
    if (!commands.empty()) fallback.error("command override does not name a represented action: " + commands.begin()->first,
                                          "generator");
    return {{"schema", "cx-generated-plan/1"}, {"actions", std::move(actions)}};
}
Json Graph::data() const {
    Json items = Json::array();
    for (auto &[name, t] : targets) {
        for (auto &dep : t.dependencies)
            if (!targets.contains(dep))
                t.origin.error("unknown target dependency " + dep, "dependency");
        std::set<string> linked(t.dependencies.begin(), t.dependencies.end());
        for (auto &[alias, _] : t.imports.items())
            if (!linked.insert(alias).second)
                t.origin.error("import name collides with workspace dependency", "dependency");
        if (linked != std::set<string>(t.order.begin(), t.order.end()))
            t.origin.error("incomplete link order for " + name, "dependency");
        items.push_back(t.data());
    }
    Json constraints = Json::array();
    for (const auto &constraint : generator_constraints)
        constraints.push_back(constraint.data());
    Json actions = Json::array();
    for (const auto &action : generators) actions.push_back(action.data());
    return {{"name", profile}, {"roots", roots}, {"targets", items}, {"aliases", aliases},
            {"generatorConstraints", constraints},
            {"generators", {{"schema", "cx-generated-plan/1"}, {"actions", actions}}}};
}
namespace {
Path clean_path(Path p) {
    p = p.lexically_normal();
    return !p.has_filename() && p != p.root_path() ? p.parent_path() : p;
}
bool under(const Path &base, const Path &file) {
    auto rel = file.lexically_relative(base);
    return !rel.empty() && !rel.has_root_path() && *rel.begin() != "..";
}
void checked(const Path &root, const Path &file, const Location &at) {
    if (!under(root, file) || !inside(root, file) || fs::weakly_canonical(file) != file ||
        fs::is_symlink(file))
        at.error("path escapes the declared tree or traverses a symlink", "path");
    if (file != root)
        local(root, u8(file.lexically_relative(root)), "migration input");
}
} // namespace
Context::Context(const Path &directory, const Options &opt)
    : opts(opt), root(fs::canonical(directory)), build(root), language(opt.arg) {
    if (!fs::is_directory(root))
        fail("migration", "expected a source directory");
    if (language == "ninja" && !opt.from_builds.empty()) {
        if (opt.from_builds.size() != 1)
            fail("migration", "select a single Ninja build tree");
        build = fs::canonical(path(opt.from_builds.front()));
        if (!fs::is_directory(build))
            fail("migration", "expected a Ninja build directory");
    }
    entry = opt.migration_entry;
    if (entry.empty())
        entry = language == "ninja"   ? "build.ninja"
                : language == "xmake" ? "xmake.lua"
                                      : "CMakeLists.txt";
    local(build, entry, "entry file");
    imports = opt.migration_rules.value("imports", Json::object());
    for (auto &[alias, spec] : imports.items())
        import_keys.emplace(spec.at("target").get<string>(), alias);
    static const std::regex key(R"([A-Za-z_][A-Za-z0-9_.+-]*(:[A-Za-z]+)?)");
    for (auto &arg : opts.migration_defines) {
        auto i = arg.find('=');
        string k = arg.substr(0, i);
        if (language != "cmake" && language != "xmake")
            fail("migration", "-D sets a CMake cache entry or Xmake option");
        if (language == "xmake" && k.contains(':'))
            Location{entry}.error("Xmake options use -DNAME=VALUE without a type suffix", "config");
        if (i == string::npos || k.size() > 128 || !std::regex_match(k, key) ||
            arg.size() > 16384 || arg.find_first_of("\r\n") != string::npos)
            fail("migration", "-D expects NAME=VALUE");
        auto key_name = k.substr(0, k.find(':'));
        if (credential(arg) || credential(key_name + "="))
            Location{entry}.error("do not put sensitive definitions in a migration plan",
                                  "private");
        overrides[key_name] = arg.substr(i + 1);
    }
}
void Context::imported(Target &target, const string &source, const Location &at) const {
    auto &key = import_keys.at(source);
    target.imports[key] = imports.at(key);
    target.order.push_back(key);
    target.provenance.push_back({{"target", source},
                                 {"as", key},
                                 {"origin", at.data()},
                                 {"registry", imports.at(key).at("dependency")}});
}
void Context::tick(const Location &where, std::size_t cost) {
    operations += cost;
    if (operations > 2000000)
        where.error("interpreter work limit exceeded", "limit");
}
string Context::name(const Path &file) const {
    if (build != root && under(build, file))
        return "$build/" + u8(file.lexically_relative(build));
    return u8(file.lexically_relative(root));
}
bool Context::available(const Path &input, const Location &at, bool directory) {
    auto p = clean_path(input);
    checked(root, p, at);
    if (p == root)
        return directory;
    auto rel = u8(p.lexically_relative(root));
    if (!directory && generated.contains(rel))
        return true;
    if (directory)
        for (const auto &[key, _] : generated.items())
            if (key.starts_with(rel + "/"))
                return true;
    bool result = directory ? fs::is_directory(p) : fs::is_regular_file(p);
    probes[u8(p.lexically_relative(root))][directory ? "directory" : "file"] = result;
    return result;
}
string Context::file(const Path &dir, const string &value, const Location &at,
                     bool directory) const {
    if (value.empty() || value.find_first_of("\r\n") != string::npos ||
        value.find('\0') != string::npos)
        at.error("expected a path", "path");
    auto p = clean_path(dir / path(value));
    checked(root, p, at);
    auto rel = u8(p.lexically_relative(root));
    if (directory) {
        if (fs::is_directory(p))
            return rel;
        for (auto &[key, _] : generated.items())
            if (key.starts_with(rel + "/"))
                return rel;
        for (const auto &key : declared_outputs)
            if (key.starts_with(rel + "/"))
                return rel;
    } else if (fs::is_regular_file(p) || generated.contains(rel) || declared_outputs.contains(rel))
        return rel;
    at.error(string(directory ? "include directory " : "file ") + rel + " does not exist",
             "missing");
}
string Context::declare_output(const Path &base, const string &value, const Location &at) {
    if (value.empty() || value.find_first_of("\r\n") != string::npos || value.contains('\0'))
        at.error("expected a generated output path", "path");
    const Path output = clean_path(base / path(value));
    checked(root, output, at);
    if (output == root) at.error("a generated output must name a file", "path");
    const string relative = u8(output.lexically_relative(root));
    if (generated.contains(relative))
        at.error("an action output collides with a configured file: " + relative, "generator");
    declared_outputs.insert(relative);
    return relative;
}
string Context::load(const Path &input, const Location &at, bool raw_bytes) {
    auto p = clean_path(input);
    bool ext = build != root && under(build, p);
    auto &base = ext ? build : root;
    checked(base, p, at);
    if (!fs::is_regular_file(p))
        at.error("missing input " + name(p), "missing");
    auto size = fs::file_size(p);
    bytes += size;
    if (size > 16 * 1024 * 1024 || bytes > 64 * 1024 * 1024)
        at.error("build language input exceeds size limit", "limit");
    auto contents = read(p);
    if (!raw_bytes && contents.find('\0') != string::npos)
        at.error("binary configuration input", "syntax");
    auto &map = ext ? external : sources;
    auto key = u8(p.lexically_relative(base)), digest = hash(contents);
    if (map.contains(key) && map.at(key) != digest)
        at.error("input changed during interpretation", "changed");
    map[key] = digest;
    if (raw_bytes)
        return contents;
    if (contents.starts_with("\xef\xbb\xbf"))
        contents.erase(0, 3);
    string normalized;
    for (size_t i = 0; i < contents.size(); ++i)
        if (contents[i] != '\r' || i + 1 == contents.size() || contents[i + 1] != '\n')
            normalized += contents[i];
    return normalized;
}
GeneratorInput Context::generator_input(const string &spelling, GeneratorRelation relation,
                                        const Location &at) {
    tick(at);
    GeneratorInput result;
    result.path = spelling;
    result.relation = relation;
    const auto input = clean_path(build / path(spelling));
    Path base;
    if (build != root && (input == build || under(build, input))) {
        result.boundary = GeneratorBoundary::build;
        base = build;
    } else if (input == root || under(root, input)) {
        result.boundary = GeneratorBoundary::source;
        base = root;
    } else
        return result; // Never inspect or open an undeclared external producer input.
    result.path = name(input);
    auto cursor = base;
    std::error_code ec;
    if (input != base)
        for (const auto &part : input.lexically_relative(base)) {
            cursor /= part;
            if (fs::is_symlink(cursor, ec)) {
                result.observation = GeneratorObservation::indirect;
                return result;
            }
            if (ec && ec != std::errc::no_such_file_or_directory && ec != std::errc::not_a_directory)
                return result;
            ec.clear();
        }
    const bool exists = fs::exists(input, ec);
    if (ec)
        return result;
    if (input != base)
        probes[u8(input.lexically_relative(base))][base == build && build != root ? "build-entry" : "entry"] = exists;
    if (!exists) {
        result.observation = GeneratorObservation::missing;
        return result;
    }
    if (fs::is_directory(input, ec)) {
        result.observation = GeneratorObservation::directory;
        return result;
    }
    if (ec || !fs::is_regular_file(input, ec) || ec)
        return result;
    const auto size = fs::file_size(input, ec);
    if (ec || size > 16 * 1024 * 1024 || bytes + size > 64 * 1024 * 1024)
        return result;
    checked(base, input, at);
    try {
        result.sha256 = bounded_file_hash(input, size);
    } catch (const internal::Failure &) {
        at.error("cannot capture a stable bounded generator input " + result.path, "changed");
    }
    checked(base, input, at);
    if (fs::file_size(input, ec) != size || ec)
        at.error("generator input changed during interpretation", "changed");
    auto &observed = base == build && build != root ? external : sources;
    const auto relative = u8(input.lexically_relative(base));
    if (observed.contains(relative) && observed.at(relative) != result.sha256)
        at.error("generator input changed during interpretation", "changed");
    observed[relative] = result.sha256;
    bytes += size;
    result.observation = GeneratorObservation::captured;
    return result;
}
void Context::emit(const string &relative, const string &body, const Location &at) {
    auto f = local(root, relative, "generated file");
    if (!relative.starts_with("cx-generated/") || fs::exists(f) || fs::is_symlink(f))
        at.error("configure output must be a new file below the virtual binary directory", "path");
    if (generated.contains(relative) && generated.at(relative) != body)
        at.error("profile-dependent configured file " + relative + " requires --config", "matrix");
    if (body.size() > 4 * 1024 * 1024 || generated.size() > 1000 ||
        (bytes += body.size()) > 64 * 1024 * 1024)
        at.error("configured text exceeds size limit", "limit");
    generated[relative] = body;
}
namespace {
// Each configuration owns a private binary tree. Preserve
// relative includes between siblings by moving the *entire* tree together.
void isolate_generated(Context &ctx, Graph &graph, Json &files, const Location &at) {
    const string root = "cx-generated", dest = root + "/" + graph.profile;
    auto relocate = [&](string &file) {
        if (file == dest || file.starts_with(dest + "/")) return;
        if (file == root || file.starts_with(root + "/"))
            file.replace(0, root.size(), dest);
    };
    auto options = [&](Usage &usage) {
        for (auto *dirs : {&usage.includes, &usage.system})
            for (auto &dir : *dirs)
                relocate(dir);
    };
    for (auto &[_, target] : graph.targets) {
        options(target.common);
        for (auto &file : target.auxiliary)
            if (files.contains(file))
                relocate(file);
        Variables relocated_modules;
        for (const auto &[name, visibility] : target.module_interfaces) {
            string file = name;
            if (files.contains(file))
                relocate(file);
            relocated_modules.emplace(file, visibility);
        }
        target.module_interfaces = std::move(relocated_modules);
        for (auto &use : target.provenance)
            if (use.contains("fileSet"))
                for (const auto *key : {"baseDirectories", "files"})
                    for (auto &value : use.at(key)) {
                        auto file = value.get<string>();
                        relocate(file);
                        value = std::move(file);
                    }
        for (auto &unit : target.units) {
            if (files.contains(unit.file))
                relocate(unit.file);
            options(unit.options);
        }
    }
    for (auto &[file, data] : files.items()) {
        string name = file;
        relocate(name);
        auto p = ctx.root / path(name);
        if (fs::exists(p) || fs::is_symlink(p) || local(ctx.root, name, "generated file") != p)
            at.error("profile output collides with a source path " + name, "path");
        ctx.generated[name] = std::move(data);
    }
}
} // namespace
std::vector<Graph> evaluate_profiles(Context &ctx, const Strings &profiles,
                                     const std::function<Graph(const string &)> &evaluate) {
    std::vector<Graph> result;
    Json generated;
    for (auto &profile : profiles) {
        ctx.generated = Json::object();
        ctx.declared_outputs.clear();
        Location start{ctx.entry};
        auto graph = evaluate(profile);
        if (profiles.size() == 2) {
            if (result.empty())
                generated = std::move(ctx.generated);
            else if (generated != ctx.generated) {
                Json second = std::move(ctx.generated);
                ctx.generated = Json::object();
                isolate_generated(ctx, result.front(), generated, start);
                isolate_generated(ctx, graph, second, start);
                ctx.note("Generated inputs vary by configuration. The candidate keeps separate "
                         "Debug and Release trees under cx-generated.");
            }
        }
        result.push_back(std::move(graph));
    }
    return result;
}
int compile(const Path &source, const Options &opt) {
    Context ctx(source, opt);
    Json preset_report;
    PresetChoices presets;
    if (ctx.language == "cmake" && !opt.candidates.empty())
        presets = read_presets(ctx, preset_report);
    auto graphs = ctx.language == "ninja"   ? parse_ninja(ctx)
                  : ctx.language == "xmake" ? parse_xmake(ctx)
                                            : parse_cmake(ctx, presets);
    Json obs = {{"frontend", ctx.language}, {"configs", Json::array()}};
    for (auto &graph : graphs)
        obs["configs"].push_back(graph.data());
    Json findings = {{"schema", "cx.migration.ir/1"},
                     {"mode", "source"},
                     {"language", ctx.language},
                     {"entry", ctx.entry},
                     {"project", ctx.project},
                     {"version", ctx.version},
                     {"defines", opt.migration_defines},
                     {"requested", opt.migration_targets},
                     {"profile", opt.profile},
                     {"inputs", ctx.sources},
                     {"buildInputs", ctx.external},
                     {"probes", ctx.probes},
                     {"globs", ctx.globs},
                     {"notes", ctx.notes},
                     {"generatorConstraints", generator_constraints(graphs)},
                     {"rules", opt.migration_rules},
                     {"builds", Json::array({obs})},
                     {"verification", "not-run"}};
    if (!presets.empty())
        findings["configurePresets"] = std::move(preset_report);
    for (auto &[name, body] : ctx.generated.items())
        findings["generated"][name] = hash(body.get<string>());
    if (!opt.out.empty()) {
        Options effective = opt;
        if (effective.with.empty() && !ctx.version.empty())
            effective.with = ctx.version;
        if (!graphs.empty() && !graphs.front().roots.empty())
            effective.migration_targets = graphs.front().roots;
        findings["versionOverride"] = opt.with;
        findings["generatedContents"] = ctx.generated;
        return generate_candidate(ctx.root, findings, effective);
    }
    if (opt.json) {
        cout << findings.dump(2) << "\n";
        return 0;
    }
    for (auto &g : graphs) {
        cout << ctx.language << "  " << ctx.entry << "   " << g.profile << "\n";
        for (auto &[key, t] : g.targets)
            cout << "  " << key << "  " << t.kind << "  " << t.units.size() << " units  "
                 << t.origin.file << ":" << t.origin.line
                 << (t.order.empty() ? "" : "  -> " + join(t.order, ", ")) << "\n";
    }
    for (auto &note : ctx.notes)
        cout << "  note  " << note << "\n";
    return 0;
}
} // namespace cx::migration
