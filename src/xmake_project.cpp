// SPDX-License-Identifier: Apache-2.0
#include "xmake_frontend.hpp"
#include "upstream.hpp"
#include <array>
#include <cmath>

namespace cx::migration::xmake {
namespace {
bool valid_name(const string &name) {
    return !name.empty() && name.size() <= 110 &&
           name.find_first_not_of(
               "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.+-") ==
               string::npos &&
           name.front() != '.' && name.front() != '-';
}
// Translate a literal sequence of task.run("run", {target = "..."})
// declarations. Never invoke a task closure or import a Lua module.
void read_runs(RunTask &task, const Value &value, const Location &at) {
    if (value.kind != Value::function || !task.commands.empty())
        at.error("a run task requires exactly one on_run(function ... end)", "task");
    const auto &fn = *value.closure->syntax;
    if (!fn.names.empty() || value.closure->lexical->find("import") ||
        value.closure->lexical->find("task"))
        at.error("run tasks require an unshadowed literal task module", "task");
    const auto &items = fn.children.at(0).children;
    if (items.size() < 2 || items.size() > 1025)
        at.error("expected a task import and 1 to 1024 literal run commands", "task");
    auto named = [](const Node &node, Tag kind, const string &text) {
        return node.tag == kind && node.text == text;
    };
    const auto &first = items.front();
    if (first.tag != Tag::call || first.children.size() != 2 ||
        !named(first.children[0], Tag::variable, "import") ||
        !named(first.children[1], Tag::literal, "core.project.task"))
        first.at.error("run tasks must begin with a literal core.project.task import", "task");
    std::set<string> seen;
    for (size_t i = 1; i < items.size(); ++i) {
        const auto &item = items[i];
        if (item.tag != Tag::call || item.children.size() != 3 ||
            !named(item.children[1], Tag::literal, "run"))
            item.at.error("expected a literal task.run(\"run\", {target = ...})", "task");
        const auto &head = item.children[0];
        const auto &args = item.children[2];
        if (head.tag != Tag::index || head.children.size() != 2 ||
            !named(head.children[0], Tag::variable, "task") ||
            !named(head.children[1], Tag::literal, "run") || args.tag != Tag::table ||
            args.children.size() != 1)
            item.at.error("only static task.run calls with one target may be migrated", "task");
        const auto &pair = args.children[0];
        if (pair.tag != Tag::pair || pair.children.size() != 2 ||
            !named(pair.children[0], Tag::literal, "target") ||
            pair.children[1].tag != Tag::literal || !valid_name(pair.children[1].text))
            pair.at.error("expected a literal Xmake target name", "task");
        const auto &name = pair.children[1].text;
        if (!seen.insert(name).second)
            pair.at.error("a repeated task invocation cannot be represented by one test", "task");
        task.commands.emplace_back(name, item.at);
    }
}

Value option_value(const string &s) {
    auto v = lower(s);
    if (v == "true" || v == "yes" || v == "on" || v == "y")
        return Value(true);
    if (v == "false" || v == "no" || v == "off" || v == "n")
        return Value(false);
    return Value(s);
}
bool compare_version(string actual, const string &request, const Location &at) {
    // Only numeric requirements are verifiable without executing an Xrepo resolver.
    using Triple = std::array<int, 3>;
    auto parse_version = [&](string input, bool range, size_t *precision = nullptr) {
        Triple version{};
        if (input.starts_with('v'))
            input.erase(0, 1);
        auto fields = split(input, '.', true);
        size_t i = 0;
        bool next = false;
        for (auto &f : fields) {
            if (i >= version.size() || f.empty())
                at.error("a package mapping needs a numeric version", "package");
            if (range && (f == "*" || f == "x" || f == "X"))
                next = true;
            else {
                if (next || f.size() > 9 || f.find_first_not_of("0123456789") != string::npos)
                    at.error("unsupported Xmake package version expression", "package");
                version[i++] = number(f, at, 0, 999999999);
            }
        }
        if (precision)
            *precision = i;
        return version;
    };
    if (request.empty() || request == "*")
        return true;
    auto have = parse_version(actual.substr(0, actual.find('#')), false);
    string pending;
    for (auto value : split(request, ' ')) {
        string op = std::move(pending);
        pending.clear();
        if (op.empty())
            for (string sign : {">=", "<=", "==", ">", "<", "=", "~", "^"})
                if (value.starts_with(sign)) {
                    op = sign;
                    value.erase(0, sign.size());
                    break;
                }
        if (value.empty()) {
            pending = op;
            continue;
        }
        size_t n = 0;
        auto need = parse_version(value, op.empty(), &n);
        if (op == "^" || op == "~") {
            if (have < need || have[0] != need[0])
                return false;
            if (n >= 2 && (op == "~" || !need[0]) && have[1] != need[1])
                return false;
            if (n == 3 && op == "^" && !need[0] && !need[1] && have[2] != need[2])
                return false;
        } else if (op.empty() && value.find_first_of("*xX") != string::npos) {
            if (!std::equal(need.begin(), need.begin() + n, have.begin()))
                return false;
        } else if (!(op == ">="   ? have >= need
                     : op == "<=" ? have <= need
                     : op == ">"  ? have > need
                     : op == "<"  ? have < need
                                  : have == need))
            return false;
    }
    if (!pending.empty())
        at.error("missing package version after comparison", "package");
    return true;
}
bool config_matches(const string &s, const string &pattern, const Location &at) {
    if (s == pattern)
        return true;
    if (pattern.find_first_of("()[]%+?*^$") == string::npos)
        return false;
    auto star = pattern.find(".*");
    if (star != string::npos) {
        auto head = pattern.substr(0, star), tail = pattern.substr(star + 2);
        if ((head + tail).find_first_of("()[]%+?*^$") == string::npos)
            return s.size() >= head.size() + tail.size() && s.starts_with(head) &&
                   s.ends_with(tail);
    }
    at.error("use exact Xmake configuration values or a single .* wildcard", "condition");
}
} // namespace
bool identifier(const string &s) {
    return !s.empty() && s.size() <= 256 &&
           s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") ==
               string::npos &&
           (s.front() < '0' || s.front() > '9');
}
Strings list(const Json &v, const Location &at) {
    if (v.is_string())
        return {v.get<string>()};
    if (!v.is_array())
        at.error("expected an Xmake string or array", "value");
    Strings result;
    for (auto &item : v) {
        if (!item.is_string())
            at.error("expected strings in the Xmake array", "value");
        result.push_back(item.get<string>());
    }
    return result;
}
void fields(const Json &attrs, const std::set<string> &allowed, const Location &at) {
    if (!attrs.is_object())
        at.error("expected an Xmake settings table", "value");
    for (auto &[key, _] : attrs.items())
        if (!allowed.contains(key))
            at.error("unsupported Xmake setting " + key, "option");
}
bool flag(const Json &attrs, const string &key, const Location &at, bool fallback) {
    if (!attrs.contains(key))
        return fallback;
    auto &v = attrs.at(key);
    if (!v.is_boolean())
        at.error("expected boolean for " + key, "value");
    return v.get<bool>();
}
string scalar(const Json &attrs, const string &key, const Location &at, const string &fallback) {
    if (!attrs.contains(key))
        return fallback;
    auto &v = attrs.at(key);
    if (!v.is_string())
        at.error("expected string for " + key, "value");
    return v.get<string>();
}
Json Project::data(const Value &v, const Location &at, unsigned depth) {
    if (depth > 20)
        at.error("recursive or deeply nested Xmake settings table", "limit");
    charge(at, sizeof(Value) + v.text.size());
    switch (v.kind) {
    case Value::literal:
        return expand(v.text, at);
    case Value::number:
        if (std::trunc(v.numeric) == v.numeric)
            return static_cast<long long>(v.numeric);
        return v.numeric;
    case Value::boolean:
        return v.truth();
    case Value::table: {
        auto &t = *v.items;
        if (!t.sequence.empty() && !t.fields.empty())
            at.error("separate named settings from positional arguments", "value");
        auto result = t.sequence.empty() ? Json::object() : Json::array();
        for (auto &entry : t.sequence)
            result.push_back(data(entry, at, depth + 1));
        for (auto &[k, entry] : t.fields) {
            if (!valid_name(k))
                at.error("invalid Xmake attribute name", "value");
            result[k] = data(entry, at, depth + 1);
        }
        return result;
    }
    default:
        at.error("dynamic Lua values cannot be stored in a build description", "command");
    }
}
Project::Project(Context &c, string selected)
    : Evaluator(c), profile(std::move(selected)), mode(lower(profile)), dir(c.root) {
#ifdef _WIN32
    plat = "windows";
    arch = "x64";
#else
    plat = "linux";
    arch = "x86_64";
#endif
    host_name = plat;
    config["plat"] = Value(plat);
    config["mode"] = Value(mode);
    config["arch"] = Value(arch);
    config["buildir"] = Value(u8(ctx.root / "cx-generated"));
    for (auto &[key, v] : c.overrides) {
        if (config.contains(key))
            Location{c.entry}.error("choose a mode with --config and use the host target",
                                    "config");
        config[key] = option_value(v);
    }
    config.try_emplace("kind", Value(string("static")));
}
void Project::requirement(const Declaration &d) {
    fields(d.attrs, {"optional", "alias", "system"}, d.at);
    auto alias = scalar(d.attrs, "alias", d.at);
    if (!alias.empty() && d.args.size() != 1)
        d.at.error("add_requires alias needs exactly one package", "package");
    for (const auto &arg : d.args) {
        auto words = split(trim(arg), ' ');
        if (words.empty() || !valid_name(words.front()))
            d.at.error("supply a named package and a registry mapping", "package");
        auto key = alias.empty() ? words[0] : alias;
        if (!valid_name(key) || packages.contains(key))
            d.at.error("invalid or duplicate Xmake package alias", "package");
        auto version = trim(trim(arg).substr(words.front().size()));
        packages.emplace(key,
                         Requirement{words[0], version, flag(d.attrs, "optional", d.at), d.at});
        if (flag(d.attrs, "system", d.at))
            d.at.error("a system-only package needs a manual SDK contract", "package");
    }
}
bool Project::has_package(const string &key, const Location &at) const {
    if (!packages.contains(key))
        at.error("missing add_requires for " + key, "package");
    auto &r = packages.at(key);
    if (!ctx.import_keys.contains(key)) {
        if (r.optional)
            return false;
        at.error("map " + key + " in [imports] with a fixed registry coordinate", "package");
    }
    const auto &mapping = ctx.imports.at(ctx.import_keys.at(key));
    if (mapping.value("package", r.name) != r.name)
        r.at.error("Xmake package name differs from the import rule", "package");
    auto version = coordinate(mapping.at("dependency").get<string>()).version;
    if (!compare_version(version, r.version, r.at))
        r.at.error("mapped version does not satisfy add_requires for " + r.name, "package");
    return true;
}

Value Project::builtin(const string &name, const Values &args, const Location &at) {
    auto require = [&](size_t min, size_t max) { arity(name, args, min, max, at); };
    auto arg = [&](size_t i) { return expand(args.at(i).str(at), at); };
    auto many = [&]() {
        Strings result;
        for (const auto &a : args)
            extend(result, list(data(a, at), at));
        return result;
    };
    if (name == "print" || name == "cprint" || name == "wprint") {
        ctx.note("Xmake diagnostic output was suppressed during source translation.");
        return {};
    }
    if (name == "task") {
        require(1, 1);
        auto id = arg(0);
        if (!valid_name(id) || tasks.size() >= 1000 || tasks.contains(id) || targets.contains(id))
            at.error("invalid, duplicate or ambiguous Xmake task " + id, "task");
        task = &tasks.emplace(id, RunTask{at, {}}).first->second;
        current = nullptr;
        in_option = false;
        return {};
    }
    if (name == "task_end") {
        require(0, 0);
        if (!task)
            at.error("mismatched task_end()", "scope");
        task = nullptr;
        return {};
    }
    if (task && name != "target" && name != "option") {
        require(1, 1);
        if (name == "on_run")
            read_runs(*task, args[0], at);
        else if (name == "set_menu") {
            const auto &menu = args[0].as_table(at);
            if (!menu.sequence.empty())
                at.error("expected named Xmake task metadata", "task");
            for (const auto &[key, value] : menu.fields) {
                if (key == "options") {
                    auto &options = value.as_table(at);
                    if (!options.fields.empty() || !options.sequence.empty())
                        at.error("task command-line options require manual migration", "task");
                } else if ((key != "description" && key != "usage") || value.kind != Value::literal)
                    at.error("unsupported Xmake task metadata " + key, "task");
            }
        } else
            at.error("dynamic Xmake task behavior requires manual translation", "task");
        return {};
    }
    if (name == "target" || name == "option") {
        task = nullptr;
        require(1, 2);
        auto id = arg(0);
        if (!valid_name(id))
            at.error("invalid Xmake " + name + " name", "target");
        bool option = name == "option";
        if (!option && tasks.contains(id))
            at.error("a target and run task share the name " + id, "task");
        auto &records = option ? options : targets;
        if (records.size() >= 10000)
            at.error("Xmake declaration limit exceeded", "limit");
        if (records.contains(id))
            at.error("duplicate Xmake " + name + " " + id, "duplicate");
        auto previous = current;
        bool was_option = in_option;
        in_option = option;
        current = &records.emplace(id, Scope{id, at, {}}).first->second;
        if (!option) {
            charge(at, defaults.size() * sizeof(Declarations::value_type));
            current->rules = defaults;
            target_order.push_back(id);
        }
        if (args.size() == 2) {
            if (args[1].kind == Value::function)
                invoke(args[1], {}, at);
            else {
                auto &t = args[1].as_table(at);
                if (!t.sequence.empty())
                    at.error("inline Xmake scopes need named fields", "value");
                for (auto &[k, v] : t.fields) {
                    static const std::set<string> setters = {
                        "kind",     "languages", "warnings",    "symbols",  "optimize",
                        "default",  "enabled",   "description", "showmenu", "values",
                        "basename", "filename",  "configdir"};
                    auto cmd = (setters.contains(k) ? "set_" : "add_") + k;
                    declare(cmd, {v}, at);
                }
            }
            current = previous;
            in_option = was_option;
        }
        return {};
    }
    if (name == "target_end" || name == "option_end") {
        require(0, 0);
        if (!current || in_option != (name == "option_end"))
            at.error("mismatched " + name + "()", "scope");
        current = nullptr;
        in_option = false;
        return {};
    }
    if (name == "is_cross") {
        require(0, 0);
        return Value(false);
    }
    if (name == "is_mode" || name == "is_arch" || name == "is_plat" || name == "is_host" ||
        name == "is_os" || name == "is_kind" || name == "is_config" || name == "is_tool") {
        bool keyed = name == "is_config" || name == "is_tool";
        require(keyed ? 2 : 1, 1000);
        auto key = keyed ? arg(0) : name.substr(3);
        string expected;
        if (name == "is_tool") {
            if (key == "cc")
                expected = "gcc";
            else if (key == "cxx" || key == "ld" || key == "sh")
                expected = "g++";
            else if (key == "ar")
                expected = "ar";
            else
                at.error("unsupported Xmake tool query", "condition");
        } else if (name == "is_host" || name == "is_os")
            expected = host_name;
        else if (!config.contains(key))
            return Value(false);
        else
            expected = config.at(key).str(at);
        for (size_t i = keyed ? 1 : 0; i < args.size(); ++i)
            if (config_matches(expected, arg(i), at))
                return Value(true);
        return Value(false);
    }
    if (name == "get_config") {
        require(1, 1);
        auto key = arg(0);
        return config.contains(key) ? config.at(key) : Value{};
    }
    if (name == "has_config" || name == "has_package") {
        require(1, 1000);
        for (auto &key : many())
            if (name == "has_package" ? has_package(key, at)
                                      : (config.contains(key) && config.at(key).truth()))
                return Value(true);
        return Value(false);
    }
    if (name == "includes") {
        require(1, 1000);
        for (auto &spec : many()) {
            auto files = paths(dir, spec, at);
            if (spec.find_first_of("*?") != string::npos)
                std::erase_if(files, [](auto &name) { return path(name).extension() != ".lua"; });
            auto dirs = paths(dir, spec, at, true);
            for (auto &sub : dirs) {
                auto entry = ctx.root / path(sub) / "xmake.lua";
                if (ctx.available(entry, at))
                    unique_add(files, u8(entry.lexically_relative(ctx.root)));
            }
            if (files.empty())
                at.error("no Xmake project matched includes(" + spec + ")", "include");
            std::sort(files.begin(), files.end());
            for (auto &file : files) {
                auto p = ctx.root / path(file);
                if (p.extension() != ".lua")
                    at.error("includes() expects a .lua file or project directory", "include");
                include(p, at);
            }
        }
        return {};
    }
    if (name == "os.scriptdir" || name == "os.projectdir" || name == "os.host" ||
        name == "os.arch") {
        require(0, 0);
        if (name == "os.host" || name == "os.arch")
            return Value(name == "os.host" ? host_name : arch);
        return Value(u8(name == "os.scriptdir" ? dir : ctx.root));
    }
    if (name == "os.files" || name == "os.dirs") {
        require(1, 1);
        auto query = arg(0);
        auto found = paths(dir, query, at, name == "os.dirs");
        for (auto &item : found) {
            auto file = ctx.root / path(item);
            item = u8(path(query).is_absolute() ? file : file.lexically_relative(dir));
        }
        return sequence(found, at);
    }
    if (name == "os.isfile" || name == "os.isdir" || name == "os.exists") {
        require(1, 1);
        auto p = dir / path(arg(0));
        return Value((name != "os.isdir" && ctx.available(p, at)) ||
                     (name != "os.isfile" && ctx.available(p, at, true)));
    }
    if (name == "os.getenv" || name == "os.setenv")
        at.error("Xmake environment access is disabled. Supply -D and get_config().",
                 "environment");
    if (name == "path.join") {
        require(1, 1000);
        Path p;
        for (const auto &s : many())
            p /= path(s);
        return Value(u8(p.lexically_normal()));
    }
    if (name == "path.basename" || name == "path.filename" || name == "path.extension" ||
        name == "path.directory" || name == "path.absolute" || name == "path.relative") {
        require(1, name == "path.absolute" || name == "path.relative" ? 2 : 1);
        auto p = path(arg(0));
        if (name == "path.basename")
            return Value(u8(p.stem()));
        if (name == "path.filename")
            return Value(u8(p.filename()));
        if (name == "path.extension")
            return Value(u8(p.extension()));
        if (name == "path.directory")
            return Value(p.has_parent_path() ? u8(p.parent_path()) : string("."));
        auto base = args.size() == 2 ? (dir / path(arg(1))).lexically_normal() : dir;
        auto abs = ((name == "path.absolute" ? base : dir) / p).lexically_normal();
        if (!inside(ctx.root, base) || !inside(ctx.root, abs))
            at.error("Xmake path escapes the project", "path");
        return Value(u8(name == "path.absolute" ? abs : abs.lexically_relative(base)));
    }
    if (name == "set_project") {
        require(1, 1);
        auto id = arg(0);
        if (!valid_name(id))
            at.error("invalid Xmake project name", "value");
        if (!ctx.project.empty() && ctx.project != id)
            at.error("conflicting Xmake project names", "matrix");
        ctx.project = id;
        return {};
    }
    if (name == "set_version") {
        require(1, 1);
        auto parts = split(arg(0), '.', true);
        if (parts.empty() || parts.size() > 3)
            at.error("expected a numeric project version", "value");
        for (auto &v : parts)
            (void)number(v, at, 0, 999999999);
        parts.resize(3, "0");
        auto version = join(parts, ".");
        if (!ctx.version.empty() && ctx.version != version)
            at.error("multiple project versions require explicit package boundaries", "matrix");
        ctx.version = version;
        return {};
    }
    declare(name, args, at);
    return {};
}

void Project::declare(const string &name, const Values &args, const Location &at) {
    static const std::set<string> metadata = {
        "set_description", "set_showmenu",   "set_category",    "set_license",     "set_homepage",
        "set_group",       "set_xmakever",   "set_defaultmode", "set_targetdir",   "set_objectdir",
        "set_dependir",    "set_installdir", "add_headerfiles", "add_installfiles"};
    static const std::set<string> one = {"set_kind",       "set_default",   "set_enabled",
                                         "set_filename",   "set_basename",  "set_prefixname",
                                         "set_suffixname", "set_extension", "set_configdir",
                                         "set_optimize",   "set_strip",     "set_exceptions"};
    static const std::set<string> many = {
        "set_languages",      "set_warnings",     "set_symbols",      "set_values",
        "set_allowedmodes",   "set_allowedplats", "set_allowedarchs", "add_rules",
        "add_files",          "set_files",        "remove_files",     "add_deps",
        "add_options",        "add_requires",     "add_packages",     "add_tests",
        "add_configfiles",    "set_configvar",    "add_defines",      "add_includedirs",
        "add_sysincludedirs", "add_cflags",       "add_cxxflags",     "add_cxflags",
        "add_ldflags",        "add_shflags",      "add_links",        "add_syslinks",
        "add_linkdirs",       "set_policy"};
    if (!metadata.contains(name) && !one.contains(name) && !many.contains(name))
        at.error("cannot statically translate " + name + "(). No Lua callback or process ran.",
                 "command");
    arity(name, args, 1, 100000, at);
    if (metadata.contains(name)) {
        if (name == "add_headerfiles" || name == "add_installfiles" || name == "set_installdir")
            ctx.note("Xmake install paths and header export filters need a packaging review.");
        else if (name == "set_targetdir" || name == "set_objectdir" || name == "set_dependir")
            ctx.note("CX chooses its own build directories. Product filenames are preserved.");
        else if (name == "set_xmakever")
            ctx.note("set_xmakever() is metadata. No installed Xmake version is queried.");
        for (auto &v : args)
            (void)data(v, at);
        return;
    }
    if (in_option && name == "set_default") {
        arity(name, args, 1, 1, at);
        auto v = args.front();
        if (v.kind != Value::boolean && v.kind != Value::literal && v.kind != Value::number)
            at.error("an option default must be a scalar", "value");
        auto &id = current->name;
        if (!ctx.overrides.contains(id))
            config[id] = v;
        else if (v.kind == Value::literal)
            config[id] = Value(ctx.overrides.at(id));
        else if (v.kind == Value::boolean && config.at(id).kind != Value::boolean) {
            auto override = ctx.overrides.at(id);
            if (override != "0" && override != "1")
                at.error("expected a boolean -D value for " + id, "config");
            config[id] = Value(override == "1");
        } else if (v.kind == Value::number)
            config[id] =
                Value(static_cast<double>(number(ctx.overrides.at(id), at, -999999999, 999999999)));
        return;
    }
    Declaration d{name, {}, Json::object(), at, dir};
    size_t end = args.size();
    if (end > 1 && args.back().kind == Value::table && args.back().items->sequence.empty()) {
        d.attrs = data(args.back(), at);
        --end;
    }
    if (name == "set_configvar") {
        fields(d.attrs, {"quote", "escape"}, at);
        if (end != 2 || args[0].kind != Value::literal || !identifier(args[0].text))
            at.error("set_configvar expects a name and a scalar", "syntax");
        d.args.push_back(args[0].text);
        d.attrs["value"] = data(args[1], at);
        if (credential(args[0].text + "=" + d.attrs.at("value").dump()))
            at.error("sensitive configuration variable requires a local override", "private");
    } else {
        for (size_t i = 0; i < end; ++i)
            if (args[i].kind == Value::table) {
                if (!args[i].items->fields.empty())
                    at.error("use an array of Xmake settings", "value");
                for (auto &v : args[i].items->sequence)
                    d.args.push_back(expand(v.str(at), at));
            } else
                d.args.push_back(expand(args[i].str(at), at));
        if (d.args.empty()) {
            if (name.starts_with("add_") || name.starts_with("remove_"))
                return;
            at.error("no values for " + name + "()", "syntax");
        }
    }
    if (one.contains(name) && d.args.size() != 1)
        at.error("expected one value for " + name + "()", "syntax");
    if (name == "add_requires") {
        requirement(d);
        return;
    }
    if (name == "set_values") {
        if (!in_option)
            at.error("set_values outside an option", "scope");
        if (config.contains(current->name)) {
            auto value = config.at(current->name).str(at);
            if (std::find(d.args.begin(), d.args.end(), value) == d.args.end())
                at.error("configuration is not in set_values for " + current->name, "config");
        }
        return;
    }
    if (name == "set_allowedmodes" || name == "set_allowedplats" || name == "set_allowedarchs") {
        auto &want = name == "set_allowedmodes" ? mode : name == "set_allowedplats" ? plat : arch;
        if (std::find(d.args.begin(), d.args.end(), want) == d.args.end())
            at.error("project excludes " + want + ". Select a supported configuration.", "config");
        return;
    }
    if (name == "add_files" || name == "set_files")
        fields(d.attrs,
               {"defines", "cflags", "cxflags", "cxxflags", "includedirs", "sysincludedirs",
                "sourcekind", "languages", "force"},
               at);
    else if (name == "add_tests")
        fields(d.attrs, {"runargs", "run_timeout"}, at);
    else if (name == "add_linkdirs") {
        fields(d.attrs, {}, at);
        for (const auto &value : d.args)
            if (value != u8(ctx.root / "cx-generated"))
                at.error("only the build directory of a declared library is relocatable", "link");
    } else if (name == "add_deps")
        fields(d.attrs, {"inherit"}, at);
    else if (name == "add_configfiles")
        fields(d.attrs, {"filename", "prefixdir", "variables", "onlycopy", "pattern"}, at);
    else if (name == "set_configvar") {
    } else if (name == "add_rules") {
        fields(d.attrs, {}, at);
        for (auto &rule : d.args)
            if (rule != "mode.debug" && rule != "mode.release" && rule != "mode.releasedbg" &&
                rule != "mode.minsizerel")
                at.error("custom Xmake rules require manual translation: " + rule, "rule");
    } else if (name == "set_policy") {
        fields(d.attrs, {}, at);
        if (d.args.size() != 2 || d.args[0] != "build.release.strip")
            at.error("unsupported Xmake policy", "policy");
    } else if (name.starts_with("add_")) {
        fields(d.attrs, {"public", "private", "interface", "force"}, at);
        int n = 0;
        for (string key : {"public", "private", "interface"})
            n += flag(d.attrs, key, at);
        if (n > 1)
            at.error("conflicting Xmake visibility settings", "option");
        if (d.attrs.contains("force"))
            (void)flag(d.attrs, "force", at);
    } else
        fields(d.attrs, {}, at);
    if (name == "set_enabled" || name == "set_default" || name == "set_policy")
        if (args.back().kind != Value::boolean)
            at.error(name + "() expects a boolean", "value");
    auto &rules = current ? current->rules : defaults;
    charge(at, sizeof(Declaration) + d.args.size() * sizeof(string));
    rules.push_back(std::make_shared<const Declaration>(std::move(d)));
}

Graph Project::run() {
    include(ctx.root / path(ctx.entry), Location{ctx.entry});
    for (const auto &[id, task] : tasks) {
        if (task.commands.empty())
            task.at.error("Xmake run task " + id + " has no literal commands", "task");
        ctx.note("Select --target " + id +
                 " to translate its literal run commands into individual tests. "
                 "No task or Lua module ran.");
    }
    return lower_graph();
}
} // namespace cx::migration::xmake

namespace cx::migration {
std::vector<Graph> parse_xmake(Context &ctx) {
    Strings profiles = {"Debug", "Release"};
    if (!ctx.opts.profile.empty()) {
        profiles.clear();
        for (string p : {"Debug", "Release", "ReleaseDbg", "MinSizeRel"})
            if (lower(p) == lower(ctx.opts.profile))
                profiles.push_back(p);
        if (profiles.empty())
            Location{ctx.entry}.error("unsupported Xmake mode " + ctx.opts.profile, "config");
    }
    ctx.note("Static xmake.lua description for the host with GNU-compatible CXC flags. "
             "No Xmake, Lua engine, external script or package installer was invoked.");
    return evaluate_profiles(
        ctx, profiles, [&](const string &profile) { return xmake::Project(ctx, profile).run(); });
}
} // namespace cx::migration
