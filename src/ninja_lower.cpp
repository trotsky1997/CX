// SPDX-License-Identifier: Apache-2.0
#include "ninja_frontend.hpp"
#include "ninja_dyndep.hpp"
#include "migration_path.hpp"
#include <cctype>
#include <regex>

namespace cx::migration::ninja {
namespace {
bool source(const string &name) {
    static const std::set<string> extensions = {".c", ".cc", ".cpp", ".cxx", ".c++", ".C", ".CPP"};
    return extensions.contains(u8(path(name).extension()));
}
bool contains(const Strings &items, const string &v) {
    return std::find(items.begin(), items.end(), v) != items.end();
}
struct Action {
    string kind, program, mode, language;
    bool gnu = false, cpp_for_c = false;
    Strings inputs, link, search, headers;
    std::vector<std::pair<string, string>> libraries;
    Usage usage;
};
bool versioned(const string &s, const string &key) {
    if (s == key)
        return true;
    if (!s.starts_with(key + "-") || s.size() == key.size() + 1)
        return false;
    return std::all_of(s.begin() + key.size() + 1, s.end(),
                       [](char c) { return c == '.' || (c >= '0' && c <= '9'); });
}
string program(const string &s) {
    auto p = u8(path(s).filename());
    if (p.ends_with(".exe"))
        p.resize(p.size() - 4);
    return p;
}
Strings command(const Edge &e) {
    auto &at = e.at;
    Strings result, group;
    bool pre = false, post = false;
    auto finish = [&] {
        if (group.empty())
            at.error("empty command in Ninja rule", "command");
        auto exe = program(group.front());
        if (group == Strings{":"}) {
        } else if (exe == "rm" && group.size() == 3 && group[1] == "-f" &&
                   group[2] == e.outputs.front() && result.empty())
            pre = true;
        else if (exe == "cmake" && group.size() == 5 && group[1] == "-E" && group[2] == "rm" &&
                 group[3] == "-f" && group[4] == e.outputs.front() && result.empty())
            pre = true;
        else if ((exe == "ranlib" || exe == "llvm-ranlib") && group.size() == 2 &&
                 group[1] == e.outputs.front() && !result.empty())
            post = true;
        else if (!result.empty())
            at.error("compound Ninja command requires a manual rule", "command");
        else
            result = group;
        group.clear();
    };
    for (auto &arg : e.arguments()) {
        if (arg == "&&")
            finish();
        else
            group.push_back(arg);
    }
    finish();
    if (result.empty())
        at.error("rule has no build operation", "command");
    if ((pre || post) && program(result.front()) != "ar" && program(result.front()) != "llvm-ar" &&
        program(result.front()) != "gcc-ar")
        at.error("archive wrapper on non-archive command", "command");
    return result;
}
Action classify(const Edge &e, Context &ctx, const Strings &headers,
                const Variables &generated_paths) {
    auto &at = e.at;
    if (!e.dyndep_outputs.empty())
        e.dyndep_outputs.begin()->second.error("dyndep adds a compiler/link output that cannot be mapped to native sources or module material; BMI/object/side outputs need an explicit native provider", "dyndep-output");
    if (e.outputs.size() != 1 || !e.implicit_outputs.empty())
        at.error("one output per compile or link action is required", "edge");
    if ((!e.get("dyndep").empty() && e.dyndep_material.empty()) || !e.validations.empty())
        at.error("unbound dynamic dependencies and validation commands require a manual rule", "edge");
    auto argv = command(e);
    Action a;
    auto &out = e.outputs.front();
    auto exe = program(argv.front());
    a.program = exe;
    if (exe == "ar" || exe == "gcc-ar" || exe == "llvm-ar") {
        if (argv.size() < 4)
            at.error("incomplete archive invocation", "command");
        auto flags = argv[1];
        if (flags.starts_with("-"))
            flags.erase(0, 1);
        if (flags.find_first_not_of("qrscDv") != string::npos ||
            flags.find_first_of("rq") == string::npos || normalize(argv[2], at) != out)
            at.error("expected ar rcs or qc with declared output", "command");
        a.kind = "static";
        for (size_t i = 3; i < argv.size(); ++i)
            a.inputs.push_back(normalize(argv[i], at));
        return a;
    }
    bool cc = versioned(exe, "gcc") || versioned(exe, "cc") || versioned(exe, "clang");
    bool cxx = versioned(exe, "c++") || versioned(exe, "g++") || versioned(exe, "clang++") ||
               versioned(exe, "cxc");
    if (!cc && !cxx)
        at.error("rule " + e.rule->name +
                     " is not a supported compiler, linker or archiver. No command ran.",
                 "command");
    bool compile = false, shared = false, reloc = false, after_library = false;
    string output;
    for (size_t i = 1; i < argv.size(); ++i) {
        auto &flag = argv[i];
        auto value = [&](size_t n = string::npos) {
            if (n < flag.size())
                return flag.substr(n);
            if (++i >= argv.size())
                at.error("missing argument for " + flag, "option");
            return argv[i];
        };
        if (flag == "-c")
            compile = true;
        else if (flag == "-shared")
            shared = true;
        else if (flag == "-r")
            reloc = true;
        else if (flag == "-MD" || flag == "-MMD" || flag == "-MP" || flag == "-pipe" ||
                 flag == "-fdiagnostics-color" || flag == "-fdiagnostics-color=always" ||
                 flag == "-fdiagnostics-color=never" || flag.starts_with("-Wl,--dependency-file="))
            continue;
        else if (flag.starts_with("-MF") || flag.starts_with("-MT") || flag.starts_with("-MQ"))
            (void)value(3);
        else if (flag.starts_with("-o")) {
            if (!output.empty())
                at.error("multiple output arguments", "command");
            output = normalize(value(2), at);
        } else if (flag.starts_with("-std=")) {
            auto mode = flag.substr(5);
            a.gnu = mode.starts_with("gnu");
            auto off = mode.find("++");
            if (off != string::npos && (mode.starts_with("gnu++") || mode.starts_with("c++")))
                a.mode = "c++" + std::to_string(standard(mode.substr(off + 2), at));
            else {
                if (!a.gnu && !mode.starts_with('c'))
                    at.error("unsupported language standard " + mode, "standard");
                string v = mode.substr(a.gnu ? 3 : 1);
                if (v == "2x")
                    v = "23";
                if (v != "90" && v != "99" && v != "11" && v != "17" && v != "23")
                    at.error("unsupported C standard " + v, "standard");
                a.mode = "c" + v;
            }
        } else if (flag.starts_with("-L")) {
            auto dir = normalize(value(2), at);
            if (dir != ".")
                (void)local(ctx.build, dir, "Ninja library directory");
            unique_add(a.search, dir);
        } else if (flag == "-l") {
            auto library = "-l" + value();
            option(library, true, at);
            after_library = true;
            a.link.push_back(library);
        } else if (flag.starts_with("-I") || flag.starts_with("-isystem")) {
            auto system = flag.starts_with("-isystem");
            auto dir = value(system ? 8 : 2);
            auto &dirs = system ? a.usage.system : a.usage.includes;
            auto name = normalize(dir, at);
            const auto prefix = name == "." ? string{} : name + "/";
            bool mapped = false;
            for (const auto &header : headers) {
                ctx.tick(at);
                if (header.starts_with(prefix)) {
                    unique_add(dirs, name == "." ? "cx-generated" : "cx-generated/" + name);
                    unique_add(a.headers, header);
                    mapped = true;
                }
            }
            bool future = false;
            for (const auto &[original, replacement] : generated_paths) {
                const auto spelling = path(original).is_absolute()
                    ? u8(path(original).lexically_relative(ctx.build)) : original;
                if (!spelling.starts_with(prefix)) continue;
                const auto suffix = spelling.substr(prefix.size());
                if (replacement.size() < suffix.size()) continue;
                auto mapped_directory = replacement.substr(0, replacement.size() - suffix.size());
                while (mapped_directory.ends_with('/')) mapped_directory.pop_back();
                unique_add(dirs, mapped_directory.empty() ? "." : mapped_directory);
                future = true;
            }
            if ((!mapped && !future) || (fs::is_directory(ctx.build / path(dir)) &&
                                        inside(ctx.root, (ctx.build / path(dir)).lexically_normal())))
                unique_add(dirs, ctx.file(ctx.build, dir, at, true));
        } else if (flag.starts_with("-D")) {
            auto def = value(2);
            if (def.empty() || credential(def) || def.find_first_of("\n\r") != string::npos)
                at.error("nonportable macro requires a local override", "private");
            unique_add(a.usage.defines, def);
        } else if (flag.starts_with("-x")) {
            a.language = value(2);
            if (a.language != "c" && a.language != "c++")
                at.error("unknown language " + a.language, "language");
        } else if (flag == "-Wl,-soname," + u8(path(out).filename()))
            continue;
#ifdef _WIN32
        else if (out.ends_with(".exe") &&
                 flag == "-Wl,--major-image-version,0,--minor-image-version,0")
            continue;
        else if (out.ends_with(".exe") &&
                 flag == "-Wl,--out-implib,lib" + u8(path(out).stem()) + ".dll.a")
            ctx.note("The MinGW executable is selected. An optional executable export archive is "
                     "outside the translated outputs.");
#endif
        else if (flag.starts_with("-")) {
            option(flag, true, at);
            if (flag.starts_with("-l") || flag.starts_with("-Wl,--start-group") ||
                flag.starts_with("-Wl,--end-group") || flag.ends_with("as-needed"))
                after_library = true;
            a.link.push_back(flag);
        } else if (!flag.empty()) {
            if (after_library)
                at.error("a file after a positional link option would change link order", "link");
            a.inputs.push_back(normalize(flag, at));
        } else
            at.error("empty command argument", "command");
    }
    if (output.empty() && compile && a.inputs.size() == 1)
        output = u8(path(a.inputs.front()).stem()) + ".o";
    if (output.empty() && !compile)
        output = "a.out";
    if (output != out)
        at.error("command output does not match declared output " + out, "command");
    if ((compile && shared) || (compile && reloc) || (shared && reloc))
        at.error("conflicting compiler actions", "command");
    a.kind = compile ? "compile" : shared ? "shared" : reloc ? "objects" : "app";
    if (compile && (a.inputs.size() != 1 || !source(a.inputs.front())))
        at.error("compile rule must consume one C or C++ translation unit", "edge");
    bool has_source = std::any_of(a.inputs.begin(), a.inputs.end(), source);
    if (compile || has_source) {
        if (a.language.empty())
            a.language = cc ? "auto" : "c++";
        for (auto &flag : a.link) {
            if (!compile && (flag.starts_with("-l") || flag.starts_with("-Wl,") ||
                             flag == "-static" || flag == "-s"))
                continue;
            option(flag, false, at);
            a.usage.flags.push_back(flag);
        }
        if (compile)
            a.link.clear();
    }
    return a;
}
class Lower {
    Context &ctx;
    const File &file;
    Graph graph;
    std::map<const Edge *, Action> actions;
    std::map<const Edge *, string> names;
    std::set<const Edge *> pending, expanded, embedded;
    std::set<const Edge *> manifest_edges, preparing, generator_active;
    std::map<const Edge *, std::vector<GeneratorAction>> generator_plans;
    Variables generated_paths;
    std::set<string> graph_generator_ids;
    std::vector<GeneratorAction> selected_generators;
    static Location dependency_origin(const Edge& edge,const string& name) {
        const auto origin=edge.dyndep_inputs.find(name);
        return origin==edge.dyndep_inputs.end()?edge.at:origin->second;
    }
    std::map<string, std::pair<string, bool>> languages;
    static void append_generators(std::vector<GeneratorAction> &into,
                                  const std::vector<GeneratorAction> &more) {
        for (const auto &action : more)
            if (std::none_of(into.begin(), into.end(), [&](const auto &existing) {
                    return existing.id == action.id;
                })) into.push_back(action);
    }
    bool build_driver(const Edge &edge) const {
        const auto argv = command(edge);
        const auto exe = program(argv.front());
        return exe == "ar" || exe == "gcc-ar" || exe == "llvm-ar" ||
               versioned(exe, "gcc") || versioned(exe, "cc") || versioned(exe, "clang") ||
               versioned(exe, "c++") || versioned(exe, "g++") || versioned(exe, "clang++") ||
               versioned(exe, "cxc");
    }
    Path action_directory() const {
        if (inside(ctx.root, ctx.build)) return ctx.build;
        return local(ctx.root, "cx-generated/ninja/" + graph.profile, "Ninja generated directory");
    }
    string output_path(const string &name, const Location &at) {
        const auto original = (ctx.build / path(name)).lexically_normal();
        if (!inside(ctx.build, original)) at.error("generator output leaves the build directory", "path");
        const auto output = action_directory() / original.lexically_relative(ctx.build);
        const auto relative = ctx.declare_output(ctx.root, u8(output.lexically_relative(ctx.root)), at);
        generated_paths[name] = relative;
        return relative;
    }
    const std::vector<GeneratorAction> &generator(const Edge &edge) {
        if (generator_plans.contains(&edge)) return generator_plans.at(&edge);
        if (manifest_edges.contains(&edge))
            edge.at.error("manifest regeneration remains a separate unrepresented constraint", "generator");
        if (!generator_active.insert(&edge).second || generator_active.size() > 128)
            edge.at.error("Ninja generator dependency cycle", "cycle");
        if ((!edge.get("dyndep").empty() && edge.dyndep_material.empty()) || !edge.validations.empty())
            edge.at.error("unbound generator dyndep/validation requires an explicit native rule", "generator");
        const auto argv = command(edge);
        if (argv.front().contains('='))
            edge.at.error("shell environment assignments require explicit action environment semantics", "command");
        static const std::set<string> shells = {"sh", "bash", "dash", "zsh", "ksh", "cmd", "cmd.exe",
                                                 "powershell", "powershell.exe", "pwsh", "pwsh.exe"};
        if (shells.contains(lower(u8(path(argv.front()).filename()))))
            edge.at.error("shell generator bodies require an explicit native rule", "generator");
        GeneratorAction action;
        action.id = "ninja:" + graph.profile + ":" + edge.outputs.front();
        action.origin = edge.at;
        action.restat = !edge.get("restat",false).empty();
        const auto directory = action_directory();
        action.directory = u8(directory.lexically_relative(ctx.root));
        if (action.directory.empty()) action.directory = ".";
        Variables paths;
        auto map_path = [&](const string &original, const string &mapped) {
            const string relative = u8((ctx.root / path(mapped)).lexically_relative(directory));
            paths[original] = relative;
            paths[u8((ctx.build / path(original)).lexically_normal())] = relative;
            Path before = path(original).parent_path(), after = path(relative).parent_path();
            while (!before.empty() && before != "." && before != before.root_path()) {
                paths[u8(before)] = u8(after);
                paths[u8((ctx.build / before).lexically_normal())] = u8(after);
                before = before.parent_path();
                after = after.parent_path();
            }
        };
        for (const auto *outputs : {&edge.outputs, &edge.implicit_outputs})
            for (const auto &name : *outputs) {
                const auto mapped = output_path(name, edge.at);
                unique_add(action.outputs, mapped);
                map_path(name, mapped);
            }
        std::vector<GeneratorAction> closure;
        std::set<const Edge *> phony_active;
        std::function<void(const string &, bool)> dependency = [&](const string &name, bool order_only) {
            if (const auto material=file.dyndep_materials.find(name);material!=file.dyndep_materials.end()) {
                unique_add(action.inputs,material->second);
                if (order_only) unique_add(action.order_only,material->second);
                map_path(name,material->second);
                return;
            }
            if (const auto *producer = get(name)) {
                if (producer->phony()) {
                    if (!phony_active.insert(producer).second || phony_active.size() > 128)
                        producer->at.error("cycle through a generator's phony dependency", "cycle");
                    for (const auto *group : {&producer->inputs, &producer->implicit, &producer->order})
                        for (const auto &nested : *group) dependency(nested, order_only || group == &producer->order);
                    phony_active.erase(producer);
                    return;
                }
                if (build_driver(*producer))
                    edge.at.error("a generator consuming a compiled artifact requires a build-stage tool action", "generator");
                const auto &required = generator(*producer);
                append_generators(closure, required);
                for (const auto &required_action : required)
                    unique_add(action.depends_on, required_action.id);
                const auto mapped = generated_paths.at(name);
                unique_add(action.inputs, mapped);
                if (order_only) unique_add(action.order_only, mapped);
                map_path(name, mapped);
            } else if (order_only && fs::is_directory(ctx.build / path(name))) {
                // Directory order dependencies do not become regular-file inputs.
                unique_add(action.order_only, u8(path(name).lexically_normal()));
            } else {
                const auto mapped = ctx.file(ctx.build, name, dependency_origin(edge,name));
                unique_add(action.inputs, mapped);
                if (order_only) unique_add(action.order_only, mapped);
                map_path(name, mapped);
            }
        };
        for (const auto &name : edge.inputs) dependency(name, false);
        for (const auto &name : edge.implicit) dependency(name, false);
        for (const auto &name : edge.order) dependency(name, true);
        const string depfile = edge.get("depfile", false);
        if (!depfile.empty()) {
            action.depfile = output_path(normalize(depfile, edge.at), edge.at);
            map_path(normalize(depfile, edge.at), action.depfile);
        }
        auto relocate = [&](const string &argument) {
            if (const auto found = paths.find(argument); found != paths.end()) return found->second;
            if (const auto equal = argument.find('='); equal != string::npos) {
                const auto found = paths.find(argument.substr(equal + 1));
                if (found != paths.end()) return argument.substr(0, equal + 1) + found->second;
            }
            for (const string prefix : {"-isystem", "-MF", "-I", "-o"})
                if (argument.starts_with(prefix) && argument.size() > prefix.size()) {
                    const auto found = paths.find(argument.substr(prefix.size()));
                    if (found != paths.end()) return prefix + found->second;
                }
            return argument;
        };
        action.program = argv.front();
        const Path original_program = (ctx.build / path(action.program)).lexically_normal();
        if (path(action.program).has_parent_path() && inside(ctx.root, original_program)) {
            const auto relative = ctx.file(original_program.parent_path(), u8(original_program.filename()), edge.at);
            unique_add(action.inputs, relative);
            action.program = u8(original_program.lexically_relative(directory));
            if (!path(action.program).has_parent_path()) action.program = "./" + action.program;
        } else if (!path(action.program).is_absolute() && path(action.program).has_parent_path() &&
                   directory != ctx.build) {
            edge.at.error("a relative generator executable outside the project requires an explicit tool override", "generator");
        }
        for (size_t index = 1; index < argv.size(); ++index) action.arguments.push_back(relocate(argv[index]));
        action.provenance = {{"frontend", "ninja"}, {"configuration", graph.profile},
                             {"rule", edge.rule->name}, {"ruleOrigin", edge.rule->at.data()},
                             {"explicitInputs", edge.inputs}, {"implicitInputs", edge.implicit},
                             {"orderOnlyInputs", edge.order}, {"responseFileExpanded", !edge.get("rspfile").empty()}};
        if (!edge.dyndep_material.empty()) action.provenance["dyndep"]=edge.dyndep_material;
        if (action.restat) action.provenance["restatOrigin"]=edge.binding_origin("restat").data();
        closure.push_back(std::move(action));
        for (const auto &entry : closure)
            if (graph_generator_ids.insert(entry.id).second) graph.generators.push_back(entry);
        generator_active.erase(&edge);
        return generator_plans.emplace(&edge, std::move(closure)).first->second;
    }
    void prepare_dependencies(const Edge &edge) {
        if (!preparing.insert(&edge).second || preparing.size() > 128)
            edge.at.error("Ninja dependency cycle", "cycle");
        (void)headers(edge);
        for (const auto *group : {&edge.inputs, &edge.implicit, &edge.order})
            for (const auto &name : *group) {
                if (file.dyndep_materials.contains(name)) continue;
                if (const auto *dependency = get(name)) {
                    if (embedded.contains(dependency)) continue;
                    if (dependency->phony() || build_driver(*dependency)) prepare_dependencies(*dependency);
                    else (void)generator(*dependency);
                }
            }
        preparing.erase(&edge);
    }
    void attach_generator(Target &target, const Edge &edge) {
        const auto &closure = generator(edge);
        append_generators(target.generators, closure);
        std::set<string> outputs;
        for (const auto &action : closure) outputs.insert(action.outputs.begin(), action.outputs.end());
        for (const auto &action : closure)
            for (const auto &input : action.inputs)
                if (!outputs.contains(input) && !ctx.generated.contains(input)) unique_add(target.auxiliary, input);
    }
    const Edge *get(const string &v) const {
        if (file.dyndep_materials.contains(v)) return nullptr;
        auto it = file.by_output.find(v);
        return it == file.by_output.end() ? nullptr : it->second.get();
    }
    // Missing paths can later shadow the reviewed archive or generated header.
    // Record those negative lookups in the same receipt used by diff and apply.
    bool present(const string &relative, const Location &at) {
        const auto file = local(ctx.build, relative, "Ninja build path");
        if (file != ctx.build / path(relative) || fs::is_symlink(file))
            at.error("Ninja build path traverses a symlink", "path");
        auto found = fs::exists(file);
        ctx.probes[relative][ctx.build == ctx.root ? "entry" : "build-entry"] = found;
        return found;
    }
    // A rule file supplies a reviewed, content-bound data transform.
    // Check the script and the complete command
    // shape before reading any bytes. Preserve a dependency on both files.
    void embed(const Edge &producer, const Json &binding) {
        if (embedded.contains(&producer))
            return;
        const auto &at = producer.at;
        if (producer.inputs.size() != 1 || producer.outputs.size() != 1 ||
            producer.implicit != Strings{binding.at("script").get<string>()} ||
            !producer.implicit_outputs.empty() || !producer.order.empty() ||
            !producer.validations.empty() || !producer.get("dyndep").empty() ||
            !producer.get("depfile").empty() || !producer.get("rspfile").empty())
            at.error("an embedded header needs one input, one output and its script dependency",
                     "embed");
        const auto &input = producer.inputs.front();
        const auto &script = producer.implicit.front();
        const auto &header = producer.outputs.front();
        if (!header.ends_with(".h") && !header.ends_with(".hpp") && !header.ends_with(".inc"))
            at.error("a byte-string generator must produce a header", "embed");
        auto command = trim(producer.get("command"));
        auto left = command.find(" < "), right = command.find(" > ");
        if (left == string::npos || right == string::npos || right < left + 4)
            at.error("expected SCRIPT IDENTIFIER < INPUT > HEADER", "embed");
        auto call = words(command.substr(0, left), at);
        auto from = words(command.substr(left + 3, right - (left + 3)), at);
        auto to = words(command.substr(right + 3), at);
        static const std::regex identifier("[A-Za-z_][A-Za-z0-9_]{0,126}");
        if (call.size() != 2 || normalize(call.front(), at) != script ||
            !std::regex_match(call[1], identifier) || from.size() != 1 || to.size() != 1 ||
            normalize(from.front(), at) != input || normalize(to.front(), at) != header)
            at.error("embedded header command does not match the declared inputs", "embed");
        auto path_for = [&](const string &relative) {
            if (relative == "." || path(relative).has_root_path() || relative == ".." ||
                relative.starts_with("../"))
                at.error("embed paths must remain inside the Ninja build tree", "path");
            return ctx.build / path(relative);
        };
        (void)path_for(header);
        if (get(script) || get(input))
            at.error("embedded script and payload must be source files", "embed");
        if (present(header, at))
            at.error("remove the stale generated header or migrate a fresh source tree", "embed");
        auto driver = ctx.load(path_for(script), at, true);
        if (hash(driver) != binding.at("sha256").get_ref<const string &>())
            at.error("the reviewed header generator changed", "integrity");
        auto bytes = ctx.load(path_for(input), at, true);
        if (bytes.size() > 1000000)
            at.error("embedded input exceeds 1000000 bytes", "limit");
        const char *hex = "0123456789abcdef";
        string output = "const char " + call[1] + "[] = \n";
        for (size_t offset = 0;; offset += 16) {
            output += '"';
            for (size_t i = offset; i < std::min(offset + 16, bytes.size()); ++i) {
                auto byte = static_cast<unsigned char>(bytes[i]);
                output += "\\x";
                output += hex[byte >> 4];
                output += hex[byte & 15];
            }
            output += '"';
            if (offset + 16 >= bytes.size())
                break;
            output += '\n';
        }
        output += ';';
        ctx.emit("cx-generated/" + header, output, at);
        embedded.insert(&producer);
        ctx.note("Embedded header bytes were generated from a reviewed rule. No script ran.");
    }
    Strings headers(const Edge &edge) {
        Strings result;
        if (!ctx.opts.migration_rules.contains("embed"))
            return result;
        const auto &rules = ctx.opts.migration_rules.at("embed");
        for (auto group : {&edge.implicit, &edge.order})
            for (const auto &name : *group) {
                const auto *dep = get(name);
                if (dep && dep->rule && rules.contains(dep->rule->name)) {
                    embed(*dep, rules.at(dep->rule->name));
                    unique_add(result, name);
                }
            }
        return result;
    }
#ifdef _WIN32
    // A declared import library can outrank a static archive even when the
    // producing edge uses a different spelling and the output is not built yet.
    std::map<string, const string *> output_names;
    void resolve_spelling(string &relative, const Location &at) {
        if (output_names.empty()) {
            for (const auto &[name, _] : file.by_output) {
                ctx.tick(at);
                auto [entry, unique] = output_names.emplace(migration_path_key(name), &name);
                if (!unique)
                    entry->second = nullptr;
            }
        }
        auto entry = output_names.find(migration_path_key(relative));
        if (entry == output_names.end())
            return;
        if (!entry->second)
            at.error("multiple declared outputs match a Windows library name", "link");
        relative = *entry->second;
    }
#endif
    // A search directory does not authorize discovering libraries on disk.
    // Resolve only archives in the declared Ninja graph and require each one
    // to be an input of this link edge. Preserve the order of -l operands.
    void resolve_libraries(Action &a, const Edge &edge) {
        if (a.search.empty())
            return;
        if (a.kind != "app" && a.kind != "shared")
            edge.at.error("library search directories require an executable or shared link",
                          "link");
#ifndef _WIN32
        // Compiler-driver -static is global, even when written after -l.
        // Runtime-only options such as -static-libgcc do not change this lookup.
        const bool static_only = contains(a.link, "-static");
#endif
        Strings remaining;
        for (const auto &flag : a.link) {
            if (flag.starts_with("-Wl,"))
                edge.at.error("positional linker options with local library search need a rule",
                              "link");
            if (!flag.starts_with("-l")) {
                remaining.push_back(flag);
                continue;
            }
            if (ctx.import_keys.contains(flag))
                edge.at.error("a local search path cannot override a registry mapping", "link");
            string resolved;
            const auto name = flag.substr(2);
            const auto archive = "lib" + name + ".a";
#ifdef _WIN32
            // GNU PE searches import archives before the static archive.
            // The later names still matter in any earlier -L directory.
            const Strings names = {
                "lib" + name + ".dll.a", name + ".dll.a",       archive,      name + ".lib",
                "lib" + name + ".lib",   "lib" + name + ".dll", name + ".dll"};
#else
            const Strings names =
                static_only ? Strings{archive} : Strings{"lib" + name + ".so", archive};
#endif
            for (const auto &dir : a.search) {
                for (const auto &candidate : names) {
                    ctx.tick(edge.at);
                    auto relative = normalize(u8(path(dir) / path(candidate)), edge.at);
#ifdef _WIN32
                    resolve_spelling(relative, edge.at);
#endif
                    const auto *dep = get(relative);
                    if (!dep) {
                        // An existing file might shadow a later declared library.
                        if (present(relative, edge.at))
                            edge.at.error("undeclared local library " + relative, "link");
                        continue;
                    }
                    if (candidate != archive)
                        edge.at.error("a shared or import library precedes the local archive: " +
                                          relative,
                                      "link");
                    if (dep->phony() ||
                        (!contains(edge.inputs, relative) && !contains(edge.implicit, relative)))
                        edge.at.error("local archive " + relative +
                                          " must be a declared input of the link",
                                      "link");
                    resolved = relative;
                    break;
                }
                if (!resolved.empty())
                    break;
            }
            if (resolved.empty())
                edge.at.error("cannot bind " + flag + " to a declared local archive", "link");
            a.inputs.push_back(resolved);
            a.libraries.emplace_back(flag, resolved);
        }
        if (a.libraries.empty())
            edge.at.error("unbound library search directory", "link");
        a.link = std::move(remaining);
    }
    const Action &action(const Edge &edge) {
        if (!actions.contains(&edge)) {
            const auto generated = headers(edge);
            prepare_dependencies(edge);
            auto parsed = classify(edge, ctx, generated, generated_paths);
            if (!generated.empty() &&
                (parsed.kind != "compile" || parsed.headers.size() != generated.size()))
                edge.at.error("embedded headers require a matching compile include path", "embed");
            resolve_libraries(parsed, edge);
            actions.emplace(&edge, std::move(parsed));
        }
        return actions.at(&edge);
    }
    void add_unit(Target &t, const Action &a, const string &input, const Edge &edge) {
        auto &at = edge.at;
        string file_name;
        if (const auto *producer = get(input)) {
            if (producer->phony() || build_driver(*producer))
                at.error("a translation unit requires a source-producing generator", "edge");
            attach_generator(t, *producer);
            file_name = generated_paths.at(input);
        } else file_name = ctx.file(ctx.build, input, at);
        bool suffix = path(file_name).extension() == ".c";
        bool c = a.language == "c" || (suffix && a.language == "auto");
        if (!suffix && c)
            at.error("C language override on a C++ filename", "language");
        if (suffix && !c)
            t.cpp_for_c = true;
        string key = t.name + (c ? "/C" : "/CXX");
        if (!a.mode.empty() && (c == a.mode.starts_with("c++")))
            at.error("incompatible language standard", "language");
        auto mode = std::make_pair(a.mode.empty() ? string(c ? "c23" : "c++23") : a.mode,
                                   a.mode.empty() || a.gnu);
        if (languages.contains(key) && languages.at(key) != mode)
            at.error("mixed standards for the same language in one target", "standard");
        languages[key] = mode;
        if (c) {
            t.c = number(mode.first.substr(1), at, 1, 99);
            t.gnu_c = mode.second;
        } else {
            t.cpp = standard(mode.first.substr(3), at);
            t.gnu = mode.second;
        }
        t.units.push_back({file_name, at, a.usage, c});
        for (const auto &header : a.headers) {
            const auto *producer = get(header);
            t.provenance.push_back({{"embeddedHeader", "cx-generated/" + header},
                                    {"rule", producer->rule->name},
                                    {"origin", producer->at.data()},
                                    {"input", producer->inputs.front()}});
        }
        t.provenance.push_back({{"rule", edge.rule->name},
                                {"ruleOrigin", edge.rule->at.data()},
                                {"edge", at.data()},
                                {"output", edge.outputs.front()},
                                {"driver", a.program}});
        if (!edge.dyndep_material.empty()) t.provenance.push_back({{"ninjaDyndep",edge.dyndep_material}});
    }
    void extra(Target &t, const Edge &edge, const Strings &actual, std::set<const Edge *> &seen) {
        if (expanded.contains(&edge))
            edge.at.error("cycle through Ninja dependency " + edge.outputs.front(), "cycle");
        if (!seen.insert(&edge).second)
            return;
        if (!expanded.insert(&edge).second || expanded.size() > 256)
            edge.at.error("Ninja dependency nesting limit", "limit");
        if (seen.size() > 10000)
            edge.at.error("Ninja dependency expansion limit", "limit");
        if (edge.phony() && (!edge.validations.empty() || !edge.implicit_outputs.empty()))
            edge.at.error("unsupported phony dependency", "edge");
        auto dependencies = edge.inputs;
        extend(dependencies, edge.implicit);
        extend(dependencies, edge.order);
        for (auto &name : dependencies) {
            ctx.tick(edge.at);
            if (contains(actual, name))
                continue;
            if (const auto material=file.dyndep_materials.find(name);material!=file.dyndep_materials.end()) {
                unique_add(t.auxiliary,material->second); continue;
            }
            if (auto dep = get(name)) {
                if (embedded.contains(dep)) {
                    unique_add(t.auxiliary, "cx-generated/" + name);
                    continue;
                }
                if (dep->phony()) {
                    extra(t, *dep, actual, seen);
                    continue;
                }
                if (!build_driver(*dep)) {
                    attach_generator(t, *dep);
                    continue;
                }
                if (contains(t.artifacts, name))
                    edge.at.error("dependency cycle through " + name, "cycle");
                auto id = build(*dep);
                if (!contains(t.dependencies, id))
                    unique_add(t.build_only, id);
            } else if (name != "." && !fs::is_directory(ctx.build / path(name))) {
                const auto origin=dependency_origin(edge,name);
                auto path_ = ctx.file(ctx.build, name, origin);
                if (source(name))
                    origin.error("source input is not passed to the compile action", "edge");
                unique_add(t.auxiliary, path_);
            }
        }
        expanded.erase(&edge);
    }
    string build(const Edge &e) {
        auto &at = e.at;
        if (names.contains(&e))
            return names.at(&e);
        if (!pending.insert(&e).second || pending.size() > 128)
            at.error("cyclic Ninja edge or excessive depth", "cycle");
        auto &a = action(e);
        auto output = e.outputs.front();
        auto leaf = u8(path(output).filename());
        string id = output;
        if (path(output).has_root_path() || output == ".." || output.starts_with("../"))
            at.error("Ninja output outside the build tree", "path");
        if ((a.kind == "shared" || a.kind == "static") && leaf.starts_with("lib") &&
            (leaf.ends_with(".a") || leaf.ends_with(".so"))) {
            string short_name = u8(path(leaf).stem()).substr(3);
            if (!short_name.empty() && !names_used(short_name))
                id = short_name;
        }
#ifdef _WIN32
        if (a.kind == "app" && id.ends_with(".exe")) {
            auto short_name = id.substr(0, id.size() - 4);
            auto alias = get(short_name);
            if (alias && alias->phony() && alias->inputs == Strings{output} &&
                !names_used(short_name))
                id = short_name;
        }
#endif
        if (graph.targets.contains(id))
            at.error("duplicate normalized target " + id, "duplicate");
        Target t;
        t.name = id;
        t.origin = at;
        t.output = leaf;
#ifdef _WIN32
        if (a.kind == "app" && !t.output.ends_with(".exe"))
            t.output += ".exe";
#endif
        t.artifacts = {output};
        t.kind = a.kind == "compile" ? "objects" : a.kind;
        t.link = a.link;
        for (const auto &[flag, archive] : a.libraries) {
            const auto *dep = get(archive);
            if (!dep || action(*dep).kind != "static")
                at.error("a local -l operand must resolve to an archive rule", "link");
            t.provenance.push_back({{"flag", flag},
                                    {"archive", archive},
                                    {"origin", dep->at.data()},
                                    {"search", a.search}});
        }
        t.provenance.push_back({{"rule", e.rule->name},
                                {"ruleOrigin", e.rule->at.data()},
                                {"edge", at.data()},
                                {"output", output},
                                {"driver", a.program}});
        if (!e.dyndep_material.empty()) t.provenance.push_back({{"ninjaDyndep",e.dyndep_material}});
        std::set<const Edge *> seen;
        std::vector<const Edge *> objects;
        for (auto &value : a.inputs) {
            if (!contains(e.inputs, value) && !contains(e.implicit, value))
                at.error("command reads undeclared input " + value, "edge");
            if (auto dep = get(value)) {
                if (dep->phony())
                    at.error("phony path used as a command operand", "edge");
                if (!build_driver(*dep)) {
                    if (!source(value))
                        at.error("a generated binary/object link input needs an explicit ABI mapping", "generator");
                    if (!t.order.empty()) at.error("a generated source after a library changes link order", "link");
                    add_unit(t, a, value, e);
                } else if (action(*dep).kind == "compile") {
                    if (a.kind == "compile")
                        at.error("compile rule cannot consume a compiled object", "edge");
                    if (!t.order.empty())
                        at.error("an object after a library would change link order", "link");
                    auto &unit = action(*dep);
                    if (!contains(dep->inputs, unit.inputs.front()))
                        dep->at.error("undeclared compilation input", "edge");
                    add_unit(t, unit, unit.inputs.front(), *dep);
                    objects.push_back(dep);
                } else {
                    if (t.kind == "static")
                        at.error("static archive cannot contain another library", "edge");
                    auto name = build(*dep);
                    unique_add(t.dependencies, name);
                    t.order.push_back(name);
                }
            } else if (source(value)) {
                if (!t.order.empty())
                    at.error("a source after a library would change link order", "link");
                add_unit(t, a, value, e);
            } else
                at.error("unresolved link input " + value + " needs a package mapping",
                         "dependency");
        }
        bool external = false;
        std::erase_if(t.link, [&](auto &flag) {
            if (ctx.import_keys.contains(flag)) {
                if (external)
                    at.error("mapped library after system flag requires an explicit group", "link");
                ctx.imported(t, flag, at);
                return true;
            }
            if (flag.starts_with("-l"))
                external = true;
            return false;
        });
        for (auto dep : objects)
            extra(t, *dep, action(*dep).inputs, seen);
        extra(t, e, a.inputs, seen);
        if (t.cpp_for_c && languages.contains(id + "/C"))
            at.error("mixed .c overrides in one Ninja target", "language");
        if (!t.units.empty() && std::all_of(t.units.begin(), t.units.end(), [&](auto &u) {
                return u.options == t.units.front().options;
            })) {
            t.common = t.units.front().options;
            for (auto &unit : t.units)
                unit.options = {};
        }
        pending.erase(&e);
        if (!graph.targets.emplace(id, std::move(t)).second)
            at.error("target name collision for " + id, "duplicate");
        names[&e] = id;
        if (output != id)
            graph.aliases[output] = id;
        return id;
    }
    bool names_used(const string &name) const {
        if (graph.targets.contains(name))
            return true;
        auto e = get(name);
        return e && !e->phony();
    }
    void select(const string &name, const Location &at) {
        auto e = get(name);
        if (!e)
            at.error("no Ninja edge produces target " + name, "target");
        if (!e->phony()) {
            if (!build_driver(*e)) {
                append_generators(selected_generators, generator(*e));
                return;
            }
            unique_add(graph.roots, build(*e));
            return;
        }
        if (!pending.insert(e).second || pending.size() > 128)
            e->at.error("cycle through phony " + name, "cycle");
        Strings values = e->inputs;
        extend(values, e->implicit);
        extend(values, e->order);
        for (auto &path_ : values) {
            if (get(path_))
                select(path_, e->at);
            else if (path_ != "." && !fs::exists(ctx.build / path(path_)))
                e->at.error("unresolved phony input " + path_, "edge");
        }
        if (values.size() == 1 && get(values.front()) && !graph.targets.contains(name))
            graph.aliases[name] = graph.aliases.contains(values.front())
                                      ? graph.aliases.at(values.front())
                                      : values.front();
        pending.erase(e);
    }

