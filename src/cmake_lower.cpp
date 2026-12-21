// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"

namespace cx::migration::cmake {
namespace {
string val(const Model &m, const string &key, const string &fallback = {}) {
    auto it = m.settings.find(key);
    return it == m.settings.end() ? fallback : it->second;
}
void macro(Usage &u, string d, const Location &at) {
    if (d.starts_with("-D"))
        d.erase(0, 2);
    if (d.empty())
        return;
    if (credential(d))
        at.error("sensitive compile definition requires a local override", "private");
    auto id = d.substr(0, d.find('='));
    if (id.empty() || !std::all_of(id.begin(), id.end(), ident) ||
        d.find_first_of("\r\n") != string::npos)
        at.error("malformed compile definition", "option");
    unique_add(u.defines, d);
}
int c_standard(const string &v, const Location &at) {
    for (int x : {90, 99, 11, 17, 23})
        if (v == std::to_string(x))
            return x;
    at.error("unsupported C standard " + v, "standard");
}
string output_name(Project &p, const Model &m) {
    string config = upper(p.profile), suffix, prefix;
    if (m.kind == "app")
        suffix = val(m, "EXECUTABLE_SUFFIX");
    else if (m.kind == "objects") {
#ifdef _WIN32
        suffix = ".a";
#else
        suffix = ".o";
#endif
    } else {
        prefix = val(m, upper(m.kind) + "_LIBRARY_PREFIX", "lib");
        suffix = val(m, upper(m.kind) + "_LIBRARY_SUFFIX", m.kind == "static" ? ".a" : ".so");
    }
    auto name = val(m, "OUTPUT_NAME_" + config, val(m, "OUTPUT_NAME", m.name));
    if (m.kind == "static")
        name = val(m, "ARCHIVE_OUTPUT_NAME_" + config, val(m, "ARCHIVE_OUTPUT_NAME", name));
    name += val(m, config + "_POSTFIX");
    return p.expr(val(m, "PREFIX", prefix) + name + val(m, "SUFFIX", suffix), m.at, "CXX", m.name);
}
class Lower {
    Project &p;
    Context &ctx;
    Graph graph;
    std::set<string> active;
    template <class Function>
    void each(const Properties &props, const string &key, const string &lang, const string &owner,
              Function fn) {
        for (auto &piece : props.get(key)) {
            ctx.tick(piece.at);
            if (key == "SOURCES" && piece.value.starts_with("$<TARGET_OBJECTS:") &&
                piece.value.ends_with(">")) {
                fn(piece.value, piece);
                continue;
            }
            auto s = p.expr(piece.value, piece.at, lang, owner);
            for (auto &entry : list(s))
                fn(entry, piece);
        }
    }
    void flags(Usage &use, const Strings &all, const Path &dir, const Location &at) {
        for (size_t i = 0; i < all.size(); ++i) {
            auto flag = all[i];
            auto operand = [&](size_t count) {
                if (flag.size() > count)
                    return flag.substr(count);
                if (++i == all.size())
                    at.error("missing argument for " + flag, "option");
                return all[i];
            };
            if (flag.starts_with("-D"))
                macro(use, operand(2), at);
            else if (flag.starts_with("-I"))
                unique_add(use.includes, ctx.file(dir, operand(2), at, true));
            else if (flag.starts_with("-isystem"))
                unique_add(use.system, ctx.file(dir, operand(8), at, true));
            else if (!flag.empty()) {
                option(flag, false, at);
                unique_add(use.flags, flag);
            }
        }
    }
    Usage options(Target &t, const Model &model, const Properties &props, const string &lang,
                  bool global) {
        Usage u;
        if (global) {
            for (auto &k : Strings{lang + "_FLAGS", lang + "_FLAGS_" + upper(p.profile)}) {
                auto ff = words(val(model, k), model.at);
                flags(u, ff, model.dir, model.at);
            }
            auto visibility = val(model, lang + "_VISIBILITY_PRESET");
            if (!visibility.empty())
                flags(u, {"-fvisibility=" + visibility}, model.dir, model.at);
            if (lang == "CXX" && truth(val(model, "VISIBILITY_INLINES_HIDDEN")))
                unique_add(u.flags, "-fvisibility-inlines-hidden");
            if (truth(val(model, "POSITION_INDEPENDENT_CODE")))
                unique_add(u.flags, t.kind == "app" ? "-fPIE" : "-fPIC");
            if (truth(val(model, "INTERPROCEDURAL_OPTIMIZATION")))
                unique_add(u.flags, "-flto");
            if (t.kind == "shared") {
                string symbol = t.name + "_EXPORTS";
                for (char &c : symbol)
                    if (!ident(c))
                        c = '_';
                macro(u, val(model, "DEFINE_SYMBOL", symbol), t.origin);
            }
        }
        for (string key : {"COMPILE_FEATURES", "INCLUDE_DIRECTORIES", "SYSTEM_INCLUDE_DIRECTORIES",
                           "COMPILE_DEFINITIONS", "COMPILE_OPTIONS", "COMPILE_FLAGS"}) {
            each(props, key, lang, t.name, [&](string value, const Piece &piece) {
                auto &at = piece.at;
                if (key == "COMPILE_FEATURES") {
                    if (value.starts_with("cxx_std_"))
                        t.cpp = std::max(t.cpp, standard(value.substr(8), at));
                    else if (value.starts_with("c_std_")) {
                        auto required = c_standard(value.substr(6), at);
                        auto rank = [](int i) { return i >= 90 ? i - 100 : i; };
                        if (rank(required) > rank(t.c))
                            t.c = required;
                    } else if (!list_has_feature(value, t.cpp))
                        at.error("unsupported compile feature " + value, "feature");
                } else if (key == "COMPILE_DEFINITIONS")
                    macro(u, value, at);
                else if (key == "COMPILE_OPTIONS" || key == "COMPILE_FLAGS") {
                    auto ff = value.starts_with("SHELL:") ? words(value.substr(6), at)
                              : key == "COMPILE_FLAGS"    ? words(value, at)
                                                          : Strings{value};
                    flags(u, ff, piece.dir, at);
                } else {
                    auto name = ctx.file(piece.dir, value, at, true);
                    auto &dest = key == "SYSTEM_INCLUDE_DIRECTORIES" ? u.system : u.includes;
                    unique_add(dest, name);
                }
            });
        }
        std::erase_if(u.includes, [&](auto &inc) {
            return std::find(u.system.begin(), u.system.end(), inc) != u.system.end();
        });
        return u;
    }
    static bool list_has_feature(const string &feature, int &cpp) {
        static const std::map<string, int> features = {{"cxx_auto_type", 11},
                                                       {"cxx_constexpr", 11},
                                                       {"cxx_variadic_templates", 11},
                                                       {"cxx_rvalue_references", 11},
                                                       {"cxx_lambdas", 11},
                                                       {"cxx_nullptr", 11},
                                                       {"cxx_generic_lambdas", 14},
                                                       {"cxx_return_type_deduction", 14},
                                                       {"cxx_relaxed_constexpr", 14},
                                                       {"cxx_variable_templates", 14}};
        if (!features.contains(feature))
            return false;
        cpp = std::max(cpp, features.at(feature));
        return true;
    }
    void link_args(Target &t, const Properties &props) {
        each(props, "LINK_OPTIONS", "CXX", t.name, [&](string value, const Piece &entry) {
            if (value.starts_with("LINKER:"))
                value = "-Wl," + value.substr(7);
            auto opts =
                value.starts_with("SHELL:") ? words(value.substr(6), entry.at) : Strings{value};
            for (auto &opt : opts) {
                option(opt, true, entry.at);
                unique_add(t.link, opt);
            }
        });
    }
    void dependencies(Target &t, Properties &usage, const Properties &props,
                      std::set<string> &inherited, std::set<string> &chain, bool propagate,
                      bool &external) {
        each(props, "LINK_LIBRARIES", "CXX", t.name, [&](const string &name, const Piece &spec) {
            auto &at = spec.at;
            auto id = p.resolve(name, at);
            if (!p.models.contains(id)) {
                if (id.contains("::") || id.empty())
                    at.error("unresolved imported target " + name, "package");
                auto flag = id.starts_with("-") ? id : "-l" + id;
                option(flag, true, at);
                t.link.push_back(flag);
                if (flag.starts_with("-l"))
                    external = true;
                return;
            }
            auto &dep = p.models.at(id);
            if (dep.kind == "import") {
                if (external)
                    at.error("mapped library after system flags requires explicit link grouping",
                             "link");
                ctx.imported(t, id, at);
                return;
            }
            if (dep.kind == "app")
                at.error("cannot link executable " + name, "dependency");
            if (!chain.insert(id).second || chain.size() > 120)
                at.error("link interface cycle through " + id, "cycle");
            if (propagate && inherited.insert(id).second) {
                usage.append(dep.exposed);
                link_args(t, dep.exposed);
            }
            if (dep.kind != "interface") {
                if (external)
                    at.error(
                        "interleaved workspace and system libraries require explicit link grouping",
                        "link");
                build(id);
                unique_add(t.dependencies, id);
                t.order.push_back(id);
            }
            t.provenance.push_back(
                {{"target", id}, {"as", name}, {"origin", at.data()}, {"compileUsage", propagate}});
            if (dep.kind == "static" || dep.kind == "objects") {
                // A static archive cannot resolve private references at archive creation.
                // Public dependencies are present in both lists. Forward them only once.
                Properties private_only;
                std::multiset<string> public_items;
                for (auto &entry : dep.exposed.get("LINK_LIBRARIES"))
                    public_items.insert(entry.value);
                for (auto &entry : dep.own.get("LINK_LIBRARIES")) {
                    auto it = public_items.find(entry.value);
                    if (it != public_items.end())
                        public_items.erase(it);
                    else
                        private_only.values["LINK_LIBRARIES"].push_back(entry);
                }
                dependencies(t, usage, private_only, inherited, chain, false, external);
            }
            dependencies(t, usage, dep.exposed, inherited, chain, propagate, external);
            chain.erase(id);
        });
    }
    void sources(Target &t, const Model &model, const Properties &usage) {
        std::set<string> seen;
        bool c = false, cxx = false, force_cxx = false;
        each(usage, "SOURCES", "CXX", t.name, [&](const string &value, const Piece &piece) {
            if (value.starts_with("$<TARGET_OBJECTS:") && value.ends_with(">")) {
                auto id = p.resolve(value.substr(17, value.size() - 18), piece.at);
                if (!p.models.contains(id) || p.models.at(id).kind != "objects")
                    piece.at.error("unknown object library " + id, "dependency");
                build(id);
                if (t.kind == "static")
                    piece.at.error("embedding object members in a static archive requires an "
                                   "explicit source rule",
                                   "link");
                unique_add(t.dependencies, id);
                unique_add(t.order, id);
                return;
            }
            auto ext = u8(path(value).extension());
            static const std::set<string> headers = {
                ".h",  ".hpp", ".hh",  ".hxx",    ".inl",   ".ipp",  ".inc", ".tcc", ".def",
                ".md", ".txt", ".rst", ".natvis", ".cmake", ".h.in", ".in",  ".tpp"};
            if (headers.contains(lower(ext)) || path(value).filename() == "LICENSE")
                return;
            auto file = ctx.file(piece.dir, value, piece.at);
            if (!seen.insert(file).second)
                return;
            auto &special = p.perFile[file];
            if (!special.get("HEADER_FILE_ONLY").empty() &&
                truth(special.get("HEADER_FILE_ONLY").back().value))
                return;
            auto language =
                special.get("LANGUAGE").empty() ? "" : special.get("LANGUAGE").back().value;
            if (ext != ".c" && ext != ".C" && ext != ".cc" && ext != ".cpp" && ext != ".cxx" &&
                ext != ".c++" && ext != ".CPP")
                piece.at.error("unsupported translation unit " + file, "language");
            if (!language.empty() && language != "CXX" && !(language == "C" && ext == ".c"))
                piece.at.error("unsupported language override", "language");
            bool is_c = ext == ".c" && language != "CXX";
            if (is_c)
                c = true;
            else
                cxx = true;
            if (!is_c && ext == ".c")
                force_cxx = true;
            t.units.push_back({file, piece.at, {}, is_c});
        });
        if (c && force_cxx)
            t.origin.error("mixed C and C++ modes for .c sources require separate targets",
                           "language");
        t.cpp_for_c = force_cxx;
        Usage u, v;
        if (c)
            u = options(t, model, usage, "C", true);
        if (cxx)
            v = options(t, model, usage, "CXX", true);
        if (!(c && cxx))
            t.common = c ? u : v;
        for (auto &unit : t.units) {
            if (c && cxx)
                unit.options = unit.c ? u : v;
            unit.options.append(
                options(t, model, p.perFile.at(unit.file), unit.c ? "C" : "CXX", false));
        }
    }
    void build(const string &id) {
        if (graph.targets.contains(id))
            return;
        auto &model = p.models.at(id);
        if (!active.insert(id).second || active.size() > 128)
            model.at.error("dependency cycle at " + id, "cycle");
        Target t;
        t.name = id;
        t.kind = model.kind;
        t.origin = model.at;
        t.install = model.install;
        t.output = output_name(p, model);
        t.cpp = standard(val(model, "CXX_STANDARD", val(model, "CXX_STANDARD_DEFAULT", "23")),
                         model.at);
        t.c =
            c_standard(val(model, "C_STANDARD", val(model, "C_STANDARD_DEFAULT", "23")), model.at);
        t.gnu = truth(val(model, "CXX_EXTENSIONS", "ON"));
        t.gnu_c = truth(val(model, "C_EXTENSIONS", "ON"));
        if (t.kind == "shared" &&
            (!val(model, "VERSION").empty() || !val(model, "SOVERSION").empty()))
            t.origin.error("versioned shared-library sonames require an explicit ABI mapping",
                           "link");
        Properties usage = model.own;
        link_args(t, model.own);
        if (t.kind == "app" || t.kind == "shared") {
            auto prefix = string(t.kind == "app" ? "EXE" : "SHARED") + "_LINKER_FLAGS";
            for (auto &key : Strings{prefix, prefix + "_" + upper(p.profile)})
                for (auto &f : words(val(model, key), model.at)) {
                    option(f, true, model.at);
                    t.link.push_back(f);
                }
            if (truth(val(model, "INTERPROCEDURAL_OPTIMIZATION")))
                unique_add(t.link, "-flto");
        }
        std::set<string> inherited, chain{id};
        bool external = false;
        dependencies(t, usage, model.own, inherited, chain, true, external);
        sources(t, model, usage);
        active.erase(id);
        graph.targets.emplace(id, std::move(t));
    }

