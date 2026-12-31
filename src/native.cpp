#include "build_state.hpp"
#include <cctype>
#include <iostream>
#include "native_cxc_profile.hpp"
#include "native_cpp2_profile.hpp"
#include "native_sdk_discovery.hpp"
#include "resolutions.hpp"
#include "diagnostic.hpp"
#include "diagnostic_patterns.hpp"
#include "cps_consumer.hpp"
#include "native_sources.hpp"
#include "native_test_dev_link_scope.hpp"
#include "native_generator_namespace.hpp"
#include "cx_test_runner.hpp"
#include "native_api.hpp"
#include "native_workflow.hpp"
#include "native_artifacts.hpp"
#include "native_resource_stage.hpp"
#include "cppfront.hpp"
#include "cross.hpp"
#include "upstream.hpp"
#include "registry_build.hpp"
#include "parallel.hpp"
#include "safety.hpp"
#include "inputs.hpp"
#include "evidence_scope.hpp"
#include "link.hpp"
#include "wasm.hpp"
#include <condition_variable>
#include <queue>
#include <semaphore>
#include <numeric>
#include <functional>
#include "runner.hpp"
#include "output.hpp"
#include <chrono>
#include <algorithm>
#include <regex>
#include <syncstream>

namespace cx {
using Clock = std::chrono::steady_clock;
struct Input {
    string id, label, key, reason, content, prefix, prefix_key, messages, replay_deps,
           namespace_key;
    Json diagnostics, compile_facts;
    std::shared_ptr<const DiagnosticPatternPolicy> diagnostic_policy;
    Path cwd, file, obj, header_unit;
    std::shared_ptr<const Cpp2Translation> cpp2;
    Strings args, command, translation_arguments;
    std::function<void()> require_prefix;
    bool hit = false, c_source = false, host = false;
    long long micros = 0;
};
void validate_native_option(const string &a, bool link) {
    // An option must not add a response file, load a plugin, write a new output
    // or turn a source path into compiler options. SDK choices belong to CX.
    static const std::regex compile(
        R"(^(-O(0|1|2|3|g|s|z|fast)|-g([0-3]|gdb[0-3]?|line-tables-only)?|-nostdinc|-w|-W[a-zA-Z0-9_+-]+(=[0-9]+)?|-pedantic(-errors)?|-pthread|-m(32|64|sse[234]?|avx2?|avx512f|arch=[a-zA-Z0-9_.+-]+)|-f(no-)?(PIC|pic|PIE|pie|exceptions|rtti|function-sections|data-sections|strict-aliasing|omit-frame-pointer|visibility-inlines-hidden|visibility=(hidden|default|protected)|fast-math|signed-char|unsigned-char|short-wchar|threadsafe-statics|freestanding|builtin|tree-loop-distribute-patterns|wrapv|stack-protector(-strong)?|common|lto(=thin)?))$)");
    static const std::regex library(
        R"(^(-l[A-Za-z0-9_+.-]+|-s|-no-pie|-static|-municode|-pthread|-rdynamic|-static-libstdc\+\+|-static-libgcc|-Wl,--(gc-sections|as-needed|no-as-needed|start-group|end-group)|-Wl,-z,(relro|now))$)");
    if (!std::regex_match(a, compile) && !(link && std::regex_match(a, library)))
        fail("native", "unsupported option " + a);
}
namespace {
Path relative_dir(const Path &base, const string &name) {
    if (name == "." || name.empty())
        return base;
    auto p = local(base, name, "native path");
    if (!fs::is_directory(p))
        fail("native", "missing directory " + name);
    return p;
}
void append_options(Strings &args, const Json &data, const Path &root, const Path &cwd) {
    for (const auto &f : data.value("flags", Strings{})) {
        validate_native_option(f, false);
        args.push_back(f);
    }
    for (auto &d : data.value("defines", Strings{})) {
        if (d.empty() || d.find_first_of("\n\r") != string::npos || d.find('\0') != string::npos)
            fail("native", "invalid macro");
        args.emplace_back("-D" + d);
    }
    for (auto type : {"includes", "systemIncludes"})
        for (auto &name : data.value(type, Strings{})) {
            auto dir = relative_dir(root, name);
            auto rel = u8(dir.lexically_relative(cwd));
            if (string(type) == "systemIncludes")
                args.insert(args.end(), {"-isystem", rel});
            else
                args.emplace_back("-I" + rel);
        }
}
Path generated(const Plan &p, const Options &opt, const Path &cwd, const Json &gen, Inputs &inputs,
               const string &compiler) {
    if (!opt.allow_tools)
        fail("permission", "review native.generateHeader before passing --allow-tools");
    auto script = local(p.root, gen.at("script"), "native.generateHeader.script");
    if (!fs::is_regular_file(script))
        fail("generator", "script not found");
    auto out = artifact(p.root, "generated/" + hash(u8(cwd) + gen.dump()).substr(0, 18),
                        "generated headers");
    auto file = local(out, gen.at("output"), "header name");
    auto marker = file;
    marker += ".stamp";
    auto runner = tool(gen.at("program"));
    string key;
    std::map<string, string> resources{{u8(script), file_hash(script)}};
    for (auto &name : gen.value("inputs", Strings{})) {
        auto input = local(p.root, name, "native.generateHeader.inputs");
        if (!fs::is_regular_file(input))
            fail("generator", "missing declared input " + name);
        resources[u8(input)] = file_hash(input);
    }
    if (gen.value("cache", false)) {
        key = hash(Json::array({"generator-v3", gen, inputs.environment, compiler, u8(cwd),
                                resources, file_identity(runner), file_identity("/usr/bin/g++"),
                                file_identity("/usr/bin/clang++")})
                       .dump());
        if (!opt.force && fs::is_regular_file(file) && fs::is_regular_file(marker) &&
            read(marker) == key + file_hash(file))
            return out;
    }
#ifdef _WIN32
    Json declared = Json::array();
    for (auto &[file, _] : resources)
        declared.push_back(file);
    Json spec = {{"root", u8(p.root)},
                 {"inputs", declared},
                 {"cwd", u8(cwd.lexically_relative(p.root))},
                 {"script", u8(script.lexically_relative(p.root))}};
    if (gen.contains("environment"))
        spec["environment"] = gen.at("environment");
    Strings args{"__winjob", "120", "header", "-", u8(runner), spec.dump()};
    for (auto &arg : gen.value("arguments", Strings{}))
        args.emplace_back(arg);
    auto text = invoke(this_exe(), args, cwd, "native header generator");
#else
    Strings args = {"--die-with-parent",
                    "--unshare-net",
                    "--unshare-pid",
                    "--ro-bind",
                    "/usr",
                    "/usr",
                    "--symlink",
                    "usr/lib",
                    "/lib",
                    "--symlink",
                    "usr/lib",
                    "/lib64",
                    "--symlink",
                    "usr/bin",
                    "/bin",
                    "--proc",
                    "/proc",
                    "--dev",
                    "/dev",
                    "--tmpfs",
                    "/tmp"};
    if (key.empty())
        args.insert(args.end(), {"--ro-bind", u8(p.root), u8(p.root)});
    else {
        args.insert(args.end(), {"--dir", u8(cwd)});
        for (auto &[file, _] : resources)
            args.insert(args.end(), {"--ro-bind", file, file});
    }
    args.insert(args.end(), {"--chdir", u8(cwd), "--clearenv", "--setenv", "PATH", "/usr/bin:/bin",
                             "--setenv", "HOME", "/tmp"});
    if (gen.contains("environment"))
        for (auto &[key, value] : gen.at("environment").items()) {
            if (key == "PATH" || key == "HOME" || key.starts_with("LD_") ||
                key.starts_with("PYTHON") || key.starts_with("PERL"))
                fail("generator", "environment variable not enabled: " + key);
            args.insert(args.end(), {"--setenv", key, value.get<string>()});
        }
    args.insert(args.end(), {"--", u8(runner), u8(script)});
    for (auto &arg : gen.value("arguments", Strings{}))
        args.emplace_back(arg);
    auto text = invoke(tool("bwrap"), args, cwd, "native header generator");
#endif
    if (text.empty())
        fail("generator", "empty generated header");
    if (!fs::is_regular_file(file) || read(file) != text)
        write(file, text);
    if (!key.empty()) {
        for (auto &[name, expected] : resources)
            if (file_hash(name) != expected)
                fail("generator", "input changed during generation: " + name);
        write(marker, key + file_hash(file));
    }
    return out;
}
// -Mno-modules removes the extra Make targets but keeps mapper and CMI
// inputs. The prefix receipt already covers the CMI's complete source closure.
// Checking actual consumption prevents a stale mapper or a path spelling
// difference from silently reverting to a textual include.
void consume_generated(string &deps, const Path &input, const string &kind) {
    const auto name = u8(input) + "\n";
    size_t i = 0;
    bool found = false;
    while ((i = deps.find(name, i)) != string::npos) {
        if (!i || deps[i - 1] == '\n') {
            deps.erase(i, name.size());
            found = true;
        } else {
            i += name.size();
        }
    }
    if (!found)
        fail("precompile", "compiler did not report the expected " + kind + " " + u8(input));
}

string native_dependencies(const Input &unit, const Path &depfile) {
    auto deps = dependencies(depfile, unit.cwd);
    if (!unit.header_unit.empty())
        consume_generated(deps, unit.header_unit, "header unit");
    return deps;
}

void compile(Input &unit, const Plan &p, const Options &opt, const Compiler &cc, Inputs &in,
             const string &compiler) {
    auto start = Clock::now();
    const bool collect_facts = (opt.compile_facts || opt.analyzer_collect_semantic || opt.typed_facts || opt.diagnostic_facts) && !unit.host;
    // Cpp2 facts and dependency identity bind the actual original path.
    auto rel = native_cpp2_source(unit.file)?u8(unit.file):u8(unit.file.lexically_relative(unit.cwd));
    if (rel.starts_with('-') || rel.starts_with('@'))
        rel = "./" + rel;
    auto stamp = unit.obj;
    stamp += ".inputs";
    auto depfile = unit.obj;
    depfile += ".d";
    auto id = hash(Json::array({"native-v5", compiler, u8(unit.cwd), rel, unit.args}).dump());
    if (unit.cpp2)
        id = hash(id + unit.cpp2->key);
    if (!unit.prefix_key.empty())
        id = hash(id + unit.prefix_key);
    id = hash("native-lookup-names/1" + id + unit.namespace_key);
    unit.command = unit.args;
    unit.command.insert(unit.command.end(), {"-c", rel, "-o", u8(unit.obj)});
    std::vector<Path> files{unit.obj};
    if (opt.command == "coverage") {
        auto notes = unit.obj;
        notes.replace_extension(".gcno");
        files.push_back(notes);
    }
    if (opt.command == "check") {
        unit.command = unit.args;
        unit.command.insert(unit.command.end(), {"-fsyntax-only", rel});
        auto receipt = unit.obj;
        receipt += ".checked";
        auto previous = Receipt::load(receipt);
        auto check_id = hash("check-only/" + id);
        if (!opt.force && !collect_facts && previous.id == check_id && previous.dirs == in.directories)
            unit.key = in.key(check_id, previous.deps);
        if (!unit.key.empty() && unit.key == previous.key) {
            unit.hit = true;
            unit.reason = "verified syntax and type check";
        } else {
            // A current full object also proves this frontend invocation succeeded.
            auto compiled = Receipt::load(stamp);
            if (!opt.force && !collect_facts && compiled.id == id && compiled.dirs == in.directories &&
                compiled.key == in.key(id, compiled.deps) && fs::is_regular_file(unit.obj) &&
                file_hash(unit.obj) == compiled.output) {
                unit.key = compiled.key;
                unit.hit = true;
                unit.reason = "verified full compilation";
            } else {
                auto args = unit.command;
                args.insert(args.end(), {"-MD", "-MF", u8(depfile), "-MT", "cx", "-Wdate-time",
                                         "-Wno-error=date-time"});
                if (unit.require_prefix)
                    unit.require_prefix();
                auto calendar = calendar_before();
                unit.messages = compile_source(cc, p.root, unit.cwd, unit.file, args,
                                               "checking " + unit.label, unit.diagnostics, opt,
                                               unit.diagnostic_policy.get(), (collect_facts||native_cpp2_source(unit.file)) ? &unit.compile_facts : nullptr);
                auto deps =
                    dated_inputs(native_dependencies(unit, depfile), unit.messages, unit.cwd, calendar);
                unit.key = in.key(check_id, deps);
                if (!unit.key.empty())
                    Receipt{check_id, in.directories, unit.key, hash("checked"), deps}.save(
                        receipt);
                else if (fs::is_regular_file(receipt))
                    fs::remove(receipt);
                unit.reason = "checked without code generation";
            }
        }
        unit.micros =
            std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
        return;
    }
    auto previous = Receipt::load(stamp);
    if (!opt.force && previous.id.empty() && files.size() == 1)
        previous = Receipt::shared(p.root, id, in.directories);
    bool valid =
        !opt.force && !collect_facts && previous.id == id && previous.dirs == in.directories && files.size() == 1;
    if (valid)
        unit.key = in.key(id, previous.deps);
    if (valid && !unit.key.empty() && previous.key == unit.key && fs::is_regular_file(unit.obj) &&
        file_hash(unit.obj) == previous.output) {
        unit.hit = true;
        unit.reason = "verified dependency closure";
        unit.content = previous.output;
        unit.replay_deps = previous.deps;
    } else if (valid && !unit.key.empty() && restore_action(p.root, unit.key, files)) {
        unit.hit = true;
        unit.reason = "restored verified content";
        unit.content = file_hash(unit.obj);
        unit.replay_deps = previous.deps;
        Receipt{id, in.directories, unit.key, unit.content, previous.deps}.save(stamp);
    } else {
        if (!opt.force && !collect_facts && !previous.id.empty() && files.size() == 1) {
            // The same paths can describe a different invocation. In
            // particular, the PCH digest is part of id. Skip a map only
            // if this invocation already tried the very same paths.
            auto recover = [&](const Receipt &alt) {
                if (alt.id != id || alt.dirs != in.directories ||
                    (valid && alt.deps == previous.deps) || alt.key != in.key(id, alt.deps))
                    return false;
                if (!restore_action(p.root, alt.key, files))
                    return false;
                unit.content = file_hash(unit.obj);
                if (unit.content != alt.output)
                    return false;
                unit.key = alt.key;
                unit.replay_deps = alt.deps;
                unit.hit = true;
                unit.reason = "restored previous dependency closure";
                alt.remember(stamp, previous);
                return true;
            };
            for (unsigned n = 0; n < Receipt::history_limit; ++n) {
                Path slot = stamp;
                slot += ".last" + std::to_string(n);
                auto alt = Receipt::load(slot);
                if (alt.id.empty() || recover(alt))
                    break;
            }
            if (!unit.hit && !valid)
                recover(Receipt::shared(p.root, id, in.directories));
        }
    }
    ResolutionCapture capture(wants_resolutions(opt) && !unit.c_source && !unit.host);
    if (unit.hit && !capture.reusable(p.root, unit.key, unit.file))
        unit.hit = false;
    if (!unit.hit) {
        unit.reason = opt.force                         ? "forced rebuild"
                      : previous.id.empty()             ? "new translation unit"
                      : previous.dirs != in.directories ? "include search paths changed"
                      : previous.id != id
                          ? (unit.prefix.empty() ? "compiler or options changed"
                                                 : "precompiled inputs or compiler options changed")
                      : previous.key == unit.key ? "missing or damaged object"
                                                 : "source or header content changed";
        if (verbose)
            std::osyncstream(std::cerr) << " Compile  " << unit.label << "\n";
        // One frontend invocation generates the object and the complete dependency list.
        // -pipe lets the assembler consume output as the frontend emits it.
        Strings args = unit.command;
        capture.instrument(args);
        if (unit.require_prefix)
            unit.require_prefix();
        args.insert(args.end(), {"-pipe", "-MD", "-MF", u8(depfile), "-MT", "cx", "-Wdate-time",
                                 "-Wno-error=date-time"});
        auto calendar = calendar_before();
        unit.messages = compile_source(cc, p.root, unit.cwd, unit.file, args,
                                       "compiling " + unit.label, unit.diagnostics, opt,
                                       unit.diagnostic_policy.get(), (collect_facts||native_cpp2_source(unit.file)) ? &unit.compile_facts : nullptr);
        auto deps = dated_inputs(native_dependencies(unit, depfile), unit.messages, unit.cwd, calendar);
        unit.content = file_hash(unit.obj);
        unit.key = in.key(id, deps);
        if (unit.key.empty()) {
            // Volatile macros and unrecognized dependency files must never be reused.
            unit.key = hash(id + unit.content + nonce());
            if (fs::exists(stamp))
                fs::remove(stamp);
        } else {
            unit.replay_deps = deps;
            store_action(p.root, unit.key, files);
            Receipt complete{id, in.directories, unit.key, unit.content, deps};
            complete.remember(stamp, previous);
            if (files.size() == 1)
                complete.share(p.root);
        }
        capture.finish(p.root, unit.key, unit.file);
    }
    unit.micros =
        std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
}
// Precompiled prefixes are explicit source semantics for legacy/native
// targets. Never inject one automatically: visibility can change overloads.
struct Prefix {
    string text, identity, closure;
    Path header, binary, editor_header, cwd;
    bool modular = false;
    Path mapper;
    string relative_name(const Path &file) const {
        auto name = u8(file.lexically_relative(cwd));
        if (name.empty() || name.find_first_of(" \t\n\r?") != string::npos)
            fail("precompile", "cannot represent a header unit path in the module mapper");
        return name;
    }
    string mapping(const Path &output) const {
        // GCC adds "./" to a relative -include name. Its tuple reader
        // expects the resolved spelling, even when it contains "..".
        return "./" + relative_name(header) + " " + relative_name(output) + "\n";
    }
    string mapper_arg(const Path &file) const { return "-fmodule-mapper=" + relative_name(file); }
    Strings args;
    std::set<Path> include_dirs;
    size_t consumers = 0;
    std::vector<size_t> waiting;
    bool hit = false, checked = false, recalled = false;
    string expected;
    std::unique_ptr<std::once_flag> guard = std::make_unique<std::once_flag>();
    void demand(const Compiler &cc, const Options &opt, Inputs &in) {
        std::call_once(*guard, [&] {
            if (checked)
                return;
            if (!fs::is_regular_file(binary) || fs::is_symlink(binary) ||
                file_hash(binary) != expected) {
                auto previous = closure;
                auto force = opt;
                force.force = true;
                prepare(cc, force, in);
                if (previous != closure)
                    fail("stale", "precompiled header inputs changed during compilation");
            }
            checked = true;
        });
    }
    long long micros = 0;
    void prepare(const Compiler &cc, const Options &opt, Inputs &in) {
        auto start = Clock::now();
        if (fs::is_symlink(header) || !fs::is_regular_file(header) || read(header) != text)
            write(header, text);
        if (modular) {
            if (!fs::equivalent(cwd / path(relative_name(header)), header))
                fail("precompile", "ambiguous working directory for header unit");
            auto contents = mapping(binary);
            if (fs::is_symlink(mapper) || !fs::is_regular_file(mapper) || read(mapper) != contents)
                write(mapper, contents);
        }
        // Editor processes can outlive this build. A sibling .gch would be
        // selected automatically by GCC even after a later input reversal.
        // Give the compilation database a stable textual include instead.
        if (fs::is_symlink(editor_header) || !fs::is_regular_file(editor_header) ||
            read(editor_header) != text)
            write(editor_header, text);
        auto stamp = header;
        stamp += ".inputs";
        auto prior = Receipt::load(stamp);
        // Recover a previously proven header closure without fetching a
        // large binary. A real compile or analysis will demand the PCH and
        // verify its bytes first. All-object restores need no frontend.
        auto matches = [&](const Receipt &recipe) {
            if (recipe.id != identity || recipe.dirs != in.directories || recipe.key.empty() ||
                recipe.key != in.key(identity, recipe.deps))
                return false;
            closure = recipe.key;
            expected = recipe.output;
            return true;
        };
        hit = !opt.force && matches(prior);
        if (!opt.force && !hit && !prior.id.empty()) {
            for (unsigned n = 0; n < Receipt::history_limit; ++n) {
                Path slot = stamp;
                slot += ".last" + std::to_string(n);
                auto alt = Receipt::load(slot);
                if (alt.id.empty())
                    break;
                if (matches(alt)) {
                    hit = true;
                    recalled = true;
                    break;
                }
            }
        }
        if (!hit) {
            auto out = binary;
            out += ".tmp-" + nonce();
            auto dep = header;
            dep += ".d";
            auto command = args;
            if (cc.clang)
                command.insert(command.end(), {"-Xclang", "-fno-pch-timestamp"});
            command.insert(command.end(), {"-c", "-x", "c++-header", "-MD", "-MF", u8(dep), "-MT",
                                           "cx", "-Werror=date-time"});
            auto writing = out;
            writing += ".mapper";
            try {
                if (modular) {
                    // Compile through a separate producer map. No unverified
                    // CMI is ever exposed at the consumer path.
                    write(writing, mapping(out));
                    command.insert(command.end(), {mapper_arg(writing), "-Mno-modules",
                                                   "./" + relative_name(header)});
                } else {
                    command.insert(command.end(), {u8(header), "-o", u8(out)});
                }
                auto result = run_process(cc.exe, command, cwd);
                if (result.status)
                    fail("precompile",
                         "preparing shared C++ headers failed\n" + result.err + result.out);
                if (!result.err.empty())
                    std::osyncstream(std::cerr) << result.err;
                auto deps = dependencies(dep, cwd);
                if (modular) {
                    consume_generated(deps, cwd / path(relative_name(writing)),
                                      "header unit mapper");
                    fs::remove(writing);
                    if (fs::is_symlink(out) || !fs::is_regular_file(out))
                        fail("precompile", "compiler did not write the header unit");
                }
                closure = in.key(identity, deps);
                if (closure.empty())
                    fail("precompile", "cannot verify header dependency set");
                fs::rename(out, binary);
                expected = file_hash(binary);
                Receipt{identity, in.directories, closure, expected, deps}.remember(stamp, prior,
                                                                                    true);
                checked = true;
            } catch (...) {
                std::error_code ignored;
                fs::remove(out, ignored);
                if (modular)
                    fs::remove(writing, ignored);
                throw;
            }
        }
        micros =
            std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
    }
};
struct PrefixText {
    string text;
    std::set<Path> include_dirs;
};
PrefixText prefix_text(const Json &config, const Path &root) {
    PrefixText result;
    static const std::regex library(R"(^<[A-Za-z0-9][A-Za-z0-9_./+-]*>$)");
    for (auto &name : config.at("headers").get<Strings>()) {
        if (std::regex_match(name, library) && name.find("..") == string::npos)
            result.text += "#include " + name + "\n";
        else {
            auto file = local(root, name, "native.precompile.headers");
            if (!fs::is_regular_file(file) || u8(file).find_first_of("\"\\\n\r") != string::npos)
                fail("precompile", "invalid project header " + name);
            result.text += "#include \"" + u8(file) + "\"\n";
            result.include_dirs.insert(file.parent_path());
        }
    }
    return result;
}

// A little-endian x86-64 COFF object containing exactly one RT_MANIFEST.
// The XML stays data. No project-controlled resource compiler or preprocessor
// runs. IMAGE_REL_AMD64_ADDR32NB resolves the manifest's RVA at final link.
static string manifest_coff(const string &xml, bool dll) {
    if (xml.empty() || xml.size() > (1u << 22) || xml.find('\0') != string::npos)
        fail("manifest", "a Windows manifest must contain 1 to 4194304 UTF-8 bytes");
    const size_t data = 20 + 40;
    const size_t rdata = 3 * 24 + 16;
    const auto size = (rdata + xml.size() + 3) & ~size_t(3);
    const auto reloc = data + size;
    const auto sym = reloc + 10;
    string bytes(sym + 18 + 4, '\0');
    auto put = [&](size_t offset, size_t value, size_t width = 4) {
        for (size_t i = 0; i < width; ++i)
            bytes.at(offset + i) = static_cast<char>((value >> (8 * i)) & 0xff);
    };
    put(0, 0x8664, 2);
    put(2, 1, 2);
    put(8, sym);
    put(12, 1);
    bytes.replace(20, 5, ".rsrc");
    put(36, size);
    put(40, data);
    put(44, reloc);
    put(52, 1, 2);
    put(56, 0x40300040);
    for (unsigned i = 0; i < 3; ++i) {
        auto pos = data + 24 * i;
        put(pos + 14, 1, 2);
        put(pos + 16, i == 0 ? 24 : i == 1 ? (dll ? 2 : 1) : 0x0409);
        put(pos + 20, 24 * (i + 1) | (i < 2 ? 0x80000000u : 0u));
    }
    put(data + 72, rdata);
    put(data + 76, xml.size());
    bytes.replace(data + rdata, xml.size(), xml);
    put(reloc, 72);
    put(reloc + 8, 3, 2);
    bytes.replace(sym, 5, ".rsrc");
    put(sym + 12, 1, 2);
    put(sym + 16, 3, 1);
    put(sym + 18, 4);
    return bytes;
}

static Json native_target(const Json &native, const string &target) {
    auto result = native.value("target", Json::object()).value(target, Json::object());
    if (target != "windows-x64-gnu" &&
        (result.contains("stackSize") || result.contains("manifest")))
        fail("native", "stack-size and manifest require the Windows x64 target");
    return result;
}
// The project requests a named SDK facility, never an arbitrary outside path.
// The SDK directory is selected by the compiler pin and audited again at link.
struct CxcInputs {
    Path directory;
    Strings link;
    std::map<string, string> digests;
};
CxcInputs cxc_inputs(const Compiler &cc) {
    if (cc.family != "cxc" || !cc.target_root.empty())
        fail("sdk", "CXC bootstrap components require the hosted CXC toolchain");
    const auto prefix = cc.exe.parent_path().parent_path();
    const auto index = local(prefix, "share/cxc/sdk.json", "CXC SDK inventory");
    if (!fs::is_regular_file(index) || fs::is_symlink(index))
        fail("sdk", "missing CXC SDK inventory");
    const auto manifest = Json::parse(read(index));
#ifdef _WIN32
    const string os = "windows", executable = "bin/cxc.exe";
#else
    const string os = "linux", executable = "bin/cxc";
#endif
    if (manifest.value("schema", "") != "cxc.sdk.v1" || manifest.value("host", "") != os ||
        manifest.value("triple", "") != cc.triple)
        fail("sdk", "CXC SDK does not match the host compiler");
    const auto &files = manifest.at("files");
    const string frontend = manifest.at("frontend");
    if (files.value(executable, "") != cc.driver_digest ||
        files.value(frontend, "") != cc.frontend_digest ||
        !fs::equivalent(local(prefix, frontend, "CXC frontend"), cc.frontend) ||
        file_hash(cc.exe) != cc.driver_digest || file_hash(cc.frontend) != cc.frontend_digest)
        fail("sdk", "CXC SDK driver or frontend has changed");
    const string relative = "lib/cxc-bootstrap/inputs.json";
    const auto data = local(prefix, relative, "CXC bootstrap inputs");
    if (!fs::is_regular_file(data) || fs::is_symlink(data))
        fail("sdk", "CXC SDK does not contain bootstrap inputs");
    const auto raw = read(data);
    if (hash(raw) != files.value(relative, ""))
        fail("sdk", "CXC bootstrap inventory has changed");
    const auto inputs = Json::parse(raw);
    if (inputs.value("schema", "") != "cxc.bootstrap.inputs.v1" || inputs.value("target", "") != os)
        fail("sdk", "incompatible CXC bootstrap inventory");
    CxcInputs result{data.parent_path(), inputs.at("link").get<Strings>(), {}};
    if (result.link.empty() || result.link.front() != "gnu_main.o")
        fail("sdk", "missing CXC hosted entry point");
    Strings names = result.link;
    names.emplace_back("cppgm_builtin_host_config.h");
    if (names.size() != inputs.at("sha256").size())
        fail("sdk", "inconsistent CXC bootstrap inventory");
    static const std::regex library(R"(^[a-zA-Z0-9_+][a-zA-Z0-9_.+-]*\.(o|a)$)");
    for (const auto &name : names) {
        if ((name != names.back() && !std::regex_match(name, library)) ||
            result.digests.contains(name))
            fail("sdk", "invalid or duplicate CXC bootstrap input");
        const auto path = local(result.directory, name, "CXC bootstrap input");
        if (!fs::is_regular_file(path) || fs::is_symlink(path) ||
            (result.digests[name] = file_hash(path)) != inputs.at("sha256").value(name, ""))
            fail("sdk", "changed CXC bootstrap input " + name);
    }
    return result;
}
struct NativeBuild {
    const Plan &plan;
    const Plan &original;
    const Compiler &cc;
    const Options &opt;
    std::vector<Input> inputs;
    std::map<string, size_t> unique;
    std::map<string, std::vector<size_t>> units;
    std::map<string, Path> products;
    std::map<string, Path> generated_dirs;
    std::map<string, Json> completed_generators;
    std::map<string, string> link_state;
    std::map<string, Json> link_details;
    std::map<string, Strings> link_commands;
    std::map<string, string> product_hashes;
    std::unordered_map<string, Path> source_paths;
    string link_environment;
    std::map<string, Prefix> prefixes;
    Json pch = Json::array();
    double prefix_span_ms = 0;
    size_t early_units = 0;
    void prepare_group(Prefix &prefix, const std::vector<size_t> &order, Inputs &in) {
        prefix.prepare(cc, opt, in);
        if (opt.command == "trace" || opt.command == "expand" || opt.command == "inspect" ||
            opt.command == "lsp" || opt.command == "query" || opt.command == "diff" ||
            opt.command == "doc")
            prefix.demand(cc, opt, in);
        if (!prefix.hit || verbose)
            std::osyncstream(std::cerr) << (prefix.hit ? " Reusing" : "     PCH") << "  "
                                   << prefix.consumers << " translation units\n";
        // Bind every key before any consumer can request a lazy integrity
        // check. Repairing a damaged PCH may replace its closure.
        for (auto rank : prefix.waiting) {
            auto &input = inputs.at(order.at(rank));
            input.prefix_key = prefix.closure;
            input.require_prefix = [this, &prefix, &in] { prefix.demand(cc, opt, in); };
            if (prefix.modular) {
                input.header_unit = prefix.cwd / path(prefix.relative_name(prefix.binary));
                input.args.insert(input.args.end(),
                                  {prefix.mapper_arg(prefix.mapper), "-Mno-modules", "-include",
                                   prefix.relative_name(prefix.header)});
            } else if (cc.clang)
                input.args.insert(input.args.end(), {"-include-pch", u8(prefix.binary)});
            else
                input.args.insert(input.args.end(), {"-include", u8(prefix.header), "-fpch-deps",
                                                     "-Werror=invalid-pch"});
        }
    }
    string compiler;
    Path base;
    explicit NativeBuild(const Plan &p, const Compiler &c, const Options &o, const Plan &source)
        : plan(p), original(source), cc(c), opt(o) {
        compiler = hash(Json::array({cc.data(), u8(cc.exe), file_hash(cc.exe)}).dump());
        if (native_strict_request(opt)) compiler=hash(compiler+"native-runtime-scope-v1");
        base = artifact(p.root, "native/" + compiler.substr(0, 12), "native build");
        fs::create_directories(base / "obj");
    }
    void prepare_generators() {
        // The namespace consumed by the actual compile must be observed only
        // after expected future generated sources exist. Scope the transition
        // to outputs of the validated selected generator graphs.
        for (const auto &name : plan.order) {
            const auto &node = plan.nodes.at(name);
            if ((!node.registry.is_null() && !imported_source(node)) || node.is_host ||
                !node.cfg.contains("native"))
                fail("native", "explicit source sets require local targets");
            const auto &n = node.cfg.at("native");
            (void)cx_test_target(n);
            (void)native_api_configuration(n);
            (void)relative_dir(plan.root, n.value("directory", "."));
            const auto *generators = native_generators(n, opt.release);
            if (!generators)
                continue;
            if (!opt.allow_tools)
                fail("tools-not-allowed", "generator execution requires --allow-tools");
            const auto graph = generator_plan(plan.root, *generators);
            Json remaining = {{"actions", Json::array()}};
            for (auto action : graph.at("actions")) {
                action.erase("source");
                const auto id = action.at("id").get<string>();
                if (const auto previous = completed_generators.find(id);
                    previous != completed_generators.end()) {
                    if (previous->second != action)
                        fail("generator", "conflicting declarations of generator action " + id);
                    continue;
                }
                Json dependencies = Json::array();
                for (const auto &dependency : action.at("dependsOn"))
                    if (!completed_generators.contains(dependency.get<string>()))
                        dependencies.push_back(dependency);
                action["dependsOn"] = std::move(dependencies);
                remaining["actions"].push_back(std::move(action));
            }
            if (!remaining.at("actions").empty()) {
                const auto pending_plan = generator_plan(plan.root, remaining);
                std::set<Path> outputs;
                for (const auto &action : pending_plan.at("actions"))
                    for (const auto &output : action.at("outputs"))
                        outputs.insert(path(output.get<string>()));
                auto snapshot = [&] {
                    try {
                        return native_generator_namespace::Guard(plan.root, outputs,
                            [](const Path &file) { return file_identity(u8(file)); },
                            [](const Path &file) {
                                // file_identity starts with stable device/inode
                                // or volume/file-index fields, followed by times.
                                auto id = file_identity(u8(file));
#ifdef _WIN32
                                constexpr int stable_fields = 3;
#else
                                constexpr int stable_fields = 2;
#endif
                                size_t end = 0;
                                for (int i = 0; i < stable_fields; ++i) {
                                    end = id.find(':', end);
                                    if (end == string::npos) return string{};
                                    if (i + 1 < stable_fields) ++end;
                                }
                                return id.substr(0, end);
                            });
                    } catch (const std::exception &error) {
                        fail("stale", string("cannot observe generator workspace names: ") + error.what());
                    }
                }();
                const auto report = run_generators(plan.root, pending_plan, opt);
                if (!report.value("ok", false)) {
                    internal::Failure error("generator", "a declared generator failed; generated sources were not consumed");
                    error.evidence = {{"schema", "cx-generated-run/1"}, {"report", report}};
                    throw error;
                }
                bool unchanged = false;
                try {
                    unchanged = snapshot.matches();
                } catch (const std::exception &error) {
                    fail("stale", string("cannot observe generator workspace names: ") + error.what());
                }
                if (!unchanged)
                    fail("stale", "undeclared workspace include names changed during native generation");
                for (const auto &action : graph.at("actions")) {
                    for (const auto &output : action.at("outputs")) {
                        const auto file = local(plan.root, output.get<string>(), "native.generators.outputs");
                        if (!fs::is_regular_file(file) || fs::is_symlink(file))
                            fail("generator", "generator did not produce its declared file: " + output.get<string>());
                    }
                    auto descriptor = action;
                    descriptor.erase("source");
                    completed_generators.emplace(action.at("id").get<string>(), std::move(descriptor));
                }
            }
        }
    }
    void add(const Node &node, Inputs &in) {
        if ((!node.registry.is_null() && !imported_source(node)) || node.is_host ||
            !node.cfg.contains("native"))
            fail("native", "explicit source sets require local targets");
        const auto &n = node.cfg.at("native");
        (void)cx_test_target(n);
        (void)native_api_configuration(n);
        const auto diagnostic_policy = std::make_shared<DiagnosticPatternPolicy>(
            diagnostic_pattern_policy(node.cfg, plan.root, node.dir / "cx.toml"));
        auto cwd = relative_dir(plan.root, n.value("directory", "."));
        auto shared = n.value("common", Json::object());
        string profile = opt.release ? "release" : "dev";
        auto mode = n.value(profile, Json::object());
        Strings flags = {string("-std=") + (n.value("gnu", false) ? "gnu++" : "c++") +
                             node.cfg.at("cpp").dump(),
                         "-fdiagnostics-color=never"};
        cc.runtime_flags(flags);
        if (native_cxc_sdk(cc)) flags.insert(flags.end(), {"-nostdinc", "-nostdinc++",
                                                             native_sdk_sysroot_argument(cc.native_sdk_discovery)});
        if (native_strict_request(opt)) flags.push_back("--strict");
        upstream_flags(flags, original, original.nodes.at(node.id), n.at("kind") == "test", cc.family);
        append_options(flags, shared, plan.root, cwd);
        append_options(flags, native_target(n, plan.target.id).value("common", Json::object()),
                       plan.root, cwd);
        append_options(flags, mode, plan.root, cwd);
        if (!n.contains("common") && !n.contains(profile)) {
            if (opt.release)
                flags.insert(flags.end(), {"-O2", "-DNDEBUG"});
            else
                flags.insert(flags.end(), {"-O0", "-g1"});
        }
        if (opt.split_debug)
            flags.emplace_back("-g");
        if (n.contains("sdkComponent")) {
            if (n.at("sdkComponent") == "core-headers") {
                if(!native_cxc_sdk(cc))fail("sdk","public Core headers require Native CXCfronted");
                native_sdk_append_core_headers(flags,cc.native_sdk_discovery);
            } else if (n.at("sdkComponent") == "cxc-host-config") {
                auto sdk = cxc_inputs(cc);
                flags.emplace_back("-I" + u8(sdk.directory));
            } else if (n.at("kind") != "app" || cc.family != "cxc")
                fail("sdk", "cxc-driver requires a hosted CXC application");
        }
        if (n.value("reproducible", false)) {
            flags.emplace_back("-ffile-prefix-map=" + u8(plan.root) + "=/cx/source");
            if (cc.family == "cxc")
                flags.emplace_back("-ffile-prefix-map=" + u8(cc.exe.parent_path().parent_path()) +
                                   "=/cx/sdk");
        }
        if (n.contains("generateHeader")) {
            const auto &gen = n.at("generateHeader");
            auto key = u8(cwd) + gen.dump();
            if (!generated_dirs.contains(key))
                generated_dirs[key] = generated(plan, opt, cwd, gen, in, compiler);
            flags.emplace_back("-I" + u8(generated_dirs.at(key).lexically_relative(cwd)));
        }
        if (opt.strict || opt.deny_warnings ||
            node.cfg.value("diagnostics", Json::object()).value("strict", false))
            flags.insert(flags.end(), {"-Wall", "-Wextra", "-Wpedantic", "-Wconversion", "-Wshadow",
                                       "-Werror", "-fdiagnostics-parseable-fixits"});
        if (opt.checked_examples) {
            flags.emplace_back("-Wno-unknown-attributes");
            auto include = this_exe().parent_path().parent_path() / "support";
            if (fs::is_directory(include))
                flags.insert(flags.end(), {"-isystem", u8(include)});
        }
        if (node.cfg.contains("safety")) {
            auto args = safety_flags(node, cc);
            flags.insert(flags.end(), args.begin(), args.end());
        }
        if (opt.asan)
            flags.insert(flags.end(), {"-fsanitize=address", "-fno-omit-frame-pointer"});
        if (opt.ubsan)
            flags.insert(flags.end(), {"-fsanitize=undefined", "-fno-sanitize-recover=undefined"});
        if (opt.tsan)
            flags.emplace_back("-fsanitize=thread");
        if (opt.command == "coverage") {
            if (cc.clang)
                fail("coverage", "gcov requires GCC");
            flags.push_back("--coverage");
        }
        if (opt.command == "profile")
            flags.push_back("-pg");
        if (n.at("kind") == "shared")
            flags.push_back("-fPIC");
        std::set<string> seen;
        std::map<string, PrefixText> prefixes_by_file;
        auto source_list = native_sources(n, opt.release).get<Strings>();
        const std::set<string> declared(source_list.begin(), source_list.end());
        const bool header_units = n.contains("precompile") && n.value("modules", false);
        if (header_units && cc.clang)
            fail("precompile", "native header units require CXC or GCC");
        if (header_units && node.cfg.at("cpp").get<int>() < 20)
            fail("precompile", "native header units require C++20 or newer");
        if (n.contains("precompile")) {
            const auto &config = n.at("precompile");
            if (config.is_object()) {
                auto text = prefix_text(config, plan.root);
                for (auto &file : source_list)
                    prefixes_by_file[file] = text;
                for (auto &excluded : config.value("exclude", Strings{}))
                    if (!prefixes_by_file.erase(excluded))
                        fail("precompile", "unknown or duplicate exclusion " + excluded);
            } else
                for (auto &group : config) {
                    auto text = prefix_text(group, plan.root);
                    for (auto &file : group.at("sources").get<Strings>()) {
                        if (!declared.contains(file))
                            fail("precompile", "unknown consumer " + file);
                        if (!prefixes_by_file.emplace(file, text).second)
                            fail("precompile", "multiple prefixes for " + file);
                    }
                }
        }
        for (const auto &source : source_list) {
            if (!seen.insert(source).second)
                fail("native", "duplicate source " + source);
            auto [position, inserted] = source_paths.try_emplace(source);
            if (inserted) {
                position->second = local(plan.root, source, "native.sources");
                if (!fs::is_regular_file(position->second))
                    fail("source", "not a regular file: " + source);
            }
            const auto &file = position->second;
            Input inp;
            inp.id = node.id;
            inp.diagnostic_policy = diagnostic_policy;
            inp.cwd = cwd;
            inp.file = file;
            inp.label = source;
            inp.args = flags;
            bool c_source = file.extension() == ".c" && !n.value("cxxForC", false);
            inp.c_source = c_source;
            inp.host = node.is_host;
            if (c_source) {
                inp.args[0] = string("-std=") + (n.value("gnuC", false) ? "gnu" : "c") +
                              std::to_string(n.value("cStandard", 17));
                inp.args.insert(inp.args.end(), {"-x", "c"});
            } else {
                language_flags(inp.args, cc, node.cfg);
                if (n.value("modules", false) && !cc.clang)
                    inp.args.emplace_back("-fmodules");
                // The built-in Cpp2 frontend is selected by the original
                // source suffix; forcing -x c++ would select the wrong grammar.
                if(!native_cpp2_source(file))inp.args.insert(inp.args.end(), {"-x", "c++"});
            }
            if (n.contains("perFile") && n.at("perFile").contains(source))
                append_options(inp.args, n.at("perFile").at(source), plan.root, cwd);
            auto override_key = opt.release ? "perFileRelease" : "perFileDev";
            if (n.contains(override_key) && n.at(override_key).contains(source))
                append_options(inp.args, n.at(override_key).at(source), plan.root, cwd);
            wasm_compile(cc, inp.args, !c_source);
            const bool capture = enforce_safety(inp.args, opt, cc, node);
            if(file.extension()==".h2")
                fail("cpp2","the current built-in Cpp2 scope accepts individual .cpp2 sources, not .h2 headers");
            if(native_cpp2_source(file)) {
                if(!native_cxc_sdk(cc)||!native_cpp2_capability(cc.native_sdk_discovery)||
                   opt.cpp2_index_replay||!native_cpp2_source_extent(file))
                    fail("cpp2","built-in Native Cpp2 requires a bounded original local source and current CXCfronted SDK");
                if(prefixes_by_file.contains(source))
                    fail("cpp2","the current built-in Cpp2 scope does not admit precompiled headers");
            }
            // A shared prefix can grant permissions only within its owner.
            // Attach evidence paths after deriving stable artifact names.
            auto identity = hash(Json::array({u8(cwd), u8(file), inp.args}).dump());
            if (inp.cpp2)
                identity = hash(identity + inp.cpp2->key);
            if (capture)
                identity = hash(Json::array({"audit", node.id, identity}).dump());
            if (auto selected = prefixes_by_file.find(source); selected != prefixes_by_file.end()) {
                if (c_source)
                    fail("precompile", "C++ prefix requested for C source " + source);
                const auto &preamble = selected->second.text;
                inp.prefix =
                    hash(Json::array({header_units ? "native-header-unit-v1" : "native-pch-v2",
                                      compiler, u8(cwd), inp.args, preamble})
                             .dump());
                if (capture)
                    inp.prefix = hash(Json::array({"audit", node.id, inp.prefix}).dump());
                identity = hash(identity + inp.prefix);
                if (!prefixes.contains(inp.prefix)) {
                    Prefix prefix;
                    prefix.text = preamble;
                    prefix.include_dirs = selected->second.include_dirs;
                    prefix.identity = inp.prefix;
                    prefix.args = inp.args;
                    prefix.cwd = cwd;
                    auto language = std::find(prefix.args.begin(), prefix.args.end(), "-x");
                    if (language != prefix.args.end())
                        prefix.args.erase(language, language + 2);
                    prefix.header = local(base, "pch/" + inp.prefix.substr(0, 26) + ".hpp",
                                          "precompiled header");
                    if (capture)
                        attach_safety_report(prefix.args, opt, node, prefix.header, cwd);
                    prefix.editor_header = prefix.header;
                    prefix.editor_header += ".text.hpp";
                    prefix.binary = prefix.header;
                    prefix.modular = header_units;
                    if (header_units) {
                        prefix.binary += ".gcm";
                        prefix.mapper = prefix.header;
                        prefix.mapper += ".mapper";
                    } else
                        prefix.binary += cc.clang ? ".pch" : ".gch";
                    prefixes.emplace(inp.prefix, std::move(prefix));
                }
            }
            // A per-TU random seed must not split the shared header group.
            if (n.value("reproducible", false) && !cc.clang) {
                inp.args.emplace_back("-frandom-seed=" + hash(source).substr(0, 16));
                identity = hash(identity + inp.args.back());
            }
            auto [it, added] = unique.emplace(identity, inputs.size());
            if (added) {
                if (capture)
                    attach_safety_report(inp.args, opt, node, inp.file, cwd);
                if (!inp.prefix.empty())
                    ++prefixes.at(inp.prefix).consumers;
                auto object_name = "obj/" + identity.substr(0, 26);
                if (n.value("reproducible", false) &&
                    (n.at("kind") == "static" ||
                     (plan.target.os == "windows" && n.at("kind") == "objects"))) {
                    // ar preserves member basenames. Keep include, workspace and SDK paths
                    // out of those names even when two sources share a basename.
                    object_name += "/" + hash(source).substr(0, 26);
                }
                inp.obj = local(base, object_name + ".o", "object path");
                if (inp.obj.parent_path() != base / "obj")
                    fs::create_directories(inp.obj.parent_path());
                inputs.push_back(std::move(inp));
            }
            units[node.id].push_back(it->second);
        }
        if (n.contains("perFile"))
            for (auto &[key, _] : n.at("perFile").items())
                if (!seen.contains(key))
                    fail("native", "perFile refers to an absent source: " + key);
    }
    void link(const Node &member) {
        const auto &n = member.cfg.at("native");
        auto kind = n.at("kind").get<string>();
        string name = n.value("output", kind == "static"   ? "lib" + member.alias + ".a"
                                        : kind == "shared" ? "lib" + member.alias + ".so"
                                                           : member.alias);
        name = n.value(opt.release ? "outputRelease" : "outputDev", name);
        if (cc.wasm && (kind == "app" || kind == "test" || kind == "bench") &&
            !name.ends_with(".wasm"))
            name += ".wasm";
        const bool pe = plan.target.os == "windows";
        if (pe) {
            if ((kind == "app" || kind == "test" || kind == "bench") && !name.ends_with(".exe"))
                name += ".exe";
            if (kind == "objects" && !name.ends_with(".a"))
                name += ".a";
            if (kind == "shared") {
                if (name.ends_with(".so"))
                    name.resize(name.size() - 3);
                if (!name.ends_with(".dll"))
                    name += ".dll";
            }
        }
        auto dir =
            local(base, "bin/" + member.alias + (opt.release ? "/release" : "/dev"), "output");
        fs::create_directories(dir);
        auto out = local(dir, name, "native.output");
        auto staging = local(dir, name + ".pending", "pending product");
        // A partial PE link can detach SEH unwind entries from their COMDAT
        // code. Keep COFF members intact until the final link. Whole-archive
        // also retains translation units whose only effect is initialization.
        bool coff_group = kind == "objects" && plan.target.os == "windows";
        bool archive = kind == "static" || coff_group;
        auto driver = archive
                          ? (cc.wasm                  ? binary(cc.target_root / "bin/llvm-ar")
                             : windows_cross(cc)      ? mingw_tool(cc.target_root, "ar")
                             : cc.target_root.empty() ? tool("ar")
                                                      : cc.target_root / "bin/aarch64-linux-gnu-ar")
                          : cc.exe;
        Strings args;
        if (archive)
            args = {"rcsD", u8(staging)};
        if (kind == "shared")
            args.insert(args.end(),
                        {"-shared", pe ? "-Wl,--export-all-symbols" : "-Wl,-soname," + name});
        if (kind == "objects" && !coff_group)
            args.insert(args.end(), {"-r", "-nostdlib"});
        Strings keys, ordered_libraries;
        for (auto idx : units.at(member.id)) {
            auto &item = inputs.at(idx);
            // The linker sees ordered paths and object bytes. Source-only edits
            // that reproduce identical bytes do not change its input.
            args.emplace_back(u8(item.obj));
            keys.push_back(item.content);
        }
        if (coff_group) {
            std::set<string> included;
            auto gather = [&](auto &&self, const Node &part) -> void {
                if (!included.insert(part.id).second)
                    return;
                const auto &config = part.cfg.at("native");
                auto ordered = config.value("linkOrder", part.deps);
                auto extra = config.value("orderOnly", Strings{});
                std::set<string> names(ordered.begin(), ordered.end());
                names.insert(extra.begin(), extra.end());
                if (names != std::set<string>(part.deps.begin(), part.deps.end()))
                    fail("link", "linkOrder must cover the declared dependencies of " + part.id);
                for (const auto &id : ordered) {
                    const auto &child = plan.nodes.at(id);
                    if (child.cfg.at("native").at("kind") != "objects")
                        fail("link",
                             "link non-object dependency " + id + " on the final Windows target");
                    if (included.contains(id))
                        continue;
                    for (auto idx : units.at(id)) {
                        const auto &item = inputs.at(idx);
                        args.push_back(u8(item.obj));
                        keys.push_back(item.content);
                    }
                    self(self, child);
                }
            };
            gather(gather, member);
        }
        if (!archive) {
            auto requested = n.value("linkOrder", member.deps);
            std::set<string> seen;
            for (auto &dep : n.value("orderOnly", Strings{})) {
                if (std::find(member.deps.begin(), member.deps.end(), dep) == member.deps.end() ||
                    std::find(requested.begin(), requested.end(), dep) != requested.end() ||
                    !seen.insert(dep).second)
                    fail("link", "orderOnly must be a separate declared dependency: " + dep);
            }
            for (auto &dep : requested) {
                if (std::find(member.deps.begin(), member.deps.end(), dep) == member.deps.end())
                    fail("link", "linkOrder needs declared dependency " + dep);
                auto lib = products.at(dep);
                bool whole = plan.target.os == "windows" &&
                             plan.nodes.at(dep).cfg.at("native").at("kind") == "objects";
                if (whole)
                    args.emplace_back("-Wl,--whole-archive");
                args.push_back(u8(lib));
                ordered_libraries.push_back(dep);
                if (whole)
                    args.emplace_back("-Wl,--no-whole-archive");
                keys.push_back(product_hashes.at(dep));
                seen.insert(dep);
                if (!pe && plan.nodes.at(dep).cfg.at("native").at("kind") == "shared")
                    args.push_back("-Wl,-rpath,$ORIGIN/" +
                                   u8(lib.parent_path().lexically_relative(dir)));
            }
            for (auto &dep : member.deps)
                if (!seen.contains(dep))
                    fail("link", "missing " + dep + " from linkOrder");
            if (n.value("sdkComponent", "") == "cxc-driver") {
                const auto sdk = cxc_inputs(cc);
                for (const auto &name : sdk.link) {
                    // CX emits the PE resource from this project's manifest.
                    if (name == "manifest.o")
                        continue;
                    args.emplace_back(u8(sdk.directory / name));
                    keys.emplace_back(sdk.digests.at(name));
                }
            }
            auto target_options = native_target(n, plan.target.id);
            if (plan.target.id == "windows-x64-gnu" && kind != "objects") {
                args.emplace_back("-Wl,--no-insert-timestamp");
                if (target_options.contains("stackSize"))
                    args.emplace_back("-Wl,--stack," + target_options.at("stackSize").dump());
                if (target_options.contains("manifest")) {
                    auto source =
                        local(plan.root, target_options.at("manifest"), "native.target.manifest");
                    auto data = manifest_coff(read(source), kind == "shared");
                    auto key = hash(data);
                    auto resource = local(base, "obj/" + key + ".res.o", "Windows resource");
                    if (!fs::is_regular_file(resource) || file_hash(resource) != key)
                        write(resource, data);
                    args.emplace_back(u8(resource));
                    keys.push_back(key);
                }
            }
            cc.runtime_flags(args);
            if (native_cxc_sdk(cc))
                args.insert(args.end(), {"--linker=cxclinker",
                                         native_sdk_sysroot_argument(cc.native_sdk_discovery)});
            if (kind != "objects")
                wasm_link(cc, args, kind == "app");
            else if (cc.wasm)
                args.insert(args.end(), {"--no-default-config", "--target=" + cc.wasm->triple});
            Strings native_links = n.value("link", Strings{});
            if (kind != "objects" &&
                upstream_threads(original, original.nodes.at(member.id), kind == "test"))
                native_links.emplace_back("-pthread");
            for (const auto &extra : n.value(opt.release ? "linkRelease" : "linkDev", Strings{}))
                native_links.push_back(extra);
            for (const auto &extra : target_options.value("link", Strings{}))
                native_links.push_back(extra);
            for (auto &opt : native_links) {
                validate_native_option(opt, true);
                args.push_back(opt);
            }
            if (!cc.clang && std::any_of(plan.nodes.begin(), plan.nodes.end(), [](const auto &kv) {
                    return kv.second.cfg.contains("requires") &&
                           kv.second.cfg.at("requires").value("contracts", false);
                }))
                args.emplace_back("-fcontracts");
            if (opt.asan)
                args.push_back("-fsanitize=address");
            if (opt.ubsan)
                args.push_back("-fsanitize=undefined");
            if (opt.tsan)
                args.push_back("-fsanitize=thread");
            if (opt.command == "profile")
                args.push_back("-pg");
            if (opt.command == "coverage")
                args.push_back("--coverage");
            args.insert(args.end(), {"-o", u8(staging)});
        }
        Strings strip;
        if (opt.static_runtime && kind == "app")
            args.insert(args.end(), {"-static-libstdc++", "-static-libgcc"});
        if (cc.wasm && n.value("strip", false)) {
            if (archive || n.contains("stripSections"))
                fail("wasm", "the WebAssembly pack only strips final programs");
            args.emplace_back("-Wl,--strip-all");
        } else if (n.value("strip", false) && !opt.split_debug) {
            strip = {"--strip-all"};
            for (auto &s : n.value("stripSections", Strings{}))
                strip.push_back("--remove-section=" + s);
        }
        auto link_options = opt;
        if (!archive && cps_link_arguments(args, original, original.nodes.at(member.id), cc.family, kind == "test"))
            link_options.force = true;
        auto report = link_product(plan.root, cc, link_options, link_environment, out, driver, args, keys,
                                   archive ? "static" : kind, strip);
        if (!archive) stage_cps_runtime(original, original.nodes.at(member.id), out, kind == "test");
        if (pe && !archive) {
            // PE searches relative to the executable. Include DLLs imported
            // by other DLLs even when the app only links their public owner.
            std::set<string> visited;
            std::map<string, Path> files;
            auto collect = [&](auto &&walk, const Node &parent) -> void {
                const auto &cfg = parent.cfg.at("native");
                for (auto &id : cfg.value("linkOrder", parent.deps)) {
                    if (!visited.insert(id).second)
                        continue;
                    auto &child = plan.nodes.at(id);
                    if (child.cfg.at("native").at("kind") != "shared")
                        continue;
                    const auto &lib = products.at(id);
                    auto key = u8(lib.filename());
                    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char ch) {
                        return static_cast<char>(std::tolower(ch));
                    });
                    if (!files.emplace(key, lib).second)
                        fail("link", "conflicting Windows DLLs named " + key);
                    walk(walk, child);
                }
            };
            collect(collect, member);
            for (const auto &[key, lib] : files) {
                auto copy = dir / lib.filename();
                if (copy == out || fs::is_symlink(copy))
                    fail("link", "invalid DLL destination " + key);
                if (!fs::exists(copy) || file_hash(copy) != file_hash(lib))
                    write(copy, read(lib));
            }
            stage_pe_runtime(cc, out);
        }
        if (coff_group)
            report.details["representation"] = "coff-archive";
        product_hashes.at(member.id) = report.digest;
        link_state.at(member.id) = report.status;
        report.details["libraries"] = member.deps;
        // Match the actual linker operands, including repeats. Order-only
        // prerequisites and archive construction do not add library operands.
        report.details["orderedLibraries"] = std::move(ordered_libraries);
        link_details.at(member.id) = std::move(report.details);
        args.insert(args.begin(), u8(driver));
        link_commands.at(member.id) = args;
        products.at(member.id) = out;
    }
    void schedule(Inputs &in, bool produce) {
        std::vector<size_t> order(inputs.size());
        std::iota(order.begin(), order.end(), 0);
        std::vector<Strings> users(inputs.size());
        std::map<string, size_t> remaining;
        std::map<string, Strings> dependent;
        for (auto &[name, indices] : units) {
            auto &deps = plan.nodes.at(name).deps;
            remaining[name] = indices.size() + deps.size();
            for (auto &dep : deps)
                dependent[dep].push_back(name);
            for (auto idx : indices)
                users[idx].push_back(name);
        }
        std::vector<uint64_t> cost;
        for (size_t i = 0; i < inputs.size(); i++) {
            auto &input = inputs[i];
            auto rank = fs::file_size(input.file) + users[i].size() * 2048;
            // A timestamp is only a hint to start likely misses first. Every
            // scheduled action must still verify its content and name lookups.
            std::error_code ec;
            auto object_time = fs::last_write_time(input.obj, ec);
            if (ec || fs::last_write_time(input.file) > object_time)
                rank += uint64_t{1} << 55;
            cost.push_back(rank);
        }
        std::stable_sort(order.begin(), order.end(),
                         [&](auto a, auto b) { return cost[a] > cost[b]; });
        size_t window = std::min<size_t>(32, job_budget(order.size(), opt.jobs) * 2);
        for (size_t i = 0; i < window && i < order.size(); i++)
            in.prefetch(inputs[order[i]].file);
        // Each precompiled header is a prerequisite for its own users. Give
        // headers the first worker tickets, then take the highest-ranked
        // available input. Never occupy a compile slot while waiting for a PCH.
        std::vector<Prefix *> groups;
        std::priority_queue<size_t, std::vector<size_t>, std::greater<size_t>> available;
        if (!prefixes.empty()) {
            for (auto &[_, prefix] : prefixes)
                groups.push_back(&prefix);
            std::stable_sort(groups.begin(), groups.end(),
                             [](auto *a, auto *b) { return a->consumers > b->consumers; });
            for (size_t i = 0; i < order.size(); ++i) {
                const auto &group = inputs[order[i]].prefix;
                if (group.empty())
                    available.push(i);
                else
                    prefixes.at(group).waiting.push_back(i);
            }
        }
        size_t pending = groups.size();
        std::mutex mutex;
        std::condition_variable_any cv;
        std::queue<string> ready;
        std::exception_ptr fault;
        // Independent roots may finish together. Link only when all their own
        // objects and prerequisite libraries are ready. The same work budget
        // bounds both compilation and linking, including -j1.
        auto jobs = job_budget(inputs.size(), opt.jobs);
        std::counting_semaphore<> slots(static_cast<std::ptrdiff_t>(std::max<size_t>(1, jobs)));
        struct Permit {
            std::counting_semaphore<> &pool;
            explicit Permit(std::counting_semaphore<> &p) : pool(p) { pool.acquire(); }
            ~Permit() { pool.release(); }
        };
        size_t completed = 0;
        std::vector<std::jthread> linkers;
        if (produce) {
            link_environment = in.environment;
            for (auto &[id, list] : units) {
                products.try_emplace(id);
                product_hashes.try_emplace(id);
                link_state.try_emplace(id);
                link_details.try_emplace(id);
                link_commands.try_emplace(id);
                if (remaining.at(id) == 0)
                    ready.push(id);
            }
            auto count = std::min<size_t>({units.size(), std::max<size_t>(1, jobs), 4});
            for (size_t i = 0; i < count; ++i)
                linkers.emplace_back([&](std::stop_token stop) {
                    try {
                        for (;;) {
                            std::unique_lock held(mutex);
                            if (!cv.wait(held, stop, [&] {
                                    return !ready.empty() || completed == units.size() || fault;
                                }))
                                return;
                            if (fault || stop.stop_requested() || completed == units.size())
                                return;
                            auto id = std::move(ready.front());
                            ready.pop();
                            held.unlock();
                            {
                                Permit permit(slots);
                                link(plan.nodes.at(id));
                            }
                            held.lock();
                            ++completed;
                            for (auto &next : dependent[id])
                                if (--remaining.at(next) == 0)
                                    ready.push(next);
                            cv.notify_all();
                        }
                    } catch (...) {
                        std::scoped_lock guard(mutex);
                        if (!fault)
                            fault = std::current_exception();
                        cv.notify_all();
                    }
                });
        }
        const auto started = Clock::now();
        parallel_for(order.size() + groups.size(), static_cast<int>(jobs), [&](size_t ticket) {
            try {
                if (ticket < groups.size()) {
                    auto &group = *groups[ticket];
                    {
                        Permit permit(slots);
                        prepare_group(group, order, in);
                    }
                    {
                        std::scoped_lock held(mutex);
                        for (auto rank : group.waiting)
                            available.push(rank);
                        if (--pending == 0)
                            prefix_span_ms =
                                std::chrono::duration<double, std::milli>(Clock::now() - started)
                                    .count();
                    }
                    cv.notify_all();
                    return;
                }
                auto i = ticket - groups.size();
                if (i + window < order.size())
                    in.prefetch(inputs[order[i + window]].file);
                if (!groups.empty()) {
                    std::unique_lock held(mutex);
                    cv.wait(held, [&] { return fault || !available.empty(); });
                    if (fault)
                        return;
                    i = available.top();
                    available.pop();
                    if (pending)
                        ++early_units;
                }
                auto index = order.at(i);
                {
                    Permit permit(slots);
                    compile(inputs[index], plan, opt, cc, in, compiler);
                }
                if (produce) {
                    std::scoped_lock held(mutex);
                    for (auto &name : users.at(index))
                        if (--remaining.at(name) == 0)
                            ready.push(name);
                    if (!ready.empty())
                        cv.notify_all();
                }
            } catch (...) {
                // A failed prerequisite cannot release its dependents. Wake
                // all queues before the worker pool starts joining threads.
                {
                    std::scoped_lock held(mutex);
                    if (!fault)
                        fault = std::current_exception();
                }
                cv.notify_all();
                throw;
            }
        });
        for (auto &linker : linkers)
            linker.join();
        if (fault)
            std::rethrow_exception(fault);
    }
    int run() {
        if (opt.command == "boundary")
            fail("boundary", "select a module package with an explicit interface");
        if (opt.command == "call")
            fail("call", "use a package with exported modules for call expressions");
        auto start = Clock::now();
        if (opt.cpp2_index_replay)
            opt.cpp2_index_replay->validate();
        prepare_generators();
        Inputs in(plan.root, cc, opt.jobs != 1);
        EvidenceInputs evidence(plan, opt);
        auto prepared = Clock::now();
        for (auto &name : plan.order)
            add(plan.nodes.at(name), in);
        std::cerr << "  Native  " << inputs.size() << " distinct translation units, " << units.size()
             << " targets\n";
        auto planned = Clock::now();
        in.ready();
        auto ready = Clock::now();
        bool analysis = opt.command == "trace" || opt.command == "inspect" ||
                        opt.command == "expand" || opt.command == "graph" ||
                        opt.command == "query" || opt.command == "diff" || opt.command == "doc" ||
                        opt.command == "lsp";
        const bool replay_capture = cc.family == "cxc" && opt.verifier && clang_index(opt) &&
                                    std::any_of(inputs.begin(), inputs.end(),
                                                [](const Input &u) { return u.cpp2 != nullptr; });
        const bool semantic_capture = cc.clang && clang_index(opt) && opt.command != "lsp";
        InputSearchObservation semantic_names;
        std::set<Path> all_directories;
        std::map<string, InputSearchObservation> producer_names;
        auto lookup_directories = [](const Path &source, const Path &cwd, const Strings &args) {
            std::set<Path> directories{source.parent_path()};
            for (size_t i = 0; i < args.size(); ++i) {
                const auto &arg = args[i];
                if ((arg == "-I" || arg == "-isystem" || arg == "-iquote") && i + 1 < args.size())
                    directories.insert(cwd / path(args[++i]));
                else if (arg.starts_with("-I") && arg.size() > 2)
                    directories.insert(cwd / path(arg.substr(2)));
            }
            return directories;
        };
        auto observe_names = [&](const std::set<Path> &directories) -> const InputSearchObservation & {
            Json names = Json::array();
            for (const auto &directory : directories)
                names.push_back(u8(directory));
            auto [entry, added] = producer_names.try_emplace(names.dump());
            if (added)
                entry->second = observe_include_directories(plan.root, directories);
            all_directories.insert(directories.begin(), directories.end());
            return entry->second;
        };
        // Include lookup is part of every producer action, including builds
        // that supply a later index. A fresh consumer snapshot cannot certify
        // an old object whose implicit generated-directory lookup changed.
        for (auto &u : inputs)
            u.namespace_key = observe_names(lookup_directories(u.file, u.cwd, u.args)).identity;
        for (auto &[id, prefix] : prefixes) {
            auto directories = lookup_directories(plan.root / "prefix.hpp", prefix.cwd, prefix.args);
            directories.insert(prefix.include_dirs.begin(), prefix.include_dirs.end());
            prefix.identity = hash("native-lookup-names/1" + prefix.identity +
                                    observe_names(directories).identity);
        }
        if (semantic_capture)
            semantic_names = observe_include_directories(plan.root, all_directories);
        Json replay_namespaces = Json::object();
        if (replay_capture)
            for (const auto &u : inputs) {
                if (!u.prefix.empty())
                    fail("cppfront", "verified Cpp2 index replay does not yet support native PCH");
                auto namespaces = index_include_names(u.file, u.cwd, u.args);
                for (const auto &[name, observed] : namespaces.items()) {
                    if (replay_namespaces.contains(name) && replay_namespaces.at(name) != observed)
                        fail("stale", "native include lookup changed before compilation: " + name);
                    replay_namespaces[name] = observed;
                }
            }
        schedule(in, opt.command != "check" && !analysis);
        if (!in.project.watch.empty() && !in.project.matches())
            fail("stale", "workspace include names changed during the native build");
        for (const auto &[id, observed] : producer_names)
            if (!observed.roots.empty() && !observed.matches())
                fail("stale", "include names changed during the native build");
        auto built = Clock::now();
        for (auto &[key, prefix] : prefixes)
            pch.push_back({{"id", key},
                           {"prefix", u8(prefix.header)},
                           {"kind", prefix.modular ? "header-unit" : "pch"},
                           {"binary", u8(prefix.binary)},
                           {"key", prefix.closure},
                           {"microseconds", prefix.micros},
                           {"cached", prefix.hit},
                           {"consumers", prefix.consumers},
                           {"recalledInputs", prefix.recalled},
                           {"binaryChecked", prefix.checked}});
        int cached = 0;
        std::vector<Cpp2CompileEvidence> replay_actions;
        Json replay_inputs = Json::object();
        Json graph = Json::array(), db = Json::array();
        for (auto &u : inputs) {
            if (u.hit)
                ++cached;
            Strings cmd = u.command;
            // GCC 16 crashes when replaying -fpch-deps without -MD. Neither
            // dependency generation nor its consumer option belongs in the
            // editor recipe. Actual compiles and checks always pass both.
            std::erase(cmd, "-fpch-deps");
            std::erase_if(cmd, [](const auto &a) { return a.starts_with("-fcx-safety-report="); });
            cmd.insert(cmd.begin(), u8(cc.exe));
            graph.push_back({{"package", u.id},
                             {"group", u.id},
                             {"label", u.label},
                             {"source", u8(u.file)},
                             {"sourceSha256", in.digest(u8(u.file))},
                             {"directory", u8(u.cwd)},
                             {"arguments", cmd},
                             {"object", u8(u.obj)},
                             {"imports", Json::array()},
                             {"module", ""},
                             {"test", ""},
                             {"syntaxOnly", opt.command == "check"},
                             {"key", u.key},
                             {"prefix", u.prefix},
                             {"reason", u.reason},
                             {"cached", u.hit},
                             {"microseconds", u.micros},
                             {"level", 0}});
            if(opt.typed_facts || opt.diagnostic_facts){
                for(const auto* field:{"typedFacts","diagnosticFacts"})
                    if(u.compile_facts.contains(field))graph.back()[field]=u.compile_facts.at(field);
            }else if (!u.compile_facts.is_null() && (opt.compile_facts||opt.analyzer_collect_semantic))
                graph.back()["compileFacts"] = u.compile_facts;
            if(native_cpp2_source(u.file)) {
                if(!u.compile_facts.contains("nativeCpp2"))
                    fail("cpp2","missing actual built-in Cpp2 unit facts for "+u.label);
                graph.back()["nativeCpp2"]=u.compile_facts.at("nativeCpp2");
                if(u.compile_facts.contains("nativeCpp2Dependencies"))
                    graph.back()["nativeCpp2Dependencies"]=u.compile_facts.at("nativeCpp2Dependencies");
                graph.back()["language"]="cpp2";
            }
            if (wants_resolutions(opt)) {
                graph.back()["language"] = native_cpp2_source(u.file)?"cpp2":u.c_source ? "c" : "c++";
                graph.back()["executionRole"] = u.host ? "host" : "target";
            }
            if (u.cpp2)
                u.cpp2->describe(graph.back());
            if (replay_capture || semantic_capture) {
                if (replay_capture && !u.prefix.empty())
                    fail("cppfront", "verified Cpp2 index replay does not yet support native PCH");
                auto observed = in.observed(u.replay_deps);
                for (const auto &[name, digest] : observed.items()) {
                    if (replay_inputs.contains(name) && replay_inputs.at(name) != digest)
                        fail("stale", "native actions observed different input contents: " + name);
                    replay_inputs[name] = digest;
                }
                if (replay_capture && u.cpp2)
                    replay_actions.push_back({graph.back(), std::move(observed),
                                              u.translation_arguments, u.cpp2});
            }
            if (native_strict_request(opt)) {
                auto report=native_runtime_strict_sidecar(u.obj);
                if(!fs::is_regular_file(report) || fs::is_symlink(report) || fs::file_size(report)>1024*1024)
                    fail("safety","missing Native ABI/symbol safety evidence for "+u.label);
                auto selected=native_edition_argument(u.command);
                if(!selected)fail("safety","missing or conflicting canonical CXCfronted C++ edition for "+u.label);
                auto accepted=native_runtime_strict_report(read(report),*selected);
                if(!accepted) fail("safety","invalid Native ABI/symbol safety evidence for "+u.label);
                graph.back()["nativeSafety"]=std::move(*accepted);
            }
            if (u.diagnostic_policy)
                apply_diagnostic_pattern_policy(u.diagnostics, *u.diagnostic_policy);
            compiler_diagnostics(plan.root, graph.back(), u.messages, opt.json, u.diagnostics);
            if (u.diagnostic_policy && graph.back().contains("diagnostics"))
                apply_diagnostic_pattern_policy(graph.back()["diagnostics"], *u.diagnostic_policy);
            if (!u.prefix.empty()) {
                const auto &prefix = prefixes.at(u.prefix);
                auto materialized = prefix.modular ? prefix.relative_name(prefix.header)
                                                   : u8(cc.clang ? prefix.binary : prefix.header);
                auto pos = std::find(cmd.begin(), cmd.end(), materialized);
                if (pos == cmd.end() || pos == cmd.begin() ||
                    *(pos - 1) != (cc.clang ? "-include-pch" : "-include"))
                    fail("precompile", "missing precompiled header argument for " + u.label);
                *(pos - 1) = "-include";
                *pos = u8(prefix.editor_header);
                if (prefix.modular) {
                    std::erase(cmd, prefix.mapper_arg(prefix.mapper));
                    std::erase(cmd, "-Mno-modules");
                }
            }
            db.push_back({{"directory", u8(u.cwd)},
                          {"arguments", cmd},
                          {"file", u8(u.file)},
                          {"output", u8(u.obj)}});
        }
        Json outputs = Json::object();
        for (auto &[name, file] : products)
            outputs[name] = u8(file);
        auto compiled = inputs.size() - static_cast<size_t>(cached);
        Json resource_staging = Json::object();
        if (opt.command != "check" && !analysis)
            resource_staging = stage_native_app_resources(plan, products);
        Json summary = {{"schema", 1},
                        {"compiler", cc.data()},
                        {"host", host().id},
                        {"plan", plan.data()},
                        {"units", graph},
                        {"precompiledHeaders", pch},
                        {"targets", units},
                        {"compiled", compiled},
                        {"cached", cached},
                        {"outputs", outputs},
                        {"links", link_commands},
                        {"linkStatus", link_state},
                        {"linkDetails", link_details}};
        if (native_strict_request(opt))
            summary["nativeSafety"]={{"scope","native-runtime-scope-v1"},{"fullStrict",false},{"frontend","CXCfronted"}};
        if (!resource_staging.empty()) summary["resourceStaging"] = resource_staging;
        publish_compile_facts(plan.root,opt,summary);
        if (opt.command == "build")
            summary["artifactReport"] = native_artifact_report(plan, cc, opt, products, link_state, resource_staging);
        auto ms = [](auto a, auto b) {
            return std::chrono::duration<double, std::milli>(b - a).count();
        };
        Json timings = {
            {"buildUs",
             std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count()},
            {"scheduler", "native-pch-pipeline"},
            {"namespaceMs", in.scan_ms},
            {"systemTreeHit", in.system_cached},
            {"projectTreeHit", in.project_cached},
            {"namespaceWaitMs", ms(planned, ready)},
            {"setupMs", ms(start, prepared)},
            {"planMs", ms(prepared, planned)},
            {"pchMs", prefix_span_ms},
            {"pchWithinPipeline", true},
            {"unitsReleasedBeforeAllPch", early_units},
            {"pipelineMs", ms(ready, built)},
            {"jobs", job_budget(inputs.size(), opt.jobs)},
            {"hashed", in.reads.load()},
            {"digestHits", in.hits.load()},
            {"dependencyBlockHits", in.block_hits.load()},
            {"dependencyBlockMisses", in.block_misses.load()},
            {"reusedInputRecords", in.reused_paths.load()},
            {"prefetchHints", in.prefetched.load()}};
        summary["timings"] = timings;
        if (opt.json)
            build_diagnostics(summary);
        Json observed_workspace;
        if (semantic_capture)
            for (const auto &[id, prefix] : prefixes) {
                // Clang's depfile expands the original header closure, but
                // the AST worker also consumes this already-verified PCH.
                auto name = u8(prefix.binary);
                if (replay_inputs.contains(name) && replay_inputs.at(name) != Json(prefix.expected))
                    fail("stale", "native actions observed different precompiled inputs: " + name);
                replay_inputs[name] = prefix.expected;
            }
        evidence.record(in, opt, summary,
                        (replay_capture || semantic_capture) ? &observed_workspace : nullptr);
        write(artifact_root(plan.root) / "compile_commands.json", db.dump(2) + "\n");
        timings["reportMs"] = ms(built, Clock::now());
        if (opt.timings || !env("CX_TIMINGS").empty())
            std::cerr << " Timings  " << timings.dump() << "\n";
        std::cerr << "Finished  " << compiled << " compiled, " << cached << " cached\n";
        if (analysis) {
            if (opt.doc_test)
                fail("doc", "native targets need explicit tests. Use cx test --workspace.");
            auto request = opt;
            if (semantic_capture)
                request.semantic_inputs = observe_semantic_inputs(plan.root, cc.data(),
                    observed_workspace, replay_inputs, in.project, &in.search, semantic_names);
            if (replay_capture)
                request.cpp2_index_replay = seal_cpp2_index(plan, cc, opt, summary,
                                                           observed_workspace, in.all_names,
                                                           replay_inputs, in.search, replay_namespaces,
                                                           replay_actions);
            return analyze(plan, cc, request, summary);
        }
        if (opt.command == "check" || (opt.command == "build" && opt.json)) {
            summary["timings"] = timings;
            build_event(opt, summary);
            return 0;
        }
        if (opt.command == "build") {
            for (auto &id : plan.roots)
                std::cout << u8(products.at(id)) << "\n";
            return 0;
        }
        if (opt.command == "run" || opt.command == "debug" || opt.command == "profile" ||
            opt.command == "pack") {
            auto id = plan.roots.front();
            if (plan.roots.size() != 1 || plan.nodes.at(id).cfg.at("native").at("kind") != "app")
                fail("entry", "select a single native application");
            if (opt.command == "pack")
                return package_output(plan, opt, products.at(id));
            const auto& native = plan.nodes.at(id).cfg.at("native");
            auto settings = native_app_run_options(native, opt);
            if (opt.command == "run" && native.contains("api"))
                summary["nativeApi"] = {{"provider", "cx-api"}, {"configuration", native_api_configuration(native)}, {"arguments", settings.passthrough}};
            return launch(products.at(id), settings, plan.root, summary);
        }
        if (opt.command == "bench" || opt.command == "fuzz")
            fail("native", "this command requires a benches/ or fuzz/ module package");
        Suite suite{plan, opt, cc};
        if (opt.command == "coverage")
            for (auto &u : inputs) {
                auto data = u.obj;
                data.replace_extension(".gcda");
                if (fs::is_regular_file(data))
                    fs::remove(data);
            }
        for (auto &id : plan.roots) {
            auto node = plan.nodes.at(id);
            auto &n = node.cfg.at("native");
            if (n.at("kind") != "test")
                continue;
            suite.run_native(node, products.at(id), file_hash(products.at(id)));
        }
        if (opt.command == "coverage")
            for (auto &u : inputs)
                suite.report_coverage(u.obj, u.file);
        return suite.finish(summary.value("sourceInputId", ""));
    }
};
} // namespace
int execute_native(const Plan &p, const Compiler &c, const Options &o) {
    if (list_tests(o)) {
        Suite suite{p, o, c};
        for (const auto &id : p.roots) {
            const auto &node = p.nodes.at(id);
            const auto &native = node.cfg.at("native");
            if (native.at("kind") != "test")
                continue;
            suite.run_native(node, {}, {});
        }
        return suite.finish();
    }
    Plan graph = p;
    native_test_dev_link_scope(graph);
    if (std::none_of(p.nodes.begin(), p.nodes.end(),
                     [](auto &item) { return imported_source(item.second) || installed_cps(item.second); }))
        return NativeBuild(graph, c, o, p).run();
    // Header-only nodes contribute flags but produce no linker inputs. A small
    // static target collects only the translation units selected by the user.
    std::erase_if(graph.order, [&](const string &id) {
        auto &node = graph.nodes.at(id);
        if (installed_cps(node)) return true;
        if (!imported_source(node))
            return false;
        Strings units;
        for (auto &src : node.registry.at("interface").at("sources")) {
            auto f = local(node.dir / "src", src.get<string>(), "adapter.sources");
            units.push_back(u8(f.lexically_relative(p.root)));
        }
        if (units.empty())
            return true;
        node.alias = "dep-" + hash(node.id).substr(0, 16);
        const auto &api = node.registry.at("interface");
        node.cfg["native"] = {{"kind", "static"},
                              {"sources", units},
                              {"cStandard", api.value("cStandard", 17)},
                              {"gnuC", api.value("gnuC", false)}};
        return false;
    });
    for (auto &id : graph.order) {
        auto &n = graph.nodes.at(id);
        Strings deps;
        std::set<string> seen;
        std::function<void(const string &)> visit = [&](auto &dep) {
            if (!seen.insert(dep).second)
                return;
            auto &child = graph.nodes.at(dep);
            if (!installed_cps(child) && (!imported_source(child) || child.cfg.contains("native")))
                deps.push_back(dep);
            if (imported_source(child))
                for (auto &link : p.nodes.at(dep).deps)
                    visit(link);
        };
        for (auto &dep : n.deps)
            visit(dep);
        if (n.cfg.contains("native") && n.cfg.at("native").contains("linkOrder")) {
            auto order = n.cfg.at("native").at("linkOrder").get<Strings>();
            Strings expanded;
            for (auto &item : order) {
                if (std::find(n.deps.begin(), n.deps.end(), item) == n.deps.end())
                    fail("link", "linkOrder needs declared dependency " + item);
                auto &child = graph.nodes.at(item);
                if (!installed_cps(child) && (!imported_source(child) || child.cfg.contains("native")))
                    expanded.push_back(item);
                if (imported_source(child)) {
                    std::set<string> added;
                    auto add = [&](auto &self, const string &key) -> void {
                        if (!added.insert(key).second)
                            return;
                        auto &next = graph.nodes.at(key);
                        if (!installed_cps(next) && (!imported_source(next) || next.cfg.contains("native")))
                            expanded.push_back(key);
                        if (imported_source(next))
                            for (auto &name : p.nodes.at(key).deps)
                                self(self, name);
                    };
                    for (auto &name : p.nodes.at(item).deps)
                        add(add, name);
                }
            }
            n.cfg["native"]["linkOrder"] = expanded;
        }
        n.deps = std::move(deps);
    }
    return NativeBuild(graph, c, o, p).run();
}
} // namespace cx