  public:
    Lower(Context &context, const File &f) : ctx(context), file(f) { graph.profile = file.profile; }
    Graph run() {
        // Ninja refreshes every loaded manifest before running a selected
        // target. Preserve those producers even when they are outside the
        // selected compile/link closure; they are not native CX actions.
        std::set<Path> manifests;
        Variables manifest_inputs;
        for (const auto &[name, digest] : ctx.sources.items()) {
            manifests.insert((ctx.root / path(name)).lexically_normal());
            manifest_inputs[name] = digest.get<string>();
        }
        for (const auto &[name, digest] : ctx.external.items()) {
            manifests.insert((ctx.build / path(name)).lexically_normal());
            manifest_inputs["$build/" + name] = digest.get<string>();
        }
        std::size_t input_count = 0;
        for (const auto &edge : file.edges) {
            auto outputs = edge->outputs;
            extend(outputs, edge->implicit_outputs);
            const bool refresh = std::any_of(outputs.begin(), outputs.end(), [&](const auto &output) {
                return manifests.contains((ctx.build / path(output)).lexically_normal());
            });
            if (!refresh)
                continue;
            manifest_edges.insert(edge.get());
            if (graph.generator_constraints.size() >= 256)
                edge->at.error("manifest regeneration constraint limit", "limit");
            GeneratorConstraint constraint;
            constraint.configuration = graph.profile;
            constraint.manifest_inputs = manifest_inputs;
            constraint.rule = edge->phony() ? "phony" : edge->rule->name;
            constraint.origin = edge->at;
            constraint.rule_origin = edge->phony() ? edge->at : edge->rule->at;
            constraint.outputs = std::move(outputs);
            constraint.definition = hash(Json::array({edge->phony() ? Json::object() : Json(edge->rule->fields),
                                                      edge->local}).dump());
            for (const auto &[relation, names] : {
                     std::pair{GeneratorRelation::explicit_input, &edge->inputs},
                     std::pair{GeneratorRelation::implicit_input, &edge->implicit},
                     std::pair{GeneratorRelation::order_only, &edge->order},
                     std::pair{GeneratorRelation::validation, &edge->validations}})
                for (const auto &input : *names) {
                    if (constraint.inputs.size() >= 4096 || ++input_count > 16384)
                        edge->at.error("manifest regeneration input limit", "limit");
                    constraint.inputs.push_back(ctx.generator_input(input, relation, edge->at));
                }
            graph.generator_constraints.push_back(std::move(constraint));
        }
        if (!graph.generator_constraints.empty())
            ctx.note("Manifest regeneration is unrepresented and its freshness is unverified. "
                     "The partial graph is for review; migrate verify/apply cannot approve it. "
                     "No upstream producer was executed; inputs outside the declared source/build "
                     "roots were not opened.");
        Strings roots =
            ctx.opts.migration_targets.empty() ? file.defaults : ctx.opts.migration_targets;
        Location at{ctx.entry};
        if (roots.empty()) {
            std::set<string> consumed;
            for (auto &edge : file.edges)
                for (auto *set : {&edge->inputs, &edge->implicit, &edge->order})
                    consumed.insert(set->begin(), set->end());
            for (auto &edge : file.edges)
                if (!consumed.contains(edge->outputs.front()))
                    roots.push_back(edge->outputs.front());
        }
        for (auto &name : roots)
            select(normalize(name, at), at);
        if (graph.targets.empty())
            at.error("no buildable Ninja roots. Choose an explicit --target.", "empty");
        for (auto &[_, target] : graph.targets) {
            append_generators(target.generators, selected_generators);
            std::set<string> outputs;
            for (const auto &action : selected_generators) outputs.insert(action.outputs.begin(), action.outputs.end());
            for (const auto &action : selected_generators)
                for (const auto &input : action.inputs)
                    if (!outputs.contains(input) && !ctx.generated.contains(input)) unique_add(target.auxiliary, input);
        }
        if (ctx.opts.migration_targets.empty())
            std::stable_partition(graph.roots.begin(), graph.roots.end(),
                                  [&](auto &id) { return graph.targets.at(id).kind == "app"; });
        ctx.note("Only the selected Ninja dependency graph was translated. Shell commands, "
                 "external response files, dynamic dependency generators and unrelated utilities "
                 "were not executed.");
        return std::move(graph);
    }
};
} // namespace
Graph lower_graph(Context &ctx, const File &file) {
    const auto materialized=materialize_dyndep(ctx,file);
    return Lower(ctx,materialized).run();
}
} // namespace cx::migration::ninja
