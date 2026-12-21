// SPDX-License-Identifier: Apache-2.0
#include "xmake_frontend.hpp"

namespace cx::migration::xmake {
namespace {
struct Edge {
    string id;
    Location at;
    bool inherit;
};
struct Model {
    string kind;
    Declarations rules;
    std::vector<Edge> deps;
    std::map<string, const Declaration *> settings;
    bool compiled() const { return kind != "headeronly" && kind != "phony"; }
    string get(const string &key, const string &fallback = {}) const {
        if (auto i = settings.find(key); i != settings.end())
            return i->second->args.back();
        return fallback;
    }
};

void language(Target &target, string mode, const Location &at) {
    mode = lower(std::move(mode));
    bool gnu = mode.starts_with("gnu");
    if (gnu)
        mode.erase(0, 3);
    else if (mode.starts_with('c'))
        mode.erase(0, 1);
    else
        at.error("unsupported language " + mode, "standard");
    if (mode.starts_with("xx") || mode.starts_with("++")) {
        auto level = mode.substr(2);
        target.cpp = level == "latest" ? 26 : standard(level, at);
        target.gnu = gnu;
    } else {
        if (mode == "latest" || mode == "2x")
            mode = "23";
        if (mode == "89")
            mode = "90";
        if (mode == "18")
            mode = "17";
        if (mode != "90" && mode != "99" && mode != "11" && mode != "17" && mode != "23")
            at.error("unsupported C standard " + mode, "standard");
        target.c = number(mode, at, 11, 99);
        target.gnu_c = gnu;
    }
}

void output(Target &target, const Model &m) {
    if (m.kind == "binary")
        target.kind = "app";
    else if (m.kind == "object")
        target.kind = "objects";
    else if (m.kind == "static" || m.kind == "shared")
        target.kind = m.kind;
    else
        target.origin.error("unsupported Xmake target kind " + m.kind, "target");
    string prefix, ext;
#ifdef _WIN32
    ext = target.kind == "app" ? ".exe" : target.kind == "shared" ? ".dll" : ".a";
#else
    prefix = target.kind == "shared" || target.kind == "static" ? "lib" : "";
    ext = target.kind == "app"      ? ""
          : target.kind == "shared" ? ".so"
          : target.kind == "static" ? ".a"
                                    : ".o";
#endif
    ext = m.get("set_extension", ext);
    if (!ext.empty() && ext.front() != '.')
        ext.insert(0, 1, '.');
    auto file = m.get("set_prefixname", prefix) + m.get("set_basename", target.name) +
                m.get("set_suffixname") + ext;
    target.output = m.get("set_filename", file);
}

void add_test(Target &target, const Declaration &d) {
    for (auto &label : d.args) {
        if (label.empty() || label.find_first_of("/\\:\r\n") != string::npos)
            d.at.error("invalid Xmake test name", "test");
        for (auto &test : target.tests)
            if (test.label == label)
                d.at.error("duplicate Xmake test name", "test");
        Test test;
        test.origin = d.at;
        test.label = label;
        if (d.attrs.contains("runargs")) {
            test.args = list(d.attrs.at("runargs"), d.at);
            for (auto &arg : test.args)
                if (credential(arg) || path(arg).has_root_path() ||
                    arg.find_first_of("\r\n") != string::npos)
                    d.at.error("unsafe or non-relocatable test argument", "test");
        }
        if (d.attrs.contains("run_timeout")) {
            auto &v = d.attrs.at("run_timeout");
            if (!v.is_number_integer() || v < 1000 || v > 86400000 || v.get<int>() % 1000)
                d.at.error("run_timeout must be 1 to 86400 whole seconds in milliseconds", "test");
            test.timeout = v.get<int>() / 1000;
        }
        target.tests.push_back(std::move(test));
    }
}

void compile_setting(Project &project, Usage &usage, bool c, const Declaration &d) {
    auto &ctx = project.context();
    auto macro = [&](const string &v) {
        if (credential(v))
            d.at.error("sensitive macro requires a local override", "private");
        if (!identifier(v.substr(0, v.find('='))) || v.find_first_of("\n\r") != string::npos ||
            v.contains(u8(ctx.root)))
            d.at.error("unsupported or non-relocatable preprocessor definition", "option");
        unique_add(usage.defines, v);
    };
    auto include = [&](const string &v, bool system) {
        if (v.empty())
            d.at.error("missing include directory", "path");
        auto dir = project.mapped(d.dir / path(v));
        unique_add(system ? usage.system : usage.includes, ctx.file(ctx.root, u8(dir), d.at, true));
    };
    if (d.name == "add_includedirs" || d.name == "add_sysincludedirs") {
        for (auto &v : d.args)
            include(v, d.name == "add_sysincludedirs");
    } else if (d.name == "add_defines") {
        for (auto &v : d.args)
            macro(v);
    } else if (d.name == "add_cxflags" || (c && d.name == "add_cflags") ||
               (!c && d.name == "add_cxxflags")) {
        for (size_t i = 0; i < d.args.size(); ++i) {
            const auto &v = d.args[i];
            if (v.starts_with("-D") || v.starts_with("-I") || v.starts_with("-isystem")) {
                auto value = v.substr(v.starts_with("-isystem") ? 8 : 2);
                if (value.empty() && i + 1 < d.args.size())
                    value = d.args[++i];
                if (v.starts_with("-D"))
                    macro(value);
                else
                    include(value, v.starts_with("-isystem"));
            } else {
                option(v, false, d.at);
                usage.flags.push_back(v);
            }
        }
    }
}

// Mode rules are fallback setters. An explicit set_optimize or set_symbols in
// either directory or target scope takes precedence in all configurations.
void compiler_defaults(Target &target, const Model &m, const string &mode, Usage &usage, bool c) {
    auto &f = usage.flags;
    bool active = false;
    for (auto &ptr : m.rules)
        if (ptr->name == "add_rules" &&
            std::find(ptr->args.begin(), ptr->args.end(), "mode." + mode) != ptr->args.end())
            active = true;
    auto append = [&](const string &setting, const std::map<string, Strings> &map,
                      Strings fallback = {}) {
        auto found = m.settings.find(setting);
        auto &values = found == m.settings.end() ? fallback : found->second->args;
        for (auto &key : values) {
            if (auto flags = map.find(key); flags != map.end())
                for (auto &item : flags->second)
                    unique_add(f, item);
            else
                found->second->at.error("unsupported " + setting + " value " + key, "option");
        }
    };
    Strings symbols, opt;
    if (active) {
        if (mode == "debug" || mode == "releasedbg")
            symbols = {"debug"};
        else if (mode == "minsizerel" || target.kind != "shared")
            symbols = {"hidden"};
        opt = {mode == "debug" ? "none" : mode == "minsizerel" ? "smallest" : "fastest"};
        if (mode != "debug")
            unique_add(usage.defines, "NDEBUG");
    }
    append("set_symbols",
           {{"debug", {"-g"}},
            {"none", {}},
            {"hidden", c ? Strings{"-fvisibility=hidden"}
                         : Strings{"-fvisibility=hidden", "-fvisibility-inlines-hidden"}}},
           symbols);
    append("set_warnings", {{"none", {"-w"}},
                            {"less", {"-Wall"}},
                            {"more", {"-Wall"}},
                            {"all", {"-Wall"}},
                            {"extra", {"-Wextra"}},
                            {"allextra", {"-Wall", "-Wextra"}},
                            {"error", {"-Werror"}},
                            {"pedantic", {"-Wpedantic"}}});
    append("set_optimize",
           {{"none", {"-O0"}},
            {"fast", {"-O1"}},
            {"faster", {"-O2"}},
            {"fastest", {"-O3"}},
            {"smallest", {"-Os"}},
            {"aggressive", {"-Ofast"}}},
           opt);
    if (!c)
        append("set_exceptions", {{"no", {"-fno-exceptions"}}, {"cxx", {"-fexceptions"}}});
    if (!c && (target.kind == "app" || target.kind == "shared")) {
        bool strip = active && mode != "debug" && mode != "releasedbg" &&
                     (mode == "minsizerel" || m.get("set_policy", "true") == "true");
        auto level = m.get("set_strip", strip ? "all" : "none");
        if (level == "all")
            target.link.push_back("-s");
        else if (level != "none")
            m.settings.at("set_strip")->at.error("unsupported strip level " + level, "option");
    }
}

struct Lower {
    Project &project;
    Context &ctx;
    Graph graph;
    std::map<string, Model> models;
    std::set<string> selected, active;

