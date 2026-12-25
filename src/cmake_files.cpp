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
namespace {
string configure_text(Context &ctx, Scope &scope, string body, const Location &at,
                      bool at_only, bool escape, bool material = true) {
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
    if (material && output.contains(u8(ctx.root)))
        at.error("configured output embeds an absolute project path", "path");
    return output;
}
} // namespace
string Project::configured(Scope &scope, string body, const Location &at, bool at_only,
                           bool escape) {
    return configure_text(ctx, scope, std::move(body), at, at_only, escape);
}
void configure_string(Context &ctx, Scope &scope, const Strings &args, const Location &at) {
    if (args.size() < 3 || args[2].empty())
        at.error("string(CONFIGURE) requires input and output variable", "syntax");
    bool at_only = false, escape = false;
    for (size_t i = 3; i < args.size(); ++i) {
        if (args[i] == "@ONLY")
            at_only = true;
        else if (args[i] == "ESCAPE_QUOTES")
            escape = true;
        else
            at.error("unsupported string(CONFIGURE) option " + args[i], "syntax");
    }
    // This result is a scoped intermediate, not an emitted material file.
    // Ordinary absolute project paths may subsequently be resolved as paths.
    scope.put(args[2], configure_text(ctx, scope, args[1], at, at_only, escape, false));
}
void configure_inline_file(Context &ctx, Scope &scope, const Strings &args, const Location &at) {
    std::optional<string> output, content;
    bool escape = false, at_only = false, style_seen = false, crlf = host_crlf;
    for (size_t i = 1; i < args.size(); ++i) {
        const auto &keyword = args[i];
        if (keyword == "OUTPUT" || keyword == "CONTENT") {
            auto &value = keyword == "OUTPUT" ? output : content;
            if (value || ++i == args.size())
                at.error("invalid file(CONFIGURE) " + keyword, "syntax");
            value = args[i];
        } else if (keyword == "ESCAPE_QUOTES") escape = true;
        else if (keyword == "@ONLY") at_only = true;
        else if (keyword == "NEWLINE_STYLE") {
            if (style_seen || ++i == args.size())
                at.error("invalid file(CONFIGURE) NEWLINE_STYLE", "syntax");
            style_seen = true;
            if (args[i] == "LF" || args[i] == "UNIX") crlf = false;
            else if (args[i] == "CRLF" || args[i] == "DOS" || args[i] == "WIN32") crlf = true;
            else at.error("unknown file(CONFIGURE) NEWLINE_STYLE", "syntax");
        } else at.error("unsupported file(CONFIGURE) argument " + keyword, "syntax");
    }
    if (!output || output->empty() || !content)
        at.error("file(CONFIGURE) requires OUTPUT and CONTENT", "syntax");
    if (output->find_first_of("<>") != string::npos || content->contains("$<"))
        at.error("file(CONFIGURE) does not represent generator expressions", "unsupported");
    if (content->contains('\0') || output->contains('\0') || output->find_first_of("\r\n") != string::npos)
        at.error("invalid file(CONFIGURE) text or output", "syntax");
    auto file = (scope.binary / path(*output)).lexically_normal();
    if (!file.has_filename() || !inside(ctx.root, file) || file != fs::weakly_canonical(file))
        at.error("file(CONFIGURE) output outside the virtual build tree", "path");
    replace_all(*content, "\r\n", "\n");
    if (style_seen && !content->empty() && !content->ends_with("\n")) *content += '\n';
    auto body = configure_text(ctx, scope, std::move(*content), at, at_only, escape);
    if (crlf) replace_all(body, "\n", "\r\n");
    ctx.emit(u8(file.lexically_relative(ctx.root)), body, at);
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
            definition.command_origins.push_back(at);
            argv.clear();
        }
    };
    bool seen_working = false, seen_depfile = false, append = false, seen_byproducts = false;
    bool seen_main_dependency = false;
    for (; position < a.size(); ++position) {
        const auto &value = a[position];
        if (keywords.contains(value)) {
            flush();
            field = value;
            if (value == "APPEND") {
                if (target || append) at.error("APPEND requires one OUTPUT custom command", "generator");
                append = true;
                field.clear();
            } else if (value == "BYPRODUCTS") {
                seen_byproducts = true;
            } else if (value == "VERBATIM") {
                definition.verbatim = true;
                field.clear();
            } else if (value == "COMMAND_EXPAND_LISTS") {
                definition.expand_lists = true;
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
                    definition.depfile = expr(operand, at);
                    seen_depfile = true;
                } else if (value == "MAIN_DEPENDENCY") {
                    seen_main_dependency = true;
                    definition.depends.push_back({operand, at, sc.dir});
                }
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
    if (append) {
        if (outputs.size() != 1 || (definition.commands.empty() && definition.depends.empty()))
            at.error("APPEND requires a single existing first OUTPUT and COMMAND or DEPENDS", "generator");
        if (definition.verbatim || definition.expand_lists || seen_depfile || seen_byproducts ||
            seen_working || seen_main_dependency)
            at.error("APPEND cannot change the initial native generator options", "generator");
        const auto relative = u8((sc.binary / path(outputs.front())).lexically_normal().lexically_relative(ctx.root));
        const auto owner = custom_outputs.find(relative);
        if (owner == custom_outputs.end())
            at.error("APPEND requires an existing custom command for " + relative, "generator");
        auto &prior = custom.at(owner->second);
        if (!prior.target.empty() || prior.source != sc.dir || prior.binary != sc.binary ||
            prior.outputs.empty() || prior.outputs.front() != relative)
            at.error("APPEND requires the first OUTPUT in the original directory", "generator");
        if (prior.commands.size() + definition.commands.size() > 256 ||
            prior.depends.size() + definition.depends.size() > 512)
            at.error("APPEND exceeds generator command or dependency limit", "limit");
        for (auto &command : definition.commands) prior.commands.push_back(std::move(command));
        for (auto &origin : definition.command_origins) prior.command_origins.push_back(std::move(origin));
        for (auto &dependency : definition.depends) prior.depends.push_back(std::move(dependency));
        return true;
    }
    if (seen_depfile) definition.depfile = ctx.declare_output(sc.binary, definition.depfile, at);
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
    const auto name = definition.target;
    custom.emplace(definition.id, std::move(definition));
    if (!name.empty()) directory_target_names[sc.dir].push_back(name);
    return true;
}
void Project::generate_deferred_files() {
    // Read INPUT from ordinary or already-configured material, before any of
    // the queued generation-phase files exist. Do not infer ordering between
    // multiple file(GENERATE) declarations as an input dependency.
    std::vector<string> bodies;
    bodies.reserve(deferred_files.size());
    for (const auto &item : deferred_files) {
        auto body = item.input;
        if (item.from_input) {
            const auto source = (item.source / path(item.input)).lexically_normal();
            if (!inside(ctx.root, source) || source != fs::weakly_canonical(source))
                item.at.error("file(GENERATE) input outside the ordinary project tree", "path");
            const auto relative = u8(source.lexically_relative(ctx.root));
            body = ctx.generated.contains(relative) ? ctx.generated.at(relative).get<string>()
                                                    : ctx.load(source, item.at, true);
            replace_all(body, "\r\n", "\n");
            if (!body.empty() && !body.ends_with("\n")) body += '\n';
        }
        if (body.contains('\0') || body.size() > 4 * 1024 * 1024)
            item.at.error("file(GENERATE) requires bounded text material", "generator");
        bodies.push_back(std::move(body));
    }
    std::set<string> outputs;
    for (size_t i = 0; i < deferred_files.size(); ++i) {
        const auto &item = deferred_files[i];
        const auto condition = expr(item.condition, item.at, "GENERATION");
        if (condition == "0") continue;
        if (condition != "1")
            item.at.error("file(GENERATE) CONDITION must evaluate to 0 or 1", "generator");
        const auto name = expr(item.output, item.at, "GENERATION");
        if (name.empty() || name.contains('\0') || name.find_first_of("\r\n") != string::npos)
            item.at.error("file(GENERATE) requires a file path", "path");
        const auto destination = (item.binary / path(name)).lexically_normal();
        if (destination == top.binary || !inside(top.binary, destination) ||
            destination != fs::weakly_canonical(destination))
            item.at.error("file(GENERATE) output outside the virtual profile directory", "path");
        const auto relative = u8(destination.lexically_relative(ctx.root));
        if (!outputs.insert(relative).second || ctx.generated.contains(relative))
            item.at.error("duplicate file(GENERATE) output " + relative, "generator");
        auto body = expr(bodies[i], item.at, "GENERATION");
        replace_all(body, "\r\n", "\n");
        if (item.explicit_newline && !body.empty() && !body.ends_with("\n")) body += '\n';
        if (item.crlf) replace_all(body, "\n", "\r\n");
        if (body.size() > 4 * 1024 * 1024 || body.contains('\0'))
            item.at.error("file(GENERATE) requires bounded text material", "generator");
        try { (void)Json(body).dump(); }
        catch (const Json::type_error&) {
            item.at.error("file(GENERATE) requires UTF-8 material", "generator");
        }
        ctx.emit(relative, body, item.at);
    }
    deferred_files.clear();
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
    if (op == "CONFIGURE") {
        configure_inline_file(ctx, sc, a, at);
        return true;
    }
    if (op == "GENERATE") {
        DeferredFile item;
        item.at = at;
        item.source = sc.dir;
        item.binary = sc.binary;
        item.crlf = host_crlf;
        std::optional<string> output, input, content, condition;
        for (size_t i = 1; i < a.size(); ++i) {
            const auto &keyword = a[i];
            if (keyword == "NO_SOURCE_PERMISSIONS") continue; // no permissions in static material
            if (i + 1 == a.size()) at.error("missing file(GENERATE) option value", "syntax");
            const auto &value = a[++i];
            if (keyword == "OUTPUT" && !output) output = value;
            else if (keyword == "INPUT" && !input && !content) input = value;
            else if (keyword == "CONTENT" && !input && !content) content = value;
            else if (keyword == "CONDITION" && !condition) condition = value;
            else if (keyword == "NEWLINE_STYLE" && !item.explicit_newline) {
                item.explicit_newline = true;
                if (value == "LF" || value == "UNIX") item.crlf = false;
                else if (value == "CRLF" || value == "DOS" || value == "WIN32") item.crlf = true;
                else at.error("unknown file(GENERATE) NEWLINE_STYLE", "syntax");
            } else at.error("unsupported or repeated file(GENERATE) option " + keyword, "syntax");
        }
        if (!output || output->empty() || (!input && !content))
            at.error("file(GENERATE) requires OUTPUT and exactly one INPUT or CONTENT", "syntax");
        if (input && (input->empty() || input->contains("$<") || input->contains('\0') ||
                      input->find_first_of("\r\n") != string::npos))
            at.error("file(GENERATE) requires an ordinary INPUT path", "path");
        if (deferred_files.size() >= 256)
            at.error("file(GENERATE) declaration limit exceeded", "limit");
        item.output = std::move(*output);
        item.from_input = input.has_value();
        item.input = input ? std::move(*input) : std::move(*content);
        if (condition) item.condition = std::move(*condition);
        deferred_files.push_back(std::move(item));
        return true;
    }
    if (op == "COPY_FILE") {
        expect(a, 3, at, "file(COPY_FILE)");
        bool only_if_different = false;
        std::optional<string> result;
        for (size_t i = 3; i < a.size(); ++i) {
            if (a[i] == "ONLY_IF_DIFFERENT" && !only_if_different)
                only_if_different = true;
            else if (a[i] == "RESULT" && !result && i + 1 < a.size() && !a[i + 1].empty())
                result = a[++i];
            else at.error("unsupported file(COPY_FILE) option " + a[i], "syntax");
        }
        for (size_t i : {size_t{1}, size_t{2}})
            if (a[i].empty() || a[i].contains('\0') || a[i].find_first_of("\r\n") != string::npos)
                at.error("file(COPY_FILE) expects ordinary file paths", "path");
        // Both relative operands are relative to the current source directory
        // in CMake, not the current binary directory.
        const auto source = (sc.dir / path(a[1])).lexically_normal();
        const auto destination = (sc.dir / path(a[2])).lexically_normal();
        if (destination == top.binary || !inside(top.binary, destination))
            at.error("file(COPY_FILE) destination outside the virtual profile directory", "side-effect");
        const auto input = relative(source), output = relative(destination);
        auto ordinary_error = [&](const string& message) {
            if (result) sc.put(*result, message);
            else at.error(message, "file-copy");
        };
        if (ctx.available(source, at, true)) {
            ordinary_error("cannot copy a directory");
            return true;
        }
        if (ctx.available(destination, at, true)) {
            ordinary_error("cannot copy to a directory");
            return true;
        }
        if (!ctx.available(source, at)) {
            ordinary_error("copy input file does not exist");
            return true;
        }
        auto body = ctx.generated.contains(input) ? ctx.generated.at(input).get<string>()
                                                  : ctx.load(source, at, true);
        if (body.size() > 4 * 1024 * 1024)
            at.error("copied file exceeds configured material size limit", "limit");
        // The existing generated-material wire format is a JSON string.
        // Reject unrepresentable bytes instead of replacing them or failing
        // later in the public candidate serializer.
        try { (void)Json(body).dump(); }
        catch (const Json::type_error&) {
            at.error("file(COPY_FILE) input is not representable as UTF-8 material", "file-copy");
        }
        if (ctx.generated.contains(output) && ctx.generated.at(output) == body && only_if_different) {
            if (result) sc.put(*result, "0");
            return true;
        }
        std::optional<Json> previous;
        if (ctx.generated.contains(output)) {
            previous = ctx.generated.at(output);
            ctx.generated.erase(output);
        }
        try { ctx.emit(output, body, at); }
        catch (...) {
            if (previous) ctx.generated[output] = std::move(*previous);
            throw;
        }
        if (result) sc.put(*result, "0");
        return true;
    }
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
    } else if (op == "SIZE") {
        if (a.size() != 3 || a[1].empty() || a[2].empty())
            at.error("file(SIZE) requires a file and output variable", "syntax");
        const auto source = sc.dir / path(a[1]);
        const auto rel = relative(source);
        // Use original bytes, not normalized text, and retain ordinary
        // source-input observation for dependent static selections.
        const auto size = ctx.generated.contains(rel)
            ? ctx.generated.at(rel).get_ref<const string &>().size()
            : ctx.load(source, at, true).size();
        sc.put(a[2], std::to_string(size));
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
            if (name.empty()) continue;
            auto f = (sc.dir / path(name)).lexically_normal();
            if (!inside(top.binary, f))
                at.error("directory creation outside the virtual build directory", "side-effect");
            ctx.make_directory(f, at);
        }
    } else
        at.error("file(" + op + ") would require an unsupported operation", "side-effect");
    return true;
}
} // namespace cx::migration::cmake
