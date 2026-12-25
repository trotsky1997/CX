// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"

namespace cx::migration::cmake {
Strings evaluate_custom_argv(Project &project, const CustomCommand &definition, const Strings &command) {
    Strings result;
    for (const auto &raw : command) {
        auto value = project.expr(raw, definition.at);
        project.ctx.tick(definition.at, 1 + value.size() / 64);
        if (definition.expand_lists) {
            auto pieces = list(value);
            result.insert(result.end(), pieces.begin(), pieces.end());
        } else {
            result.push_back(std::move(value));
        }
        if (result.size() > 4097)
            definition.at.error("expanded generator arguments exceed native argv limit", "limit");
    }
    if (result.empty() || result.front().empty())
        definition.at.error("empty generator executable", "generator");
    return result;
}

Strings lower_link_options(const string &value, const Location &at) {
    Strings result;
    auto emit = [&](const string& flag) {
        option(flag, true, at); // same existing native allowlist; never widen it
        result.push_back(flag);
    };
    auto linker = [&](const string& spelling) {
        const auto body = spelling.substr(7);
        const bool shell = body.starts_with("SHELL:");
        const auto args = shell ? words(body.substr(6), at) : split(body, ',', true);
        if (args.empty() || args.size() > 64)
            at.error("LINKER wrapper requires 1 to 64 native arguments", "option");
        for (size_t i = 0; i < args.size(); ++i) {
            const auto &arg = args[i];
            if (arg.empty() || arg.contains(',') || arg.starts_with("SHELL:"))
                at.error("invalid LINKER wrapper argument", "option");
            if (arg == "-z") {
                if (i + 1 == args.size() || args[i+1].empty() || args[i+1].contains(','))
                    at.error("LINKER -z requires an operand", "option");
                emit("-Wl,-z," + args[++i]);
            } else {
                // Existing native approved linker options remain individual
                // driver tokens. Split only because the native driver
                // contract does not carry arbitrary linker argv groups.
                emit("-Wl," + arg);
            }
        }
    };
    if (value.starts_with("LINKER:")) linker(value);
    else if (value.starts_with("SHELL:")) {
        for (const auto& word : words(value.substr(6), at)) {
            if (word.starts_with("LINKER:")) linker(word);
            else emit(word);
        }
    } else emit(value);
    return result;
}

void apply_compile_definition(Usage &u, string d, const Location &at, bool ordered_raw) {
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
    if (ordered_raw) {
        Usage addition;
        addition.defines.push_back(std::move(d));
        u.append(addition);
    } else
        unique_add(u.defines, d);
}
void prioritize_source_includes(Target &target, const std::map<string, Strings> &priorities) {
    if (std::none_of(priorities.begin(), priorities.end(),
                     [](const auto &entry) { return !entry.second.empty(); }))
        return;
    // Native common options precede per-file options. Move only the normal
    // include sequence into each unit so the CMake source INCLUDE_DIRECTORIES
    // property can take precedence, without changing other option ordering.
    for (auto &unit : target.units) {
        Strings ordered;
        if (const auto it = priorities.find(unit.file); it != priorities.end())
            for (const auto &dir : it->second) unique_add(ordered, dir);
        for (const auto &dir : target.common.includes) unique_add(ordered, dir);
        for (const auto &dir : unit.options.includes) unique_add(ordered, dir);
        unit.options.includes = std::move(ordered);
    }
    target.common.includes.clear();
}
void capture_current_include_setting(const Scope &scope, std::map<string, Model> &models) {
    const auto enabled = boolean(scope.value("CMAKE_INCLUDE_CURRENT_DIR"));
    for (auto &[_, model] : models)
        if (model.dir == scope.dir && model.binary == scope.binary)
            model.settings["INCLUDE_CURRENT_DIR"] = enabled ? "ON" : "OFF";
}
void apply_current_directory_includes(Context &ctx, const Model &model, Usage &usage) {
    const auto setting = model.settings.find("INCLUDE_CURRENT_DIR");
    if (setting == model.settings.end() || !boolean(setting->second)) return;
    // Native configure never creates directories in the upstream project.
    // The current binary directory is real candidate material even if empty.
    ctx.make_directory(model.binary, model.at);
    Strings ordered;
    for (const auto &directory : {model.binary, model.dir}) {
        const auto name = ctx.file(ctx.root, u8(directory.lexically_relative(ctx.root)), model.at, true);
        if (std::find(usage.system.begin(), usage.system.end(), name) == usage.system.end())
            unique_add(ordered, name);
    }
    for (const auto &directory : usage.includes) unique_add(ordered, directory);
    usage.includes = std::move(ordered);
}
namespace {
string val(const Model &m, const string &key, const string &fallback = {}) {
    auto it = m.settings.find(key);
    return it == m.settings.end() ? fallback : it->second;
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
    std::map<Path, std::set<string>> header_files;
    std::map<string, std::vector<GeneratorAction>> custom_plans;
    std::set<string> custom_active, graph_actions;
    static void append_actions(std::vector<GeneratorAction> &into,
                               const std::vector<GeneratorAction> &more) {
        for (const auto &action : more)
            if (std::none_of(into.begin(), into.end(), [&](const auto &existing) {
                    return existing.id == action.id;
                })) into.push_back(action);
    }
    const std::vector<GeneratorAction> &custom_plan(const string &id) {
        if (custom_plans.contains(id)) return custom_plans.at(id);
        auto &definition = p.custom.at(id);
        if (!custom_active.insert(id).second || custom_active.size() > 128)
            definition.at.error("custom command dependency cycle", "generator");
        std::vector<GeneratorAction> actions;
        Strings inputs, dependencies;
        for (const auto &piece : definition.depends) {
            for (const auto &raw : list(p.expr(piece.value, piece.at))) {
                const auto named = p.resolve(raw, piece.at);
                if (p.custom.contains(named)) {
                    const auto &required = custom_plan(named);
                    append_actions(actions, required);
                    for (const auto &action : required) unique_add(dependencies, action.id);
                    continue;
                }
                if (p.models.contains(named))
                    piece.at.error("a generator depending on a compiled target requires a build-stage tool action: " + named,
                                   "generator");
                Path file = (piece.dir / path(raw)).lexically_normal();
                const Path binary = (definition.binary / path(raw)).lexically_normal();
                const auto binary_name = u8(binary.lexically_relative(ctx.root));
                if (ctx.declared_outputs.contains(binary_name) || ctx.generated.contains(binary_name)) file = binary;
                const auto relative = ctx.file(file.parent_path(), u8(file.filename()), piece.at);
                if (p.custom_outputs.contains(relative)) {
                    const auto &required = custom_plan(p.custom_outputs.at(relative));
                    append_actions(actions, required);
                    for (const auto &action : required) unique_add(dependencies, action.id);
                }
                unique_add(inputs, relative);
            }
        }
        const auto directory = u8(definition.directory.lexically_relative(ctx.root));
        auto argument = [&](string value) {
            // CMake has already expanded source/binary variables. Relocate that
            // declared project root so the staged project uses its own files.
            const string original = u8(ctx.root);
            const string relative = u8(ctx.root.lexically_relative(definition.directory));
            for (size_t position = 0; (position = value.find(original, position)) != string::npos;) {
                const size_t end = position + original.size();
                if (end != value.size() && value[end] != '/' && value[end] != '\\') {
                    position = end;
                    continue;
                }
                value.replace(position, original.size(), relative.empty() ? "." : relative);
                position += relative.empty() ? 1 : relative.size();
            }
            if (value.contains('\0') || value.find_first_of("\r\n") != string::npos)
                definition.at.error("control characters in a generator argument", "generator");
            return value;
        };
        for (size_t i = 0; i < definition.commands.size(); ++i) {
            const auto command = evaluate_custom_argv(p, definition, definition.commands[i]);
            GeneratorAction action;
            action.id = "cmake:" + graph.profile + ":" + id + ":" + std::to_string(i + 1);
            action.origin = i < definition.command_origins.size() ? definition.command_origins[i] : definition.at;
            action.directory = directory.empty() ? "." : directory;
            const auto &executable = command.front();
            const auto driver = lower(u8(path(executable).filename()));
            static const std::set<string> shells = {"sh", "bash", "dash", "zsh", "ksh", "cmd", "cmd.exe",
                                                     "powershell", "powershell.exe", "pwsh", "pwsh.exe"};
            if (shells.contains(driver))
                definition.at.error("shell generator bodies require an explicit native rule", "generator");
            if (p.models.contains(p.resolve(executable, definition.at)))
                definition.at.error("a project executable generator requires a build-stage tool action", "generator");
            action.program = argument(executable);
            if (path(executable).is_absolute()) {
                if (!inside(ctx.root, path(executable)))
                    definition.at.error("an absolute generator executable outside the project requires an explicit native tool override", "generator");
                if (!path(action.program).has_parent_path()) action.program = "./" + action.program;
                unique_add(inputs, ctx.file(path(executable).parent_path(), u8(path(executable).filename()), definition.at));
            }
            if (action.program.empty()) definition.at.error("empty generator executable", "generator");
            for (size_t index = 1; index < command.size(); ++index)
                action.arguments.push_back(argument(command[index]));
            action.inputs = inputs;
            action.depends_on = dependencies;
            const bool last = i + 1 == definition.commands.size();
            if (last) {
                action.outputs = definition.outputs;
                action.depfile = definition.depfile;
            }
            action.always = !last || !definition.target.empty();
            action.provenance = {{"frontend", "cmake"}, {"configuration", graph.profile},
                                 {"customTarget", definition.target}, {"verbatim", true}};
            if (definition.expand_lists) action.provenance["commandExpandLists"] = true;
            dependencies = {action.id};
            actions.push_back(std::move(action));
        }
        custom_active.erase(id);
        for (const auto &action : actions)
            if (graph_actions.insert(action.id).second) graph.generators.push_back(action);
        return custom_plans.emplace(id, std::move(actions)).first->second;
    }
    void attach(Target &target, const string &id) {
        const auto &actions = custom_plan(id);
        append_actions(target.generators, actions);
        for (const auto &action : actions)
            for (const auto &input : action.inputs)
                if (!p.custom_outputs.contains(input) && !ctx.generated.contains(input))
                    unique_add(target.auxiliary, input);
    }
    string generated_reference(const Model &model, const Piece &piece, const string &value) const {
        for (const auto &base : {piece.dir, model.binary}) {
            if (base.empty()) continue;
            const auto file = (base / path(value)).lexically_normal();
            const auto relative = u8(file.lexically_relative(ctx.root));
            if (p.custom_outputs.contains(relative)) return relative;
        }
        return {};
    }
    static bool contains(const string &directory, const string &file) {
        const auto relative = path(file).lexically_relative(path(directory));
        return !relative.empty() && !relative.has_root_path() && *relative.begin() != "..";
    }
    void prepare_header_sets() {
        for (auto &[id, model] : p.models)
            for (const auto &name : model.header_set_order) {
                auto &set = model.header_sets.at(name);
                if (set.type == "CXX_MODULES" && (!model.install.empty() || p.module_install))
                    (p.module_install ? *p.module_install : set.at)
                        .error("installing or exporting CXX_MODULES needs a module installation "
                               "adapter; no BMI/EXPORT rules are executed", "file-set");
                for (const auto &piece : set.directories)
                    for (const auto &value : list(p.expr(piece.value, piece.at, "CXX", id))) {
                        ctx.tick(piece.at);
                        auto directory = ctx.file(piece.dir, value, piece.at, true);
                        if (std::find(set.resolved_directories.begin(), set.resolved_directories.end(),
                                      directory) != set.resolved_directories.end())
                            continue;
                        for (const auto &other : set.resolved_directories) {
                            ctx.tick(piece.at);
                            if (contains(other, directory) || contains(directory, other))
                                piece.at.error("file set base directories cannot contain "
                                               "one another, including across declarations", "file-set");
                        }
                        set.resolved_directories.push_back(directory);
                    }
                for (const auto &piece : set.files)
                    for (const auto &value : list(p.expr(piece.value, piece.at, "CXX", id))) {
                        ctx.tick(piece.at);
                        auto file = ctx.file(piece.dir, value, piece.at);
                        bool member = false;
                        for (const auto &directory : set.resolved_directories) {
                            ctx.tick(piece.at);
                            member = member || contains(directory, file);
                        }
                        if (!member)
                            piece.at.error("file set file " + file +
                                           " is outside its BASE_DIRS", "file-set");
                        unique_add(set.resolved_files, file);
                        // File-set source properties belong to the target's CMake
                        // directory, not every directory that references this path.
                        if (set.type == "HEADERS")
                            header_files[model.dir].insert(file);
                    }
            }
    }
    void file_sets(Target &target, const Model &model, bool interface_usage) {
        for (const auto &name : model.header_set_order) {
            const auto &set = model.header_sets.at(name);
            if (interface_usage && set.visibility == "PRIVATE")
                continue;
            if (set.type == "HEADERS") {
                for (const auto &file : set.resolved_files)
                    unique_add(target.auxiliary, file);
            } else if (!interface_usage) {
                target.named_modules = true;
                for (const auto &file : set.resolved_files)
                    if (!target.module_interfaces.emplace(file, set.visibility).second)
                        set.at.error("module interface belongs to multiple file sets: " + file,
                                     "file-set");
            }
            target.provenance.push_back({{"fileSet", name},
                                         {"kind", set.type},
                                         {"scope", set.visibility},
                                         {"owner", model.name},
                                         {"baseDirectories", set.resolved_directories},
                                         {"files", set.resolved_files},
                                         {"origin", set.at.data()},
                                         {"interfaceUsage", interface_usage}});
        }
    }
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
    void flags(Usage &use, const Strings &all, const Path &dir, const Location &at,
               bool ordered_raw = false, bool ordered_flags = false) {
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
                apply_compile_definition(use, operand(2), at, ordered_raw);
            else if (flag.starts_with("-I"))
                unique_add(use.includes, ctx.file(dir, operand(2), at, true));
            else if (flag.starts_with("-isystem"))
                unique_add(use.system, ctx.file(dir, operand(8), at, true));
            else if (!flag.empty()) {
                option(flag, false, at);
                if (ordered_flags) use.flags.push_back(flag);
                else unique_add(use.flags, flag);
            }
        }
    }
    Usage options(Target &t, const Model &model, const Properties &props, const string &lang,
                  bool global, Strings *source_includes = nullptr) {
        Usage u;
        if (global) {
            for (auto &k : Strings{lang + "_FLAGS", lang + "_FLAGS_" + upper(p.profile)}) {
                auto ff = words(val(model, k), model.at);
                flags(u, ff, model.dir, model.at, true);
            }
            auto visibility = val(model, lang + "_VISIBILITY_PRESET");
            if (!visibility.empty())
                flags(u, {"-fvisibility=" + visibility}, model.dir, model.at);
            if (lang == "CXX" && truth(val(model, "VISIBILITY_INLINES_HIDDEN")))
                unique_add(u.flags, "-fvisibility-inlines-hidden");
            if (truth(val(model, "POSITION_INDEPENDENT_CODE")) &&
                val(model, "SYSTEM_NAME") != "Windows")
                unique_add(u.flags, t.kind == "app" ? "-fPIE" : "-fPIC");
            if (truth(val(model, "INTERPROCEDURAL_OPTIMIZATION")))
                unique_add(u.flags, "-flto");
            if (t.kind == "shared") {
                string symbol = t.name + "_EXPORTS";
                for (char &c : symbol)
                    if (!ident(c))
                        c = '_';
                apply_compile_definition(u, val(model, "DEFINE_SYMBOL", symbol), t.origin);
            }
        }
        std::set<string> seen_compile_options;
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
                    apply_compile_definition(u, value, at);
                else if (key == "COMPILE_OPTIONS" || key == "COMPILE_FLAGS") {
                    const bool grouped = value.starts_with("SHELL:");
                    const bool ordered = key == "COMPILE_OPTIONS";
                    // CMake de-duplicates complete option spellings before
                    // expansion of SHELL groups. A distinct plain flag can
                    // legitimately repeat a flag produced by a group.
                    if (ordered && !seen_compile_options.insert(value).second) return;
                    auto ff = grouped ? words(value.substr(6), at)
                              : key == "COMPILE_FLAGS" ? words(value, at)
                                                        : Strings{value};
                    const auto begin = u.flags.size();
                    flags(u, ff, piece.dir, at, ordered || key == "COMPILE_FLAGS", ordered);
                    if (ordered && grouped) {
                        Strings emitted(u.flags.begin() + begin, u.flags.end());
                        t.provenance.push_back({{"compileOption", value}, {"nativeFlags", emitted},
                            {"language", lang}, {"scope", global ? "target" : "source"},
                            {"origin", at.data()}});
                    }
                } else {
                    auto name = ctx.file(piece.dir, value, at, true);
                    auto &dest = key == "SYSTEM_INCLUDE_DIRECTORIES" ? u.system : u.includes;
                    unique_add(dest, name);
                    if (source_includes && key == "INCLUDE_DIRECTORIES")
                        unique_add(*source_includes, name);
                }
            });
        }
        std::erase_if(u.includes, [&](auto &inc) {
            return std::find(u.system.begin(), u.system.end(), inc) != u.system.end();
        });
        if (global) apply_current_directory_includes(ctx, model, u);
        if (source_includes)
            std::erase_if(*source_includes, [&](const string &dir) {
                return std::find(u.includes.begin(), u.includes.end(), dir) == u.includes.end();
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
            auto opts = lower_link_options(value, entry.at);
            const bool wrapped = value.starts_with("LINKER:") ||
                (value.starts_with("SHELL:") && value.contains("LINKER:"));
            if (wrapped) {
                // CMake de-duplicates complete option spellings before
                // expanding a wrapper. Keep the ordered atoms inside a
                // distinct group; deduplicating individual atoms could
                // change the final as-needed mode.
                const auto seen = std::any_of(t.provenance.begin(), t.provenance.end(), [&](const auto& item) {
                    return item.contains("linkOption") && item.at("linkOption") == value;
                });
                if (!seen) {
                    extend(t.link, opts);
                    t.provenance.push_back({{"linkOption", value}, {"nativeOptions", opts},
                                            {"origin", entry.at.data()}});
                }
            } else for (const auto &opt : opts) unique_add(t.link, opt);
        });
    }
    struct Link {
        string name;
        bool flag = false;
        auto operator<=>(const Link &) const = default;
    };
    struct LinkGraph {
        std::map<Link, std::vector<Link>> after;
        std::map<Link, Location> origins;
        std::set<string> chain, expanded, inherited;

        void add(const string &from, Link item, const Location &at) {
            origins.try_emplace(item, at);
            after[{from}].push_back(std::move(item));
        }

        // CMake's REORDER_MINIMALLY preserves all direct occurrences, then
        // appends unresolved prerequisites. An archive before its user may
        // need to appear again. Reverse postorder preserves sibling order
        // while placing a diamond's common archive after both consumers.
        std::vector<Link> order(const string &root, Context &ctx, const Location &at) const {
            auto find = [&](const Link &item) -> const std::vector<Link> & {
                static const std::vector<Link> empty;
                auto i = after.find(item);
                return i == after.end() ? empty : i->second;
            };
            auto direct = find({root});
            std::vector<Link> required, tail;
            std::set<Link> pending, discovered, marked;
            for (const auto &item : direct) {
                pending.erase(item);
                for (const auto &child : find(item)) {
                    ctx.tick(at);
                    if (discovered.insert(child).second)
                        required.push_back(child);
                    pending.insert(child);
                }
            }
            auto append = [&](auto &&self, const Link &item, unsigned depth) -> void {
                ctx.tick(at);
                if (depth > 120)
                    at.error("excessive link graph depth", "limit");
                if (!marked.insert(item).second)
                    return;
                auto &children = find(item);
                for (auto i = children.rbegin(); i != children.rend(); ++i)
                    self(self, *i, depth + 1);
                tail.push_back(item);
            };
            for (auto i = required.rbegin(); i != required.rend(); ++i)
                if (pending.contains(*i))
                    append(append, *i, 0);
            direct.insert(direct.end(), tail.rbegin(), tail.rend());
            return direct;
        }
    };
    void collect_links(Target &t, Properties &usage, const Properties &props, const string &from,
                       LinkGraph &links, bool record, bool propagate) {
        each(props, "LINK_LIBRARIES", "CXX", t.name, [&](const string &name, const Piece &spec) {
            auto &at = spec.at;
            auto id = p.resolve(name, at);
            if (!p.models.contains(id)) {
                if (id.contains("::") || id.empty())
                    at.error("unresolved imported target " + name, "package");
                auto flag = id.starts_with("-") ? id : "-l" + id;
                option(flag, true, at);
                if (record)
                    links.add(from, {flag, true}, at);
                return;
            }
            auto &dep = p.models.at(id);
            if (record)
                links.add(from, {id}, at);
            if (dep.kind == "import") {
                if (record)
                    ctx.imported(t, id, at);
                return;
            }
            if (dep.kind == "app")
                at.error("cannot link executable " + name, "dependency");
            if (!links.chain.insert(id).second || links.chain.size() > 120)
                at.error("link interface cycle through " + id, "cycle");
            const bool visible = propagate && !spec.value.starts_with("$<LINK_ONLY:");
            const bool expose = visible && links.inherited.insert(id).second;
            const bool expand = links.expanded.insert(id).second;
            if (expose) {
                usage.append(dep.exposed);
                link_args(t, dep.exposed);
                file_sets(t, dep, true);
            }
            if (expand && dep.kind != "interface")
                build(id);
            if (record)
                t.provenance.push_back({{"target", id},
                                        {"as", name},
                                        {"origin", at.data()},
                                        {"compileUsage", visible}});
            if (expand && (dep.kind == "static" || dep.kind == "objects")) {
                // Plain LINK_LIBRARIES properties and directory defaults may
                // supply private links outside target_link_libraries().
                Properties private_only;
                std::multiset<string> public_items;
                for (auto &entry : dep.exposed.get("LINK_LIBRARIES")) {
                    constexpr std::string_view prefix = "$<LINK_ONLY:";
                    const auto &s = entry.value;
                    public_items.insert(s.starts_with(prefix) && s.ends_with(">")
                                            ? s.substr(prefix.size(), s.size() - prefix.size() - 1)
                                            : s);
                }
                for (auto &entry : dep.own.get("LINK_LIBRARIES")) {
                    auto it = public_items.find(entry.value);
                    if (it != public_items.end())
                        public_items.erase(it);
                    else
                        private_only.values["LINK_LIBRARIES"].push_back(entry);
                }
                collect_links(t, usage, private_only, id, links, true, false);
            }
            if (expand || expose)
                collect_links(t, usage, dep.exposed, id, links, expand, expose);
            links.chain.erase(id);
        });
    }
    void dependencies(Target &t, Properties &usage, const Properties &props) {
        const auto &model = p.models.at(t.name);
        if (val(model, "LINK_LIBRARIES_STRATEGY", "REORDER_MINIMALLY") != "REORDER_MINIMALLY")
            t.origin.error("unsupported link ordering strategy", "link");
        LinkGraph links;
        links.chain.insert(t.name);
        collect_links(t, usage, props, t.name, links, true, true);
        // imported() also records its traversal order. Replace that provisional
        // sequence with the final order for both local and imported libraries.
        t.order.clear();
        bool external = false;
        for (const auto &item : links.order(t.name, ctx, t.origin)) {
            auto &id = item.name;
            if (item.flag) {
                if (t.kind == "static")
                    unique_add(t.link, id);
                else
                    t.link.push_back(id);
                if (id.starts_with("-l") || id.starts_with("-Wl,"))
                    external = true;
                continue;
            }
            const auto &kind = p.models.at(id).kind;
            if (kind == "interface")
                continue;
            // An archiver consumes only object files. At a final link the
            // native schema places all system flags after local libraries.
            if (external && t.kind != "static")
                links.origins.at(item).error(
                    "interleaved workspace and system libraries require explicit link grouping",
                    "link");
            if (kind == "import")
                t.order.push_back(ctx.import_keys.at(id));
            else {
                unique_add(t.dependencies, id);
                t.order.push_back(id);
            }
        }
    }
    void sources(Target &t, const Model &model, const Properties &usage) {
        Properties source_usage = usage;
        for (const auto &name : model.header_set_order) {
            const auto &set = model.header_sets.at(name);
            if (set.type == "CXX_MODULES")
                source_usage.add("SOURCES", set.resolved_files, set.at, ctx.root);
        }
        std::set<string> seen;
        bool c = false, cxx = false, force_cxx = false;
        each(source_usage, "SOURCES", "CXX", t.name, [&](const string &value, const Piece &piece) {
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
            const auto promised = generated_reference(model, piece, value);
            if (!promised.empty()) attach(t, p.custom_outputs.at(promised));
            static const std::set<string> headers = {
                ".h",  ".hpp", ".hh",  ".hxx",    ".inl",   ".ipp",  ".inc", ".tcc", ".def",
                ".md", ".txt", ".rst", ".natvis", ".cmake", ".h.in", ".in",  ".tpp"};
            if ((headers.contains(lower(ext)) || path(value).filename() == "LICENSE") &&
                !t.module_interfaces.contains(value))
                return;
            auto file = promised.empty() ? ctx.file(piece.dir, value, piece.at) : promised;
            if (!seen.insert(file).second)
                return;
            if (header_files[model.dir].contains(file)) {
                if (t.module_interfaces.contains(file))
                    piece.at.error("a CXX_MODULES interface is also in a HEADERS file set", "file-set");
                return;
            }
            auto &special = p.perFile[file];
            const auto &header_only = special.get("HEADER_FILE_ONLY");
            const auto &language_setting = special.get("LANGUAGE");
            for (const auto *setting : {&header_only, &language_setting})
                if (!setting->empty() && setting->back().dir != model.dir)
                    setting->back().at.error("source scalar property belongs to another defining directory", "property");
            if (!header_only.empty()) {
                const auto &setting = header_only.back();
                const bool skip = truth(setting.value);
                t.provenance.push_back({{"sourceHeaderOnly", file}, {"enabled", skip},
                                        {"origin", setting.at.data()}});
                if (skip) {
                    if (t.module_interfaces.contains(file))
                        piece.at.error("a CXX_MODULES interface cannot be HEADER_FILE_ONLY", "file-set");
                    return;
                }
            }
            auto language = language_setting.empty() ? "" : language_setting.back().value;
            if (!language_setting.empty())
                t.provenance.push_back({{"sourceLanguage", file}, {"language", language},
                                        {"origin", language_setting.back().at.data()}});
            if (ext != ".c" && ext != ".C" && ext != ".cc" && ext != ".cpp" && ext != ".cxx" &&
                ext != ".c++" && ext != ".CPP" && !t.module_interfaces.contains(file))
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
        std::map<string, Strings> priorities;
        for (auto &unit : t.units) {
            if (c && cxx)
                unit.options = unit.c ? u : v;
            unit.options.append(
                options(t, model, p.perFile.at(unit.file), unit.c ? "C" : "CXX", false,
                        &priorities[unit.file]));
        }
        prioritize_source_includes(t, priorities);
        const auto &headers = model.own.get("PRECOMPILE_HEADERS");
        if (!headers.empty() && boolean(val(model, "DISABLE_PRECOMPILE_HEADERS"))) {
            const auto &setting = model.own.get("DISABLE_PRECOMPILE_HEADERS");
            t.provenance.push_back({{"precompileDisabled", true},
                {"source", setting.empty() ? "target-initial-value" : "target-property"},
                {"origin", setting.empty() ? model.at.data() : setting.back().at.data()}});
            return;
        }
        for (const auto& header : headers) {
            if (c || !cxx || t.named_modules)
                header.at.error("native C++ precompiled headers require a non-module C++-only target", "precompile");
            string spelling = header.value;
            if (!spelling.starts_with("<")) {
                const auto file = path(spelling);
                if (!ctx.available(file, header.at))
                    header.at.error("precompiled header is not ordinary or configured material", "precompile");
                spelling = ctx.file(header.dir, spelling, header.at);
                unique_add(t.auxiliary, spelling);
            }
            t.precompile_headers.push_back(spelling);
            t.provenance.push_back({{"precompileHeader", spelling}, {"scope", "PRIVATE"},
                                    {"origin", header.at.data()}});
        }
        if (!t.precompile_headers.empty())
            for (const auto &unit : t.units) {
                const auto &skip = p.perFile.at(unit.file).get("SKIP_PRECOMPILE_HEADERS");
                if (!skip.empty() && boolean(skip.back().value)) {
                    t.precompile_excluded_sources.push_back(unit.file);
                    t.provenance.push_back({{"precompileExcludedSource", unit.file},
                                            {"origin", skip.back().at.data()}});
                }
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
        dependencies(t, usage, model.own);
        for (const auto &dependency : model.order_targets) {
            const auto name = p.resolve(dependency, model.at);
            if (p.custom.contains(name)) attach(t, name);
            else if (p.models.contains(name) && p.models.at(name).kind != "interface" &&
                     p.models.at(name).kind != "import") {
                build(name);
                unique_add(t.build_only, name);
            } else model.at.error("unknown build dependency " + dependency, "dependency");
        }
        if (ctx.opts.migration_targets.empty())
            for (const auto &[name, definition] : p.custom)
                if (definition.all) attach(t, name);
        file_sets(t, model, false);
        sources(t, model, usage);
        active.erase(id);
        graph.targets.emplace(id, std::move(t));
    }

  public:
    explicit Lower(Project &project) : p(project), ctx(p.ctx) {
        graph.profile = p.profile;
        graph.aliases = p.aliases;
        prepare_header_sets();
    }
    std::pair<Target, Target> library(const string &requested) {
        Location at{ctx.entry};
        auto id = p.resolve(requested, at);
        if (!p.models.contains(id))
            at.error("no library target " + requested, "target");
        const auto &model = p.models.at(id);
        if (std::any_of(model.header_sets.begin(), model.header_sets.end(), [](const auto &entry) {
                return entry.second.type == "CXX_MODULES";
            }))
            model.at.error("registry CXX_MODULES need a module-aware source adapter", "file-set");
        if (model.kind != "static" && model.kind != "interface")
            model.at.error("registry target must be STATIC or INTERFACE", "target");

        // Compute the usage of a consumer independently of the options
        // needed to compile the archive. Private flags never cross the edge.
        Target consumer;
        consumer.name = id;
        consumer.kind = "interface";
        consumer.origin = model.at;
        Properties usage = model.exposed;
        file_sets(consumer, model, true);
        link_args(consumer, model.exposed);
        dependencies(consumer, usage, model.exposed);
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
        const bool modules = std::any_of(graph.targets.begin(), graph.targets.end(),
                                         [](const auto &entry) { return entry.second.named_modules; });
        if (modules) {
            const auto &first = graph.targets.begin()->second;
            for (auto &[_, target] : graph.targets) {
                if (!target.precompile_headers.empty())
                    target.origin.error("named-module migration cannot combine native C++ precompiled headers", "precompile");
                if ((target.kind != "static" && target.kind != "app") ||
                    !target.imports.empty() || !target.install.empty() || !target.tests.empty() ||
                    target.cpp < 20 || target.cpp != first.cpp || target.gnu != first.gnu ||
                    std::any_of(target.units.begin(), target.units.end(), [](const Unit &u) {
                        return u.c || path(u.file).extension() == ".cpp2";
                    }))
                    target.origin.error("a named-module migration currently needs local static/app "
                                        "C++ targets in one language mode, without C, Cpp2, "
                                        "imported targets, CTest or installation rules", "file-set");
                target.named_modules = true;
            }
        }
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
Graph Project::lower_graph() { generate_deferred_files(); return Lower(*this).run(); }
std::pair<Target, Target> Project::library(const string &name) {
    generate_deferred_files();
    return Lower(*this).library(name);
}
} // namespace cx::migration::cmake