    explicit Lower(Project &p) : project(p), ctx(p.context()) { graph.profile = p.profile; }

    void settings(Model &model, const Declarations &rules, std::set<string> &applying,
                  const Json &visibility = Json::object()) {
        for (auto &ptr : rules) {
            const auto &d = *ptr;
            ctx.tick(d.at, 1 + d.args.size());
            if (d.name == "add_options") {
                for (auto &key : d.args) {
                    if (!project.options.contains(key))
                        d.at.error("unknown option " + key, "config");
                    if (!project.config.contains(key) || !project.config.at(key).truth())
                        continue;
                    if (applying.size() > 64 || !applying.insert(key).second)
                        d.at.error("cyclic or deeply nested Xmake options", "cycle");
                    settings(model, project.options.at(key).rules, applying,
                             d.attrs.empty() ? visibility : d.attrs);
                    applying.erase(key);
                }
                continue;
            }
            if (!visibility.empty() && d.name.starts_with("add_")) {
                auto rewritten = d;
                rewritten.attrs.update(visibility);
                model.rules.push_back(std::make_shared<const Declaration>(std::move(rewritten)));
            } else
                model.rules.push_back(ptr);
            if (d.name == "add_deps") {
                auto inherit = flag(d.attrs, "inherit", d.at, true);
                for (auto &id : d.args)
                    model.deps.push_back({id, d.at, inherit});
            } else if (d.name.starts_with("set_"))
                model.settings[d.name] = &d;
        }
    }

