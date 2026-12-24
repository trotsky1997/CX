// SPDX-License-Identifier: Apache-2.0
#include "xmake_frontend.hpp"
#include "xmake_config_pattern.hpp"

namespace cx::migration {
namespace {
// One star stays inside a path component. Two stars can cross directories.
// Match with bounded dynamic programming, never a user-controlled regex.
bool matches(std::string_view pattern, std::string_view file, size_t &work, const Location &at) {
    work += (pattern.size() + 1) * (file.size() + 1);
    if (work > 64000000)
        at.error("Xmake file matching exceeds work limit", "limit");
    std::vector<unsigned char> prev(file.size() + 1), next(prev);
    prev[0] = 1;
    for (size_t i = 0; i < pattern.size(); ++i) {
        auto c = pattern[i];
        bool many = c == '*' && i + 1 < pattern.size() && pattern[i + 1] == '*';
        if (many)
            ++i;
        next[0] = c == '*' && prev[0];
        for (size_t j = 1; j <= file.size(); ++j) {
            if (c == '*')
                next[j] = prev[j] || ((many || file[j - 1] != '/') && next[j - 1]);
            else
                next[j] = prev[j - 1] && (c == file[j - 1] || (c == '?' && file[j - 1] != '/'));
        }
        if (many && i + 1 < pattern.size() && pattern[i + 1] == '/') {
            // **/ may absorb an empty sequence of complete path components.
            ++i;
            for (size_t j = 1; j <= file.size(); ++j)
                next[j] = prev[j] || (file[j - 1] == '/' && next[j]);
        }
        prev.swap(next);
    }
    return prev.back() != 0;
}
} // namespace

Strings xmake_glob(const Path &root, const string &pattern, bool directories, const Location &at) {
    auto specs = split(pattern, '|', true);
    if (specs.size() > 128 || pattern.size() > 4096 ||
        pattern.find_first_of("[]\\:\n\r") != string::npos)
        at.error("invalid or oversized Xmake file pattern", "path");
    for (const auto &spec : specs) {
        auto p = path(spec);
        if (spec.empty() || p.has_root_path())
            at.error("a file pattern must be relative to its source root", "path");
        for (const auto &part : p)
            if (part == "..")
                at.error("Xmake wildcard escapes its source root", "path");
    }
    const auto &main = specs.front();
    size_t slash = main.rfind('/', main.find_first_of("*?"));
    string base = slash == string::npos ? "" : main.substr(0, slash + 1);
    bool recursive = main.find('/', base.size()) != string::npos || main.contains("**");
    auto candidates = glob(root, base + "*", recursive, directories, at);
    size_t work = 0;
    std::erase_if(candidates, [&](const auto &name) {
        if (!matches(main, name, work, at) || (directories && !fs::is_directory(root / path(name))))
            return true;
        auto tail = std::string_view(name).substr(base.size());
        for (size_t i = 1; i < specs.size(); ++i)
            if (matches(specs[i], tail, work, at))
                return true;
        return false;
    });
    return candidates;
}
} // namespace cx::migration

