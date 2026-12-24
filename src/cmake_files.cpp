// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
namespace cx::migration {
namespace {
bool wildcard(std::string_view rule, std::string_view name, const Location &at) {
    size_t i = 0, j = 0, star = string::npos, retry = 0;
    while (j < name.size()) {
        if (i < rule.size() && rule[i] == '*') {
            star = i++;
            retry = j;
            continue;
        }
        if (i < rule.size() && rule[i] == '[')
            at.error("bracket globs need an explicit source list");
        if (i < rule.size() && (rule[i] == '?' || rule[i] == name[j])) {
            ++i;
            ++j;
            continue;
        }
        if (star == string::npos)
            return false;
        i = star + 1;
        j = ++retry;
    }
    while (i < rule.size() && rule[i] == '*')
        ++i;
    return i == rule.size();
}
} // namespace
Strings glob(const Path &root, const string &pattern, bool recurse, bool directories,
             const Location &at) {
    auto p = path(pattern);
    if (pattern.empty() || p.has_root_path() || pattern.contains('\\') || pattern.contains(':') ||
        pattern.find_first_of("\r\n") != string::npos)
        at.error("glob must stay under the project root", "path");
    Strings parts;
    for (auto &part : p) {
        if (part == ".." || part.empty())
            at.error("unsafe glob path", "path");
        if (part != ".")
            parts.push_back(u8(part));
    }
    if (parts.empty() || parts.size() > 128)
        at.error("invalid glob depth", "limit");
    std::vector<std::pair<Path, size_t>> stack{{root, 0}};
    Strings result;
    size_t visits = 0;
    while (!stack.empty()) {
        auto [dir, index] = stack.back();
        stack.pop_back();
        if (!fs::is_directory(dir))
            continue;
        if (fs::is_symlink(dir) || !inside(root, dir))
            at.error("unsafe glob directory", "path");
        bool last = index + 1 == parts.size();
        if (!last && !parts[index].contains('*') && !parts[index].contains('?') &&
            !parts[index].contains('[')) {
            stack.emplace_back(dir / path(parts[index]), index + 1);
            continue;
        }
        for (auto &entry : fs::directory_iterator(dir)) {
            if (++visits > 200000)
                at.error("glob exceeds visit limit", "limit");
            if (entry.is_symlink())
                continue;
            bool folder = entry.is_directory();
            auto name = u8(entry.path().filename());
            if (folder && last && recurse) {
                if (name == ".cx" || name == ".git" || name == "cx-members" ||
                    name == "cx-generated")
                    continue;
                stack.emplace_back(entry.path(), index);
            }
            if (!wildcard(parts[index], name, at))
                continue;
            if (!last) {
                if (folder)
                    stack.emplace_back(entry.path(), index + 1);
                continue;
            }
            if (entry.is_regular_file() || (folder && directories))
                result.push_back(u8(entry.path().lexically_relative(root)));
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}
} // namespace cx::migration

namespace cx::migration::cmake {
namespace {
#ifdef _WIN32
constexpr bool host_crlf = true;
#else
constexpr bool host_crlf = false;
#endif
} // namespace
string Project::configured(Scope &scope, string body, const Location &at, bool at_only,
                           bool escape) {
    string output;
    for (size_t pos = 0; pos < body.size();) {
        auto end = body.find('\n', pos);
        auto line = body.substr(pos, end - pos);
        auto start = line.find_first_not_of(" \t");
        if (start != string::npos && line.compare(start, 1, "#") == 0) {
            auto d = line.find_first_not_of(" \t", start + 1);
            if (d != string::npos && line.compare(d, 11, "cmakedefine") == 0) {
                d += 11;
                bool binary = line.compare(d, 2, "01") == 0;
                if (binary)
                    d += 2;
                auto b = line.find_first_not_of(" \t", d);
                if (b == string::npos)
                    at.error("missing name in #cmakedefine", "syntax");
                size_t k = b;
                while (k < line.size() && ident(line[k]))
                    ++k;
                string key = line.substr(b, k - b);
                auto on = truth(scope.value(key));
                string prefix = line.substr(0, start);
                if (binary)
                    line = prefix + "#define " + key + (on ? " 1" : " 0");
                else if (on)
                    line = prefix + "#define " + line.substr(b);
                else
                    line = prefix + "/* #undef " + key + " */";
            }
        }
        for (size_t i = 0; i < line.size();) {
            bool dollar = !at_only && line.compare(i, 2, "${") == 0;
            if (line[i] == '@' || dollar) {
                auto b = i + (dollar ? 2 : 1), k = b;
                while (k < line.size() &&
                       (ident(line[k]) || line[k] == '-' || line[k] == '.' || line[k] == '/'))
                    ++k;
                if (k > b && k < line.size() && line[k] == (dollar ? '}' : '@')) {
                    auto key = line.substr(b, k - b);
                    auto value = scope.value(key);
                    if (credential(key + "=" + value))
                        at.error("sensitive configured value requires a local override", "private");
                    if (escape)
                        replace_all(value, "\"", "\\\"");
                    output += value;
                    i = k + 1;
                    if (output.size() > 4 * 1024 * 1024)
                        at.error("configured file exceeds limit", "limit");
                    continue;
                }
            }
            output += line[i++];
        }
        if (end == string::npos)
            break;
        output += '\n';
        pos = end + 1;
    }
    if (output.contains(u8(ctx.root)))
        at.error("configured output embeds an absolute project path", "path");
    return output;
}
bool Project::custom_command(Scope &sc, const string &cmd, const Strings &a, const Location &at) {
    const bool target = cmd == "add_custom_target";
    expect(a, target ? 1 : 2, at, cmd);
    CustomCommand definition;
    definition.at = at;
    definition.source = sc.dir;
    definition.binary = sc.binary;
    definition.directory = sc.binary;
    std::size_t position = 0;
    if (target) {
        definition.target = a[position++];
        definition.id = definition.target;
        if (definition.id.empty() || definition.id.find_first_of("/\\;\r\n") != string::npos ||
            models.contains(definition.id) || aliases.contains(definition.id) || custom.contains(definition.id))
            at.error("invalid or duplicate custom target " + definition.id, "target");
        if (position < a.size() && a[position] == "ALL") {
            definition.all = true;
            ++position;
        }
    } else if (a.front() != "OUTPUT")
        at.error("target PRE_BUILD/PRE_LINK/POST_BUILD custom commands require a link-stage action", "generator");

    static const std::set<string> keywords = {"OUTPUT", "COMMAND", "DEPENDS", "BYPRODUCTS",
        "WORKING_DIRECTORY", "COMMENT", "VERBATIM", "DEPFILE", "SOURCES", "ALL",
        "MAIN_DEPENDENCY", "APPEND", "TARGET", "PRE_BUILD", "PRE_LINK", "POST_BUILD",
        "IMPLICIT_DEPENDS", "COMMAND_EXPAND_LISTS", "USES_TERMINAL", "JOB_POOL",
        "JOB_SERVER_AWARE", "DEPENDS_EXPLICIT_ONLY", "CODEGEN"};
    string field;
    Strings outputs, byproducts, argv;
    auto flush = [&] {
        if (field == "COMMAND") {
            if (argv.empty()) at.error("COMMAND requires an executable", "generator");
            definition.commands.push_back(std::move(argv));
            argv.clear();
        }
    };
    bool seen_working = false, seen_depfile = false;
    for (; position < a.size(); ++position) {
        const auto &value = a[position];
        if (keywords.contains(value)) {
            flush();
            field = value;
            if (value == "VERBATIM") {
                definition.verbatim = true;
                field.clear();
            } else if (value == "WORKING_DIRECTORY" || value == "DEPFILE" || value == "COMMENT" ||
                       value == "MAIN_DEPENDENCY") {
                expect(a, position + 2, at, value);
                const auto &operand = a[++position];
                if (value == "WORKING_DIRECTORY") {
                    if (seen_working) at.error("repeated WORKING_DIRECTORY", "generator");
                    definition.directory = (sc.binary / path(expr(operand, at))).lexically_normal();
                    seen_working = true;
                } else if (value == "DEPFILE") {
                    if (seen_depfile) at.error("repeated DEPFILE", "generator");
                    definition.depfile = ctx.declare_output(sc.binary, expr(operand, at), at);
                    seen_depfile = true;
                } else if (value == "MAIN_DEPENDENCY")
                    definition.depends.push_back({operand, at, sc.dir});
                field.clear();
            } else if (value != "OUTPUT" && value != "BYPRODUCTS" && value != "COMMAND" &&
                       value != "DEPENDS" && value != "SOURCES")
                at.error("custom command option needs an explicit native action contract: " + value, "generator");
            continue;
        }
        if (field.empty() && target && definition.commands.empty()) field = "COMMAND";
        if (field == "COMMAND") argv.push_back(value);
        else if (field == "OUTPUT") outputs.push_back(expr(value, at));
        else if (field == "BYPRODUCTS") byproducts.push_back(expr(value, at));
        else if (field == "DEPENDS") definition.depends.push_back({value, at, sc.dir});
        else if (field == "SOURCES") {
            // IDE-only custom-target SOURCES do not add a compilation operation.
        } else at.error("unexpected custom command argument " + value, "generator");
    }
    flush();
    if (!definition.commands.empty() && !definition.verbatim)
        at.error("static argv migration requires VERBATIM on a custom command", "generator");
    if (!target && (outputs.empty() || definition.commands.empty()))
        at.error("OUTPUT custom commands require outputs and at least one COMMAND", "generator");
    if (!inside(ctx.root, definition.directory) ||
        fs::weakly_canonical(definition.directory) != definition.directory || fs::is_symlink(definition.directory))
        at.error("custom command working directory is outside the project or traverses a symlink", "path");
    extend(outputs, byproducts);
    for (const auto &output : outputs) {
        const auto relative = ctx.declare_output(sc.binary, output, at);
        if (custom_outputs.contains(relative))
            at.error("multiple custom commands produce " + relative, "generator");
        unique_add(definition.outputs, relative);
    }
    if (definition.id.empty()) definition.id = "output:" + definition.outputs.front();
    if (custom.size() >= 256 || custom.contains(definition.id))
        at.error("duplicate custom action or custom action count limit", "generator");
    for (const auto &output : definition.outputs) custom_outputs[output] = definition.id;
    custom.emplace(definition.id, std::move(definition));
    return true;
}
bool Project::files(Scope &sc, const string &cmd, const Strings &a, const Location &at) {
    if (cmd != "file" && cmd != "configure_file" && cmd != "get_filename_component")
        return false;
    expect(a, 2, at, cmd);
    auto has = [&](const string &k) { return std::find(a.begin() + 2, a.end(), k) != a.end(); };
    auto relative = [&](const Path &s) {
        auto p = s.lexically_normal();
        if (!inside(ctx.root, p) || p != fs::weakly_canonical(p))
            at.error("file operation outside source tree", "path");
        return u8(p.lexically_relative(ctx.root));
    };
    auto emit = [&](const string &name, const string &body) {
        auto path_ = sc.binary / path(name);
        ctx.emit(relative(path_), body, at);
    };
    if (cmd == "get_filename_component") {
        expect(a, 3, at, cmd);
        auto f = path(a[1]);
        string value;
        if (a[2] == "DIRECTORY" || a[2] == "PATH")
            value = u8(f.parent_path());
        else if (a[2] == "NAME")
            value = u8(f.filename());
        else if (a[2] == "EXT" || a[2] == "NAME_WE") {
            value = u8(f.filename());
            auto index = value.find('.');
            if (a[2] == "NAME_WE")
                value = value.substr(0, index);
            else
                value = index == string::npos ? "" : value.substr(index);
        } else if (a[2] == "LAST_EXT")
            value = u8(f.extension());
        else if (a[2] == "NAME_WLE")
            value = u8(f.stem());
        else if (a[2] == "ABSOLUTE" || a[2] == "REALPATH") {
            auto base = sc.dir;
            if (a.size() == 5 && a[3] == "BASE_DIR")
                base /= path(a[4]);
            else if (a.size() != 3)
                at.error("invalid get_filename_component() base", "syntax");
            auto absolute = (base / f).lexically_normal();
            // ABSOLUTE operates on strings, including virtual install prefixes.
            // REALPATH and all later filesystem queries still require a local path.
            if (a[2] == "REALPATH")
                relative(absolute);
            value = u8(absolute);
        } else
            at.error("unsupported file component " + a[2]);
        sc.put(a[0], value);
        return true;
    }
    if (cmd == "configure_file") {
        bool crlf = host_crlf, style_seen = false;
        const bool copy = has("COPYONLY");
        for (size_t i = 2; i < a.size(); ++i) {
            const auto &flag = a[i];
            if (flag == "NEWLINE_STYLE") {
                if (copy || style_seen || ++i == a.size())
                    at.error("invalid configure_file NEWLINE_STYLE", "syntax");
                style_seen = true;
                if (a[i] == "LF" || a[i] == "UNIX")
                    crlf = false;
                else if (a[i] == "CRLF" || a[i] == "DOS" || a[i] == "WIN32")
                    crlf = true;
                else
                    at.error("unknown configure_file NEWLINE_STYLE", "syntax");
            } else if (flag != "@ONLY" && flag != "COPYONLY" && flag != "ESCAPE_QUOTES" &&
                       flag != "NO_SOURCE_PERMISSIONS")
                at.error("unsupported configure_file mode " + flag);
        }
        auto file = sc.dir / path(a[0]);
        auto rel = relative(file);
        auto body = ctx.generated.contains(rel) ? ctx.generated.at(rel).get<string>()
                                                : ctx.load(file, at, copy);
        if (!copy) {
            if (body.contains('\0'))
                at.error("binary configure_file input requires COPYONLY", "syntax");
            // file(WRITE) may already have materialized native line endings.
            if (ctx.generated.contains(rel))
                replace_all(body, "\r\n", "\n");
            if (!body.empty() && body.back() != '\n')
                body += '\n';
            body = configured(sc, std::move(body), at, has("@ONLY"), has("ESCAPE_QUOTES"));
            if (crlf)
                replace_all(body, "\n", "\r\n");
        }
        string output = a[1];
        if (output == "." || output.ends_with("/") ||
            (sc.binary / path(output)).lexically_normal() == sc.binary)
            output = u8(path(output) / file.filename());
        emit(output, body);
        return true;
    }
    auto &op = a.front();
    if (op == "GLOB" || op == "GLOB_RECURSE") {
        expect(a, 3, at, "file(" + op + ")");
        bool recursive = op == "GLOB_RECURSE", directories = !recursive;
        size_t j = 2;
        Path base;
        while (j < a.size()) {
            if (a[j] == "CONFIGURE_DEPENDS")
                ++j;
            else if (a[j] == "RELATIVE" || a[j] == "LIST_DIRECTORIES") {
                expect(a, j + 2, at, a[j]);
                if (a[j] == "RELATIVE") {
                    base = (sc.dir / path(a[j + 1])).lexically_normal();
                    relative(base);
                } else
                    directories = truth(a[j + 1]);
                j += 2;
            } else
                break;
        }
        if (j == a.size())
            at.error("missing glob pattern", "syntax");
        std::set<string> results;
        for (auto &pat : slice(a, j)) {
            auto pattern = u8((sc.dir / path(pat)).lexically_normal().lexically_relative(ctx.root));
            auto found = glob(ctx.root, pattern, recursive, directories, at);
            Json row = {{"pattern", pattern},
                        {"recursive", recursive},
                        {"directories", directories},
                        {"matches", found},
                        {"origin", at.data()}};
            if (std::find(ctx.globs.begin(), ctx.globs.end(), row) == ctx.globs.end())
                ctx.globs.push_back(row);
            for (auto &f : found) {
                auto file = ctx.root / path(f);
                results.insert(u8(base.empty() ? file : file.lexically_relative(base)));
            }
        }
        sc.put(a[1], join(Strings(results.begin(), results.end()), ";"));
    } else if (op == "READ" || op == "STRINGS") {
        expect(a, 3, at, "file(" + op + ")");
        auto source = sc.dir / path(a[1]);
        auto rel = relative(source);
        auto body = ctx.generated.contains(rel) ? ctx.generated.at(rel).get<string>()
                                                : ctx.load(source, at, op == "READ");
        if (op == "READ") {
            // Seek on the original bytes. Hex mode reads exact bytes, while
            // the text reader consumes normalized lines (including a newline
            // at a truncated line boundary).
            size_t offset = 0, length = string::npos;
            bool hex = false;
            for (size_t i = 3; i < a.size(); ++i) {
                if (a[i] == "HEX")
                    hex = true;
                else if (a[i] == "OFFSET" || a[i] == "LIMIT") {
                    expect(a, i + 2, at, "file(READ)");
                    auto value = number(a[i + 1], at, 0, 2147483647);
                    if (a[i] == "OFFSET")
                        offset = value;
                    else
                        length = value;
                    ++i;
                } else
                    at.error("unknown file(READ) option " + a[i], "syntax");
            }
            body.erase(0, std::min(offset, body.size()));
            if (hex) {
                if (body.size() > length)
                    body.resize(length);
                if (body.size() > 4 * 1024 * 1024)
                    at.error("hex output exceeds variable size limit", "limit");
                constexpr char digits[] = "0123456789abcdef";
                string encoded;
                encoded.reserve(body.size() * 2);
                for (unsigned char b : body) {
                    encoded.push_back(digits[b >> 4]);
                    encoded.push_back(digits[b & 15]);
                }
                sc.put(a[2], encoded);
            } else {
                string value;
                value.reserve(std::min(length, body.size()));
                for (size_t j = 0; j < body.size(); ++j) {
                    if (value.size() == length) {
                        if (!value.empty() && value.back() != '\n')
                            value += '\n';
                        break;
                    }
                    if (body[j] == '\0')
                        at.error("binary file(READ) input requires HEX", "syntax");
                    if (body[j] == '\r' && j + 1 < body.size() && body[j + 1] == '\n')
                        ++j;
                    value += body[j];
                }
                body = std::move(value);
                sc.put(a[2], body);
            }
        } else {
            string filter;
            int limit = 100000;
            for (size_t i = 3; i < a.size(); i += 2) {
                expect(a, i + 2, at, "file(STRINGS)");
                if (a[i] == "REGEX")
                    filter = a[i + 1];
                else if (a[i] == "LIMIT_COUNT")
                    limit = number(a[i + 1], at, 1, 100000);
                else
                    at.error("unsupported file(STRINGS) filter");
            }
            Strings lines;
            for (auto line : split(body, '\n')) {
                if (line.ends_with('\r'))
                    line.pop_back();
                if (!filter.empty() && match(filter, line, at, ctx).start == string::npos)
                    continue;
                replace_all(line, ";", "\\;");
                lines.push_back(line);
                if (static_cast<int>(lines.size()) >= limit)
                    break;
            }
            sc.put(a[2], join(lines, ";"));
        }
    } else if (op == "RELATIVE_PATH") {
        expect(a, 4, at, "file(RELATIVE_PATH)");
        sc.put(a[1], u8(path(a[3]).lexically_relative(path(a[2]))));
    } else if (op == "TO_CMAKE_PATH") {
        expect(a, 3, at, "file(TO_CMAKE_PATH)");
        string v = a[1];
        std::replace(v.begin(), v.end(), '\\', '/');
        sc.put(a[2], v);
    } else if (op == "WRITE" || op == "APPEND") {
        if (!path(a[1]).is_absolute())
            at.error("file(" + op + ") would modify the source directory", "side-effect");
        auto rel = relative(path(a[1]));
        string body;
        if (op == "APPEND" && ctx.generated.contains(rel))
            body = ctx.generated.at(rel).get<string>();
        ctx.generated.erase(rel);
        for (auto &piece : slice(a, 2)) {
            // Translate new text only. Previous virtual APPEND output already
            // contains the native byte sequence.
            if (host_crlf)
                replace_all(piece, "\n", "\r\n");
            if (body.size() + piece.size() > 4 * 1024 * 1024)
                at.error("generated file exceeds size limit", "limit");
            body += piece;
        }
        ctx.emit(rel, body, at);
    } else if (op == "MAKE_DIRECTORY") {
        for (auto &name : slice(a, 1)) {
            auto f = (sc.dir / path(name)).lexically_normal();
            if (!inside(top.binary, f))
                at.error("directory creation outside the virtual build directory", "side-effect");
        }
    } else
        at.error("file(" + op + ") would require an unsupported operation", "side-effect");
    return true;
}
} // namespace cx::migration::cmake