    Model &lookup(const string &id, const Location &at) {
        if (!models.contains(id))
            at.error("unknown Xmake target " + id + " in " + graph.profile, "target");
        auto &m = models.at(id);
        if (m.get("set_enabled", "true") == "false")
            at.error("requested target " + id + " is disabled", "target");
        return m;
    }

    void select(const string &id, const Location &at) {
        if (selected.contains(id))
            return;
        auto &model = lookup(id, at);
        if (active.size() > 128 || !active.insert(id).second)
            at.error("cyclic or deeply nested Xmake dependency on " + id, "cycle");
        for (auto &dep : model.deps)
            select(dep.id, dep.at);
        project.configure(id, model.rules);
        selected.insert(id);
        active.erase(id);
    }

    void roots(const string &id, const Location &at, std::set<string> &seen) {
        if (!seen.insert(id).second)
            return;
        auto &model = lookup(id, at);
        if (model.kind == "headeronly")
            at.error("select a consuming target for the header-only interface " + id, "target");
        if (model.kind == "phony") {
            for (auto &dep : model.deps)
                roots(dep.id, dep.at, seen);
        } else
            unique_add(graph.roots, id);
    }

    // Preserve the reverse dependency postorder used to collect visible usage
    // and libraries. In particular, the common base of a diamond links last.
    void dependencies(Target &target, const Model &model, std::set<string> &seen,
                      std::vector<const Edge *> &order, bool direct = true) {
        for (auto it = model.deps.rbegin(); it != model.deps.rend(); ++it) {
            const auto &dep = *it;
            ctx.tick(dep.at);
            const auto &other = models.at(dep.id);
            if (!dep.inherit) {
                if (direct) {
                    std::set<string> ordered;
                    order_only(target, dep.id, ordered);
                }
                continue;
            }
            if (!seen.insert(dep.id).second)
                continue;
            dependencies(target, other, seen, order, false);
            order.push_back(&dep);
        }
    }
    void order_only(Target &target, const string &id, std::set<string> &seen) {
        if (!seen.insert(id).second)
            return;
        auto &m = models.at(id);
        if (m.compiled())
            unique_add(target.build_only, id);
        else
            for (auto &dep : m.deps) {
                ctx.tick(dep.at);
                order_only(target, dep.id, seen);
            }
    }

