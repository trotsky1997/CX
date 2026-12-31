#include "interactive_source.hpp"
#include <iostream>
#include "boundary.hpp"
#include "diagnostic.hpp"
#include <map>
#include "manifest.hpp"
#include "output.hpp"
#include "runner.hpp"
#include "interpreter_command.hpp"
#include "upstream.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <regex>
#include <sstream>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace cx {
void InteractiveBuild::run(const Path &program, const Options &opt) {
    auto [executable, arguments] = job_command(program, {}, cwd, opt);
    auto start = std::chrono::steady_clock::now();
    execution = scripted ? run_input(executable, arguments, cwd, snapshot + "\n")
                         : run_capture(executable, arguments, cwd);
    millis =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

namespace {
using session::History;

// An expression appears twice in the generated program, once in decltype and
// once at its point of evaluation. An error in either belongs to the submitted
// cell. Never project generated helper code or diagnostics from project files.
void map_cell(internal::Failure &e, const InteractiveBuild &cell) {
    if (!e.diagnostics.is_array() || cell.file.empty() || cell.line_offsets.empty())
        return;
    const auto virtual_name = cell.scripted ? "<cell>" : "<eval>";
    auto project = [&](Json &where, const char *file_key) {
        if (!where.is_object() || !where.contains(file_key) ||
            path(where.value(file_key, "")).lexically_normal() != cell.file.lexically_normal())
            return false;
        int n = where.value("line", 0);
        for (int offset : cell.line_offsets) {
            if (n <= offset || n > offset + cell.lines)
                continue;
            if (where.contains("endLine")) {
                int end = where.value("endLine", 0);
                if (end < n || end > offset + cell.lines)
                    return false;
                where["endLine"] = end - offset;
            }
            where[file_key] = virtual_name;
            where["line"] = n - offset;
            return true;
        }
        return false;
    };
    Json visible = Json::array();
    std::map<string, size_t> emitted;
    for (auto row : e.diagnostics) {
        auto line = row.value("line", 0);
        if (project(row, "source")) {
            Json generated{{"source", u8(cell.file)}, {"line", line}};
            if (row.contains("column"))
                generated["column"] = row["column"];
            if (row.contains("columnUnit"))
                generated["columnUnit"] = row["columnUnit"];
            // An input cell is not a file that can be patched.
            row.erase("edits");
            if (row.contains("actions"))
                for (auto &action : row["actions"]) {
                    action.erase("edits");
                    action["applicability"] = "review";
                }
            for (auto key : {"origin", "use", "invalidation", "declaration", "callLocation"}) {
                if (row.contains(key)) {
                    project(row[key], "file");
                    project(row[key], "source");
                }
            }
            if (row.contains("related"))
                for (auto &note : row["related"])
                    project(note, "source");
            auto key = Json::array({row.value("code", ""), row.value("severity", ""), row["line"],
                                    row.value("column", 0), row.value("endLine", 0),
                                    row.value("endColumn", 0), row.value("message", "")})
                           .dump();
            auto [pos, first] = emitted.emplace(key, visible.size());
            if (!first) {
                visible[pos->second]["generatedLocations"].push_back(std::move(generated));
                continue;
            }
            row["generatedLocations"] = Json::array({std::move(generated)});
        }
        visible.push_back(std::move(row));
    }
    e.diagnostics = std::move(visible);
}

bool terminal() {
#ifdef _WIN32
    return _isatty(_fileno(stdin));
#else
    return isatty(STDIN_FILENO);
#endif
}
string header_path(const string &name) {
    auto input = path(name);
    if (!fs::is_regular_file(input))
        fail("session", "cannot read header " + name);
    auto file = fs::canonical(input);
    auto value = u8(file);
    std::replace(value.begin(), value.end(), '\\', '/');
    if (value.find_first_of("\"\r\n") != string::npos)
        fail("session", "expected a regular C++ header");
    return value;
}
string include_header(const string &file) {
    if (file.starts_with('<')) {
        if (file.size() < 3 || file.find('>') != file.size() - 1 ||
            file.find_first_of("\r\n") != string::npos)
            fail("session", "invalid include");
        return "#include " + file;
    }
    return "#include \"" + header_path(file) + "\"";
}
void add_module(History &history, const string &name) {
    static const std::regex valid(R"([a-zA-Z_][a-zA-Z0-9_]*(\.[a-zA-Z_][a-zA-Z0-9_]*)*)");
    if (name.size() > 256 || !std::regex_match(name, valid))
        fail("session", "invalid module name: " + name);
    if (std::find(history.imports.begin(), history.imports.end(), name) == history.imports.end())
        history.imports.push_back(name);
}
Path destination(const string &file) {
    auto target = fs::absolute(path(file)).lexically_normal();
    auto ext = target.extension();
    if (ext != ".cpp" && ext != ".cc" && ext != ".cxx")
        fail("save", "choose a new .cpp, .cc or .cxx file");
    if (fs::is_symlink(target) || fs::exists(target))
        fail("exists", "refusing to overwrite " + u8(target));
    return target;
}
Json save(const string &name, const History &history) {
    auto file = destination(name);
    auto source = history.program({}, true);
    fs::create_directories(file.parent_path());
#ifdef _WIN32
    // Some MinGW streams reject the C++23 exclusive-mode spelling on Windows.
    // Use CREATE_NEW so a concurrent writer still cannot lose an existing file.
    HANDLE out = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (out == INVALID_HANDLE_VALUE)
        fail("save", "cannot create " + u8(file) + " (Windows error " +
                         std::to_string(GetLastError()) + ")");
    size_t offset = 0;
    while (offset < source.size()) {
        auto bytes = static_cast<DWORD>(std::min<size_t>(source.size() - offset, 1024 * 1024));
        DWORD done = 0;
        if (!WriteFile(out, source.data() + offset, bytes, &done, nullptr) || !done)
            break;
        offset += done;
    }
    if (!CloseHandle(out) || offset != source.size())
        fail("save", "cannot write " + u8(file));
#else
    std::ofstream out(file, std::ios::binary | std::ios::noreplace);
    if (!out)
        fail("save", "cannot create " + u8(file));
    out << source;
    out.close();
    if (!out)
        fail("save", "cannot write " + u8(file));
#endif
    return {{"path", u8(file)}, {"sha256", hash(source)}};
}
Json scratch_dependencies(const Strings &specs) {
    Json deps = Json::object();
    for (const auto &spec : specs) {
        auto equal = spec.find('=');
        if (equal == string::npos || !equal || equal + 1 == spec.size())
            fail("arguments", "--dep expects alias=registry:package[@version] or alias=version");
        auto alias = spec.substr(0, equal), value = spec.substr(equal + 1);
        if (deps.contains(alias) || value == "workspace")
            fail("arguments", "invalid or duplicate temporary dependency " + alias);
        deps[alias] = value.contains(':') ? coordinate(value).str() : value;
    }
    return deps;
}

class Session {
    const Options &options;
    const InteractiveOptions &request;
    const bool scripted, project;
    Temp scratch;
    Options build;
    std::unique_ptr<Compiler> compiler;
    std::unique_ptr<Plan> plan;
    int standard;
    History initial, history;

    void prepare() {
        Path root = fs::current_path();
        if (!project) {
            root = scratch.dir;
            Json manifest = {{"package", {{"name", "cx-session"}, {"cpp", standard}}}};
            if (!request.dependencies.empty())
                manifest["dependencies"] = scratch_dependencies(request.dependencies);
            write(root / "cx.toml", emit_toml(manifest));
            write(root / "src/main.cpp", "int main() {}\n");
        }
        Project context(root);
        build.command = "call";
        build.json = false;
        build.save.clear();
        build.arg.clear();
        if (!build.index_dir.empty())
            build.index_dir = u8(fs::absolute(path(build.index_dir)));
        auto selected = plans(context, build);
        if (selected.size() != 1 || selected.front().roots.size() != 1)
            fail("session", "select one package with -p");
        plan = std::make_unique<Plan>(std::move(selected.front()));
        if (!plan->issues.empty())
            fail("blocked", join(plan->issues, "\n  "));
        const auto &node = plan->nodes.at(plan->roots.front());
        if (node.cfg.contains("native"))
            fail("session", "choose a CX module package or pass a standalone header with --with");
        standard = node.cfg.value("cpp", standard);
        if (request.imports.empty())
            for (auto &name : node.cfg.value("exports", Strings{}))
                add_module(initial, name);
    }

    Json run(History &candidate, const string &code, bool type) {
        if (!plan && !candidate.imports.empty())
            prepare();
        auto cell = std::make_shared<InteractiveBuild>();
        cell->source = candidate.submit(code, type, !scripted, *cell);
        cell->cwd = fs::current_path();
        cell->scripted = scripted;
        cell->snapshot = history.snapshot;
        try {
            if (plan) {
                auto active = build;
                active.interaction = cell;
                if (build_interaction(*plan, active))
                    fail("session", "package build failed");
            } else {
                if (!compiler)
                    compiler = std::make_unique<Compiler>(options.compiler);
                auto exe = binary(scratch.dir / "eval");
                cell->file = scratch.dir / "eval.cpp";
                write(cell->file, cell->source);
                Json records;
                compile_source(
                    *compiler, scratch.dir, scratch.dir, cell->file,
                    {"-std=c++" + std::to_string(standard), u8(cell->file), "-o", u8(exe)},
                    "evaluating expression", records, options);
                cell->compiler = compiler->data();
                cell->run(exe, options);
            }
        } catch (internal::Failure &e) {
            try {
                map_cell(e, *cell);
            } catch (const std::exception &) {
                // Projection must never replace the original compiler failure.
            }
            throw;
        }
        auto &execution = cell->execution;
        auto result_type = candidate.receive(execution);
        auto data = process_event(options, execution, cell->millis);
        data["compiler"] = cell->compiler;
        data["cpp"] = standard;
        data["imports"] = candidate.imports;
        data["scope"] = project                        ? "project"
                        : request.dependencies.empty() ? "standalone"
                                                       : "temporary";
        data["evaluation"] = type ? "type" : "runtime";
        if (!result_type.empty())
            data["type"] = result_type;
        if (plan) {
            data["package"] = plan->roots.front();
            data["build"] = cell->build;
        }
        if (data.at("stdoutEncoding") == "utf-8" && !execution.status) {
            auto printed = execution.out;
            if (printed.ends_with('\n')) {
                printed.pop_back();
                if (printed.ends_with('\r'))
                    printed.pop_back();
            }
            data["rendered"] = printed;
        }
        if (!options.json) {
            std::cout << execution.out << std::flush;
            std::cerr << execution.err;
            if (scripted && execution.status)
                std::cerr << "cell exited with status " << execution.status << '\n';
        }
        if (!execution.status)
            history = std::move(candidate);
        return data;
    }

    Json step(string line) {
        Json info = {{"ok", true}, {"exitCode", 0}};
        if (line == ":help") {
            string help = "Expressions print their value, statements end with ;\n"
                          "  auto n = 40;     retain an initialized value\n"
                          "  :let n = 40      short form for auto\n"
                          "  :type EXPR       inspect decltype((EXPR)) without evaluating EXPR\n"
                          "  :vars            list retained names and types\n"
                          "  import std;      import a module\n"
                          "  #include <map>   include a header\n"
                          "  :save FILE.cpp   export accepted lines as C++\n"
                          "  :reset           clear the session\n"
                          "  :quit            end the session\n";
            info["help"] = help;
            if (!options.json)
                std::cout << help;
        } else if (line == ":vars") {
            if (!options.json)
                for (auto &binding : history.bindings)
                    std::cout << binding.name << " : " << binding.type << '\n';
        } else if (line == ":reset") {
            history = initial;
        } else if (line.starts_with(":save ")) {
            info["saved"] = save(trim(line.substr(6)), history);
        } else {
            History candidate = history;
            bool type = line.starts_with(":type ");
            if (type)
                line = trim(line.substr(6));
            else if (line.starts_with("import ")) {
                if (line.ends_with(';'))
                    line.pop_back();
                add_module(candidate, trim(line.substr(7)));
                line.clear();
            } else if (line.starts_with("#include ")) {
                auto value = trim(line.substr(9));
                if (value.size() < 3)
                    fail("session", "expected #include <header> or #include \"file\"");
                if (value.starts_with('"') && value.ends_with('"'))
                    value = value.substr(1, value.size() - 2);
                else if (!value.starts_with('<') || value.find('>') != value.size() - 1)
                    fail("session", "invalid include");
                candidate.headers.push_back(include_header(value));
                line.clear();
            } else if (line.starts_with("using ") && line.ends_with(';')) {
                if (line.find(';') != line.size() - 1)
                    fail("session", "use one using declaration on a line");
                candidate.scopes.push_back(line);
                line.clear();
            } else if (line.starts_with(':') && !line.starts_with(":let ") &&
                       !line.starts_with("::"))
                fail("session", "unknown session command; enter :help");
            return run(candidate, line, type);
        }
        return info;
    }

    int stream(std::istream &input, bool prompt) {
        if (prompt)
            std::cout << "CX C++ session. Enter :help for commands or :quit to exit.\n";
        Json steps = Json::array();
        string line;
        int errors = 0, number = 0;
        for (;;) {
            if (prompt)
                std::cout << "cx> " << std::flush;
            if (!std::getline(input, line))
                break;
            ++number;
            line = trim(line);
            if (line.empty() || line.starts_with("//"))
                continue;
            if (line == ":quit" || line == ":exit")
                break;
            Json data;
            try {
                if (line.size() > 32768 || line.contains('\0'))
                    fail("session", "a cell must be text of at most 32768 bytes");
                data = step(line);
            } catch (const internal::Failure &e) {
                bool pretty = !verbose && user_diagnostic(e.code, e.diagnostics);
                data = failure(options.command, e.code,
                               pretty ? diagnostic_summary(e.diagnostics) : e.what());
                if (e.diagnostics.is_array() && !e.diagnostics.empty()) {
                    data["diagnosticSchema"] = "cx.diagnostics.v1";
                    data["diagnostics"] = e.diagnostics;
                }
                if (!options.json) {
                    if (pretty) {
                        std::cerr << "Input line " << number << '\n';
                        print_diagnostics(e.diagnostics);
                    } else
                        std::cerr << e.code << " at line " << number << ": " << e.what() << '\n';
                }
            }
            if (!data.at("ok").get<bool>())
                ++errors;
            if (options.json) {
                data["line"] = number;
                data["input"] = line;
                data["variables"] = history.variables();
                steps.push_back(std::move(data));
            }
        }
        if (input.bad())
            fail("session", "cannot read session input");
        Json report = {{"format", "cx-eval-session/1"},
                       {"schema", 1},
                       {"ok", !errors},
                       {"errors", errors},
                       {"steps", std::move(steps)},
                       {"variables", history.variables()},
                       {"imports", history.imports}};
        if (!options.save.empty() && !errors)
            report["saved"] = save(options.save, history);
        if (options.json)
            std::cout << json_text(report);
        return errors && !prompt ? 1 : 0;
    }

  public:
    Session(const Options &o, const InteractiveOptions &r)
        : options(o), request(r), scripted(o.command == "repl" || !r.script.empty()),
          project(r.project || !o.selector.empty()), build(o), standard(o.cpp ? o.cpp : 23) {
        if (!o.save.empty())
            destination(o.save);
        for (auto &file : r.headers)
            initial.headers.push_back(include_header(file));
        for (auto &name : r.imports)
            add_module(initial, name);
        if (project || !r.dependencies.empty() || !r.imports.empty())
            prepare();
        history = initial;
    }

    int execute() {
        if (scripted) {
            if (request.script.empty() || request.script == "-")
                return stream(std::cin, request.script.empty() && terminal());
            std::ifstream file(path(request.script));
            if (!file)
                fail("session", "cannot read session script " + request.script);
            return stream(file, false);
        }
        History candidate = initial;
        auto event = run(candidate, options.arg, request.type);
        int status = event.at("exitCode");
        if (!status && !options.save.empty())
            event["saved"] = save(options.save, history);
        if (options.json)
            std::cout << json_text(event);
        return status;
    }
};
} // namespace

int interactive(const Options &o, const InteractiveOptions &r) {
    if (!o.target.empty() && o.target != host().id)
        fail("target", "interactive evaluation requires the native host target");
    if (o.execution_mode == "interpret") return interpret_interactive(o, r);
    if (o.execution_mode != "compile") fail("arguments", "execution mode must be compile or interpret");
    bool project = r.project || !o.selector.empty();
    if (project && !r.dependencies.empty())
        fail("arguments", "temporary dependencies require a standalone session");
    if (!project && (o.locked || !o.features.empty() || !o.experiment.empty()))
        fail("arguments", "--locked, --feature and --experiment require --project or -p");
    if (o.command == "eval" &&
        (trim(o.arg).empty() == r.script.empty() || (r.type && !r.script.empty())))
        fail("arguments", "use eval [--type] EXPRESSION or eval --script FILE");
    if (r.engine == "clang-repl") {
        if ((!o.compiler.empty() && o.compiler != "clang") || project || !r.script.empty() ||
            !r.imports.empty() || !r.dependencies.empty() || !o.save.empty() || o.isolated ||
            o.timeout || o.offline || o.allow_tools || !o.index_dir.empty() || o.jobs)
            fail("arguments", "the external clang-repl accepts --with and --cpp");
        Strings args{"--Xcc=-std=c++" + std::to_string(o.cpp ? o.cpp : 23)};
        for (auto &file : r.headers)
            args.insert(args.end(), {"--Xcc=-include", "--Xcc=" + header_path(file)});
        return run_process(tool("clang-repl"), args, fs::current_path(), false).status;
    }
    return Session(o, r).execute();
}
} // namespace cx