namespace cx::migration::xmake {
Path Project::mapped(const Path &file) const {
    auto p = file.lexically_normal();
    if (!p.has_filename() && p != p.root_path())
        p = p.parent_path();
    for (auto &[authored, translated] : generated_dirs) {
        auto rel = p.lexically_relative(authored);
        if (!rel.empty() && *rel.begin() != ".." && !rel.has_root_path())
            return rel == "." ? translated : translated / rel;
    }
    return p;
}
Strings Project::paths(const Path &base, const string &input, const Location &at, bool directory) {
    if (input.empty() || input.find_first_of("\n\r") != string::npos)
        at.error("expected an Xmake path", "path");
    auto split_at = input.find('|');
    auto p = mapped(base / path(input.substr(0, split_at)));
    if (input.find_first_of("*?|") == string::npos) {
        if (ctx.available(p, at, directory))
            return {u8(p.lexically_relative(ctx.root))};
        return {};
    }
    auto pattern = u8(p.lexically_relative(ctx.root));
    if (split_at != string::npos)
        pattern += input.substr(split_at);
    for (const auto &row : ctx.globs)
        if (row.at("pattern") == pattern && row.at("directories") == directory) {
            ctx.tick(at, row.at("matches").size());
            return row.at("matches").get<Strings>();
        }
    if (ctx.globs.size() >= 1024)
        at.error("Xmake wildcard count exceeded", "limit");
    auto names = xmake_glob(ctx.root, pattern, directory, at);
    ctx.tick(at, 100 + names.size());
    for (const auto &s : names)
        charge(at, s.size() + sizeof(string));
    ctx.globs.push_back({{"origin", at.data()},
                         {"pattern", pattern},
                         {"recursive", pattern.contains("**")},
                         {"directories", directory},
                         {"matches", names}});
    return names;
}
string Project::expand(const string &s, const Location &at) {
    string result;
    for (size_t i = 0; i < s.size();) {
        auto begin = s.find("$(", i);
        if (begin == string::npos) {
            result.append(s, i);
            break;
        }
        result.append(s, i, begin - i);
        auto end = s.find(')', begin + 2);
        if (end == string::npos)
            at.error("unterminated Xmake variable", "syntax");
        auto key = s.substr(begin + 2, end - begin - 2);
        string value;
        if (key == "projectdir")
            value = u8(ctx.root);
        else if (key == "scriptdir")
            value = u8(dir);
        else if (key == "builddir")
            value = u8(ctx.root / "cx-generated");
        else if (key == "targetname" && current && !in_option)
            value = current->name;
        else if (key == "host" || key == "os")
            value = host_name;
        else if (key == "plat" || key == "arch" || key == "mode" || key == "kind")
            value = config.at(key).str(at);
        else if (key.starts_with("env ") || key.starts_with("shell "))
            at.error("environment or shell substitutions are disabled", "environment");
        else
            at.error("unsupported Xmake variable substitution", "value");
        charge(at, value.size());
        result += value;
        i = end + 1;
    }
    charge(at, result.size());
    return result;
}
void Project::include(const Path &input, const Location &at) {
    auto file = input.lexically_normal();
    if (!active.insert(file).second)
        at.error("recursive Xmake includes()", "cycle");
    if (active.size() > 64 || programs.size() >= 1000)
        at.error("Xmake includes() limit exceeded", "limit");
    if (!programs.contains(file)) {
        auto source = ctx.load(file, at);
        programs.emplace(file, parse(ctx.name(file), source, ctx));
    }
    auto parent = dir;
    auto previous = current;
    auto previous_task = task;
    task = nullptr;
    bool option = in_option;
    auto boundary = defaults.size();
    dir = file.parent_path();
    current = nullptr;
    in_option = false;
    execute(programs.at(file));
    defaults.resize(boundary);
    dir = parent;
    current = previous;
    task = previous_task;
    in_option = option;
    active.erase(file);
}

namespace {
string text_value(const Json &v, const Location &at) {
    if (v.is_string())
        return v.get<string>();
    if (v.is_number_integer() || v.is_boolean())
        return v.dump();
    at.error("Xmake config value requires a boolean, integer or string", "value");
}
string substitute(const string &body, const Json &vars, const Json &extra, bool alternate,
                  const Location &at) {
    auto replace = [&](const string &key) -> string {
        auto parts = split(trim(key), ' ');
        if (parts.empty())
            at.error("empty Xmake template placeholder", "syntax");
        const auto &name = parts.at(parts.size() == 1 ? 0 : 1);
        if (!identifier(name) || name.starts_with("GIT_"))
            at.error("unknown or non-reproducible Xmake template variable", "value");
        if (parts.size() == 2 && parts[0] == "define") {
            if (!vars.contains(name))
                return "/* #undef " + name + " */";
            const auto &v = vars.at(name);
            if (v.is_boolean())
                return v.get<bool>() ? "#define " + name + " 1" : "/* #define " + name + " 0 */";
            auto value = text_value(v, at);
            auto props = extra.value(name, Json::object());
            if (v.is_string() && flag(props, "quote", at, true)) {
                if (flag(props, "escape", at)) {
                    string escaped;
                    for (char c : value) {
                        if (c == '\\')
                            escaped += c;
                        escaped += c;
                    }
                    value = std::move(escaped);
                }
                value = "\"" + value + "\"";
            }
            return "#define " + name + " " + value;
        }
        if (parts.size() == 3 && parts[0] == "default")
            return vars.contains(name) ? text_value(vars.at(name), at) : parts[2];
        if (parts.size() != 1 || !vars.contains(name))
            at.error("unsupported or undefined Xmake template variable " + name, "value");
        return text_value(vars.at(name), at);
    };
    auto open = alternate ? "@"
                          : "$"
                            "{";
    char close = alternate ? '@' : '}';
    string result;
    for (size_t cursor = 0; cursor < body.size();) {
        auto begin = body.find(open, cursor);
        if (begin == string::npos) {
            result.append(body, cursor);
            break;
        }
        result.append(body, cursor, begin - cursor);
        begin += alternate ? 1 : 2;
        auto end = body.find(close, begin);
        if (end == string::npos)
            at.error("unterminated Xmake template variable", "syntax");
        result += replace(body.substr(begin, end - begin));
        if (result.size() > 4 * 1024 * 1024)
            at.error("configured Xmake text exceeds size limit", "limit");
        cursor = end + 1;
    }
    return result;
}
} // namespace
void Project::configure(const string &id, const Declarations &rules) {
    auto binary = ctx.root / "cx-generated";
    auto out_dir = binary;
    Json vars = Json::object(), extra = Json::object();
    for (auto &[key, value] : Variables{{"mode", mode},
                                        {"plat", plat},
                                        {"arch", arch},
                                        {"host", host_name},
                                        {"os", host_name}}) {
        vars[key] = value;
        vars[upper(key)] = upper(value);
    }
    vars["debug"] = vars["DEBUG"] = mode == "debug" ? 1 : 0;
    if (!ctx.version.empty()) {
        vars["VERSION"] = ctx.version;
        auto parts = split(ctx.version, '.');
        size_t index = 0;
        for (string field : {"VERSION_MAJOR", "VERSION_MINOR", "VERSION_ALTER"})
            vars[field] = number(parts.at(index++), targets.at(id).at, 0, 999999999);
    }
    for (auto &ptr : rules) {
        auto &d = *ptr;
        if (d.name == "set_configdir") {
            auto dir = (d.dir / path(d.args.front())).lexically_normal();
            if (!dir.has_filename())
                dir = dir.parent_path();
            if (dir == ctx.root || !inside(ctx.root, dir) || fs::weakly_canonical(dir) != dir)
                d.at.error("configdir must be a directory in the project", "path");
            if (inside(binary, dir))
                out_dir = dir;
            else {
                if (fs::exists(dir))
                    d.at.error("configdir overlays an existing source directory", "path");
                out_dir = binary / dir.lexically_relative(ctx.root);
                generated_dirs[dir] = out_dir;
            }
        } else if (d.name == "set_configvar") {
            const auto &key = d.args.front();
            vars[key] = d.attrs.at("value");
            extra[key] = d.attrs;
        }
    }
    for (auto &ptr : rules) {
        const auto &d = *ptr;
        if (d.name != "add_configfiles")
            continue;
        auto pattern = scalar(d.attrs, "pattern", d.at);
        auto tmpl = parse_config_pattern(pattern, d.at);
        auto values = vars;
        if (d.attrs.contains("variables")) {
            auto &v = d.attrs.at("variables");
            if (!v.is_object())
                d.at.error("expected named configuration variables", "value");
            for (auto &[key, value] : v.items())
                if (!identifier(key) || credential(key + "=" + value.dump()))
                    d.at.error("invalid or sensitive Xmake configuration variable", "private");
            values.update(v);
        }
        for (const auto &arg : d.args) {
            auto candidates = paths(d.dir, arg, d.at);
            if (candidates.empty())
                d.at.error("missing Xmake configuration template", "missing");
            for (auto &file : candidates) {
                auto source = ctx.root / path(file);
                auto dest = source.filename();
                if (dest.extension() == ".in")
                    dest = dest.stem();
                if (d.attrs.contains("filename"))
                    dest = path(scalar(d.attrs, "filename", d.at));
                auto prefix = path(scalar(d.attrs, "prefixdir", d.at));
                if (prefix.has_root_path() || !dest.has_filename() || dest != dest.filename())
                    d.at.error("invalid Xmake configuration output name", "path");
                auto out = (out_dir / prefix / dest).lexically_normal();
                if (!inside(binary, out) || fs::weakly_canonical(out) != out)
                    d.at.error("Xmake configuration output escapes the build directory", "path");
                auto body = ctx.load(source, d.at);
                if (!flag(d.attrs, "onlycopy", d.at))
                    body = apply_config_pattern(
                        body, tmpl, values,
                        [&](const string &text, bool at_mode) {
                            return substitute(text, values, extra, at_mode, d.at);
                        });
                if (body.contains(u8(ctx.root)))
                    d.at.error("generated Xmake input contains an absolute path", "path");
                auto rel = u8(out.lexically_relative(ctx.root));
                if (ctx.generated.contains(rel) && ctx.generated.at(rel) != body)
                    d.at.error("multiple producers for configured input " + rel, "duplicate");
                if (!ctx.generated.contains(rel))
                    ctx.emit(rel, body, d.at);
            }
        }
    }
}
} // namespace cx::migration::xmake