    void sources(Target &target, const Model &m, const Usage &cc, const Usage &cxx) {
        std::map<string, const Declaration *> files;
        Strings order;
        for (const auto &ptr : m.rules) {
            const auto &d = *ptr;
            if (d.name != "add_files" && d.name != "set_files" && d.name != "remove_files")
                continue;
            if (d.name == "set_files") {
                files.clear();
                order.clear();
            }
            for (const auto &v : d.args) {
                auto names = project.paths(d.dir, v, d.at);
                if (names.empty() && v.find_first_of("*?|") == string::npos &&
                    d.name != "remove_files")
                    d.at.error("missing Xmake source file " + v, "missing");
                for (auto &file : names) {
                    ctx.tick(d.at, 1 + file.size() / 32);
                    if (d.name == "remove_files")
                        files.erase(file);
                    else {
                        if (!files.contains(file))
                            order.push_back(file);
                        files[file] = &d;
                    }
                }
            }
            if (d.name == "remove_files") {
                ctx.tick(d.at, order.size());
                std::erase_if(order, [&](auto &file) { return !files.contains(file); });
            }
        }
        bool has_c = false, has_cxx = false;
        for (const auto &file : order) {
            auto &d = *files.at(file);
            auto ext = u8(path(file).extension());
            if (ext != ".c" && ext != ".cc" && ext != ".cpp" && ext != ".cxx" && ext != ".C" &&
                ext != ".CPP" && ext != ".c++")
                d.at.error("unsupported Xmake source type " + ext, "language");
            auto source = scalar(d.attrs, "sourcekind", d.at, ext == ".c" ? "cc" : "cxx");
            if (source != "cc" && source != "cxx")
                d.at.error("unsupported Xmake sourcekind " + source, "language");
            bool c = source == "cc";
            if (c && ext != ".c")
                d.at.error("C sourcekind needs a .c filename", "language");
            if (!c && ext == ".c")
                target.cpp_for_c = true;
            has_c |= c;
            has_cxx |= !c;
            if (has_c && target.cpp_for_c)
                d.at.error("use separate targets for .c inputs compiled as C and C++", "language");
            target.units.push_back({ctx.file(ctx.root, file, d.at), d.at, {}, c});
        }
        bool mixed = has_c && has_cxx && cc != cxx;
        if (!mixed)
            target.common = has_c ? cc : cxx;
        for (auto &unit : target.units) {
            auto &d = *files.at(unit.file);
            if (mixed)
                unit.options = unit.c ? cc : cxx;
            if (d.attrs.contains("languages")) {
                Target file_mode;
                for (auto &mode : list(d.attrs.at("languages"), d.at))
                    language(file_mode, mode, d.at);
                if (unit.c ? file_mode.c != target.c || file_mode.gnu_c != target.gnu_c
                           : file_mode.cpp != target.cpp || file_mode.gnu != target.gnu)
                    d.at.error("per-file language standards need separate targets", "standard");
            }
            for (string key :
                 {"cflags", "cxxflags", "cxflags", "defines", "includedirs", "sysincludedirs"})
                if (d.attrs.contains(key)) {
                    auto args = list(d.attrs.at(key), d.at);
                    ctx.tick(d.at, args.size());
                    compile_setting(project, unit.options, unit.c,
                                    {"add_" + key, std::move(args), {}, d.at, d.dir});
                }
        }
    }