  public:
    explicit Lower(Project &project) : p(project), ctx(p.ctx) {
        graph.profile = p.profile;
        graph.aliases = p.aliases;
    }
    std::pair<Target, Target> library(const string &requested) {
        Location at{ctx.entry};
        auto id = p.resolve(requested, at);
        if (!p.models.contains(id))
            at.error("no library target " + requested, "target");
        const auto &model = p.models.at(id);
        if (model.kind != "static" && model.kind != "interface")
            model.at.error("registry target must be STATIC or INTERFACE", "target");

        // Compute the usage of a consumer independently of the options
        // needed to compile the archive. Private flags never cross the edge.
        Target consumer;
        consumer.name = id;
        consumer.kind = "interface";
        consumer.origin = model.at;
        Properties usage = model.exposed;
        std::set<string> inherited, chain{id};
        bool external = false;
        link_args(consumer, model.exposed);
        dependencies(consumer, usage, model.exposed, inherited, chain, true, external);
        if (!usage.get("SOURCES").empty())
            model.at.error("an interface contributing source files needs an adapter", "target");
        consumer.common = options(consumer, model, usage, "CXX", false);
        if (model.kind == "interface") {
            if (!graph.targets.empty())
                model.at.error("interface references an unregistered compiled library", "target");
            return {consumer, consumer};
        }
        build(id);
        if (graph.targets.size() != 1)
            model.at.error("nested compiled libraries need their own adapter", "target");
        return {std::move(graph.targets.at(id)), std::move(consumer)};
    }
    Graph run() {
        Location at{ctx.entry};
        if (ctx.opts.migration_targets.empty()) {
            for (auto &[id, m] : p.models)
                if (!m.exclude && m.kind != "interface" && m.kind != "import")
                    build(id);
        } else
            for (auto &requested : ctx.opts.migration_targets) {
                auto id = p.resolve(requested, at);
                if (!p.models.contains(id))
                    at.error("target " + requested + " not found in " + p.profile, "target");
                if (p.models.at(id).kind == "interface" || p.models.at(id).kind == "import")
                    p.models.at(id).at.error(
                        "select a consuming target for the header-only interface " + id, "target");
                unique_add(graph.roots, id);
                build(id);
            }
        if (graph.targets.empty())
            at.error("no compiled targets in " + p.profile, "empty");
        for (auto &[label, test] : p.tests) {
            if (!p.testing) {
                ctx.note("Tests declared without enable_testing() remain disabled.");
                break;
            }
            string id = p.resolve(p.expr(test.exe, test.test.origin, "TEST"), test.test.origin);
            if (!graph.targets.contains(id)) {
                if (!p.models.contains(id) && ctx.opts.migration_targets.empty())
                    test.test.origin.error("test must refer to a project executable", "test");
                continue;
            }
            graph.targets.at(id).tests.push_back(test.test);
        }
        return std::move(graph);
    }
};
} // namespace
Graph Project::lower_graph() { return Lower(*this).run(); }
std::pair<Target, Target> Project::library(const string &name) {
    return Lower(*this).library(name);
}
} // namespace cx::migration::cmake
