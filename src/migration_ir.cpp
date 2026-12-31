// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <iostream>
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
    // An exact repeated definition is redundant only if it is still the
    // most recent definition of that macro. Preserve a later redefinition.
    auto macro_name = [](const string &definition) {
        return std::string_view(definition).substr(0, definition.find('='));
    };
    for (const auto &d : other.defines) {
        if (d.empty()) continue;
        auto previous = std::find_if(defines.rbegin(), defines.rend(), [&](const string &value) {
            return macro_name(value) == macro_name(d);
        });
        if (previous == defines.rend() || *previous != d)
            defines.push_back(d);
    }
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
    if (kind != "app" && kind != "static" && kind != "shared" &&
        kind != "objects" && kind != "test")
        origin.error("target kind is not representable as a native build target: " + kind, "target");
    if (units.empty())
        origin.error("target " + name + " has no compilable source files", "empty");
    // Match the native manifest's portable output-name contract at lowering.
    auto first_char = [](char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
               (ch >= '0' && ch <= '9') || ch == '_' || ch == '+';
    };
    if (output.empty() || output.size() > 111 || !first_char(output.front()) ||
        !std::all_of(output.begin(), output.end(), [&](char ch) {
            return first_char(ch) || ch == '.' || ch == '-';
        }))
        origin.error("invalid output file name", "path");
    (void)standard(std::to_string(cpp), origin);
    auto option_shape = [](const Strings &flags, const Location &at, const char *role) {
        for (const auto &flag : flags)
            if (flag.empty() || flag.find_first_of("\r\n") != string::npos || flag.contains('\0'))
                at.error(string("native ") + role + " option must be a nonempty single-line string", "option");
    };
    auto usage_data = [&](const Usage &usage, const Location &at) {
        option_shape(usage.flags, at, "compile");
        for (const auto &definition : usage.defines)
            if (definition.empty() || definition.find_first_of("\r\n") != string::npos ||
                definition.contains('\0'))
                at.error("native compile definition must be a nonempty single-line string", "option");
        for (const auto *dirs : {&usage.includes, &usage.system})
            for (const auto &dir : *dirs) {
                if (dir == ".") continue;
                auto invalid_dir = [&] {
                    at.error("native include directory requires a relative path with forward slashes or '.'",
                             "path");
                };
                if (dir.empty() || dir.contains('\0') ||
                    dir.find_first_of(":\\\r\n") != string::npos)
                    invalid_dir();
                const auto directory = path(dir);
                if (directory.has_root_path() ||
                    std::any_of(directory.begin(), directory.end(), [](const Path &part) {
                        return part.empty() || part == "." || part == "..";
                    }))
                    invalid_dir();
            }
        return usage.data();
    };
    Json n = {
        {"kind", kind}, {"output", output}, {"sources", Json::array()}, {"common", usage_data(common, origin)}};
    if (!generators.empty()) {
        n["generators"] = {{"schema", "cx-generated-plan/1"}, {"actions", Json::array()}};
        for (const auto &action : generators) n["generators"]["actions"].push_back(action.data());
    }
    if (!precompile_headers.empty()) {
        if (named_modules || std::any_of(units.begin(), units.end(), [](const Unit& u) {return u.c;}))
            origin.error("native C++ precompiled headers require a non-module C++-only target", "precompile");
        n["precompile"] = {{"headers", precompile_headers}};
        if (!precompile_excluded_sources.empty()) {
            std::set<string> selected;
            for (const auto &file : precompile_excluded_sources)
                if (!selected.insert(file).second ||
                    std::none_of(units.begin(), units.end(), [&](const Unit& u){return u.file == file;}))
                    origin.error("native precompile exclusion must name one active source: " + file, "precompile");
            n["precompile"]["exclude"] = precompile_excluded_sources;
        }
    } else if (!precompile_excluded_sources.empty())
        origin.error("native precompile exclusions require precompile headers", "precompile");
    if (!named_modules && !module_interfaces.empty())
        origin.error("module interfaces require named-module mode", "file-set");
    if (named_modules) {
        n["moduleInterfaces"] = module_interfaces;
        n["modules"] = true;
    }
    if (gnu)
        n["gnu"] = true;
    if (cpp_for_c)
        n["cxxForC"] = true;
    if (!link.empty()) {
        option_shape(link, origin, "link");
        n["link"] = link;
    }
    bool hasC = false;
    std::set<string> found;
    std::set<Path> source_paths;
    for (auto &u : units) {
        if (!found.insert(u.file).second)
            u.origin.error("duplicate translation unit " + u.file, "duplicate");
        auto invalid_source_path = [&] {
            u.origin.error("native translation unit requires a relative file path with forward slashes",
                           "path");
        };
        if (u.file.empty() || u.file.contains('\0') ||
            u.file.find_first_of(":\\\r\n") != string::npos)
            invalid_source_path();
        const auto source_path = path(u.file);
        if (source_path.has_root_path() ||
            std::any_of(source_path.begin(), source_path.end(), [](const Path &part) {
                return part.empty() || part == "." || part == "..";
            }))
            invalid_source_path();
        if (!source_paths.insert(source_path.lexically_normal()).second)
            u.origin.error("duplicate translation unit path " + u.file, "duplicate");
        const bool native_c = source_path.extension() == ".c" && !cpp_for_c;
        if (u.c != native_c)
            u.origin.error("translation unit language cannot be represented by native source mode: " + u.file,
                           "language");
        n["sources"].push_back(u.file);
        if (u.options != Usage{})
            n["perFile"][u.file] = usage_data(u.options, u.origin);
        if (u.c)
            hasC = true;
    }
    for (const auto &[file, visibility] : module_interfaces) {
        if (!found.contains(file))
            origin.error("module interface must name an active source: " + file, "file-set");
        if (visibility != "PUBLIC" && visibility != "PRIVATE")
            origin.error("module interface requires PUBLIC or PRIVATE scope: " + file, "file-set");
    }
    if (hasC) {
        if (c != 90 && c != 99 && c != 11 && c != 17 && c != 23)
            origin.error("unsupported C standard " + std::to_string(c), "standard");
        if (c != 17)
            n["cStandard"] = c;
        if (gnu_c)
            n["gnuC"] = true;
    }
    if (!tests.empty()) {
        if (kind != "app")
            origin.error("test must reference an executable", "test");
        n["kind"] = "test";
        std::set<string> test_labels;
        for (auto &test : tests) {
            if (test.label.empty())
                test.origin.error("test name must not be empty", "test");
            if (test.label.find_first_of("/\r\n") != string::npos || test.label.contains('\0'))
                test.origin.error("test name cannot contain slash, line breaks or embedded NUL", "test");
            if (!test_labels.insert(test.label).second)
                test.origin.error("duplicate test name " + test.label, "test");
            if (test.timeout < 0 || test.timeout > 86400)
                test.origin.error("test timeout must be 1 to 86400 seconds, or zero when unspecified", "test");
            Json spec = {{"label", test.label}};
            for (const auto &arg : test.args)
                if (arg.contains('\0'))
                    test.origin.error("test argument must not contain embedded NUL", "test");
            if (!test.args.empty())
                spec["arguments"] = test.args;
            if (!test.labels.empty())
                spec["tags"] = test.labels;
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
    // Auxiliary inputs are copied into the candidate rather than compiled.
    for (const auto &file : auxiliary) {
        auto invalid_auxiliary_path = [&] {
            origin.error("auxiliary input requires a relative file path with forward slashes", "path");
        };
        if (file.empty() || file.contains('\0') || file.find_first_of(":\\\r\n") != string::npos)
            invalid_auxiliary_path();
        const auto source_path = path(file);
        if (source_path.has_root_path() ||
            std::any_of(source_path.begin(), source_path.end(), [](const Path &part) {
                return part.empty() || part == "." || part == "..";
            }))
            invalid_auxiliary_path();
    }
    std::set<string> artifact_ids;
    for (const auto &artifact : artifacts) {
        if (artifact.empty() || artifact.contains('\0') || artifact.find_first_of("\r\n") != string::npos)
            origin.error("represented artifact requires a nonempty single-line identity", "target");
        if (!artifact_ids.insert(artifact).second)
            origin.error("duplicate represented artifact identity " + artifact, "target");
    }
    Json details = Json::array(), cases = Json::array();
    // A local linked dependency already orders its build before this target.
    auto order_only = build_only;
    std::erase_if(order_only, [&](const string &id) {
        return std::find(dependencies.begin(), dependencies.end(), id) != dependencies.end();
    });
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
            {"orderOnly", order_only},
            {"auxiliary", auxiliary},
            {"linkOrder", order},
            {"tests", cases},
            {"install", install},
            {"artifacts", artifacts.empty() ? Strings{output} : artifacts}};
}
void record_candidate_origin(Json &origin, const Json &target, const string &profile) {
    const string name = target.at("name");
    const auto &native = target.at("config").at("native");
    if (origin.is_null()) {
        origin = {{"target", name}, {"output", native.at("output")},
                  {"artifacts", target.at("artifacts")}, {"install", target.at("install")},
                  {"location", target.at("origin")}, {"auxiliary", target.at("auxiliary")}};
    } else {
        if (origin.at("target") != name || origin.at("install") != target.at("install"))
            fail("migration-blocked", name + ": incompatible target or installation metadata. "
                 "Select a smaller --target closure or a single --config.");
        // Candidate files are copied once for the entire profile matrix.
        // Configured headers and other auxiliary inputs may legitimately
        // differ between Debug and Release; take their stable union.
        auto all = origin.at("auxiliary").get<Strings>();
        for (const auto &file : target.at("auxiliary").get<Strings>()) unique_add(all, file);
        origin["auxiliary"] = std::move(all);
    }
    origin["profiles"][profile] = {{"output", native.at("output")},
                                   {"artifacts", target.at("artifacts")},
                                   {"sources", target.at("sources")},
                                   {"uses", target.at("uses")},
                                   {"auxiliary", target.at("auxiliary")}};
}
void record_candidate_test(Json &tests, const string &key, const Json &test,
                           const string &target, const string &profile) {
    if (tests.contains(key)) {
        auto contract = tests.at(key), incoming = test;
        // The declaration may occur on different conditional source lines.
        // Compare executable test contracts, not their provenance.
        contract.erase("origin");
        contract.erase("origins");
        incoming.erase("origin");
        if (contract != incoming)
            fail("migration-blocked", target + ": test contract changes between configurations. "
                 "Select a smaller --target closure or a single --config.");
    } else
        tests[key] = test;
    // Preserve the first origin for older consumers and exact profile facts
    // for diagnostics rather than replacing it with the most recent branch.
    tests[key]["origins"][profile] = test.at("origin");
}
void collect_candidate_action_material(const Path &source, const Json &native,
                                       const std::set<string> &outputs, const Json &configured,
                                       std::set<string> &inputs, std::set<string> &directories) {
    auto represented = [&](const string &name) {
        return outputs.contains(name) || configured.contains(name);
    };
    auto virtual_directory = [&](const string &name) {
        const auto prefix = name + "/";
        return std::any_of(outputs.begin(), outputs.end(),
                           [&](const string &output) { return output.starts_with(prefix); });
    };
    for (const char *field : {"generators", "generatorsDev", "generatorsRelease"})
        if (native.contains(field))
            for (const auto &action : native.at(field).at("actions")) {
                for (const auto &name : action.at("inputs").get<Strings>())
                    if (!represented(name)) inputs.insert(name);
                for (const auto &name : action.value("orderOnly", Strings{})) {
                    if (represented(name) || inputs.contains(name)) continue;
                    bool configured_directory = false;
                    for (const auto &[file, _] : configured.items())
                        if (file.starts_with(name + "/")) { configured_directory = true; break; }
                    if (virtual_directory(name) || configured_directory ||
                        fs::is_directory(local(source, name, "generator order-only path")))
                        directories.insert(name);
                    else
                        inputs.insert(name);
                }
            }
}
Json materialize_candidate_directories(const Path &source, const Path &stage,
                                       const std::set<string> &directories,
                                       const std::set<string> &action_outputs, Json &probes,
                                       const std::set<string> &virtual_directories) {
    Json events = Json::array();
    for (const auto &relative : directories) {
        auto dir = local(stage, relative, "candidate material directory");
        if (fs::is_directory(dir)) {
            events.push_back({{"path", relative}, {"outcome", "present"}});
            continue;
        }
        auto original = local(source, relative, "source material directory");
        const bool generated = std::any_of(action_outputs.begin(), action_outputs.end(),
            [&](const string &output) { return output.starts_with(relative + "/"); }) ||
            std::any_of(virtual_directories.begin(), virtual_directories.end(),
                [&](const string &entry) { return entry == relative || entry.starts_with(relative + "/"); });
        if (generated) {
            fs::create_directories(dir);
            events.push_back({{"path", relative}, {"outcome", "created-generated"}});
            continue;
        }
        if (original != source / path(relative) || !fs::is_directory(original))
            fail("migration", "missing include directory " + relative);
        fs::create_directories(dir);
        probes[relative]["directory"] = true;
        events.push_back({{"path", relative}, {"outcome", "created-source"}});
    }
    return events;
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
namespace {
bool has_control(const string &value) {
    return std::any_of(value.begin(), value.end(), [](unsigned char ch) {
        return ch < 0x20 || ch == 0x7f;
    });
}
std::optional<string> normalized_action_path(const string &raw) {
    if (raw.empty() || has_control(raw)) return std::nullopt;
    auto value = path(raw);
    if (value.has_root_path()) return std::nullopt;
    value = value.lexically_normal();
    if (value.empty() || value == "." ||
        std::any_of(value.begin(), value.end(), [](const Path &part) { return part == ".."; }))
        return std::nullopt;
    return u8(value);
}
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
    if (overrides.is_object() && overrides.contains("actions")) {
        // A normalized native plan envelope may include documentary root/output
        // fields, but must not silently discard another command override.
        for (const auto &[key, _] : overrides.items())
            if (key != "actions" && key != "schema" && key != "root" && key != "outputs")
                fallback.error("unsupported generator command override envelope field: " + key,
                               "generator");
        if (overrides.contains("schema") && overrides.at("schema") != "cx-generated-plan/1")
            fallback.error("unsupported generator command override schema; expected cx-generated-plan/1", "generator");
        entries = &overrides.at("actions");
    }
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
    } else fallback.error("actions must be an array or a keyed object", "generator");
    // Resolve only requested aliases before applying any command overrides.
    std::map<string, const GeneratorAction *> owners;
    std::map<const GeneratorAction *, string> assigned;
    std::map<string, Strings> requested_outputs;
    for (const auto &[key, _] : commands)
        if (auto normalized = normalized_action_path(key))
            requested_outputs[*normalized].push_back(key);
    for (const auto &action : graph.generators) {
        auto resolve = [&](const string &key) {
            if (!commands.contains(key)) return;
            auto [owner, added] = owners.emplace(key, &action);
            if (owner->second != &action)
                action.origin.error("ambiguous command override alias: " + key, "generator");
            if (added && !assigned.emplace(&action, key).second)
                action.origin.error("multiple command overrides for represented action: " + action.id, "generator");
        };
        resolve(action.id);
        for (const auto &output : action.outputs) {
            resolve(output);
            if (auto normalized = normalized_action_path(output)) {
                auto keys = requested_outputs.find(*normalized);
                if (keys != requested_outputs.end())
                    for (const auto &key : keys->second) resolve(key);
            }
        }
    }
    Json actions = Json::array();
    for (const auto &action : graph.generators) {
        Json value = action.data();
        const auto selection = assigned.find(&action);
        auto command = selection == assigned.end() ? commands.end() : commands.find(selection->second);
        if (command != commands.end()) {
            const auto &replacement = command->second;
            // A full represented/normalized row may carry documentary metadata.
            // Do not interpret it as a command change or compare its provenance.
            static const std::set<string> fields = {
                "id", "program", "arguments", "argv", "directory", "depfile", "environment",
                "inputs", "outputs", "dependsOn", "orderOnly", "always", "restat",
                "origin", "provenance", "source"};
            for (const auto &[field, _] : replacement.items())
                if (!fields.contains(field))
                    action.origin.error("unsupported generated command override field: " + field, "generator");
            if (replacement.contains("id")) {
                const auto &identity = replacement.at("id");
                if (!identity.is_string())
                    action.origin.error("id override assertion must be a string", "generator");
                if (identity != action.id && identity != command->first)
                    action.origin.error("a command override cannot change the represented action id", "generator");
            }
            if (replacement.contains("origin")) {
                const auto &origin = replacement.at("origin");
                if (!origin.is_object() || !origin.contains("file") || !origin.at("file").is_string() ||
                    !origin.contains("line") || !origin.at("line").is_number_integer() ||
                    !origin.contains("column") || !origin.at("column").is_number_integer())
                    action.origin.error("origin override assertion must be a source location", "generator");
                if (origin != action.origin.data())
                    action.origin.error("a command override cannot change the represented origin", "generator");
            }
            if (replacement.contains("argv") &&
                (replacement.contains("program") || replacement.contains("arguments")))
                action.origin.error("argv cannot be combined with program or arguments", "generator");
            for (const char *field : {"program", "directory", "depfile"})
                if (replacement.contains(field)) {
                    if (!replacement.at(field).is_string())
                        action.origin.error(string(field) + " must be an explicit string", "generator");
                    const auto &text = replacement.at(field).get_ref<const string&>();
                    if (text.empty()) {
                        if (string(field) == "program")
                            action.origin.error("program override must name a nonempty executable", "generator");
                        action.origin.error(string(field) + " override must name a nonempty path", "generator");
                    }
                    if (string(field) == "program" && has_control(text))
                        action.origin.error("program override must be control-free", "generator");
                    if (string(field) != "program" && !(string(field) == "directory" && text == ".") &&
                        !normalized_action_path(text))
                        action.origin.error(string(field) + " override must name a contained relative path",
                                            "generator");
                    value[field] = replacement.at(field);
                }
            if (replacement.contains("argv")) {
                const auto &argv = replacement.at("argv");
                if (!argv.is_array() || argv.empty() ||
                    !std::all_of(argv.begin(), argv.end(), [](const Json &v) { return v.is_string(); }) ||
                    argv.front().get_ref<const string&>().empty())
                    action.origin.error("argv requires a nonempty executable and explicit string arguments", "generator");
                if (argv.size() > 4097)
                    action.origin.error("argv override exceeds the 4096-argument limit", "generator");
                if (has_control(argv.front().get_ref<const string &>()))
                    action.origin.error("program override must be control-free", "generator");
                for (size_t i = 1; i < argv.size(); ++i)
                    if (has_control(argv[i].get_ref<const string &>()))
                        action.origin.error("argument override must be control-free", "generator");
                value["program"] = argv.front();
                value["arguments"] = Json::array();
                for (size_t i = 1; i < argv.size(); ++i) value["arguments"].push_back(argv[i]);
            } else if (replacement.contains("arguments")) {
                const auto &arguments = replacement.at("arguments");
                if (!arguments.is_array() ||
                    !std::all_of(arguments.begin(), arguments.end(), [](const Json &v) { return v.is_string(); }))
                    action.origin.error("arguments must contain explicit strings", "generator");
                if (arguments.size() > 4096)
                    action.origin.error("arguments override exceeds the 4096-entry limit", "generator");
                for (const auto &arg : arguments)
                    if (has_control(arg.get_ref<const string &>()))
                        action.origin.error("argument override must be control-free", "generator");
                value["arguments"] = arguments;
            }
            for (const char *field : {"outputs", "inputs", "dependsOn", "orderOnly"})
                if (replacement.contains(field) && replacement.at(field) != value.value(field, Json::array()))
                    action.origin.error(string("a command override cannot change the represented ") + field, "generator");
            for (const char *field : {"always", "restat"})
                if (replacement.contains(field)) {
                    if (!replacement.at(field).is_boolean())
                        action.origin.error(string(field) + " override assertion must be boolean", "generator");
                    if (replacement.at(field).get<bool>() != value.value(field, false))
                        action.origin.error(string("a command override cannot change the represented ") + field, "generator");
                }
            if (replacement.contains("environment")) {
                const auto &environment = replacement.at("environment");
                if (!environment.is_object() ||
                    !std::all_of(environment.begin(), environment.end(),
                                 [](const Json &entry) { return entry.is_string(); }))
                    action.origin.error("environment override must be an object of explicit strings", "generator");
                if (environment.size() > 128)
                    action.origin.error("environment override exceeds the 128-entry limit", "generator");
                for (const auto &[key, entry] : environment.items())
                    if (key.empty() || has_control(key) || has_control(entry.get_ref<const string &>()))
                        action.origin.error("environment override requires nonempty names and control-free strings",
                                            "generator");
                value["environment"] = environment;
            }
            commands.erase(command);
        }
        actions.push_back(std::move(value));
    }
    if (!commands.empty()) fallback.error("command override does not name a represented action: " + commands.begin()->first,
                                          "generator");
    return {{"schema", "cx-generated-plan/1"}, {"actions", std::move(actions)}};
}
Json Graph::data() const {
    // Each projected native generated-action list is a self-contained ID closure.
    auto action_ids = [](const std::vector<GeneratorAction> &actions) {
        if (actions.size() > 256)
            actions[256].origin.error("generated action plan exceeds the 256-action limit", "generator");
        std::map<string, const GeneratorAction *> ids;
        size_t total_inputs = 0, total_outputs = 0;
        for (const auto &action : actions) {
            auto list_limit = [&](const Strings &items, const char *field) {
                if (items.size() > 4096)
                    action.origin.error(string("generated action ") + field + " exceeds the 4096-entry limit",
                                        "generator");
            };
            list_limit(action.arguments, "arguments");
            list_limit(action.inputs, "inputs");
            list_limit(action.outputs, "outputs");
            list_limit(action.depends_on, "dependsOn");
            list_limit(action.order_only, "orderOnly");
            total_inputs += action.inputs.size();
            total_outputs += action.outputs.size();
            if (total_inputs > 8192)
                action.origin.error("generated action plan exceeds the 8192-input limit", "generator");
            if (total_outputs > 4096)
                action.origin.error("generated action plan exceeds the 4096-output limit", "generator");
            if (action.id.empty())
                action.origin.error("generated action id must not be empty", "generator");
            if (!ids.emplace(action.id, &action).second)
                action.origin.error("duplicate generated action id " + action.id, "generator");
        }
        for (const auto &action : actions)
            for (const auto &dep : action.depends_on)
                if (!ids.contains(dep))
                    action.origin.error("generated action dependency is absent from its plan: " + dep,
                                        "generator");
        return ids;
    };
    const auto graph_actions = action_ids(generators);
    // The native plan compares graph paths after lexical relative normalization.
    auto action_path = [](const string &raw, const Location &at) {
        auto value = normalized_action_path(raw);
        if (!value)
            at.error("generated action path must name a relative file or directory", "generator");
        return *value;
    };
    std::map<string, const GeneratorAction *> output_owners;
    for (const auto &action : generators) {
        if (has_control(action.id))
            action.origin.error("generated action id must be control-free", "generator");
        if (action.program.empty() || has_control(action.program))
            action.origin.error("generated action program must be a nonempty control-free string",
                                "generator");
        for (const auto &arg : action.arguments)
            if (has_control(arg))
                action.origin.error("generated action argument must be control-free", "generator");
        if (action.outputs.empty() && !action.always)
            action.origin.error("generated action requires at least one output unless always=true", "generator");
        if (action.directory != ".")
            (void)action_path(action.directory, action.origin);
        if (!action.depfile.empty())
            (void)action_path(action.depfile, action.origin);
        if (action.environment.size() > 128)
            action.origin.error("generated action environment exceeds the 128-entry limit", "generator");
        for (const auto &[key, value] : action.environment)
            if (key.empty() || has_control(key) || has_control(value))
                action.origin.error("generated action environment requires nonempty names and control-free strings",
                                    "generator");
        for (const auto &output : action.outputs)
            if (auto [owner, added] = output_owners.emplace(action_path(output, action.origin), &action);
                !added)
                action.origin.error("multiple declarations of generated output " + owner->first, "generator");
    }
    // Mirror implicit normalized producer edges, but retain represented action order.
    std::map<string, Strings> action_edges;
    for (const auto &action : generators) {
        auto &edges = action_edges[action.id];
        edges = action.depends_on;
        for (const auto *paths : {&action.inputs, &action.order_only})
            for (const auto &file : *paths) {
                const auto owner = output_owners.find(action_path(file, action.origin));
                if (owner != output_owners.end() && owner->second->id != action.id)
                    unique_add(edges, owner->second->id);
            }
    }
    enum class ActionVisit { active, complete };
    struct ActionFrame { const GeneratorAction *action; size_t next = 0; };
    std::map<string, ActionVisit> action_visited;
    std::vector<ActionFrame> action_pending;
    for (const auto &action : generators) {
        if (!action_visited.emplace(action.id, ActionVisit::active).second) continue;
        action_pending.push_back({&action});
        while (!action_pending.empty()) {
            auto &frame = action_pending.back();
            const auto &node = *frame.action;
            const auto &edges = action_edges.at(node.id);
            if (frame.next == edges.size()) {
                action_visited.at(node.id) = ActionVisit::complete;
                action_pending.pop_back();
                continue;
            }
            const auto &id = edges[frame.next++];
            auto [mark, added] = action_visited.emplace(id, ActionVisit::active);
            if (added) action_pending.push_back({graph_actions.at(id)});
            else if (mark->second == ActionVisit::active)
                node.origin.error("generated action dependency cycle at " + node.id + " -> " + id,
                                  "generator");
        }
    }
    std::set<string> selected;
    for (const auto &root : roots) {
        const auto target = targets.find(root);
        if (target == targets.end())
            Location{"migration-graph"}.error("unknown selected root " + root, "target");
        if (!selected.insert(root).second)
            target->second.origin.error("duplicate selected root " + root, "target");
    }
    Json items = Json::array();
    // Migration rules use one represented dependency coordinate per alias.
    std::map<string, string> import_coordinates;
    for (auto &[name, t] : targets) {
        if (name.empty() || t.name != name)
            t.origin.error("target name does not match graph identity " + name, "target");
        std::set<string> linked, order_only;
        for (const auto &dep : t.dependencies) {
            if (!targets.contains(dep))
                t.origin.error("unknown target dependency " + dep, "dependency");
            if (!linked.insert(dep).second)
                t.origin.error("duplicate target dependency " + dep, "dependency");
        }
        for (const auto &dep : t.build_only) {
            if (!targets.contains(dep))
                t.origin.error("unknown order-only target dependency " + dep, "dependency");
            if (!order_only.insert(dep).second)
                t.origin.error("duplicate order-only target dependency " + dep, "dependency");
        }
        if (!t.imports.is_object())
            t.origin.error("target imports must be a keyed object", "dependency");
        for (const auto &[alias, spec] : t.imports.items()) {
            if (alias.empty() || !spec.is_object())
                t.origin.error("target import requires a nonempty alias and object descriptor", "dependency");
            if (alias.size() > 63 || alias.front() < 'a' || alias.front() > 'z' ||
                !std::all_of(alias.begin(), alias.end(), [](char ch) {
                    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                           (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
                }))
                t.origin.error("target import alias must be a native dependency identifier", "dependency");
            if (!linked.insert(alias).second)
                t.origin.error("import name collides with workspace dependency", "dependency");
            if (order_only.contains(alias))
                t.origin.error("import name collides with order-only workspace dependency", "dependency");
            const auto dependency = spec.find("dependency");
            if (dependency == spec.end() || !dependency->is_string() ||
                dependency->get_ref<const string &>().empty() ||
                dependency->get_ref<const string &>().find_first_of("\r\n") != string::npos ||
                dependency->get_ref<const string &>().contains('\0'))
                t.origin.error("target import requires a nonempty dependency string", "dependency");
            const auto &coordinate = dependency->get_ref<const string &>();
            auto [represented, inserted] = import_coordinates.emplace(alias, coordinate);
            if (!inserted && represented->second != coordinate)
                t.origin.error("target import alias has conflicting represented dependency identity: " + alias,
                               "dependency");
            if (const auto adapter = spec.find("adapter");
                adapter != spec.end() && !adapter->is_object())
                t.origin.error("target import adapter must be an object when specified", "dependency");
        }
        if (linked != std::set<string>(t.order.begin(), t.order.end()))
            t.origin.error("incomplete link order for " + name, "dependency");
        const auto target_actions = action_ids(t.generators);
        for (const auto &action : t.generators) {
            auto represented = graph_actions.find(action.id);
            if (represented == graph_actions.end())
                action.origin.error("target generated action is absent from the graph: " + action.id,
                                    "generator");
            const auto &canonical = *represented->second;
            // Compare only executable plan fields, not source/evidence metadata.
            if (action.program != canonical.program || action.arguments != canonical.arguments ||
                action.directory != canonical.directory || action.depfile != canonical.depfile ||
                action.inputs != canonical.inputs || action.outputs != canonical.outputs ||
                action.depends_on != canonical.depends_on || action.order_only != canonical.order_only ||
                action.environment != canonical.environment || action.always != canonical.always ||
                action.restat != canonical.restat)
                action.origin.error("target generated action differs from the represented graph action: " +
                                    action.id, "generator");
            for (const auto *paths : {&action.inputs, &action.order_only})
                for (const auto &file : *paths) {
                    const auto owner = output_owners.find(action_path(file, action.origin));
                    if (owner != output_owners.end() && !target_actions.contains(owner->second->id))
                        action.origin.error("target generated action needs its graph output producer: " +
                                            owner->second->id, "generator");
                }
        }
        items.push_back(t.data());
    }
    // Local linked and order-only edges share one build scheduling graph.
    // Keep an explicit traversal stack; report the declaration closing a cycle.
    enum class Visit { active, complete };
    struct Frame { const Target *target; size_t next = 0; };
    std::map<string, Visit> visited;
    std::vector<Frame> pending;
    for (const auto &[name, target] : targets) {
        if (!visited.emplace(name, Visit::active).second) continue;
        pending.push_back({&target});
        while (!pending.empty()) {
            auto &frame = pending.back();
            const auto &node = *frame.target;
            if (frame.next == node.dependencies.size() + node.build_only.size()) {
                visited.at(node.name) = Visit::complete;
                pending.pop_back();
                continue;
            }
            const auto index = frame.next++;
            const auto &id = index < node.dependencies.size()
                ? node.dependencies[index] : node.build_only[index - node.dependencies.size()];
            auto [mark, added] = visited.emplace(id, Visit::active);
            if (added) pending.push_back({&targets.at(id)});
            else if (mark->second == Visit::active)
                node.origin.error("target dependency cycle at " + node.name + " -> " + id, "cycle");
        }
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
namespace {
bool configured_directory(const std::set<string> &dirs, const string &name) {
    return std::any_of(dirs.begin(), dirs.end(),
        [&](const string &dir) { return dir == name || dir.starts_with(name + "/"); });
}
} // namespace
bool Context::available(const Path &input, const Location &at, bool directory) {
    auto p = clean_path(input);
    checked(root, p, at);
    if (p == root)
        return directory;
    auto rel = u8(p.lexically_relative(root));
    if (!directory && generated.contains(rel))
        return true;
    if (directory && configured_directory(virtual_directories, rel)) return true;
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
        if (fs::is_directory(p) || configured_directory(virtual_directories, rel))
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
namespace {
bool generated_tree_overlap(const string &left, const string &right) {
    const auto a = u8(path(left).lexically_normal()), b = u8(path(right).lexically_normal());
    return a == b || a.starts_with(b + "/") || b.starts_with(a + "/");
}
} // namespace
void Context::make_directory(const Path &input, const Location &at) {
    auto directory = clean_path(input);
    checked(root, directory, at);
    const auto relative = u8(directory.lexically_relative(root));
    if (relative != "cx-generated" && !relative.starts_with("cx-generated/"))
        at.error("directory creation outside the virtual build directory", "side-effect");
    auto conflicts = [&](const string &file) {
        const auto normalized = u8(path(file).lexically_normal());
        return relative == normalized || relative.starts_with(normalized + "/");
    };
    for (const auto &[file, _] : generated.items())
        if (conflicts(file)) at.error("configured directory conflicts with a configured file: " + relative, "path");
    for (const auto &file : declared_outputs)
        if (conflicts(file)) at.error("configured directory conflicts with an action output: " + relative, "path");
    for (auto cursor = directory; cursor != root; cursor = cursor.parent_path())
        if (fs::is_regular_file(cursor))
            at.error("configured directory conflicts with a source file: " + relative, "path");
    virtual_directories.insert(relative);
}
string Context::declare_output(const Path &base, const string &value, const Location &at) {
    if (value.empty() || value.find_first_of("\r\n") != string::npos || value.contains('\0'))
        at.error("expected a generated output path", "path");
    const Path output = clean_path(base / path(value));
    checked(root, output, at);
    if (output == root) at.error("a generated output must name a file", "path");
    const string relative = u8(output.lexically_relative(root));
    if (configured_directory(virtual_directories, relative))
        at.error("an action output collides with a configured directory: " + relative, "generator");
    for (const auto &[name, _] : generated.items())
        if (generated_tree_overlap(relative, name))
            at.error("an action output collides with a configured file: " + relative, "generator");
    for (const auto &name : declared_outputs)
        if (name != relative && generated_tree_overlap(relative, name))
            at.error("an action output conflicts with another action output path: " + relative, "generator");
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
namespace {
void check_generated_tree(const Json &files, const string &name, const Location &at) {
    const auto identity = u8(path(name).lexically_normal());
    for (const auto &[file, _] : files.items()) {
        const auto existing = u8(path(file).lexically_normal());
        if ((identity == existing && name != file) ||
            identity.starts_with(existing + "/") || existing.starts_with(identity + "/"))
            at.error("configured file path conflicts with another generated file " + name, "path");
    }
}
} // namespace
void Context::emit(const string &relative, const string &body, const Location &at) {
    auto f = local(root, relative, "generated file");
    if (!relative.starts_with("cx-generated/") || fs::exists(f) || fs::is_symlink(f))
        at.error("configure output must be a new file below the virtual binary directory", "path");
    for (const auto &name : declared_outputs)
        if (generated_tree_overlap(relative, name))
            at.error("a configured file collides with an action output: " + relative, "generator");
    if (configured_directory(virtual_directories, u8(path(relative).lexically_normal())))
        at.error("configured file collides with a configured directory: " + relative, "path");
    check_generated_tree(generated, relative, at);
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
        for (auto *dirs : {&usage.includes, &usage.system}) {
            Strings projected_dirs;
            for (const auto &directory : *dirs) {
                const auto prefix = directory + "/";
                bool moved = false, retained = false;
                for (const auto &[file, _] : files.items()) {
                    if (!file.starts_with(prefix)) continue;
                    string projected = file;
                    relocate(projected);
                    if (projected == file) retained = true;
                    else moved = true;
                }
                // An already isolated file still needs its original include
                // root. In a mixed tree retain that root before the new one.
                if (!moved || retained) unique_add(projected_dirs, directory);
                if (moved) {
                    string projected = directory;
                    relocate(projected);
                    unique_add(projected_dirs, projected);
                }
            }
            *dirs = std::move(projected_dirs);
        }
    };
    for (auto &[_, target] : graph.targets) {
        options(target.common);
        for (auto &file : target.auxiliary)
            if (files.contains(file))
                relocate(file);
        for (auto &header : target.precompile_headers)
            if (files.contains(header)) relocate(header);
        for (auto &source : target.precompile_excluded_sources)
            if (files.contains(source)) relocate(source);
        for (auto &use : target.provenance)
            if (use.contains("precompileHeader")) {
                auto file = use.at("precompileHeader").get<string>();
                if (files.contains(file)) relocate(file);
                use["precompileHeader"] = std::move(file);
            } else if (use.contains("precompileExcludedSource")) {
                auto file = use.at("precompileExcludedSource").get<string>();
                if (files.contains(file)) relocate(file);
                use["precompileExcludedSource"] = std::move(file);
            }
        Variables relocated_modules;
        for (const auto &[name, visibility] : target.module_interfaces) {
            string file = name;
            if (files.contains(file))
                relocate(file);
            relocated_modules.emplace(file, visibility);
        }
        target.module_interfaces = std::move(relocated_modules);
        for (auto &use : target.provenance)
            if (use.contains("fileSet")) {
                const auto members = use.at("files").get<Strings>();
                Strings bases;
                for (const auto &directory : use.at("baseDirectories").get<Strings>()) {
                    bool moved = false, retained = false;
                    for (const auto &member : members) {
                        if (!member.starts_with(directory + "/")) continue;
                        string projected = member;
                        if (files.contains(member)) relocate(projected);
                        if (projected == member) retained = true;
                        else moved = true;
                    }
                    // Mixed file sets need both bases. Unrelated generated
                    // material must not move a base with only ordinary members.
                    if (!moved || retained) unique_add(bases, directory);
                    if (moved) {
                        string projected = directory;
                        relocate(projected);
                        unique_add(bases, projected);
                    }
                }
                use["baseDirectories"] = std::move(bases);
                for (auto &value : use.at("files")) {
                    auto file = value.get<string>();
                    if (files.contains(file)) relocate(file);
                    value = std::move(file);
                }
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
        if (ctx.generated.contains(name))
            at.error("profile output collides with another generated path " + name, "path");
        check_generated_tree(ctx.generated, name, at);
        ctx.generated[name] = std::move(data);
    }
}
} // namespace
std::vector<Graph> evaluate_profiles(Context &ctx, const Strings &profiles,
                                     const std::function<Graph(const string &)> &evaluate) {
    Location start{ctx.entry};
    if (profiles.empty() || profiles.size() > 2)
        start.error("select one migration configuration or a Debug and Release pair", "matrix");
    if (profiles.size() == 2 &&
        !((profiles[0] == "Debug" && profiles[1] == "Release") ||
          (profiles[0] == "Release" && profiles[1] == "Debug")))
        start.error("two migration configurations must be Debug and Release", "matrix");
    for (const auto &profile : profiles)
        if (profile != "Debug" && profile != "Release" && profile != "MinSizeRel" &&
            profile != "RelWithDebInfo" && profile != "ReleaseDbg")
            start.error("unsupported represented migration configuration", "matrix");
    std::vector<Graph> result;
    Json generated;
    std::set<string> directories;
    for (auto &profile : profiles) {
        ctx.generated = Json::object();
        ctx.declared_outputs.clear();
        ctx.virtual_directories.clear();
        auto graph = evaluate(profile);
        directories.insert(ctx.virtual_directories.begin(), ctx.virtual_directories.end());
        if (graph.profile != profile)
            start.error("represented migration graph does not match the selected configuration", "matrix");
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
    ctx.virtual_directories = std::move(directories);
    // Candidate material is global even when runtime actions belong to one
    // configuration. Check the final emitted tree against each selected graph,
    // rather than only the declarations observed during that configuration.
    for (const auto &graph : result)
        for (const auto &action : graph.generators) {
            auto check = [&](const string &output) {
                if (output.empty()) return;
                if (configured_directory(ctx.virtual_directories, u8(path(output).lexically_normal())))
                    action.origin.error("configured directory conflicts with a " + graph.profile +
                                        " action output: " + output, "generator");
                for (const auto &[file, _] : ctx.generated.items())
                    if (generated_tree_overlap(output, file))
                        action.origin.error("configured material conflicts with a " + graph.profile +
                                            " action output: " + output, "generator");
            };
            for (const auto &output : action.outputs) check(output);
            check(action.depfile);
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
    if (!ctx.virtual_directories.empty())
        findings["configuredDirectories"] = ctx.virtual_directories;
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
        std::cout << findings.dump(2) << "\n";
        return 0;
    }
    for (auto &g : graphs) {
        std::cout << ctx.language << "  " << ctx.entry << "   " << g.profile << "\n";
        for (auto &[key, t] : g.targets)
            std::cout << "  " << key << "  " << t.kind << "  " << t.units.size() << " units  "
                 << t.origin.file << ":" << t.origin.line
                 << (t.order.empty() ? "" : "  -> " + join(t.order, ", ")) << "\n";
    }
    for (auto &note : ctx.notes)
        std::cout << "  note  " << note << "\n";
    return 0;
}
} // namespace cx::migration
