// SPDX-License-Identifier: Apache-2.0
#include "ninja_frontend.hpp"
#include <cctype>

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
    Strings inputs, link;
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
        } else if (exe == "cmake" && group.size() == 5 && group[1] == "-E" && group[2] == "rm" &&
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
Action classify(const Edge &e, Context &ctx) {
    auto &at = e.at;
    if (e.outputs.size() != 1 || !e.implicit_outputs.empty())
        at.error("one output per compile or link action is required", "edge");
    if (!e.get("dyndep").empty() || !e.validations.empty())
        at.error("dynamic dependencies and validation commands require a manual rule", "edge");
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
                 flag == "-fdiagnostics-color=always" || flag == "-fdiagnostics-color=never" ||
                 flag.starts_with("-Wl,--dependency-file="))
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
        } else if (flag.starts_with("-I") || flag.starts_with("-isystem")) {
            auto system = flag.starts_with("-isystem");
            auto dir = value(system ? 8 : 2);
            unique_add(system ? a.usage.system : a.usage.includes,
                       ctx.file(ctx.build, dir, at, true));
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
    std::set<const Edge *> pending, expanded;
    std::map<string, std::pair<string, bool>> languages;
    const Edge *get(const string &v) const {
        auto it = file.by_output.find(v);
        return it == file.by_output.end() ? nullptr : it->second.get();
    }
    const Action &action(const Edge &edge) {
        if (!actions.contains(&edge))
            actions.emplace(&edge, classify(edge, ctx));
        return actions.at(&edge);
    }
    void add_unit(Target &t, const Action &a, const string &input, const Edge &edge) {
        auto &at = edge.at;
        if (get(input))
            at.error("generated translation unit " + input +
                         " requires an explicit source producer",
                     "edge");
        auto file_name = ctx.file(ctx.build, input, at);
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
        t.provenance.push_back({{"rule", edge.rule->name},
                                {"ruleOrigin", edge.rule->at.data()},
                                {"edge", at.data()},
                                {"output", edge.outputs.front()},
                                {"driver", a.program}});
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
            if (auto dep = get(name)) {
                if (dep->phony()) {
                    extra(t, *dep, actual, seen);
                    continue;
                }
                if (contains(t.artifacts, name))
                    edge.at.error("dependency cycle through " + name, "cycle");
                auto id = build(*dep);
                if (!contains(t.dependencies, id))
                    unique_add(t.build_only, id);
            } else if (name != "." && !fs::is_directory(ctx.build / path(name))) {
                auto path_ = ctx.file(ctx.build, name, edge.at);
                if (source(name))
                    edge.at.error("source input is not passed to the compile action", "edge");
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
        t.provenance.push_back({{"rule", e.rule->name},
                                {"ruleOrigin", e.rule->at.data()},
                                {"edge", at.data()},
                                {"output", output},
                                {"driver", a.program}});
        std::set<const Edge *> seen;
        std::vector<const Edge *> objects;
        for (auto &value : a.inputs) {
            if (!contains(e.inputs, value) && !contains(e.implicit, value))
                at.error("command reads undeclared input " + value, "edge");
            if (auto dep = get(value)) {
                if (dep->phony())
                    at.error("phony path used as a command operand", "edge");
                if (action(*dep).kind == "compile") {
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
Graph lower_graph(Context &ctx, const File &file) { return Lower(ctx, file).run(); }
} // namespace cx::migration::ninja