    void build(const string &id) {
        const auto &m = models.at(id);
        auto &target = graph.targets[id];
        target.name = id;
        target.origin = project.targets.at(id).at;
        output(target, m);
        target.gnu = target.gnu_c = true;
        target.c = 23;
        if (m.settings.contains("set_languages")) {
            auto &d = *m.settings.at("set_languages");
            for (auto &mode : d.args)
                language(target, mode, d.at);
        }
        Usage cc, cxx;
        // The native Xmake project selects an architecture before per-target
        // options. Retain that choice even when CXC defaults to this width.
        if (project.arch == "x86_64" || project.arch == "x64") {
            cc.flags.emplace_back("-m64");
            cxx.flags.emplace_back("-m64");
            if (target.kind == "shared" || target.kind == "app")
                target.link.emplace_back("-m64");
        }
        compiler_defaults(target, m, project.mode, cc, true);
        compiler_defaults(target, m, project.mode, cxx, false);

        std::set<string> seen;
        std::vector<const Edge *> order;
        dependencies(target, m, seen, order);
        std::reverse(order.begin(), order.end());
        std::erase_if(target.build_only, [&](auto &dep) { return seen.contains(dep); });
        for (auto *edge : order) {
            const auto &other = models.at(edge->id);
            bool link = other.compiled() && other.kind != "binary";
            if (link) {
                target.dependencies.push_back(edge->id);
                target.order.push_back(edge->id);
            } else if (other.kind == "binary")
                unique_add(target.build_only, edge->id);
            target.provenance.push_back(
                {{"target", edge->id}, {"origin", edge->at.data()}, {"link", link}});
        }

        const bool local_directory = std::ranges::any_of(
            m.rules, [](const auto &rule) { return rule->name == "add_linkdirs"; });
        bool local_library = false;
        auto usage = [&](const Model &from, bool inherited) {
            for (auto &ptr : from.rules) {
                const auto &d = *ptr;
                ctx.tick(d.at, 1 + d.args.size());
                auto interface = flag(d.attrs, "interface", d.at);
                if (inherited ? !(interface || flag(d.attrs, "public", d.at)) : interface)
                    continue;
                compile_setting(project, cc, true, d);
                compile_setting(project, cxx, false, d);
                if (d.name == "add_packages") {
                    for (auto &key : d.args)
                        if (project.has_package(key, d.at) &&
                            !target.imports.contains(ctx.import_keys.at(key)))
                            ctx.imported(target, key, d.at);
                } else if (d.name == "add_tests" && !inherited) {
                    ctx.tick(d.at, d.args.size() * (1 + target.tests.size()));
                    add_test(target, d);
                } else if (d.name == "add_links" || d.name == "add_syslinks" ||
                           (d.name == "add_ldflags" && target.kind == "app") ||
                           (d.name == "add_shflags" && target.kind == "shared")) {
                    bool library = d.name == "add_links" || d.name == "add_syslinks";
                    for (auto &value : d.args) {
                        auto arg = library ? "-l" + value : value;
                        if (arg.starts_with("-l") && !inherited && local_directory) {
                            auto name = arg.substr(2);
                            if (std::ranges::find(target.dependencies, name) ==
                                target.dependencies.end())
                                d.at.error("library " + name +
                                               " is not a declared local dependency",
                                           "link");
                            Target local;
                            local.name = name;
                            local.origin = d.at;
                            output(local, models.at(name));
                            Target canonical;
                            canonical.name = name;
                            canonical.origin = d.at;
                            Model defaults;
                            defaults.kind = models.at(name).kind;
                            output(canonical, defaults);
                            if ((local.kind != "static" && local.kind != "shared") ||
                                local.output != canonical.output)
                                d.at.error("nonstandard local library name " + local.output,
                                           "link");
                            // The same target is already in the dependency order.
                            local_library = true;
                            target.provenance.push_back({{"library", name},
                                                         {"origin", d.at.data()},
                                                         {"resolvedBy", "add_deps"}});
                            continue;
                        }
                        option(arg, true, d.at);
                        target.link.push_back(arg);
                    }
                }
            }
        };
        usage(m, false);
        if (local_directory && !local_library)
            target.origin.error("a local link directory requires a matching library dependency",
                                "link");
        for (auto *dep : order)
            usage(models.at(dep->id), true);
        sources(target, m, cc, cxx);
    }

    Graph run() {
        Location at{ctx.entry};
        for (auto &id : project.target_order) {
            auto &model = models[id];
            std::set<string> applying;
            settings(model, project.targets.at(id).rules, applying);
            model.kind = model.get("set_kind", "binary");
        }
        if (ctx.opts.migration_targets.empty()) {
            for (auto &id : project.target_order) {
                auto &model = models.at(id);
                if (model.get("set_enabled", "true") == "true" &&
                    model.get("set_default", "true") == "true" && model.kind != "headeronly")
                    select(id, at);
            }
        } else {
            std::set<string> seen;
            for (auto &id : ctx.opts.migration_targets) {
                if (auto task = project.tasks.find(id); task != project.tasks.end()) {
                    for (const auto &[target, where] : task->second.commands) {
                        if (lookup(target, where).kind != "binary")
                            where.error("a run task must select binary targets", "task");
                        select(target, where);
                        roots(target, where, seen);
                    }
                } else {
                    select(id, at);
                    roots(id, at, seen);
                }
            }
        }
        for (auto &id : selected)
            if (models.at(id).compiled())
                build(id);
        for (const auto &id : ctx.opts.migration_targets) {
            if (auto task = project.tasks.find(id); task != project.tasks.end()) {
                for (const auto &[target, where] : task->second.commands) {
                    auto &binary = graph.targets.at(target);
                    add_test(binary, {"add_tests", {id + "." + target}, Json::object(), where, {}});
                    binary.provenance.push_back({{"task", id}, {"origin", where.data()}});
                }
            }
        }
        if (graph.targets.empty())
            at.error("no compiled targets in " + graph.profile, "empty");
        return std::move(graph);
    }
};
} // namespace
Graph Project::lower_graph() { return Lower(*this).run(); }
} // namespace cx::migration::xmake
