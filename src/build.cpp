#include "build_state.hpp"
#include <iostream>
#include "resolutions.hpp"
#include "diagnostic.hpp"
#include "cps_consumer.hpp"
#include "diagnostic_patterns.hpp"
#include "compile_device.hpp"
#include "interactive.hpp"
#include "programs.hpp"
#include "cppfront.hpp"
#include "module_cache.hpp"
#include "native_sources.hpp"
#include "cross.hpp"
#include "cuda.hpp"
#include "wasm.hpp"
#include "upstream.hpp"
#include "registry_build.hpp"
#include "output.hpp"
#include "scenario.hpp"
#include "ready.hpp"
#include "safety.hpp"
#include "inputs.hpp"
#include "evidence_scope.hpp"
#include "link.hpp"
#include "runner.hpp"
#include "native_api.hpp"
#include "boundary.hpp"
#include "native_named_graph.hpp"
#include "native_artifacts.hpp"
#include "named_lookup_scope.hpp"
#include "native_module_provider.hpp"
#include "native_module_importer.hpp"
#include "native_module_batch.hpp"
#include "native_strict_module_execution.hpp"
#include "native_runtime_obligation_image.hpp"
#include "native_sdk_module.hpp"
#include "native_ownership_profile.hpp"
#include "native_sdk_discovery.hpp"
#include "native_cxc_profile.hpp"
#include "native_cpp2_profile.hpp"
#include "native_package_dag.hpp"
#include "native_dag_transaction.hpp"
#include "native_incremental_cache.hpp"
#include "native_incremental_execution.hpp"
#include "native_ordinary_execution.hpp"
#include "package_action_graph.hpp"
#include "package_schedule.hpp"
#include <syncstream>
#include <chrono>
#include <algorithm>
#include <functional>
#include <regex>

namespace cx {
namespace {
using Paths = std::vector<Path>;
bool named_native(const Node &node) {
    return node.cfg.contains("native") && node.cfg.at("native").contains("moduleInterfaces");
}
void module_native_options(Strings &args, const Json &data, const Path &root) {
    for (const auto &flag : data.value("flags", Strings{})) {
        validate_native_option(flag, false);
        args.push_back(flag);
    }
    for (const auto &define : data.value("defines", Strings{})) {
        if (define.empty() || define.find_first_of("\r\n") != string::npos ||
            define.find('\0') != string::npos)
            fail("module", "invalid native module definition");
        args.emplace_back("-D" + define);
    }
    for (const auto *key : {"includes", "systemIncludes"})
        for (const auto &name : data.value(key, Strings{})) {
            auto dir = name == "." ? root : local(root, name, "module include directory");
            if (!fs::is_directory(dir))
                fail("module", "missing module include directory " + name);
            args.insert(args.end(), {string(key) == "includes" ? "-I" : "-isystem", u8(dir)});
        }
}
void validate_named_natives(const Plan &plan, const Compiler &cc, const Options &opt) {
    if (cc.cuda || cc.wasm || cc.freestanding() ||
        (opt.command != "build" && opt.command != "check" && opt.command != "run" && opt.command != "test"))
        fail("module", "explicit native module graphs currently support hosted build/check/run/test");
    static const std::set<string> allowed = {
        "kind", "output", "outputDev", "outputRelease", "sources", "sourcesRelease",
        "common", "dev", "release", "perFile", "perFileDev", "perFileRelease", "gnu",
        "link", "linkDev", "linkRelease", "linkOrder", "modules", "moduleInterfaces", "resourceOutputs", "resourceStage", "target", "reproducible"};
    static const std::set<string> test_metadata = {
        "label", "testRunner", "tests", "arguments", "tags", "inputs", "budget", "timeout"};
    const auto &first = plan.nodes.at(plan.roots.front()).cfg;
    for (const auto &[id, node] : plan.nodes) {
        if (node.is_host || !node.registry.is_null() || !node.cfg.contains("native") ||
            !node.tools.empty() || !node.dev_deps.empty() || node.cfg.at("cpp") != first.at("cpp") ||
            node.cfg.at("cpp").get<int>() < 20 || node.cfg.at("requires") != first.at("requires"))
            fail("module", "named native modules need local targets with the same language "
                           "mode/features and no host tools or development dependencies");
        const auto &n = node.cfg.at("native");
        const bool selected_root = std::find(plan.roots.begin(), plan.roots.end(), id) != plan.roots.end();
        const bool test_root = n.at("kind") == "test" && selected_root;
        if (n.at("kind") != "app" && n.at("kind") != "static" && !test_root)
            fail("module", "named native modules support static libraries, apps and selected test roots");
        (void)named_native_target(n, plan.target.id);
        for (const auto &[key, _] : n.items())
            if (!allowed.contains(key) && !(test_root && test_metadata.contains(key)) &&
                !(n.at("kind") == "app" && n.contains("api") && (key == "api" || key == "arguments")))
                fail("module", "native module graph cannot represent native." + key);
        const auto sources = native_sources(n, opt.release).get<Strings>();
        std::set<string> files(sources.begin(), sources.end());
        if (files.size() != sources.size())
            fail("module", "duplicate native module graph source");
        for (const auto &file : sources)
            if (!named_native_source_allowed(n, file, selected_root))
                fail("module", "native module graphs require ordinary C++ sources except Cpp2 executable consumers");
        const auto module_interfaces = n.value("moduleInterfaces", Json::object());
        for (const auto &[file, scope] : module_interfaces.items())
            if (!files.contains(file) || (scope != "PUBLIC" && scope != "PRIVATE"))
                fail("module", "module interface must name an active source and PUBLIC/PRIVATE scope");
    }
}
bool extension(const string &name) {
    const auto &modules = bundled_modules();
    return std::find(modules.begin(), modules.end(), name) != modules.end();
}
bool reserved(const string &name) {
    return name == "std" || name == "cx.runtime" || extension(name);
}
bool source(const Path &p) {
    static const std::set<Path> extensions = {".cpp", ".cc",  ".cxx", ".cppm",
                                              ".ixx", ".mpp", ".cu",  ".cpp2"};
    return extensions.contains(p.extension());
}
Paths discover(const Path &folder) {
    Paths paths;
    if (!fs::exists(folder))
        return paths;
    if (!inside(folder.parent_path(), folder))
        fail("path", "source directory escapes its package: " + u8(folder));
    for (const auto &e : fs::recursive_directory_iterator(folder)) {
        if (fs::is_symlink(e.path()))
            fail("path", "symlink in source tree: " + u8(e.path()));
        if (e.is_regular_file() && source(e.path()))
            paths.push_back(e.path());
    }
    std::sort(paths.begin(), paths.end());
    return paths;
}
Json stored(const Path &file) {
    if (!fs::is_regular_file(file))
        return Json::object();
    auto value = Json::parse(read(file), nullptr, false);
    return value.is_object() ? value : Json::object();
}
bool current(const Path &stamp, const string &key, const Paths &files) {
    auto old = stored(stamp);
    if (!old.contains("key") || old.at("key") != key || !old.contains("digests"))
        return false;
    const auto &digests = old.at("digests");
    if (!digests.is_array() || digests.size() != files.size())
        return false;
    for (size_t i = 0; i < files.size(); ++i) {
        const auto &f = files.at(i);
        if (!fs::is_regular_file(f) || fs::is_symlink(f) || digests.at(i) != file_hash(f))
            return false;
    }
    return true;
}
void record(const Path &stamp, const string &key, const Paths &files) {
    Json digests = Json::array();
    for (const auto &f : files) {
        if (!fs::is_regular_file(f) || fs::is_symlink(f))
            fail("product", "missing expected product " + u8(f));
        digests.push_back(file_hash(f));
    }
    write(stamp, Json{{"key", key}, {"digests", digests}}.dump() + "\n");
}

struct Unit {
    string owner, module, expected, test, key, label;
    Path file, object;
    std::shared_ptr<Cpp2Translation> cpp2;
    Strings imports, command;
    std::set<string> visible;
    bool main = false, hit = false, scan_hit = false, compact = false;
    size_t level = 0;
    string reason, scan_key, messages, lookup_namespace;
    bool module_interface = false;
    Json diagnostics, compile_facts;
    bool device() const { return file.extension() == ".cu"; }
    bool c_source() const { return file.extension() == ".c"; }
    Dispatch dispatch;
    ModuleCache shared;
    int64_t micros = 0, scan_micros = 0;
    enum { pending, visiting, done } state = pending;
};
struct Group {
    const Plan &plan;
    const Compiler &cc;
    const Options &opt;
    const Node &root;
    bool testing;
    Program entry;
    bool example() const { return opt.examples && !root.is_host; }
    Path base;
    Strings flags, c_flags;
    DiagnosticPatternPolicy root_diagnostic_policy;
    std::map<string, DiagnosticPatternPolicy> diagnostic_policies;
    std::vector<Unit> units, filtered;
    Strings omitted;
    std::map<string, size_t> providers;
    std::set<string> members;
    std::map<string, Path> &tools;
    Inputs &inputs;
    int &hits;
    int &compiled;
    Json &link_details;
    NamedNativeArtifactLedger &native_artifacts;
    string context;

    Group(const Plan &p, const Compiler &compiler, const Options &o, const Node &node, bool tests,
          std::map<string, Path> &host_tools, Inputs &input_set, int &cached, int &built,
          Json &links, NamedNativeArtifactLedger &artifacts)
        : plan(p), cc(compiler), opt(o), root(node), testing(tests), tools(host_tools),
          inputs(input_set), hits(cached), compiled(built), link_details(links),
          native_artifacts(artifacts) {
        root_diagnostic_policy = diagnostic_pattern_policy(root.cfg, plan.root, root.dir / "cx.toml");
        for (const auto &[id, member] : plan.nodes)
            diagnostic_policies.emplace(id,
                diagnostic_pattern_policy(member.cfg, plan.root, member.dir / "cx.toml"));
        flags = {"-std=c++" + node.cfg.at("cpp").dump(), "-fdiagnostics-color=never"};
        if (!node.cfg.contains("native"))
            flags.push_back(opt.release ? "-O2" : "-O0");
        if (!cc.clang)
            flags.insert(flags.end(), {"-fmodules", "-fdiagnostics-plain-output"});
        if (!node.cfg.contains("native")) {
            if (opt.release)
                flags.push_back("-DNDEBUG");
            else
                flags.push_back("-g1");
        }
        if (opt.split_debug && !node.is_host)
            flags.emplace_back("-g");
        const auto cpp_begin = flags.size();
        language_flags(flags, cc, node.cfg);
        if (!root.is_host) {
            cc.runtime_flags(flags);
            wasm_compile(cc, flags);
        } else append_compile_device_flags(flags, cc);
        const auto cpp_end = flags.size();
        if (!root.is_host) {
            if (opt.command == "boundary")
                flags.insert(flags.end(), {"-fPIC", "-fvisibility=hidden"});
            if (opt.asan)
                flags.insert(flags.end(), {"-fsanitize=address", "-fno-omit-frame-pointer"});
            if (opt.tsan)
                flags.emplace_back("-fsanitize=thread");
            if (opt.ubsan)
                flags.insert(flags.end(),
                             {"-fsanitize=undefined", "-fno-sanitize-recover=undefined"});
            if (opt.command == "coverage") {
                if (cc.clang)
                    fail("coverage", "select --compiler gcc for gcov coverage");
                flags.emplace_back("--coverage");
            }
            if (opt.command == "profile")
                flags.emplace_back("-pg");
            if (opt.command == "fuzz") {
                if (!cc.clang)
                    fail("fuzz", "libFuzzer needs --compiler clang");
#ifdef _WIN32
                flags.emplace_back("-fsanitize-coverage=inline-8bit-counters,trace-cmp,pc-table");
#else
                flags.emplace_back("-fsanitize=fuzzer-no-link");
#endif
            }
        }
        context =
            Json::array(
                {"cx-v3",
                 opt.channel_preview ||
                     node.cfg.value("toolchain", Json::object()).value("channel", "") == "preview",
                 cc.data(), u8(cc.exe), inputs.digest(u8(cc.exe)), flags, u8(p.root), node.is_host,
                 node.cfg.value("file", "")})
                .dump();
        base = artifact(p.root, "b/" + hash(context).substr(0, 16), "build directory");
        fs::create_directories(base);
#ifdef _WIN32
        flags.emplace_back("-fdebug-prefix-map=" + u8(base) + "=.");
        auto windows_name = base.wstring();
        std::replace(windows_name.begin(), windows_name.end(), L'/', L'\\');
        auto raw = Path(windows_name).u8string();
        flags.emplace_back("-fdebug-prefix-map=" +
                           string(reinterpret_cast<const char *>(raw.data()), raw.size()) + "=.");
#endif
        // Start C units from the same profile, instrumentation and path
        // settings, without C++ modules, dialect features or C++ SDK flags.
        c_flags = flags;
        c_flags.erase(c_flags.begin() + cpp_begin, c_flags.begin() + cpp_end);
        std::erase(c_flags, "-fmodules");
        if (!node.is_host) {
            cc.runtime_flags(c_flags);
            wasm_compile(cc, c_flags, false);
        } else append_compile_device_flags(c_flags, cc);
        if (fs::is_symlink(base / "gcm.cache") || !inside(base, base / "gcm.cache"))
            fail("path", "unsafe module cache in " + u8(base));
    }
    Unit make_unit(const string &id, const Path &file, bool main, const string &test,
                   const string &expected = {}) const {
        Unit u;
        u.file = file;
        u.owner = id;
        u.main = main;
        u.test = test;
        u.expected = expected;
        u.label = id == "@std" ? expected : u8(file.lexically_relative(plan.root));
        auto logical = file;
#ifdef _WIN32
        // A generated source has the same logical name in both audit builds.
        if (!windows_trial.empty() && inside(base, file)) {
            auto within = file.lexically_relative(base);
            logical = plan.root / ".cx/b" / base.filename() / within;
            u.label = u8(logical.lexically_relative(plan.root));
        }
#endif
        u.object = base / (hash(id + "\n" + u8(logical)).substr(0, 16) + ".o");
        return u;
    }
    Unit call_source(bool compact) const {
        auto input = opt.interaction ? opt.interaction->source
                     : compact       ? compact_call(root, opt)
                                     : string{};
        bool fast = !opt.interaction && !input.empty();
        if (input.empty())
            input = scenario_entry(root, opt);
        auto file = local(base, "calls/" + hash(input).substr(0, 20) + ".cpp", "call source");
        if (!fs::is_regular_file(file) || read(file) != input)
            write(file, input);
        if (opt.interaction)
            opt.interaction->file = file;
        auto u = make_unit(root.id, file, false, "cx-call");
        u.compact = fast;
        return u;
    }
    void add(const string &id, const Path &file, bool main = false, const string &test = {},
             const string &expected = {}) {
        units.push_back(make_unit(id, file, main, test, expected));
    }
    void collect(const string &id) {
        if (!members.insert(id).second)
            return;
        const auto &node = plan.nodes.at(id);
        for (const auto &dep : node.deps)
            collect(dep);
        if ((testing || example() ||
             (opt.verifier && opt.command == "check" && opt.include_tests)) &&
            id == root.id)
            for (auto &dep : node.dev_deps)
                collect(dep);
        if (installed_cps(node)) return;
        if (imported_source(node)) {
            for (auto &src : node.registry.at("interface").at("sources")) {
                auto file = local(node.dir / "src", src.get<string>(), "upstream translation unit");
                add(id, file);
            }
            return;
        }
        if (node.cfg.contains("file")) {
            add(id, path(node.cfg.at("file")), true);
            return;
        }
        if (node.cfg.contains("native")) {
            for (const auto &source : native_sources(node.cfg.at("native"), opt.release)) {
                auto file = local(plan.root, source.get<string>(), "native module source");
                if (!fs::is_regular_file(file))
                    fail("source", "missing native module source " + u8(file));
                add(id, file);
            }
            return;
        }
        if (node.cfg.contains("tuning"))
            dispatch_header(plan, node, cc, opt, base / ("dispatch-" + hash(id).substr(0, 20)));
        auto files = discover(node.dir / "src");
        Programs programs(node.dir, node.cfg, id == root.id && example());
        if (id != root.id && !programs.files.empty())
            fail("package", id + " is an application. Only library packages can be imported.");
        if (id == root.id && !testing)
            entry = programs.select(root.is_host ? string{} : opt.entry, example());
        if (files.empty() && programs.files.empty() && programs.examples.empty() &&
            node.cfg.at("generate").empty())
            fail("source", "no sources under " + u8(node.dir / "src") + " for " + id);
        // A sibling entry may define its own main and global state. Compile it
        // only when selected or when checking every entry for a strict test.
        bool verify_all = id == root.id && opt.verifier && opt.command == "test";
        if (verify_all)
            files.insert(files.end(), programs.files.begin(), programs.files.end());
        if (id == root.id && !entry.file.empty())
            files.push_back(entry.file);
        std::sort(files.begin(), files.end());
        files.erase(std::unique(files.begin(), files.end()), files.end());
        for (const auto &f : files) {
            bool program = programs.files.contains(f);
            bool chosen = id == root.id && !entry.file.empty() && f == entry.file;
            if (program && !chosen && !verify_all)
                continue;
            add(id, f, chosen || program);
        }
        for (const auto &[label, gen] : node.cfg.at("generate").items()) {
            if (!opt.allow_tools)
                fail("permission", "build tool execution requires --allow-tools");
            auto tool_id = "host:" + gen.at("tool").get<string>();
            const auto &exe = tools.at(tool_id);
            Strings args;
            for (const auto &in : gen.at("inputs")) {
                auto file = local(node.dir, in, "generate.inputs");
                if (!fs::is_regular_file(file))
                    fail("generator", "missing input " + u8(file));
                args.push_back(u8(file));
            }
            auto dst =
                local(base, "gen/" + hash(id).substr(0, 10) + "/" + gen.at("output").get<string>(),
                      "generate.output");
            bool cacheable = gen.value("cache", false);
            bool sealed = cacheable || opt.isolated || gen.value("sandbox", false);
            Json source = Json::array();
            for (auto &arg : args)
                source.push_back({{"path", arg}, {"sha256", file_hash(path(arg))}});
            auto action = hash(
                Json::array({"generator-v1", host().id, cc.data(), gen, source, file_hash(exe)})
                    .dump());
            auto stamp = dst;
            stamp += ".generated";
            if (cacheable && !opt.force &&
                (current(stamp, action, {dst}) || restore_action(plan.root, action, {dst}))) {
                if (!current(stamp, action, {dst}))
                    record(stamp, action, {dst});
                std::cerr << " Reusing  " << id << "/" << label << " (verified generated module)\n";
                add(id, dst, false, {}, gen.at("provides"));
                continue;
            }
            Temp tmp;
            auto output = tmp.dir / dst.filename();
            std::cerr << "Generate  " << id << "/" << label << " via " << tool_id
                 << (cacheable ? "" : " (opaque task, not cached)") << "\n";
            if (sealed) {
#ifdef _WIN32
                Strings setup = {"__winjob", "60", "generate", "-", u8(exe)};
                setup.insert(setup.end(), args.begin(), args.end());
                setup.push_back(u8(output));
                invoke(this_exe(), setup, tmp.dir, "isolated generator " + label);
#else
                Strings setup = {"--die-with-parent",
                                 "--unshare-all",
                                 "--new-session",
                                 "--clearenv",
                                 "--setenv",
                                 "LC_ALL",
                                 "C.UTF-8",
                                 "--ro-bind",
                                 "/usr",
                                 "/usr",
                                 "--proc",
                                 "/proc",
                                 "--dev",
                                 "/dev",
                                 "--tmpfs",
                                 "/tmp",
                                 "--dir",
                                 "/cx",
                                 "--ro-bind",
                                 u8(exe),
                                 "/cx/tool",
                                 "--bind",
                                 u8(tmp.dir),
                                 "/out",
                                 "--chdir",
                                 "/out"};
                for (auto system : {"/lib", "/lib64"})
                    if (fs::is_directory(system))
                        setup.insert(setup.end(), {"--ro-bind", system, system});
                Strings data;
                for (size_t k = 0; k < args.size(); ++k) {
                    string in = "/in/" + std::to_string(k) + "/" + u8(path(args[k]).filename());
                    setup.insert(setup.end(), {"--ro-bind", args[k], in});
                    data.push_back(in);
                }
                setup.insert(setup.end(), {"--", "/cx/tool"});
                setup.insert(setup.end(), data.begin(), data.end());
                setup.push_back("/out/" + u8(dst.filename()));
                invoke(tool("bwrap"), setup, tmp.dir, "isolated generator " + label);
#endif
            } else {
                args.push_back(u8(output));
                invoke(exe, args, tmp.dir, "generator " + label);
            }
            if (!fs::is_regular_file(output) || fs::is_symlink(output) || !inside(tmp.dir, output))
                fail("generator", label + " produced no regular output");
            for (auto &file : source)
                if (file_hash(path(file.at("path"))) != file.at("sha256").get<string>())
                    fail("generator", "input changed while generating " + label);
            auto text = read(output);
            if (!fs::is_regular_file(dst) || read(dst) != text)
                write(dst, text);
            if (cacheable) {
                store_action(plan.root, action, {dst});
                record(stamp, action, {dst});
            }
            add(id, dst, false, {}, gen.at("provides"));
        }
    }

    string compiler_path(const Path &file) const {
        auto name = u8(file);
        auto nonascii = [](const string &s) {
            return std::any_of(s.begin(), s.end(), [](unsigned char c) { return c >= 128; });
        };
        if (cc.clang || !nonascii(name))
            return name;
        // GCC's module mapper can reject an INCLUDE-TRANSLATE request with UTF-8
        // ancestors. Keep the same relative spelling for preprocessing and codegen.
        auto rel = u8(file.lexically_relative(base));
        if (rel.empty())
            return name;
        if (rel.starts_with("-") || rel.starts_with("@"))
            rel = "./" + rel;
        return rel;
    }
    Strings arguments(const Unit &unit, bool compiling = false) const {
        auto args = unit.c_source() ? c_flags : flags;
        if (unit.c_source()) {
            const auto &node = plan.nodes.at(unit.owner);
            if (!imported_source(node))
                fail("language", "C sources require a registry adapter or native target");
            const auto &api = node.registry.at("interface");
            args.front() = string("-std=") + (api.value("gnuC", false) ? "gnu" : "c") +
                           std::to_string(api.value("cStandard", 17));
            args.insert(args.end(), {"-x", "c"});
        }
        if (unit.device()) {
            if (root.is_host || !cc.cuda)
                fail("cuda", unit.label + " requires [cuda] in cx.toml or --cuda");
            if (!unit.expected.empty() || unit.owner == "@std")
                fail("cuda", "device code cannot provide a C++ module");
            args = cc.cuda->compile;
            args.emplace_back(opt.release ? "-O3" : "-O0");
            if (opt.release)
                args.emplace_back("-DNDEBUG");
            else
                args.emplace_back("-g");
            if (opt.deny_warnings || plan.nodes.at(unit.owner)
                                         .cfg.value("diagnostics", Json::object())
                                         .value("strict", false)) {
                if (cc.cuda->clang)
                    args.insert(args.end(), {"-Wall", "-Wextra", "-Werror"});
                else
                    args.emplace_back("-Xcompiler=-Wall,-Wextra,-Werror");
            }
        }
        if (cc.cuda && unit.owner != "@std" && !root.is_host)
            args.insert(args.end(), cc.cuda->search.begin(), cc.cuda->search.end());
        if (unit.owner != "@std") {
            size_t first = args.size();
            upstream_flags(args, plan, plan.nodes.at(unit.owner),
                           !unit.test.empty() || (unit.main && example()), cc.family);
            for (size_t i = first; i + 1 < args.size(); ++i)
                if (args[i] == "-isystem")
                    args[i + 1] = compiler_path(path(args[i + 1]));
            const auto &node = plan.nodes.at(unit.owner);
            if (node.cfg.contains("native")) {
                const auto &native = node.cfg.at("native");
                args.front() = string("-std=") + (native.value("gnu", false) ? "gnu++" : "c++") +
                               node.cfg.at("cpp").dump();
                module_native_options(args, native.value("common", Json::object()), plan.root);
                module_native_options(args, named_native_target(native, plan.target.id).value("common", Json::object()), plan.root);
                module_native_options(args, native.value(opt.release ? "release" : "dev", Json::object()), plan.root);
                if (native.value("reproducible", false)) {
                    args.emplace_back("-ffile-prefix-map=" + u8(plan.root) + "=/cx/source");
                    if (cc.family == "cxc")
                        args.emplace_back("-ffile-prefix-map=" + u8(cc.exe.parent_path().parent_path()) + "=/cx/sdk");
                }
                if (!native.contains("common") && !native.contains(opt.release ? "release" : "dev")) {
                    args.push_back(opt.release ? "-O2" : "-O0");
                    args.push_back(opt.release ? "-DNDEBUG" : "-g1");
                }
                const auto &declared = unit.cpp2 ? unit.cpp2->source : unit.file;
                const auto relative = u8(declared.lexically_relative(plan.root));
                for (const auto *key : {"perFile", opt.release ? "perFileRelease" : "perFileDev"})
                    if (native.contains(key) && native.at(key).contains(relative))
                        module_native_options(args, native.at(key).at(relative), plan.root);
            }
        }
        if (unit.device())
            return args;
        if (unit.owner == "@std" && cc.family == "cxc") {
            args.emplace_back("-fno-working-directory");
#ifndef _WIN32
            args.emplace_back("-fdebug-prefix-map=" + u8(base) + "=.");
#endif
        }
        if (unit.cpp2) {
            args.insert(args.end(), {"-iquote", compiler_path(unit.cpp2->source.parent_path()),
                                     "-isystem", compiler_path(unit.cpp2->include)});
        }
        auto spelled = compiler_path(unit.file);
        if (spelled != u8(unit.file))
            args.push_back("-fmacro-prefix-map=" + spelled + "=" + u8(unit.file));
        if (unit.owner != "@std" && plan.nodes.at(unit.owner).cfg.contains("tuning"))
            args.insert(args.end(), {"-I", compiler_path(base / ("dispatch-" +
                                                                 hash(unit.owner).substr(0, 20)))});
        if (!unit.test.empty() ||
            (unit.owner != "@std" && plan.nodes.at(unit.owner).cfg.contains("session"))) {
            auto home = this_exe().parent_path().parent_path();
            for (const auto &dir : {home / "support", home / "third_party/include"})
                if (fs::is_directory(dir))
                    args.insert(args.end(), {"-isystem", compiler_path(dir)});
        }
        if (unit.owner != "@std" && (opt.strict || opt.deny_warnings ||
                                     plan.nodes.at(unit.owner)
                                         .cfg.value("diagnostics", Json::object())
                                         .value("strict", false))) {
            args.insert(args.end(), {"-Wall", "-Wextra", "-Wpedantic", "-Wshadow", "-Wconversion",
                                     "-Wformat=2", "-Werror", "-fdiagnostics-parseable-fixits"});
            if (cc.clang)
                args.insert(args.end(),
                            {"-Wunsafe-buffer-usage", "-Wreturn-stack-address", "-Wdangling"});
            else
                args.insert(args.end(),
                            {"-Wreturn-local-addr", "-Wdangling-pointer=2", "-Wuse-after-free=3"});
        }
        if (opt.checked_examples) {
            args.emplace_back("-Wno-unknown-attributes");
            auto include = this_exe().parent_path().parent_path() / "support";
            if (fs::is_directory(include))
                args.insert(args.end(), {"-isystem", compiler_path(include)});
        }
        if (unit.owner != "@std" && plan.nodes.at(unit.owner).cfg.contains("safety")) {
            auto requested = safety_flags(plan.nodes.at(unit.owner), cc);
            args.insert(args.end(), requested.begin(), requested.end());
        }
        if (unit.owner != "@std") {
            const auto &node = plan.nodes.at(unit.owner);
            // Dependency scans share the dialect, but only the compiling
            // frontend produces a complete evidence stream for this unit.
            if (enforce_safety(args, opt, cc, node) && compiling)
                attach_safety_report(args, opt, node, unit.file, base);
        }
        if (unit.c_source())
            return args;
        bool hint = unit.file.extension() == ".cppm" || unit.file.extension() == ".ixx" ||
                    unit.file.extension() == ".mpp" || unit.owner == "@std";
        bool interface_unit = cc.clang && (!unit.module.empty() || (unit.key.empty() && hint));
        args.insert(args.end(), {"-x", interface_unit ? "c++-module" : "c++"});
        return args;
    }

    void module_dependencies(Unit &u, const string &name) {
        auto report = Json::parse(read(base / (name + ".ddi")));
        auto version = report.at("version").get<int>();
        if ((version != 1 && (cc.clang || version != 0)) || report.at("revision") != 0 ||
            report.at("rules").size() != 1)
            fail("scan", "unsupported dependency report for " + u.label);
        const auto &rule = report.at("rules").at(0);
        if (rule.at("primary-output") != name)
            fail("scan", "unexpected primary output for " + u.label);
        if (rule.contains("provides")) {
            if (rule.at("provides").size() != 1)
                fail("scan", "expected one provider in " + u.label);
            u.module = rule.at("provides").at(0).at("logical-name");
            u.module_interface = rule.at("provides").at(0).value("is-interface", false);
            static const std::regex safe("^[a-zA-Z_][a-zA-Z0-9_]*([.][a-zA-Z_][a-zA-Z0-9_]*)*(:[a-"
                                         "zA-Z_][a-zA-Z0-9_]*([.][a-zA-Z_][a-zA-Z0-9_]*)*)?$");
            bool replacement = u.owner != "@std" && extension(u.module) &&
                named_local_extension_provider(plan.nodes.at(u.owner), u.module,
                    u8(u.file.lexically_relative(plan.root)), u.module_interface);
            if (!std::regex_match(u.module, safe) ||
                (u.owner != "@std" && reserved(u.module) && !replacement))
                fail("module", "unsupported module name " + u.module + " in " + u.label);
            if (!u.test.empty() || u.main)
                fail("module", "an executable entry cannot provide " + u.module);
        }
        if (!u.expected.empty() && u.module != u.expected)
            fail("generator", u.label + " must provide " + u.expected + ", got " +
                                  (u.module.empty() ? "no module" : u.module));
        if (rule.contains("requires"))
            for (const auto &r : rule.at("requires")) {
                if (r.value("lookup-method", "by-name") != "by-name")
                    fail("scan", "header units are not supported: " + u.label);
                u.imports.push_back(r.at("logical-name"));
            }
        // P1689 lists dependency edges as an unordered set. GCC may enumerate those
        // edges in a different order on each scan. Source order remains in the .ii hash.
        std::sort(u.imports.begin(), u.imports.end());
        u.imports.erase(std::unique(u.imports.begin(), u.imports.end()), u.imports.end());
    }

    void scan(Unit &u) {
        auto name = u8(u.object.filename());
        auto args = arguments(u);
        auto stamp = base / (name + ".scan");
        auto signature = base / (name + ".scan.json");
        auto identity =
            hash(Json::array({"scan-v4", context, u8(u.file), args, u.expected, u.lookup_namespace}).dump());
        if (u.cpp2)
            identity = hash(identity + u.cpp2->key);
        auto prior = Receipt::load(stamp);
        if (!opt.force && prior.id == identity && prior.dirs == inputs.directories &&
            fs::is_regular_file(signature) && file_hash(signature) == prior.output &&
            inputs.key(identity, prior.deps) == prior.key) {
            auto meta = stored(signature);
            if (meta.contains("key") && meta.contains("module") && meta.contains("imports")) {
                u.module = meta.at("module");
                u.module_interface = meta.value("interface", false);
                u.imports = meta.at("imports").get<Strings>();
                u.key = meta.at("key");
                u.scan_hit = true;
                return;
            }
        }
        if (u.device()) {
            auto calendar = calendar_before();
            string diagnostic, headers;
            bool portable = true;
            auto depfile = base / (name + ".d");
            for (auto &scan : cc.cuda->scans(args)) {
                scan.insert(scan.end(),
                            {"-M", compiler_path(u.file), "-o", u8(depfile.filename())});
                string messages;
                invoke(cc.cuda->driver, scan, base, "scanning CUDA input " + u.label, &messages);
                diagnostic += messages;
                auto files = dependencies(depfile, base);
                if (files.empty())
                    portable = false;
                headers += files;
            }
            auto deps = portable ? dated_inputs(headers, diagnostic, base, calendar) : string{};
            auto version = inputs.key(identity, deps);
            if (!version.empty()) {
                u.key = hash("cuda-input-v1" + version);
                auto data = Json{{"module", ""}, {"imports", Json::array()}, {"key", u.key}}.dump();
                write(signature, data);
                Receipt{identity, inputs.directories, version, hash(data), deps}.save(stamp);
            } else {
                // Some toolkit releases emit non-portable depfiles for paths
                // containing spaces. Retain correctness by bypassing reuse.
                u.key = hash(identity + nonce());
                if (fs::is_regular_file(stamp))
                    fs::remove(stamp);
            }
            return;
        }
        if (cc.clang && !u.c_source()) {
            Strings request = {"-format=p1689", "--", u8(cc.exe)};
            request.insert(request.end(), args.begin(), args.end());
            request.insert(request.end(), {"-c", compiler_path(u.file), "-o", name});
            auto scan = run_process(cc.scanner, request, base);
            if (scan.status)
                fail_source("compiler",
                            "scanning " + u.label + " failed (exit " + std::to_string(scan.status) +
                                ")\n" + trim(scan.err + "\n" + scan.out),
                            u.file, base, &opt);
            if (!scan.err.empty())
                std::osyncstream(std::cerr) << scan.err;
            write(base / (name + ".ddi"), scan.out);
        }
        args.insert(args.end(),
                    {"-E", "-MD", "-MF", name + ".d", "-Wdate-time", "-Wno-error=date-time"});
        if (!cc.clang && !u.c_source())
            args.insert(args.end(), {"-fdeps-format=p1689r5", "-fdeps-file=" + name + ".ddi",
                                     "-fdeps-target=" + name});
        args.insert(args.end(), {compiler_path(u.file), "-o", name + ".ii"});
        auto calendar = calendar_before();
        auto prep = run_process(cc.exe, args, base);
        if (prep.status)
            fail_source("compiler", "preprocessing " + u.label + "\n" + prep.err, u.file, base,
                        &opt);
        if (!prep.err.empty())
            std::osyncstream(std::cerr) << prep.err;
        if (!u.c_source())
            module_dependencies(u, name);
        // Retain the real scanner output with the exact include closure. An import
        // edge remains a separate input: dependency keys are folded in by compile().
        auto preprocessed = base / (name + ".ii");
        auto text_id = file_hash(preprocessed);
        u.key =
            hash(Json::array({context, u8(u.file), file_hash(u.file), text_id,
                              file_hash(base / (name + ".d")), arguments(u), u.imports, u.module})
                     .dump());
        if (u.cpp2)
            u.key = hash(u.key + u.cpp2->key);
        fs::remove(preprocessed);
        auto deps =
            dated_inputs(dependencies(base / (name + ".d"), base), prep.err, base, calendar);
        auto version_key = inputs.key(identity, deps);
        if (u.owner == "@std" && cc.family == "cxc" && !opt.force && !opt.checked_examples &&
            !opt.isolated && opt.command != "coverage" && opt.command != "profile" &&
            opt.command != "fuzz" && u.imports.empty() && compiler_path(u.file) == u8(u.file) &&
            prep.err.empty())
            u.shared.plan(plan.root, cc, inputs, u.file, u.module, arguments(u), text_id, deps);
        if (!version_key.empty()) {
            auto data = Json{{"module", u.module}, {"interface", u.module_interface},
                             {"imports", u.imports}, {"key", u.key}}.dump();
            write(signature, data);
            Receipt{identity, inputs.directories, version_key, hash(data), deps}.save(stamp);
        } else if (fs::is_regular_file(stamp))
            fs::remove(stamp);
    }
    // A call deliberately observes an import closure. An unrelated interface must
    // not force code generation or supply process-wide initializers for this trial.
    // Retain ordinary translation units, including module implementations whose
    // P1689 record only requires (rather than provides) their interface.
    void select_call_units(const Strings &scan_errors) {
        std::set<string> needed;
        for (auto &unit : units)
            if (unit.module.empty())
                needed.insert(unit.imports.begin(), unit.imports.end());
        bool changed = true;
        while (changed) {
            changed = false;
            for (auto &unit : units)
                if (!unit.module.empty() && needed.contains(unit.module))
                    for (auto &key : unit.imports)
                        changed |= needed.insert(key).second;
        }
        Strings errors;
        for (auto &err : scan_errors)
            if (!err.empty())
                errors.push_back(err);
        for (auto &key : needed)
            if (!reserved(key) && std::none_of(units.begin(), units.end(),
                                               [&](const Unit &u) { return u.module == key; })) {
                string message = "required module " + key + " is unavailable in this call";
                if (!errors.empty())
                    message += "\n" + join(errors, "\n");
                fail("import", message);
            }
        std::vector<Unit> selected;
        for (size_t i = 0; i < units.size(); ++i) {
            auto &unit = units[i];
            if (!scan_errors.at(i).empty() ||
                (!unit.module.empty() && !needed.contains(unit.module)))
                omitted.push_back(unit.label);
            else
                selected.push_back(std::move(unit));
        }
        units = std::move(selected);
    }
    // Retain the observed import closure before moving any units. A test that
    // does not match the requested modules needs no code generation or link.
    // Scan every source first, so preprocessing failures cannot turn a missing
    // edge into a claim that a test was unrelated.
    void select_tests() {
        std::map<string, Strings> graph;
        for (const auto &unit : units)
            if (!unit.module.empty())
                graph[unit.module] = unit.imports;
        std::vector<Unit> keep;
        for (auto &unit : units) {
            if (!unit.test.empty()) {
                auto pending = unit.imports;
                while (!pending.empty()) {
                    auto name = std::move(pending.back());
                    pending.pop_back();
                    if (!unit.visible.insert(name).second)
                        continue;
                    if (auto it = graph.find(name); it != graph.end())
                        pending.insert(pending.end(), it->second.begin(), it->second.end());
                }
                if (!selected_test(root, unit.test, opt, unit.visible)) {
                    filtered.push_back(std::move(unit));
                    continue;
                }
            }
            keep.push_back(std::move(unit));
        }
        units = std::move(keep);
    }
    void prepare() {
        collect(root.id);
        // The safety audit uses the same source set as the later test run,
        // but must neither link nor run the test programs during the audit.
        if (opt.verifier && opt.command == "check" && opt.include_tests && !root.is_host)
            for (const auto &file : discover(root.dir / "tests"))
                add(root.id, file, false, u8(file.stem()));
        if (testing) {
            if (opt.command == "boundary") {
                for (auto &[name, source] : boundary_sources(root, opt)) {
                    auto file = local(base, "boundary/" + hash(source).substr(0, 24) + ".cpp",
                                      "boundary source");
                    if (!fs::is_regular_file(file) || read(file) != source)
                        write(file, source);
                    add(root.id, file, false, name);
                }
            }
            if (opt.command == "call")
                units.push_back(call_source(true));
            std::set<string> tests;
            if (opt.command != "call" && opt.command != "boundary")
                for (const auto &f : discover(root.dir / case_directory(opt))) {
                    string id = u8(f.stem());
                    if (opt.command == "tune" && id != opt.label)
                        continue;
                    if (!tests.insert(id).second)
                        fail("test", "duplicate test name " + id);
                    add(root.id, f, false, id);
                }
            if (opt.doc_test) {
                for (auto &[name, body] : documentation_tests(root.dir)) {
                    if (!tests.insert(name).second)
                        fail("doc", "duplicate documentation test " + name);
                    auto file = local(base, "doctest/" + name + ".cpp", "documentation example");
                    if (!fs::exists(file) || read(file) != body)
                        write(file, body);
                    add(root.id, file, false, name);
                }
            }
            if (case_directory(opt) == "tests" && root.cfg.contains("scenarios")) {
                for (const auto &[name, scenario] : root.cfg.at("scenarios").items()) {
                    if (!tests.contains(name))
                        fail("test", "missing tests/" + name + ".cpp for " +
                                         scenario.at("entry").get<string>());
                    if (!scenario.contains("sample") &&
                        (!scenario.contains("cases") || scenario.at("cases").empty()))
                        fail("test", root.id + "/" + name + " needs at least one case");
                }
            }
        }
        // The current built-in Cpp2 scope is source-only. Named module
        // scanning must not launch the historical external translator.
        for(const auto& unit:units)
            if(native_cpp2_source(unit.file)||unit.file.extension()==".h2")
                fail("cpp2","built-in Native Cpp2 is only admitted by the explicit source-only route, not a named module or translated header");
        NamedLookupScopes lookup_scopes;
        auto prepare_lookup_scopes = [&](size_t begin) {
            for (size_t i = begin; i < units.size(); ++i) {
                auto &unit = units[i];
                unit.lookup_namespace = lookup_scopes.observe(
                    plan.root, unit.file, base, arguments(unit)).identity;
            }
        };
        prepare_lookup_scopes(0);
        bool uses_std = false;
        std::set<string> extensions;
        const bool local_call = testing && opt.command == "call";
        Strings scan_errors(units.size());
        auto lookahead = job_budget(units.size(), opt.jobs);
        for (size_t i = 0; i < lookahead; ++i)
            inputs.prefetch(units[i].file);
        parallel_for(units.size(), opt.jobs, [&](size_t i) {
            if (i + lookahead < units.size())
                inputs.prefetch(units[i + lookahead].file);
            auto &unit = units.at(i);
            try {
                scan(unit);
            } catch (const internal::Failure &error) {
                auto ext = unit.file.extension();
                if (!local_call || error.code != "compiler" ||
                    (ext != ".cppm" && ext != ".mpp" && ext != ".ixx"))
                    throw;
                scan_errors[i] = error.what();
                unit.module.clear();
                unit.imports.clear();
            }
        });
        if (local_call)
            select_call_units(scan_errors);
        if (testing && opt.command == "test" &&
            (!opt.modules.empty() || !opt.filter.empty() || !opt.label.empty() ||
             !opt.tag.empty() || list_tests(opt)))
            select_tests();
        for (auto &u : units) {
            for (const auto &name : u.imports) {
                if (name == "std")
                    uses_std = true;
                if (name == "cx.runtime" || extension(name))
                    extensions.insert(name);
            }
        }
        for (const auto &unit : units)
            if (!unit.module.empty() && unit.owner != "@std" && extension(unit.module) &&
                named_local_extension_provider(plan.nodes.at(unit.owner), unit.module,
                    u8(unit.file.lexically_relative(plan.root)), unit.module_interface))
                extensions.erase(unit.module);
        const auto first_sdk = units.size();
        for (const auto &name : extensions) {
            if (name == "cx.runtime") {
                if (!cc.freestanding() || root.is_host)
                    fail("runtime", "import cx.runtime requires --runtime freestanding");
            } else if (cc.extensions_digest.empty()) {
                fail("module", "import " + name + " requires the hosted CX extension library");
            }
            auto dir =
                cc.exe.parent_path().parent_path() / "include/c++" / cc.engine_version / "cx";
            add("@std", dir / (name.substr(3) + ".cppm"), false, {}, name);
        }
        if (uses_std) {
            const auto minimal = cc.freestanding() && !root.is_host;
            if (minimal && cc.freestanding_std.empty())
                fail("runtime", "import std requires a CXC SDK with freestanding cxlib++");
            if (!minimal && cc.std_module.empty())
                fail("std", "import std requires libstdc++.modules.json and its std source");
            add("@std", minimal ? cc.freestanding_std : cc.std_module, false, {}, "std");
        }
        prepare_lookup_scopes(first_sdk);
        parallel_for(units.size() - first_sdk, opt.jobs, [&](size_t i) {
            auto begin = std::chrono::steady_clock::now();
            auto &unit = units[first_sdk + i];
            scan(unit);
            unit.scan_micros = std::chrono::duration_cast<std::chrono::microseconds>(
                                   std::chrono::steady_clock::now() - begin)
                                   .count();
        });
        for (size_t i = 0; i < units.size(); ++i) {
            const auto &u = units.at(i);
            // Check cached and fresh P1689 results alike. This narrow native
            // route permits translated consumers, not new provider ownership.
            if (root.cfg.contains("native") && u.cpp2)
                named_native_cpp2_consumer_scan(u.module, u.label);
            if (u.module.empty())
                continue;
            auto [it, ok] = providers.emplace(u.module, i);
            if (!ok)
                fail("duplicate", "module " + u.module + " is provided by " +
                                      units.at(it->second).label + " and " + u.label);
        }
        if (local_call)
            return;
        for (const auto &unit : units) {
            if (unit.owner == "@std" || !unit.module_interface)
                continue;
            const auto &node = plan.nodes.at(unit.owner);
            if (named_native(node) &&
                !node.cfg.at("native").at("moduleInterfaces")
                     .contains(u8(unit.file.lexically_relative(plan.root))))
                fail("module", "compiler-reported module interface " + unit.label +
                               " has no explicit module-interfaces declaration");
        }
        for (const auto &id : members) {
            const auto &node = plan.nodes.at(id);
            if (!node.cfg.contains("native"))
                continue;
            const auto module_interfaces = node.cfg.at("native").value("moduleInterfaces", Json::object());
            for (const auto &[file, _] : module_interfaces.items()) {
                auto found = std::find_if(units.begin(), units.end(), [&](const Unit &unit) {
                    return unit.owner == id && unit.file == local(plan.root, file, "module interface");
                });
                if (found == units.end() || found->module.empty() || !found->module_interface)
                    fail("module", "declared module interface " + file +
                                   " must provide an exported interface according to the compiler scan");
            }
        }
        for (const auto &id : members) {
            const auto &cfg = plan.nodes.at(id).cfg;
            for (const auto &name : cfg.value("exports", Strings{})) {
                if (!providers.contains(name) || units.at(providers.at(name)).owner != id)
                    fail("export", id + " declares " + name + " but no source provides it");
            }
        }
    }

    void compile(Unit &u, Strings &stack) {
        if (u.state == Unit::done)
            return;
        if (u.state == Unit::visiting)
            fail("cycle", "module cycle: " + join(stack, " -> ") + " -> " + u.module);
        u.state = Unit::visiting;
        stack.push_back(u.module.empty() ? u.label : u.module);
        Strings deps;
        for (const auto &name : u.imports) {
            if (!providers.contains(name))
                fail("import",
                     u.label + " imports " + name + " but no selected source provides it");
            auto &other = units.at(providers.at(name));
            if (other.owner != "@std" && named_native(plan.nodes.at(u.owner)) &&
                public_module(u) && !public_module(other))
                fail("private", "public module interface " + u.label + " requires " + name +
                                ", which is provided by a private source");
            if (other.owner != u.owner && other.owner != "@std") {
                const auto &owner = plan.nodes.at(u.owner);
                auto contains = [&](const Strings &ids) {
                    return std::find(ids.begin(), ids.end(), other.owner) != ids.end();
                };
                if (contains(owner.private_deps) && !u.module.empty() && !u.module.contains(':')) {
                    if (public_module(u))
                        fail("private", u.label + " imports implementation-only dependency " +
                                            other.owner + " in a public module");
                }
                if (!contains(owner.deps) &&
                    ((u.test.empty() && !(u.main && example())) || !contains(owner.dev_deps)))
                    fail("import",
                         u.label + " needs a direct dependency on " + other.owner + " for " + name);
                if (!public_module(other))
                    fail("private", u.label + " imports " + name + ", which " + other.owner +
                                        " does not export");
            }
            compile(other, stack);
            u.level = std::max(u.level, other.level + 1);
            u.visible.insert(name);
            u.visible.insert(other.visible.begin(), other.visible.end());
            deps.push_back(other.key);
        }
        stack.pop_back();
        u.scan_key = u.key;
        u.key = hash(u.key + Json(deps).dump());
        u.state = Unit::done;
    }
    bool public_module(const Unit &unit) const {
        const auto &node = plan.nodes.at(unit.owner);
        if (node.cfg.contains("native")) {
            const auto &native = node.cfg.at("native");
            const auto scopes = native.value("moduleInterfaces", Json::object());
            const auto file = u8(unit.file.lexically_relative(plan.root));
            return scopes.contains(file) && scopes.at(file) == "PUBLIC";
        }
        const auto names = node.cfg.value("exports", Strings{});
        return std::find(names.begin(), names.end(), unit.module) != names.end();
    }
    void action(Unit &u) {
        const bool collect_facts = (opt.compile_facts || opt.analyzer_collect_semantic) && !root.is_host && u.owner != "@std" &&
            !u.device() && u.module.empty();
        const auto &diagnostic_policy = u.owner == "@std" ? root_diagnostic_policy
                                                         : diagnostic_policies.at(u.owner);
        auto start = std::chrono::steady_clock::now();
        auto obj = u8(u.object.filename());
        auto stamp = base / (obj + ".json");
        Paths outputs{u.object};
        if (opt.command == "coverage" && !root.is_host) {
            auto notes = u.object;
            notes.replace_extension(".gcno");
            outputs.push_back(notes);
        }
        if (!u.module.empty()) {
            auto gcm = u.module;
            std::replace(gcm.begin(), gcm.end(), ':', '-');
            outputs.push_back(cc.clang ? base / (obj + ".pcm")
                                       : base / "gcm.cache" / (gcm + ".gcm"));
        }
        u.command = arguments(u, true);
        if (cc.clang && !u.device() && !u.c_source()) {
            for (const auto &dep : u.visible) {
                auto pcm = u8(units.at(providers.at(dep)).object) + ".pcm";
                u.command.push_back("-fmodule-file=" + dep + "=" + pcm);
            }
            if (!u.module.empty())
                u.command.emplace_back("-fmodule-output=" + obj + ".pcm");
            if (u.owner == "@std")
                u.command.emplace_back("-Wno-reserved-module-identifier");
        }
        bool syntax_only =
            opt.command == "check" && u.module.empty() && !root.is_host && !u.device();
        if (syntax_only)
            u.command.insert(u.command.end(), {"-fsyntax-only", compiler_path(u.file)});
        else
            u.command.insert(u.command.end(), {"-c", compiler_path(u.file), "-o", obj});
        ResolutionCapture capture(wants_resolutions(opt) && !root.is_host && u.owner != "@std" &&
                                  u.test.empty() && !u.c_source() && !u.device());
        const bool reuse = !opt.force && !collect_facts && capture.reusable(plan.root, u.key, u.file);
        if (reuse && current(stamp, u.key, outputs)) {
            u.hit = true;
            u.reason = "verified outputs";
        } else if (syntax_only) {
            auto receipt = base / (obj + ".checked");
            if (!opt.force && !collect_facts && current(receipt, u.key, {})) {
                u.hit = true;
                u.reason = "verified syntax and type check";
            } else {
                std::osyncstream(std::cerr) << "   Check  " << u.label << "\n";
                u.messages = compile_source(cc, plan.root, base, u.file, u.command,
                                            "checking " + u.label, u.diagnostics, opt, &diagnostic_policy, collect_facts ? &u.compile_facts : nullptr);
                record(receipt, u.key, {});
                u.reason = "checked without code generation";
            }
        } else {
            auto previous = stored(stamp);
            if (opt.force)
                u.reason = "forced rebuild";
            else if (!previous.contains("key"))
                u.reason = "new translation unit";
            else if (previous.at("key") != u.key)
                u.reason = "source, preprocessing, options or imported module changed";
            else
                u.reason = "missing or damaged output";
            if (reuse && restore_action(plan.root, u.key, outputs)) {
                u.hit = true;
                u.reason = "restored verified content";
            } else {
                if (!collect_facts && u.shared.build(cc, u.command, outputs, u.module, u.messages)) {
                    if (u.shared.status == "restored") {
                        u.hit = true;
                        u.reason = "restored verified SDK module";
                    } else
                        u.reason = "compiled SDK module in shared cache";
                } else {
                    std::osyncstream(std::cerr)
                        << " Compile  " << u.label
                        << (u.module.empty() ? "" : "  [" + u.module + "]") << "\n";
                    if (u.device())
                        invoke(cc.cuda->driver, u.command, base, "compiling " + u.label,
                               &u.messages);
                    else if (wants_resolutions(opt)) {
                        auto instrumented = u.command;
                        capture.instrument(instrumented);
                        u.messages = compile_source(cc, plan.root, base, u.file, instrumented,
                                                    "compiling " + u.label, u.diagnostics, opt, &diagnostic_policy, collect_facts ? &u.compile_facts : nullptr);
                        capture.finish(plan.root, u.key, u.file);
                    } else
                        u.messages = compile_source(cc, plan.root, base, u.file, u.command,
                                                    "compiling " + u.label, u.diagnostics, opt, &diagnostic_policy, collect_facts ? &u.compile_facts : nullptr);
                }
                store_action(plan.root, u.key, outputs);
            }
            record(stamp, u.key, outputs);
        }
        u.micros = std::chrono::duration_cast<std::chrono::microseconds>(
                       std::chrono::steady_clock::now() - start)
                       .count();
    }
    void run_unit(Unit &u) {
        if (!u.compact) {
            action(u);
            return;
        }
        auto hint = "serializer-v1/" + u.key;
        auto start = std::chrono::steady_clock::now();
        if (opt.force || load_snapshot(plan.root, hint) != "general") {
            try {
                action(u);
                return;
            } catch (const internal::Failure &e) {
                if (e.code != "compiler" ||
                    string(e.what()).find("CX_REQUIRES_GENERAL_SERIALIZER") == string::npos)
                    throw;
            }
        }
        // Only this leaf is replaced. All its imports are already built.
        // No program is run until we have a working serializer.
        auto fallback = call_source(false);
        scan(fallback);
        if (fallback.imports != u.imports || !fallback.module.empty())
            fail("call", "serializer fallback changed the module dependencies");
        Strings stack;
        compile(fallback, stack);
        action(fallback);
        save_snapshot(plan.root, hint, "general");
        fallback.micros = std::chrono::duration_cast<std::chrono::microseconds>(
                              std::chrono::steady_clock::now() - start)
                              .count();
        u = std::move(fallback);
    }
    void compile_all() {
        Strings stack;
        std::vector<std::vector<size_t>> needs(units.size());
        for (size_t i = 0; i < units.size(); ++i) {
            auto &unit = units[i];
            compile(unit, stack);
            for (const auto &m : unit.imports)
                needs[i].push_back(providers.at(m));
        }
        auto times = dispatch_graph(needs, opt.jobs, [&](size_t i) { run_unit(units[i]); });
        for (size_t i = 0; i < units.size(); ++i) {
            units[i].dispatch = times[i];
            if (units[i].hit)
                ++hits;
            else
                ++compiled;
        }
    }
    Path link_natives() {
        std::map<string, Path> products;
        for (const auto &id : plan.order) {
            if (!members.contains(id))
                continue;
            const auto &node = plan.nodes.at(id);
            const auto &native = node.cfg.at("native");
            const bool archive = native.at("kind") == "static";
            auto name = native.value("output", archive ? "lib" + node.alias + ".a" : node.alias);
            name = native.value(opt.release ? "outputRelease" : "outputDev", name);
            if (plan.target.os == "windows" && !archive && !name.ends_with(".exe"))
                name += ".exe";
            auto directory = local(base, "native/" + node.alias, "native module output directory");
            fs::create_directories(directory);
            auto out = local(directory, name, "native module output");
            auto pending = out;
            pending += ".pending";
            auto driver = archive ? (windows_cross(cc) ? mingw_tool(cc.target_root, "ar")
                                                       : tool("ar")) : cc.exe;
            Strings command, keys, labels;
            if (archive)
                command = {"rcsD", u8(pending)};
            for (const auto &unit : units)
                // SDK module providers are shared by this selected import graph.
                // Link their objects once in the final app, never in each archive.
                if (unit.owner == id || (!archive && unit.owner == "@std")) {
                    command.push_back(u8(unit.object));
                    keys.push_back(file_hash(unit.object));
                    labels.push_back(unit.label);
                }
            Strings ordered;
            if (!archive) {
                ordered = named_native_link_order(plan, node);
                for (const auto &dependency : ordered) {
                    if (!products.contains(dependency) ||
                        plan.nodes.at(dependency).cfg.at("native").at("kind") != "static")
                        fail("module", "native module links require selected static dependencies");
                    command.push_back(u8(products.at(dependency)));
                    keys.push_back(file_hash(products.at(dependency)));
                }
                command.insert(command.end(), {"-o", u8(pending)});
                cc.runtime_flags(command);
                if (!cc.clang)
                    command.emplace_back("-lstdc++exp");
                for (const auto *key : {"link", opt.release ? "linkRelease" : "linkDev"})
                    for (const auto &flag : native.value(key, Strings{})) {
                        validate_native_option(flag, true);
                        command.push_back(flag);
                    }
                for (const auto &flag : named_native_target(native, plan.target.id).value("link", Strings{})) {
                    validate_native_option(flag, true);
                    command.push_back(flag);
                }
                for (const auto &flag : flags)
                    if (flag.starts_with("-fsanitize=") || flag == "-pg" || flag == "--coverage" ||
                        flag == "-fcontracts")
                        command.push_back(flag);
            }
            auto result = link_product(plan.root, cc, opt, inputs.environment, out, driver,
                                       command, keys, archive ? "static" : "app", {});
            if (!archive)
                stage_pe_runtime(cc, out);
            result.details["units"] = labels;
            result.details["orderedLibraries"] = ordered;
            // Capture the identity and successful state from this actual
            // link invocation, rather than inferring them from the public
            // outputs map or another group's link metadata.
            native_artifacts.observe(root.id, id, out, result.status);
            link_details[id] = std::move(result.details);
            products[id] = out;
        }
        return products.at(root.id);
    }
    Path link(const string &test = {}) {
        auto label =
            test.empty() ? entry.product(root.cfg.at("name").get<string>()) : "test-" + test;
        auto out = cc.wasm             ? base / path(label + ".wasm")
                   : windows_cross(cc) ? base / path(label + ".exe")
                                       : binary(base / path(label));
        Strings args, keys, labels;
        if (opt.command == "boundary" && test == "cx-boundary-plugin") {
#ifdef _WIN32
            out = base / ("cx_" + opt.label + ".dll");
            args.insert(args.end(), {"-shared", "-Wl,--export-all-symbols"});
#else
            args.insert(args.end(), {"-shared", "-Wl,--no-undefined"});
#endif
        }
        for (const auto &u : units) {
            if (testing && u.main)
                continue;
            if (opt.command == "boundary" && test == "cx-boundary-probe" && u.test != test)
                continue;
            bool adapter = opt.command == "boundary" && test == "cx-boundary-worker" &&
                           u.test == "cx-boundary-plugin";
            if (!u.test.empty() && u.test != test && !adapter)
                continue;
            args.push_back(u8(u.object.filename()));
            keys.push_back(file_hash(u.object));
            labels.push_back(root.id + "/" + u.label);
        }
        args.insert(args.end(), {"-o", u8(out.filename()) + ".pending"});
        if (!root.is_host)
            cc.runtime_flags(args);
        if (cc.wasm)
            wasm_link(cc, args, test.empty());
        else if (root.is_host || !cc.freestanding())
            args.emplace_back("-lstdc++exp");
        if (cc.cuda && !root.is_host)
            args.insert(args.end(), cc.cuda->link.begin(), cc.cuda->link.end());
        if (providers.contains("cx.async") || upstream_threads(plan, root, testing || example()))
            args.emplace_back("-pthread");
        if ((root.is_host ? host().os : plan.target.os) == "windows" &&
            (providers.contains("cx.net") || providers.contains("cx.http")))
            args.emplace_back("-lws2_32");
        if (opt.static_runtime && !root.is_host)
            args.insert(args.end(), {"-static-libstdc++", "-static-libgcc"});
#ifndef _WIN32
        if (opt.command == "boundary")
            args.emplace_back("-ldl");
#endif
        for (const auto &f : flags)
            if (f.starts_with("-fsanitize=") || f == "-pg" || f == "--coverage" ||
                f == "-fcontracts")
                args.push_back(f == "-fsanitize=fuzzer-no-link" ? "-fsanitize=fuzzer" : f);
#ifdef _WIN32
        if (opt.command == "fuzz" && !root.is_host) {
            auto runtime = cc.exe.parent_path().parent_path() / "lib/clang" /
                           cc.version.substr(0, cc.version.find('.')) /
                           "lib/windows/libclang_rt.fuzzer-x86_64.a";
            if (!fs::is_regular_file(runtime))
                fail("fuzz", "missing Windows libFuzzer runtime: " + u8(runtime));
            args.insert(args.end(), {u8(runtime), "-lpsapi", "-lws2_32", "-ldbghelp"});
            keys.push_back(file_hash(runtime));
            // compiler-rt exports Windows fallback hooks with a Def suffix.
            // The COFF aliases preserve any overrides supplied by the harness.
            for (string name :
                 {"LLVMFuzzerInitialize", "LLVMFuzzerCustomMutator", "LLVMFuzzerCustomCrossOver",
                  "__lsan_enable", "__lsan_disable", "__lsan_do_recoverable_leak_check",
                  "__sanitizer_log_write", "__sanitizer_purge_allocator",
                  "__sanitizer_print_memory_profile", "__msan_scoped_disable_interceptor_checks",
                  "__msan_scoped_enable_interceptor_checks", "__msan_unpoison",
                  "__msan_unpoison_param"})
                args.push_back("-Wl,--Xlink=/alternatename:" + name + "=" + name + "Def");
        } else if (!cc.wasm && cps_backend_arguments(plan, root, cc.family, testing || example()).at("runtimeFiles").empty() &&
                   (root.is_host || (!opt.asan && !opt.ubsan && cc.runtime != "shared")))
            args.push_back("-static");
#endif
        auto link_options = opt;
        if (cps_link_arguments(args, plan, root, cc.family, testing || example())) link_options.force = true;
        auto linked = link_product(plan.root, cc, link_options, inputs.environment, out, cc.exe, args, keys,
                                   "program", {});
        stage_pe_runtime(cc, out);
        stage_cps_runtime(plan, root, out, testing || example());
        linked.details["units"] = labels;
        link_details[root.id + (test.empty() ? "" : "/" + test)] = std::move(linked.details);
        return out;
    }
};

struct Builder {
    const Plan &plan;
    const Compiler &cc;
    const Options &opt;
    Inputs &inputs;
    std::map<string, Path> tools, boundary_products;
    NamedNativeArtifactLedger native_artifacts;
    int hits = 0, compiled = 0;
    Suite suite;
    Builder(const Plan &p, const Compiler &c, const Options &o, Inputs &in)
        : plan(p), cc(c), opt(o), inputs(in), suite{p, o, c} {}
    Strings omitted;
    Json graph = Json::array(), database = Json::array(), outputs = Json::object(),
         link_details = Json::object(), programs = Json::object();
    void remember(const Group &g) {
        if (!g.root.is_host && !g.entry.file.empty())
            programs[g.root.id] = g.entry.data(g.root.dir);
        omitted.insert(omitted.end(), g.omitted.begin(), g.omitted.end());
        for (const auto &unit : g.units) {
            Strings cmd = unit.command;
            std::erase_if(cmd, [](const auto &a) { return a.starts_with("-fcx-safety-report="); });
            cmd.insert(cmd.begin(), u8(unit.device() ? cc.cuda->driver : cc.exe));
            graph.push_back({{"package", unit.owner},
                             {"group", g.root.id},
                             {"executionRole", g.root.is_host ? "host" : "target"},
                             {"triple", cc.triple},
                             {"source", u8(unit.file)},
                             {"label", unit.label},
                             {"sourceSha256", inputs.digest(u8(unit.file))},
                             {"module", unit.module},
                             {"imports", unit.imports},
                             {"test", unit.test},
                             {"key", unit.key},
                             {"localKey", unit.scan_key},
                             {"schedule",
                              {{"readyUs", unit.dispatch.ready},
                               {"startUs", unit.dispatch.started},
                               {"endUs", unit.dispatch.finished},
                               {"queueUs", unit.dispatch.started - unit.dispatch.ready},
                               {"downstreamLevels", unit.dispatch.downstream}}},
                             {"object", u8(unit.object)},
                             {"language", unit.device()     ? "cuda"
                                          : unit.c_source() ? "c"
                                                            : "c++"},
                             {"syntaxOnly", opt.command == "check" && unit.module.empty() &&
                                                !g.root.is_host && !unit.device()},
                             {"cached", unit.hit},
                             {"scanCached", unit.scan_hit},
                             {"reason", unit.reason},
                             {"microseconds", unit.micros},
                             {"level", unit.level},
                             {"directory", u8(g.base)},
                             {"arguments", cmd}});
            if (!unit.compile_facts.is_null()) graph.back()["compileFacts"] = unit.compile_facts;
            if (unit.cpp2)
                unit.cpp2->describe(graph.back());
            if (unit.owner == "@std") {
                graph.back()["moduleCache"] = unit.shared.report();
                graph.back()["moduleCache"]["scanMicroseconds"] = unit.scan_micros;
            }
            if (unit.test == "cx-call")
                graph.back()["serializer"] = unit.compact ? "compact" : "general";
            compiler_diagnostics(plan.root, graph.back(), unit.messages, opt.json,
                                 unit.diagnostics);
            if (graph.back().contains("diagnostics")) {
                const auto &policy = unit.owner == "@std" ? g.root_diagnostic_policy
                                                          : g.diagnostic_policies.at(unit.owner);
                apply_diagnostic_pattern_policy(graph.back()["diagnostics"], policy);
            }
            if (unit.owner != "@std")
                database.push_back({{"directory", u8(g.base)},
                                    {"file", u8(unit.file)},
                                    {"arguments", cmd},
                                    {"output", u8(unit.object)}});
        }
    }
    void run_tests(Group &g) {
        if (opt.command == "coverage")
            for (const auto &u : g.units) {
                auto data = u.object;
                data.replace_extension(".gcda");
                if (fs::is_regular_file(data))
                    fs::remove(data);
            }
        for (const auto &unit : g.units) {
            if (unit.test.empty())
                continue;
            auto exe = g.link(unit.test);
            if (opt.command == "tune") {
                auto evidence = measure_backends(plan, g.root, cc, opt, exe);
                if (evidence.at("eligible") == true)
                    ++suite.passed;
                else
                    ++suite.failed;
                suite.results[g.root.alias + "/" + unit.test] = std::move(evidence);
            } else
                suite.run(g.root, unit.test, exe, file_hash(exe),
                          {unit.label, unit.imports, unit.visible});
        }
        if (opt.command == "coverage")
            for (const auto &u : g.units)
                if (u.owner != "@std")
                    suite.report_coverage(u.object, u.file);
    }
    Path build(const string &id) {
        const auto &pkg = plan.nodes.at(id);
        const bool explicit_native_test = opt.command == "test" && pkg.cfg.contains("native");
        if (explicit_native_test) {
            if (pkg.cfg.at("native").at("kind") != "test") return {};
            if (list_tests(opt)) {
                suite.run_native(pkg, {}, {});
                return {};
            }
        }
        bool testing =
            (!case_directory(opt).empty() || opt.command == "call" || opt.command == "boundary") &&
            !pkg.is_host && !explicit_native_test;
        if (testing && opt.doc_test && discover(pkg.dir / "examples").empty() &&
            documentation_tests(pkg.dir).empty())
            testing = false;
        if (testing && !(opt.verifier && opt.command == "test") && opt.command != "call" &&
            opt.command != "boundary" && discover(pkg.dir / case_directory(opt)).empty() &&
            !opt.doc_test && (case_directory(opt) != "tests" || !pkg.cfg.contains("scenarios")))
            return {};
        Group group(plan, cc, opt, pkg, testing, tools, inputs, hits, compiled, link_details, native_artifacts);
        group.prepare();
        for (auto &test : group.filtered)
            suite.run(pkg, test.test, {}, {}, {test.label, test.imports, test.visible});
        if (testing && list_tests(opt)) {
            for (const auto &unit : group.units)
                if (!unit.test.empty())
                    suite.run(pkg, unit.test, {}, {}, {unit.label, unit.imports, unit.visible});
            return {};
        }
        if (!group.filtered.empty() && std::none_of(group.units.begin(), group.units.end(),
                                                    [](const Unit &u) { return !u.test.empty(); }))
            return {};
        group.compile_all();
        remember(group);
        if (pkg.cfg.contains("native")) {
            if (opt.command == "check")
                return {};
            if (opt.command == "run" && pkg.cfg.at("native").at("kind") != "app")
                fail("entry", "select a native module application");
            auto result = group.link_natives();
            outputs[pkg.id] = u8(result);
            if (explicit_native_test) {
                suite.run_native(pkg, result, file_hash(result));
                return {};
            }
            if (opt.command == "build" && !opt.json)
                std::cout << u8(result) << "\n";
            return result;
        }
        if (testing && opt.command == "boundary") {
            for (auto category : {"worker", "plugin", "probe"}) {
                if (opt.action == "builtin" && string(category) != "worker")
                    continue;
                if (opt.action == "plugin" && string(category) == "worker")
                    continue;
                if (opt.action == "process" && string(category) == "plugin")
                    continue;
                boundary_products[category] = group.link(string("cx-boundary-") + category);
            }
            return {};
        }
        if (testing && opt.command == "call")
            return group.link("cx-call");
        if (testing) {
            run_tests(group);
            return {};
        }
        const bool app = std::any_of(group.units.begin(), group.units.end(),
                                     [](const auto &u) { return u.main; });
        if (!app) {
            if (pkg.is_host || opt.command == "run")
                fail("entry", id + " is a library. An application needs src/main.cpp, "
                                   "src/main.cpp2 or src/main.cu.");
            if (pkg.cfg.value("exports", Strings{}).empty())
                fail("entry", id + " needs src/main.cpp, src/main.cpp2, src/main.cu or exported "
                                   "library modules");
            return {};
        }
        if (!pkg.is_host &&
            (opt.command == "check" || opt.command == "trace" || opt.command == "inspect" ||
             opt.command == "expand" || opt.command == "graph" || opt.command == "query" ||
             opt.command == "diff" || opt.command == "doc" || opt.command == "lint" ||
             opt.command == "fix" || opt.command == "lsp"))
            return {};
        auto result = group.link();
        if (!pkg.is_host)
            outputs[pkg.id] = u8(result);
        if (opt.command == "build" && !pkg.is_host && !opt.json)
            std::cout << u8(result) << "\n";
        return result;
    }
};
} // namespace

namespace {
struct ProviderProducts {
    Path directory;
    bool keep=false;
    ~ProviderProducts(){
        if(!keep) {
            std::error_code ec;
            fs::remove_all(directory,ec);
        }
    }
};
Path fresh_module_products(const Plan& plan) {
    const auto parent=artifact(plan.root,"native-provider","Native module products");
    fs::create_directories(parent);
    const auto fresh=local(parent,nonce(),"Native module transaction");
    if(!fs::create_directory(fresh)) fail("module","cannot create fresh Native module transaction");
    return fresh;
}
struct NativeProviderResult {
    Path source,object,bmi;
    Json report,safety;
    long long micros;
};
NativeProviderResult compile_native_provider(const Plan& plan,const Compiler& cc,const Options& opt,
                                             const NativeModuleProvider& provider,const Path& fresh) {
    const auto source=local(plan.root,provider.source,"Native module provider source");
    if(!fs::is_regular_file(source) || fs::is_symlink(source))
        fail("module","missing regular Native module provider source");
    const auto object=fresh/"provider.o", bmi=fresh/"provider.bmi", facts=fresh/"provider.json";
    Strings args={"-std=c++"+std::to_string(provider.edition),"-fdiagnostics-color=never"};
    cc.runtime_flags(args);
    args.insert(args.end(),{"-nostdinc","-nostdinc++",native_sdk_sysroot_argument(cc.native_sdk_discovery),
                            "--strict",opt.release ? "-O2" : "-O0",
                            "--module-provider="+provider.name,"--module-bmi="+u8(bmi),
                            "--module-facts="+u8(facts),"-c",u8(source),"-o",u8(object)});
    Json diagnostics;
    const auto before=std::chrono::steady_clock::now();
    auto provider_options=opt;
    provider_options.typed_facts=false;provider_options.diagnostic_facts=false;
    compile_source(cc,plan.root,plan.root,source,args,"compiling Native module provider",diagnostics,provider_options);
    const auto unit_us=std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now()-before).count();
    const auto safe=native_runtime_strict_sidecar(object);
    for(const auto& file:{object,bmi,facts,safe})
        if(fs::is_symlink(file) || !fs::is_regular_file(file))
            fail("module","Native provider did not produce its fresh regular object, BMI and proof");
    if(fs::file_size(facts)>1024*1024 || fs::file_size(safe)>1024*1024)
        fail("module","Native provider proof exceeds its bounded report size");
    auto report=native_module_provider_report(read(facts),provider.name,provider.edition,
        source,object,bmi,fs::file_size(object),fs::file_size(bmi));
    auto safety=native_runtime_strict_report(read(safe),provider.edition);
    if(!report || !safety || safety->at("summary").at("objectBytes")!=report->at("objectBytes"))
        fail("module","invalid or mismatched Native module provider proof");
    return {source,object,bmi,std::move(*report),std::move(*safety),unit_us};
}
Json provider_unit(const NativeProviderResult& product,const NativeModuleProvider& provider) {
    return {{"source",u8(product.source)},{"object",u8(product.object)},{"bmi",u8(product.bmi)},
            {"module",provider.name},{"nativeSafety",product.safety},{"microseconds",product.micros}};
}
int execute_native_provider(const Plan& plan,const Compiler& cc,const Options& opt) {
    const auto started=std::chrono::steady_clock::now();
    const auto provider=native_module_provider(plan,opt);
    ProviderProducts transaction{fresh_module_products(plan)};
    const auto product=compile_native_provider(plan,cc,opt,provider,transaction.directory);
    Json data={{"schema",1},{"compiler",cc.data()},{"plan",plan.data()},{"providerOnly",true},
               {"status","produced"},{"compiled",1},{"cached",0},{"nativeModuleProvider",product.report},
               {"nativeSafety",{{"scope","native-runtime-scope-v1"},{"fullStrict",false},{"frontend","CXCfronted"}}},
               {"units",Json::array({provider_unit(product,provider)})},
               {"outputs",{{"object",u8(product.object)},{"bmi",u8(product.bmi)}}},
               {"links",Json::object()},{"linkDetails",Json::object()},
               {"timings",{{"buildUs",std::chrono::duration_cast<std::chrono::microseconds>(
                   std::chrono::steady_clock::now()-started).count()}}}};
    if(opt.json) build_event(opt,data);
    else std::cout << "Native module provider object: " << u8(product.object) << "\nNative module BMI: " << u8(product.bmi) << "\n";
    transaction.keep=true;
    return 0;
}

int execute_native_importer(const Plan& plan,const Compiler& cc,const Options& opt) {
    const auto started=std::chrono::steady_clock::now();
    const auto importer=native_module_importer(plan,opt);
    const bool ordinary=opt.execution_mode=="ordinary-module";
    ProviderProducts transaction{fresh_module_products(plan)};
    const auto provider=compile_native_provider(plan,cc,opt,importer.provider,transaction.directory);
    const auto source=local(plan.root,importer.source,"Native module importer source");
    if(!fs::is_regular_file(source) || fs::is_symlink(source))
        fail("module","missing regular Native module importer source");
    const auto object=transaction.directory/"importer.o", facts=transaction.directory/"importer.json";
    Strings args={"-std=c++"+std::to_string(importer.provider.edition),"-fdiagnostics-color=never"};
    cc.runtime_flags(args);
    args.insert(args.end(),{"-nostdinc","-nostdinc++",native_sdk_sysroot_argument(cc.native_sdk_discovery),
                            opt.release ? "-O2" : "-O0",
                            "--module-import="+importer.provider.name+"="+u8(provider.bmi),
                            "--module-import-facts="+u8(facts),"-c",u8(source),"-o",u8(object)});
    if(!ordinary) args.push_back("--strict");
    auto compiler_options=opt;
    if(ordinary) compiler_options.compiler="native-ordinary-module";
    Json diagnostics;
    const auto before=std::chrono::steady_clock::now();
    Json production_facts;
    compile_source(cc,plan.root,plan.root,source,args,"compiling Native module importer",diagnostics,compiler_options,
                   nullptr,(opt.typed_facts || opt.diagnostic_facts)?&production_facts:nullptr);
    const auto unit_us=std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now()-before).count();
    // Current BMI exports signatures, not a transferable body safety
    // proof. Strict admission cannot be inferred from ordinary evidence.
    if(!ordinary) fail("safety","Native module importer body safety is unproved");
    if(fs::is_symlink(object) || !fs::is_regular_file(object) ||
       fs::is_symlink(facts) || !fs::is_regular_file(facts) || fs::file_size(facts)>1024*1024)
        fail("module","Native importer did not produce its fresh regular object and proof");
    auto imported=native_module_importer_report(read(facts),provider.report,importer.provider.edition,
                                               source,object,fs::file_size(object));
    if(!imported) fail("module","invalid or mismatched Native module importer proof");
    const auto app=local(transaction.directory,importer.output,"Native imported application");
    if(app==provider.object || app==provider.bmi || app==object || fs::exists(app))
        fail("module","Native importer output conflicts with its current artifacts");
    Strings link_args={u8(provider.object),u8(object)};
    cc.runtime_flags(link_args);
    link_args.insert(link_args.end(),{"--linker=cxclinker",native_sdk_sysroot_argument(cc.native_sdk_discovery),
                                     "-o",u8(app)+".pending"});
    const auto linked=link_product(plan.root,cc,opt,"",app,cc.exe,link_args,
                                  {u8(provider.object),u8(object)},"app",{});
    Json data={{"schema",1},{"compiler",cc.data()},{"plan",plan.data()},{"providerOnly",false},
               {"moduleImportMode","ordinary-native"},{"status","linked"},{"compiled",2},{"cached",0},
               {"nativeModuleProvider",provider.report},{"nativeModuleImport",*imported},
               {"units",Json::array({provider_unit(provider,importer.provider),
                    {{"source",u8(source)},{"object",u8(object)},{"mode","ordinary-native"},
                     {"nativeModuleImport",*imported},{"microseconds",unit_us}}})},
               {"outputs",{{"app",u8(app)},{"providerObject",u8(provider.object)},
                           {"providerBmi",u8(provider.bmi)},{"importerObject",u8(object)}}},
               {"links",{{importer.app,link_args}}},{"linkDetails",{{importer.app,linked.details}}},
               {"timings",{{"buildUs",std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now()-started).count()}}}};
    for(const auto* field:{"typedFacts","diagnosticFacts"})
        if(production_facts.contains(field))data["units"][1][field]=production_facts.at(field);
    transaction.keep=true;
    if(opt.command=="run") return launch(app,opt,plan.root,data);
    if(opt.json) build_event(opt,data);
    else std::cout << u8(app) << "\n";
    return 0;
}
int execute_native_sdk_module(const Plan& plan,const Compiler& cc,const Options& opt) {
    const auto started=std::chrono::steady_clock::now();
    const auto application=native_sdk_module_application(plan,opt);
    const auto& sdk=cc.native_sdk_discovery;
    const auto selected=native_sdk_components({application.component});
    if(sdk.at("selectedComponents")!=selected)
        fail("sdk","Native SDK module component was not selected");
    const auto& component=sdk.at("components").at(application.component);
    const auto bmi=path(component.at("bmi").get<string>()),sdk_object=path(component.at("obj").get<string>());
    const auto material=[&] {
        if(native_dag_regular_bytes(bmi)!=component.at("bmiBytes").get<std::uint64_t>() ||
           require_native_dag_object(sdk_object)!=component.at("objectBytes").get<std::uint64_t>())
            fail("sdk","selected Native SDK module material no longer matches actual discovery");
    };
    material();
    const auto parent=artifact_root(plan.root)/"native-sdk-modules";
    if(fs::is_symlink(parent))fail("sdk","Native SDK module products require physical artifact parent");
    NativeDagTransaction tx(artifact(plan.root,"native-sdk-modules","Native SDK module products"),nonce());
    const auto source=local(plan.root,application.source,"Native SDK module source");
    if(!fs::is_regular_file(source) || source!=(plan.root/path(application.source)).lexically_normal())
        fail("module","installed SDK module application requires one regular canonical source");
    const auto object=tx.product("importer.o"),facts=tx.product("importer.json"),dependency=tx.product("importer.dependencies.json");
    const auto app=tx.product(application.output);
    if(app==object || app==facts || app==dependency || app.extension()==".pending")
        fail("module","Native SDK module application output conflicts with current products");
    Strings args={"-std=c++23","-fdiagnostics-color=never"};
    cc.runtime_flags(args);
    args.insert(args.end(),{"-nostdinc","-nostdinc++",native_sdk_sysroot_argument(sdk),
        opt.release?"-O2":"-O0","--module-import="+component.at("module").get<string>()+"="+u8(bmi),"--module-import-facts="+u8(facts),
        "--dependency-facts="+u8(dependency),"-c",u8(source),"-o",u8(object)});
    auto ordinary=opt;ordinary.compiler="native-ordinary";
    Json diagnostics,production;
    const auto before=std::chrono::steady_clock::now();
    compile_source(cc,plan.root,plan.root,source,args,"compiling installed Native SDK module importer",
        diagnostics,ordinary,nullptr,(opt.typed_facts||opt.diagnostic_facts)?&production:nullptr);
    const auto bytes=require_native_dag_object(object);
    if(native_dag_regular_bytes(facts)>1024*1024 || native_dag_regular_bytes(dependency)>4*1024*1024)
        fail("module","installed Native SDK module import proof exceeds its bounded extent");
    const auto imported=native_module_importer_report(read(facts),component,23,source,object,bytes);
    const auto dep_bytes=read(dependency);
    const auto deps=native_tu_dependency_report(std::string_view(dep_bytes),source,23);
    if(!imported || !deps || !native_incremental_tu_binding(*deps,object,bytes,"ordinary-native"))
        fail("module","invalid or contradictory installed Native SDK module import evidence");
    const auto unit_us=std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now()-before).count();
    material();
    Strings objects={u8(sdk_object),u8(object)},link_args=objects;
    cc.runtime_flags(link_args);
    link_args.insert(link_args.end(),{"--linker=cxclinker",native_sdk_sysroot_argument(sdk),"-o",u8(app)+".pending"});
    auto linked=link_product(plan.root,cc,opt,"",app,cc.exe,link_args,objects,"app",{});
    if(linked.status!="linked")fail("module","installed SDK module application requires a fresh internal link");
    tx.commit();
    const auto published=[&](const Path& p){return u8(tx.published(p));};
    Json unit={{"kind","importer"},{"source",u8(source)},{"object",published(object)},
               {"facts",published(facts)},{"dependencyReport",published(dependency)},
               {"objectBytes",bytes},{"mode","ordinary-native"},{"nativeModuleImport",*imported},
               {"dependencyFacts",deps->report},{"microseconds",unit_us}};
    for(const auto* field:{"typedFacts","diagnosticFacts"})
        if(production.contains(field))unit[field]=production.at(field);
    Json data={{"schema",1},{"compiler",cc.data()},{"plan",plan.data()},{"providerOnly",false},
        {"moduleImportMode","ordinary-native"},{"status","linked"},{"compiled",1},{"cached",0},
        {"nativeSdkModule",component},{"nativeModuleImport",*imported},{"units",Json::array({unit})},
        {"outputs",{{"app",published(app)},{"importerObject",published(object)}}},
        {"links",{{application.app,link_args}}},{"linkDetails",{{application.app,linked.details}}},
        {"timings",{{"buildUs",std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now()-started).count()}}}};
    if(opt.command=="run")
        return launch(tx.published(app),native_app_run_options(plan.nodes.at(application.app).cfg.at("native"),opt),plan.root,data);
    if(opt.json)build_event(opt,data);
    else std::cout<<published(app)<<"\n";
    return 0;
}
int execute_native_module_batch(const Plan& plan,const Compiler& cc,const Options& opt) {
    const auto started=std::chrono::steady_clock::now();
    const auto application=native_module_batch_application(plan,opt);
    const auto graph=package_action_graph(plan,plan.lock_request);
    if(graph.at("status")!="resolved")fail("module","Native module batch requires a closed selected dependency graph");
    const auto parent=artifact_root(plan.root)/"native-module-batch";
    if(fs::is_symlink(parent))fail("module","Native module batch requires a physical artifact parent");
    NativeDagTransaction tx(artifact(plan.root,"native-module-batch","Native module batch products"),nonce());
    NativeIncrementalCache cache(plan.root,tx.directory().parent_path(),
        native_incremental_context(plan,cc,opt,"ordinary-module"),native_incremental_input_roots(plan,cc));
    const auto& name=application.output;
    if(!native_dag_leaf(name) || Path(name).extension()==".o" || Path(name).extension()==".bmi" ||
       Path(name).extension()==".json" || Path(name).extension()==".jsonl" || Path(name).extension()==".tsv")
        fail("module","Native batch executable conflicts with current batch outputs");
    auto source_path=[&](const string& relative) {
        const auto source=local(plan.root,relative,"Native batch source");
        if(!fs::is_regular_file(source) || source!=(plan.root/path(relative)).lexically_normal())
            fail("module","Native module batch needs a distinct regular canonical local source");
        return source;
    };
    auto proof_bytes=[](const Path& p,std::uint64_t limit=1024*1024) {
        if(native_dag_regular_bytes(p)>limit)fail("module","Native proof exceeds report budget");
        return read(p);
    };
    struct Provider {
        NativeBatchProviderPaths paths;
        string id,prefix;
        Path dependencies;
        Json action,report,safety;
        std::optional<NativeIncrementalHit> hit;
        std::optional<NativeIncrementalDeps> deps;
    };
    std::vector<Provider> providers;
    Strings names;
    for(std::size_t i=0;i<application.providers.size();++i) {
        const auto& provider=application.providers[i];
        Provider p;
        p.id="provider/"+provider.package+"/"+provider.unit.name;
        p.prefix="provider-"+std::to_string(i);
        p.paths.package=provider.package;p.paths.module=provider.unit.name;
        p.paths.source=source_path(provider.unit.source);
        p.action={{"kind","provider"},{"module",p.paths.module},{"source",u8(p.paths.source)},
                  {"edition",application.edition},{"release",opt.release}};
        providers.push_back(std::move(p));names.push_back(provider.unit.name);
    }
    NativeBatchImporterPaths importer{source_path(application.source),{},{},names};
    Path importer_dependencies,request,batch_facts;
    const string importer_id="importer/"+application.app;
    Json imported,importer_action,importer_bindings;
    std::optional<NativeIncrementalHit> importer_hit;
    std::optional<NativeIncrementalDeps> importer_deps;
    bool importer_batched=false;
    std::optional<Json> batch;
    std::size_t compiler_actions=0,batch_actions=0;
    long long batch_us=0;
    auto read_provider=[&](Provider& p) {
        const auto object_bytes=require_native_dag_object(p.paths.object),bmi_bytes=native_dag_regular_bytes(p.paths.bmi);
        const auto object=native_batch_expected_raw(p.paths.object),bmi=native_batch_expected_raw(p.paths.bmi);
        auto report=native_module_provider_report(proof_bytes(p.paths.facts),p.paths.module,application.edition,
            p.paths.source,object,bmi,object_bytes,bmi_bytes);
        auto safe=native_runtime_strict_report(proof_bytes(p.paths.safety),application.edition);
        if(!report || !safe || safe->at("summary").at("objectBytes")!=object_bytes)
            fail("module","invalid Native provider proof for "+p.paths.module);
        p.report=std::move(*report);p.safety=std::move(*safe);
    };
    auto reserve_provider=[&](Provider& p,bool standalone) {
        p.paths.object=tx.product(p.prefix+".o");p.paths.bmi=tx.product(p.prefix+".bmi");
        p.paths.facts=tx.product(p.prefix+".json");p.paths.safety=tx.product(p.prefix+".safety.jsonl");
        if(standalone)p.dependencies=tx.product(p.prefix+".dependencies.json");
    };
    auto read_importer=[&](const std::vector<Json>& bindings,bool batched) {
        const auto bytes=proof_bytes(importer.facts);
        const auto object=native_batch_expected_raw(importer.object);
        auto proof=native_module_importer_report(bytes,bindings,application.edition,
            importer.source,object,require_native_dag_object(importer.object),batched);
        if(!proof)fail("module","invalid Native importer proof");
        imported=std::move(*proof);
    };
    auto deps_from=[&](const Json& report,const Path& source) {
        auto deps=native_tu_dependency_report(report,source,application.edition);
        if(!deps)fail("incremental","missing or contradictory Native module TU dependency evidence");
        return deps;
    };
    auto common_args=[&](){
        Strings args={"-std=c++"+std::to_string(application.edition),"-fdiagnostics-color=never"};
        cc.runtime_flags(args);
        args.insert(args.end(),{"--target=linux",native_sdk_sysroot_argument(cc.native_sdk_discovery),
            opt.release?"-O2":"-O0"});
        return args;
    };
    auto process=[&](const Strings& args,const string& label){
        ++compiler_actions;
        const auto result=run_process(cc.exe,args,plan.root);
        if(result.status)fail("module",label+" failed (exit "+std::to_string(result.status)+")\n"+
                            trim(result.err+"\n"+result.out));
    };
    const bool force=opt.force;
    std::size_t known=0;
    for(auto& p:providers)if(!force) {
        auto hit=cache.match(p.id,p.action);
        if(!hit || !hit->outputs.contains("object") || !hit->outputs.contains("bmi") ||
           !hit->outputs.contains("facts") || !hit->outputs.contains("safety") ||
           !hit->outputs.contains("dependencies"))continue;
        try {
            p.paths.object=hit->outputs.at("object");p.paths.bmi=hit->outputs.at("bmi");
            p.paths.facts=hit->outputs.at("facts");p.paths.safety=hit->outputs.at("safety");
            p.dependencies=hit->outputs.at("dependencies");
            read_provider(p);
            auto deps=deps_from(hit->proof.at("dependencyFacts"),p.paths.source);
            if(deps->cacheable && native_incremental_tu_binding(*deps,p.paths.object,require_native_dag_object(p.paths.object),"strict") &&
               hit->proof.at("provider")==p.report && hit->proof.at("safety")==p.safety) {
                p.deps=std::move(deps);p.hit=std::move(hit);++known;
            }
        }catch(const std::exception&){}
    }
    // A cold compatible group still executes the genuine S25 batch. Once any
    // accepted provider is reusable, compile only the dirty provider(s).
    if(force || (known==0 && !cache.has_prior(importer_id))) {
        std::vector<NativeBatchProviderPaths> paths;
        for(auto& p:providers){reserve_provider(p,false);paths.push_back(p.paths);}
        importer.object=tx.product("importer.o");importer.facts=tx.product("importer.json");
        request=tx.product("batch.tsv");batch_facts=tx.product("batch.json");
        write(request,native_module_batch_request(paths,importer));
        auto args=common_args();
        args.insert(args.end(),{"-c","--module-batch="+u8(request),"--module-batch-facts="+u8(batch_facts)});
        const auto before=std::chrono::steady_clock::now();
        process(args,"Native module batch");batch_actions=1;
        batch_us=std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now()-before).count();
        std::vector<Json> reports;
        for(auto& p:providers){read_provider(p);reports.push_back(p.report);}
        read_importer(reports,true);importer_batched=true;importer_bindings=reports;
        batch=native_module_batch_report(proof_bytes(batch_facts,4*1024*1024),application.edition,paths,importer,reports,imported);
        if(!batch)fail("module","invalid or contradictory Native module batch proof");
        for(std::size_t i=0;i<providers.size();++i) {
            providers[i].dependencies=batch_facts;
            providers[i].deps=deps_from(batch->at("units").at(i).at("dependencyFacts"),providers[i].paths.source);
        }
        importer_dependencies=batch_facts;
        importer_deps=deps_from(batch->at("units").back().at("dependencyFacts"),importer.source);
    }else {
        for(auto& p:providers)if(!p.hit) {
            reserve_provider(p,true);
            auto args=common_args();
            args.insert(args.end(),{"--strict","--module-provider="+p.paths.module,
                "--module-bmi="+u8(p.paths.bmi),"--module-facts="+u8(p.paths.facts),
                "--safety-report="+u8(p.paths.safety),"--dependency-facts="+u8(p.dependencies),
                "-c",u8(p.paths.source),"-o",u8(p.paths.object)});
            process(args,"Native incremental provider "+p.paths.module);
            read_provider(p);
            const auto dependency_bytes=proof_bytes(p.dependencies,4*1024*1024);
            p.deps=native_tu_dependency_report(std::string_view(dependency_bytes),p.paths.source,application.edition);
            if(!p.deps)fail("incremental","missing or contradictory Native provider dependencies");
        }
    }
    Json public_interface=Json::array();
    for(const auto& p:providers)public_interface.push_back(native_module_public_interface(p.report));
    importer_action={{"kind","ordinary-importer"},{"source",u8(importer.source)},{"edition",application.edition},
                     {"release",opt.release},{"publicInterfaces",public_interface}};
    if(!batch) {
        if(!force) {
            auto hit=cache.match(importer_id,importer_action);
            if(hit && hit->outputs.contains("object") && hit->outputs.contains("facts") &&
               hit->outputs.contains("dependencies")) {
                try {
                    importer.object=hit->outputs.at("object");importer.facts=hit->outputs.at("facts");
                    importer_dependencies=hit->outputs.at("dependencies");
                    auto bindings=hit->proof.at("bindings").get<std::vector<Json>>();
                    Json old_interface=Json::array();
                    for(const auto& binding:bindings)old_interface.push_back(native_module_public_interface(binding));
                    if(old_interface!=public_interface)fail("incremental","old importer public interface differs");
                    importer_batched=hit->proof.at("batched").get<bool>();
                    read_importer(bindings,importer_batched);
                    importer_deps=deps_from(hit->proof.at("dependencyFacts"),importer.source);
                    if(importer_deps->cacheable && native_incremental_tu_binding(*importer_deps,importer.object,require_native_dag_object(importer.object),"ordinary-native") &&
                       hit->proof.at("importer")==imported) {
                        importer_bindings=bindings;importer_hit=std::move(hit);
                    }
                }catch(const std::exception&){}
            }
        }
        if(!importer_hit) {
            importer.object=tx.product("importer.o");importer.facts=tx.product("importer.json");
            importer_dependencies=tx.product("importer.dependencies.json");
            auto args=common_args();
            std::vector<Json> bindings;
            for(const auto& p:providers) {
                args.push_back("--module-import="+p.paths.module+"="+u8(p.paths.bmi));
                auto binding=p.report;binding["bmi"]=u8(p.paths.bmi);bindings.push_back(std::move(binding));
            }
            args.insert(args.end(),{"--module-import-facts="+u8(importer.facts),
                "--dependency-facts="+u8(importer_dependencies),"-c",u8(importer.source),"-o",u8(importer.object)});
            process(args,"Native incremental importer");
            read_importer(bindings,false);importer_batched=false;importer_bindings=bindings;
            const auto dependency_bytes=proof_bytes(importer_dependencies,4*1024*1024);
            importer_deps=native_tu_dependency_report(std::string_view(dependency_bytes),importer.source,application.edition);
            if(!importer_deps)fail("incremental","missing or contradictory Native importer dependencies");
        }
    }
    Strings objects;
    for(const auto& p:providers) {
        if(!p.deps || !native_incremental_tu_binding(*p.deps,p.paths.object,p.report.at("objectBytes").get<std::uint64_t>(),"strict"))
            fail("incremental","Native provider dependency evidence does not match its object");
        native_incremental_require_current(cache,*p.deps);
        objects.push_back(u8(p.paths.object));
    }
    if(!importer_deps || !native_incremental_tu_binding(*importer_deps,importer.object,imported.at("objectBytes").get<std::uint64_t>(),"ordinary-native"))
        fail("incremental","Native importer dependency evidence does not match its object");
    native_incremental_require_current(cache,*importer_deps);
    objects.push_back(u8(importer.object));
    auto linked=native_incremental_link(cache,plan,cc,opt,objects,tx,name,"app",force);
    const std::size_t reused=known+(importer_hit?1:0),compiled=providers.size()+1-reused;
    for(const auto& p:providers)native_incremental_require_current(cache,*p.deps);
    native_incremental_require_current(cache,*importer_deps);
    native_incremental_require_current_link(cache,linked,objects);
    if(compiled || linked.linked)tx.commit();
    const auto publish=[&](const Path& p){return p.parent_path()==tx.directory()?tx.published(p):p;};
    const auto executable=publish(linked.app);
    Json units=Json::array(),provider_objects=Json::object(),provider_bmis=Json::object(),reports=Json::array();
    bool saved=true;
    for(auto& p:providers) {
        auto& paths=p.paths;
        const auto object=publish(paths.object),bmi=publish(paths.bmi),facts=publish(paths.facts),safety=publish(paths.safety),
                   dependencies=publish(p.dependencies);
        if(p.hit)cache.remember(p.id,*p.hit);
        else if(p.deps->cacheable) {
            saved=cache.record(p.id,p.action,p.deps->observed_inputs,p.deps->absent_paths,
                {{"object",object},{"bmi",bmi},{"facts",facts},{"safety",safety},{"dependencies",dependencies}},
                {{"provider",p.report},{"safety",p.safety},{"dependencyFacts",p.deps->report}})&&saved;
        }
        provider_objects[paths.module]=u8(object);provider_bmis[paths.module]=u8(bmi);
        reports.push_back(p.report);
        units.push_back({{"kind","provider"},{"package",paths.package},{"module",paths.module},{"source",u8(paths.source)},
            {"object",u8(object)},{"bmi",u8(bmi)},{"facts",u8(facts)},{"safetyReport",u8(safety)},
            {"nativeSafety",p.safety},{"state",p.hit?"reused":"compiled"},{"dependencyFacts",p.deps->report},
            {"dependencyReport",u8(dependencies)},{"publicInterface",native_module_public_interface(p.report)}});
    }
    const auto iobj=publish(importer.object),ifac=publish(importer.facts),idep=publish(importer_dependencies);
    if(importer_hit)cache.remember(importer_id,*importer_hit);
    else if(importer_deps->cacheable)
        saved=cache.record(importer_id,importer_action,importer_deps->observed_inputs,importer_deps->absent_paths,
            {{"object",iobj},{"facts",ifac},{"dependencies",idep}},
            {{"importer",imported},{"bindings",importer_bindings},{"batched",importer_batched},
             {"dependencyFacts",importer_deps->report}})&&saved;
    saved=native_incremental_record_link(cache,linked,executable)&&saved;
    saved=cache.commit()&&saved;
    units.push_back({{"kind","importer"},{"package",application.app},{"source",u8(importer.source)},
        {"object",u8(iobj)},{"facts",u8(ifac)},{"mode","ordinary-native"},{"state",importer_hit?"reused":"compiled"},
        {"dependencyFacts",importer_deps->report},{"dependencyReport",u8(idep)},{"nativeModuleImport",imported}});
    Json outputs={{"app",u8(executable)},{"providerObjects",provider_objects},{"providerBmis",provider_bmis},
                  {"importerObject",u8(iobj)}};
    if(batch){outputs["request"]=u8(publish(request));outputs["batchFacts"]=u8(publish(batch_facts));}
    Json data={{"schema",1},{"compiler",cc.data()},{"plan",plan.data()},{"packageActionGraph",graph},
        {"providerOnly",false},{"moduleImportMode","ordinary-native"},{"status",linked.linked?"linked":"reused"},
        {"compiled",compiled},{"cached",reused},{"nativeModuleProviders",reports},{"nativeModuleImport",imported},
        {"units",units},{"outputs",outputs},{"links",linked.linked?Json{{application.app,linked.args}}:Json::object()},
        {"linkDetails",{{application.app,linked.details}}},
        {"incremental",native_incremental_work("ordinary-module",compiler_actions,compiled,reused,linked.linked,batch_actions,saved)},
        {"timings",{{"batchActionUs",batch_us},{"buildUs",std::chrono::duration_cast<std::chrono::microseconds>(
                  std::chrono::steady_clock::now()-started).count()}}}};
    data["incremental"]["cacheWork"]=cache.work();
    if(batch)data["nativeModuleBatch"]=*batch;
    if(opt.command=="run")return launch(executable,opt,plan.root,data);
    if(opt.json)build_event(opt,data);
    else std::cout<<u8(executable)<<"\n";
    return 0;
}
int execute_native_strict_module_program(const Plan& plan,const Compiler& cc,const Options& opt) {
    const auto started=std::chrono::steady_clock::now();
    if(!native_cxc_sdk(cc)||!native_strict_module_capability(cc.native_sdk_discovery))
        fail("module","selected CXCfronted cannot prove a same-invocation Strict module program");
    const auto selection=native_strict_module_application(plan,opt,strict_module_graph_preflight(plan,cc,opt),native_strict_module_chain_capability(cc.native_sdk_discovery),native_strict_module_groups_capability(cc.native_sdk_discovery));
    const auto& program=selection.program;
    const auto package_graph=package_action_graph(plan,plan.lock_request);
    if(package_graph.at("status")!="resolved")fail("module","Strict module program requires a closed selected package graph");
    const auto parent=artifact(plan.root,"native-strict-module-program","Native Strict module grouped products");
    fs::create_directories(parent);
    if(fs::is_symlink(parent))fail("module","Strict module program requires a physical artifact parent");
    const auto fresh=local(parent,nonce(),"Native Strict module grouped transaction");
    if(!fs::create_directory(fresh))fail("module","cannot create fresh Strict module program transaction");
    ProviderProducts transaction{fresh};
    const auto object=fresh/"combined.o",facts=fresh/"ownership.json",manifest=fresh/"module-program.tsv";
    const auto request=native_strict_module_request(selection);
    write(manifest,request);
    Strings args={"--backend=native","--target=linux","--compile-device=cpu","-std=c++"+std::to_string(program.edition),
                  "-fdiagnostics-color=never"};
    cc.runtime_flags(args);
    args.insert(args.end(),{"-nostdinc","-nostdinc++",native_sdk_sysroot_argument(cc.native_sdk_discovery),
        "-fmodules-ts","--strict","--strict-module-program="+u8(manifest),opt.release?"-O2":"-O0",
        "--ownership-facts="+u8(facts),"-c","-o",u8(object)});
    Json diagnostics;
    const auto before=std::chrono::steady_clock::now();
    compile_source(cc,plan.root,plan.root,selection.units.back().source,args,
        "compiling Native Strict module program",diagnostics,opt);
    const auto unit_us=std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now()-before).count();
    const auto safe=native_runtime_strict_sidecar(object);
    for(const auto& file:{object,facts,safe,manifest})
        if(fs::is_symlink(file)||!fs::is_regular_file(file))
            fail("module","Strict module program did not produce a fresh object and paired proofs");
    if(fs::file_size(facts)>1024*1024||fs::file_size(safe)>1024*1024||
       fs::file_size(manifest)!=request.size()||read(manifest)!=request)
        fail("module","Strict module program proof bounds or selected manifest mismatch");
    const auto object_bytes=require_native_dag_object(object);
    const auto safety=native_runtime_strict_report(read(safe),program.edition);
    if(!safety)fail("module","invalid Strict module program safety proof");
    const auto ownership=native_ownership_report(read(facts),program.sources,program.edition,object,object_bytes,*safety);
    if(!ownership||!native_strict_module_report(*ownership,selection,request.size()))
        fail("module","invalid or mismatched same-invocation Strict module program ownership proof");
    const auto app=local(fresh,program.output,"Strict module program application");
    if(fs::exists(app))fail("module","Strict module program application conflicts with current artifacts");
    Strings link_args={u8(object)};
    cc.runtime_flags(link_args);
    link_args.insert(link_args.end(),{"--linker=cxclinker",native_sdk_sysroot_argument(cc.native_sdk_discovery),
                                       "-o",u8(app)+".pending"});
    const auto linked=link_product(plan.root,cc,opt,"",app,cc.exe,link_args,{u8(object)},"app",{});
    auto graph=selection.graph;
    graph["bodySafety"]="proved-closed-source";graph["accepted"]=true;
    graph["proofSource"]="native-strict-module-program-v1";
    Json data={{"schema",1},{"compiler",cc.data()},{"plan",plan.data()},{"status","linked"},
        {"compiled",1},{"cached",0},{"nativeOwnership",*ownership},{"nativeStrictModuleProgram",ownership->at("moduleProgram")},
        {"moduleImportMode","strict-closed-source"},{"nativeModuleGraph",graph},{"packageActionGraph",package_graph},
        {"nativeSafety",{{"scope","native-runtime-scope-v1"},{"fullStrict",false},{"frontend","CXCfronted"}}},
        {"units",Json::array({{{"sources",program.sources},{"object",u8(object)},{"nativeSafety",*safety},{"microseconds",unit_us}}})},
        {"outputs",{{"app",u8(app)},{"object",u8(object)},{"manifest",u8(manifest)},{"ownership",u8(facts)}}},
        {"links",{{program.app,link_args}}},{"linkDetails",{{program.app,linked.details}}},
        {"timings",{{"buildUs",std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now()-started).count()}}}};
    transaction.keep=true;
    if(opt.command=="run")return launch(app,opt,plan.root,data);
    if(opt.json)build_event(opt,data);
    else std::cout<<u8(app)<<"\n";
    return 0;
}
int execute_native_runtime_obligation_program(const Plan& plan,const Compiler& cc,const Options& opt) {
    const auto started=std::chrono::steady_clock::now();
    const auto program=native_strict_program(plan,opt);
    if(!native_runtime_obligation_requested(plan)||!native_runtime_obligation_capability(cc.native_sdk_discovery))
        fail("ownership","runtime-obligation transaction capability does not match");
    const auto parent=artifact(plan.root,"native-strict-program","Native Strict grouped products");
    fs::create_directories(parent);
    if(fs::is_symlink(parent))fail("ownership","runtime-obligation transaction requires physical artifact parent");
    const auto fresh=local(parent,nonce(),"Native runtime-obligation transaction");
    if(!fs::create_directory(fresh))fail("ownership","cannot create fresh runtime-obligation transaction");
    ProviderProducts transaction{fresh};
    const auto source=local(plan.root,program.sources.front(),"Native runtime-obligation source");
    if(!fs::is_regular_file(source)||fs::is_symlink(source)||
        source!=(plan.root/path(program.sources.front())).lexically_normal())
        fail("ownership","runtime-obligation source must be canonical and local");
    const auto object=fresh/"source.obj",facts=fresh/"provisional.json",
        typed=fresh/"typed.json",deps=fresh/"dependencies.json",final=fresh/"runtime-closure.json";
    Strings args={"--target=linux","-std=c++"+std::to_string(program.edition),"-O0","-ffreestanding","-fdiagnostics-color=never"};
    cc.runtime_flags(args);
    args.insert(args.end(),{"-nostdinc","-nostdinc++",native_sdk_sysroot_argument(cc.native_sdk_discovery),
        "--sdk-component=freestanding-runtime","--ownership-facts="+u8(facts),"--typed-facts="+u8(typed),
        "--dependency-facts="+u8(deps),"-c",u8(source),"-o",u8(object)});
    Json diagnostics;
    const auto before=std::chrono::steady_clock::now();
    // This compile is intentionally not an accepted Strict object. No
    // ordinary fallback, no reuse: the explicit requested obligation is
    // independently discharged below or this transaction is discarded.
    auto provisional_opt=opt;
    // This only selects the local diagnostic observer. The same pinned
    // compiler and exact explicit obligation flags are used in the one
    // compile; no alternate compiler or retry is permitted.
    provisional_opt.compiler="cxc";provisional_opt.execution_mode="ordinary-native";
    compile_source(cc,plan.root,plan.root,source,args,"compiling scoped Native runtime obligation",diagnostics,provisional_opt);
    const auto unit_us=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-before).count();
    if(fs::is_symlink(object)||!fs::is_regular_file(object))fail("ownership","missing provisional physical object");
    const auto bytes=require_native_dag_object(object);
    const auto r=read_runtime_obligation_json(facts),t=read_runtime_obligation_json(typed),d=read_runtime_obligation_json(deps);
    if(!r||!t||!d||!native_provisional_compile(*r,*t,*d,source,object,program.edition,bytes,cc.native_sdk_discovery))
        fail("ownership","invalid nonfinal runtime-obligation compile receipt");
    const auto app=local(fresh,program.output,"Native runtime-obligation application");
    if(fs::exists(app))fail("ownership","runtime-obligation output collides with current artifacts");
    Strings link_args={u8(object),"--target=linux","-std=c++"+std::to_string(program.edition),"-O0","-ffreestanding","-nostdinc","-nostdinc++"};
    cc.runtime_flags(link_args);
    link_args.insert(link_args.end(),{"--linker=cxclinker",native_sdk_sysroot_argument(cc.native_sdk_discovery),
        "--sdk-component=freestanding-runtime","-o",u8(app)+".pending"});
    const auto linked=link_product(plan.root,cc,opt,"",app,cc.exe,link_args,{u8(object)},"app",{});
    if(!linked.details.contains("nativeLink")||
       !native_runtime_obligation_link(*r,linked.details.at("nativeLink"),object,app,cc.native_sdk_discovery))
        fail("ownership","selected runtime obligation was not discharged by actual linked image");
    const Json proof={{"schema","cx.native-runtime-obligations.v1"},{"scope",native_runtime_obligation_scope},
        {"accepted",true},{"fullStrict",false},{"compileReceipt",*r},
        {"linkClosure",linked.details.at("nativeLink").at("runtimeObligationClosure")},
        {"image",u8(app)},{"imageBytes",fs::file_size(app)}};
    write(final,proof.dump());
    Json data={{"schema",1},{"compiler",cc.data()},{"plan",plan.data()},{"status","linked"},
        {"compiled",1},{"cached",0},{"nativeRuntimeObligations",proof},
        {"nativeSafety",{{"scope",native_runtime_obligation_scope},{"fullStrict",false},{"frontend","CXCfronted"}}},
        {"units",Json::array({{{"source",u8(source)},{"object",u8(object)},{"microseconds",unit_us}}})},
        {"outputs",{{"app",u8(app)},{"object",u8(object)},{"provisional",u8(facts)},{"runtimeClosure",u8(final)}}},
        {"links",{{program.app,link_args}}},{"linkDetails",{{program.app,linked.details}}},
        {"timings",{{"buildUs",std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now()-started).count()}}}};
    transaction.keep=true;
    if(opt.command=="run")return launch(app,opt,plan.root,data);
    if(opt.json)build_event(opt,data);
    else std::cout<<u8(app)<<"\n";
    return 0;
}
int execute_native_strict_program(const Plan& plan,const Compiler& cc,const Options& opt) {
    if(native_runtime_obligation_requested(plan))return execute_native_runtime_obligation_program(plan,cc,opt);
    const auto started=std::chrono::steady_clock::now();
    const auto program=native_strict_program(plan,opt);
    const auto parent=artifact(plan.root,"native-strict-program","Native Strict grouped products");
    fs::create_directories(parent);
    const auto fresh=local(parent,nonce(),"Native Strict grouped transaction");
    if(!fs::create_directory(fresh))fail("ownership","cannot create fresh Strict program transaction");
    ProviderProducts transaction{fresh};
    Strings sources;
    std::set<Path> unique;
    for(const auto& name:program.sources) {
        const auto source=local(plan.root,name,"Strict program source");
        if(!fs::is_regular_file(source) || source!=(plan.root/path(name)).lexically_normal() ||
           !unique.insert(source).second)
            fail("ownership","Strict program requires distinct regular local canonical source paths");
        sources.push_back(u8(source));
    }
    const auto object=fresh/"combined.o", facts=fresh/"ownership.json";
    Strings args={"-std=c++"+std::to_string(program.edition),"-fdiagnostics-color=never"};
    cc.runtime_flags(args);
    args.insert(args.end(),{"-nostdinc","-nostdinc++",native_sdk_sysroot_argument(cc.native_sdk_discovery),
                            "--strict","--strict-program",opt.release?"-O2":"-O0",
                            "--ownership-facts="+u8(facts),"-c"});
    args.insert(args.end(),sources.begin(),sources.end());
    args.insert(args.end(),{"-o",u8(object)});
    Json diagnostics;
    const auto before=std::chrono::steady_clock::now();
    compile_source(cc,plan.root,plan.root,path(sources.front()),args,"compiling Native Strict program",diagnostics,opt);
    const auto unit_us=std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now()-before).count();
    const auto safe=native_runtime_strict_sidecar(object);
    for(const auto& file:{object,facts,safe})
        if(fs::is_symlink(file) || !fs::is_regular_file(file))
            fail("ownership","Strict program did not produce fresh regular object and paired proofs");
    if(fs::file_size(facts)>1024*1024 || fs::file_size(safe)>1024*1024)
        fail("ownership","Strict program exceeds bounded proof size");
    const auto safety=native_runtime_strict_report(read(safe),program.edition);
    if(!safety)fail("ownership","invalid Strict program safety proof");
    const auto ownership=native_ownership_report(read(facts),sources,program.edition,object,fs::file_size(object),*safety);
    if(!ownership)fail("ownership","invalid or mismatched Native Strict program ownership proof");

    const auto app=local(fresh,program.output,"Strict program application");
    if(fs::exists(app))fail("ownership","Strict program application conflicts with current artifacts");
    Strings link_args={u8(object)};
    cc.runtime_flags(link_args);
    link_args.insert(link_args.end(),{"--linker=cxclinker",native_sdk_sysroot_argument(cc.native_sdk_discovery),
                                     "-o",u8(app)+".pending"});
    const auto linked=link_product(plan.root,cc,opt,"",app,cc.exe,link_args,{u8(object)},"app",{});
    Json data={{"schema",1},{"compiler",cc.data()},{"plan",plan.data()},{"status","linked"},
               {"compiled",1},{"cached",0},{"nativeOwnership",*ownership},
               {"nativeSafety",{{"scope","native-runtime-scope-v1"},{"fullStrict",false},{"frontend","CXCfronted"}}},
               {"units",Json::array({{{"sources",sources},{"object",u8(object)},
                                     {"nativeSafety",*safety},{"microseconds",unit_us}}})},
               {"outputs",{{"app",u8(app)},{"object",u8(object)}}},
               {"links",{{program.app,link_args}}},{"linkDetails",{{program.app,linked.details}}},
               {"timings",{{"buildUs",std::chrono::duration_cast<std::chrono::microseconds>(
                   std::chrono::steady_clock::now()-started).count()}}}};
    transaction.keep=true;
    if(opt.command=="run")return launch(app,opt,plan.root,data);
    if(opt.json)build_event(opt,data);
    else std::cout << u8(app) << "\n";
    return 0;
}
int execute_native_package_dag(const Plan& plan,const Compiler& cc,const Options& opt) {
    const auto started=std::chrono::steady_clock::now();
    const auto root_id=plan.roots.front();
    const auto graph=package_action_graph(plan,plan.lock_request);
    const auto schedule=make_package_schedule(graph,"link/"+root_id,"product/"+root_id);
    NativeDagTransaction transaction(plan.root);
    const auto& root_node=plan.nodes.at(root_id);
    const auto& config=root_node.cfg.at("native");
    const auto kind=config.at("kind").get<string>();
    const auto name=config.value(opt.release?"outputRelease":"outputDev",config.value("output",root_node.alias));
    if(!native_dag_leaf(name) || Path(name).extension()==".o" || Path(name).extension()==".pending" ||
       Path(name).extension()==".json")
        fail("dag","ordinary-native application output conflicts with its product artifacts");
    if(native_ordinary_bootstrap(opt)) {
        NativeOrdinaryExecution execution(plan,cc,opt,transaction);
        DispatchReport report;
        try {
            schedule.run(opt.jobs,[&](std::size_t index){execution.run(index,name,kind);},report);
        } catch(internal::Failure& error) {
            if(!error.evidence.is_object())error.evidence=Json::object();
            if(!report.actions.empty())error.evidence["nativeSchedule"]=schedule.data(report);
            throw;
        }
        auto data=execution.publish(graph,schedule.data(report));
        data["timings"]={{"buildUs",std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now()-started).count()}};
        const auto executable=path(data.at("outputs").at(root_id).get<string>());
        if(opt.command=="test") {
            Suite suite{plan,opt,cc};
            suite.run_native(root_node,executable,file_hash(executable));
            return suite.finish("",&data);
        }
        if(opt.json)build_event(opt,data);
        else std::cout<<u8(executable)<<"\n";
        return 0;
    }
    NativeIncrementalCache cache(plan.root,transaction.directory().parent_path(),
        native_incremental_context(plan,cc,opt,"ordinary-native"),native_incremental_input_roots(plan,cc));
    struct Unit {
        string id;Json action,proof;
        Path object,depfile;
        std::optional<NativeIncrementalHit> hit;
        std::optional<NativeIncrementalDeps> deps;
    };
    struct Product { std::vector<Unit> units; };
    std::vector<Product> products(plan.order.size());
    NativeIncrementalLink linked;
    auto cps_material=native_cps_materials(plan);
    const bool cps_selected=!cps_material.empty();
    const auto installed_archives=cps_selected?native_cps_archive_inputs(plan):Strings{};
    auto ordinary=opt;ordinary.compiler="native-ordinary";
    // Requested production fact reports describe this actual invocation; no
    // old typed/diagnostic collection is silently supplied in its place.
    const bool force=opt.force || opt.typed_facts || opt.diagnostic_facts;
    DispatchReport dispatch;
    auto run_action=[&](std::size_t index) {
        if(index==products.size()) {
            Strings objects;
            for(const auto& package:products)
                for(const auto& unit:package.units){native_incremental_require_current(cache,*unit.deps);objects.push_back(u8(unit.object));}
            if(objects.empty())fail("dag","selected ordinary-native graph produced no objects");
            for(const auto& [id,dependency]:plan.nodes)if(installed_cps(dependency))native_cps_require_current(dependency);
            objects.insert(objects.end(),installed_archives.begin(),installed_archives.end());
            linked=native_incremental_link(cache,plan,cc,opt,objects,transaction,name,kind,force);
            return;
        }
        const auto& package=plan.nodes.at(plan.order[index]);
        // A selected installed leaf is a real material-readiness action,
        // not a fictitious source or compiler invocation.
        if(installed_cps(package)){native_cps_require_current(package);return;}
        const auto& n=package.cfg.at("native");
        auto& product=products[index];
        const auto sources=native_sources(n,opt.release).get<Strings>();
        const auto directory=n.value("directory",string("."));
        const auto cwd=directory=="."?plan.root:local(plan.root,directory,"Native DAG compile directory");
        std::size_t serial=0;
        for(const auto& relative:sources) {
            const auto source=local(plan.root,relative,"Native DAG source");
            const auto prefix="package-"+std::to_string(index)+"-"+std::to_string(serial++);
            Unit unit;unit.id="tu/"+package.id+"/"+relative;
            auto args=native_dag_compile_arguments(plan,package,opt,cc,source,Path("object.o"),cps_selected);
            args.resize(args.size()-2);
            unit.action={{"mode","ordinary-native"},{"package",package.id},{"source",u8(source)},
                         {"directory",u8(cwd)},{"edition",package.cfg.at("cpp")},{"arguments",args}};
            if(!force) {
                auto hit=cache.match(unit.id,unit.action);
                if(hit && hit->outputs.contains("object") && hit->outputs.contains("dependencies")) {
                    try {
                        auto dep=native_tu_dependency_report(hit->proof.at("dependencyFacts"),source,package.cfg.at("cpp").get<int>());
                        auto bytes=require_native_dag_object(hit->outputs.at("object"));
                        bool cpp2_proof=true;
                        if(native_cpp2_source(source)) {
                            const auto extent=native_cpp2_source_extent(source);
                            cpp2_proof=dep && extent && hit->proof.contains("nativeCpp2") &&
                                native_cpp2_dependency_matches(dep->report,source,*extent) &&
                                native_cpp2_fact_matches(hit->proof.at("nativeCpp2"),cwd,source,
                                    path(dep->report.at("object").get<string>()),package.cfg.at("cpp").get<int>(),
                                    false,*extent,bytes);
                        }
                        if(dep && dep->cacheable && cpp2_proof && native_incremental_tu_binding(*dep,hit->outputs.at("object"),bytes,"ordinary-native") && hit->proof.at("objectBytes")==bytes &&
                           hit->proof.at("source")==u8(source) && hit->proof.at("mode")=="ordinary-native"){
                            if(cps_selected)native_cps_validate_tu_inputs(plan,package,dep->report,opt.command=="test");
                            unit.object=hit->outputs.at("object");unit.depfile=hit->outputs.at("dependencies");
                            unit.proof=hit->proof;unit.deps=std::move(dep);unit.hit=std::move(hit);
                            product.units.push_back(std::move(unit));continue;
                        }
                    }catch(const std::exception&){}
                }
            }
            unit.object=transaction.product(prefix+".o");
            unit.depfile=transaction.product(prefix+".dependencies.json");
            args.insert(args.end(),{"-o",u8(unit.object),"--dependency-facts="+u8(unit.depfile)});
            Json diagnostics,facts;
            const auto before=std::chrono::steady_clock::now();
            compile_source(cc,plan.root,cwd,source,args,"compiling Native package "+package.id,
                           diagnostics,ordinary,nullptr,(opt.typed_facts||opt.diagnostic_facts||native_cpp2_source(source))?&facts:nullptr);
            const auto bytes=require_native_dag_object(unit.object);
            if(native_dag_regular_bytes(unit.depfile)>4*1024*1024)
                fail("incremental","Native dependency proof exceeds its bounded extent");
            const auto dependency_bytes=read(unit.depfile);
            unit.deps=native_tu_dependency_report(std::string_view(dependency_bytes),source,package.cfg.at("cpp").get<int>());
            if(!unit.deps || !native_incremental_tu_binding(*unit.deps,unit.object,bytes,"ordinary-native"))
                fail("incremental","missing or contradictory Native TU dependency evidence");
            if(cps_selected)native_cps_validate_tu_inputs(plan,package,unit.deps->report,opt.command=="test");
            const auto micros=std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now()-before).count();
            unit.proof={{"package",package.id},{"source",u8(source)},{"stagedObject",u8(unit.object)},
                         {"objectBytes",bytes},{"mode","ordinary-native"},{"microseconds",micros},
                         {"dependencyFacts",unit.deps->report}};
            if(native_cpp2_source(source)) {
                const auto extent=native_cpp2_source_extent(source);
                if(!extent || !facts.contains("nativeCpp2") ||
                   !native_cpp2_fact_matches(facts.at("nativeCpp2"),cwd,source,unit.object,
                       package.cfg.at("cpp").get<int>(),false,*extent,bytes) ||
                   !native_cpp2_dependency_matches(unit.deps->report,source,*extent))
                    fail("cpp2","missing or contradictory actual original-source Cpp2 dependency evidence");
                unit.proof["nativeCpp2"]=facts.at("nativeCpp2");
                unit.proof["language"]="cpp2";
            }
            for(const auto* field:{"typedFacts","diagnosticFacts"})
                if(facts.contains(field))unit.proof[field]=facts.at(field);
            if(diagnostics.is_array()&&!diagnostics.empty())unit.proof["diagnostics"]=std::move(diagnostics);
            product.units.push_back(std::move(unit));
        }
    };
    try {schedule.run(opt.jobs,run_action,dispatch);}
    catch(internal::Failure& error) {
        if(!error.evidence.is_object())error.evidence=Json::object();
        if(!dispatch.actions.empty())error.evidence["nativeSchedule"]=schedule.data(dispatch);
        throw;
    }catch(const std::exception& error) {
        internal::Failure failure("dag",error.what());
        if(!dispatch.actions.empty())failure.evidence={{"nativeSchedule",schedule.data(dispatch)}};
        throw failure;
    }
    auto receipt=schedule.data(dispatch);
    if(receipt.at("status")!="succeeded" || linked.details.empty())
        fail("dag","ordinary-native package schedule did not complete its native link");
    std::size_t compiled=0,reused=0;
    Strings objects_before_publish;
    for(const auto& product:products)for(const auto& unit:product.units) {
        unit.hit?++reused:++compiled;
        native_incremental_require_current(cache,*unit.deps);
        objects_before_publish.push_back(u8(unit.object));
    }
    for(const auto& [id,dependency]:plan.nodes)if(installed_cps(dependency))native_cps_require_current(dependency);
    objects_before_publish.insert(objects_before_publish.end(),installed_archives.begin(),installed_archives.end());
    native_incremental_require_current_link(cache,linked,objects_before_publish);
    if(!installed_archives.empty()) {
        const auto& proof=linked.details.at("nativeLink").at("proof");
        if(proof.at("archiveInputs").get<std::uint64_t>() < installed_archives.size()+1 ||
           proof.at("archiveMembersDecoded").get<std::uint64_t>() <= proof.at("sdkRuntimeMembersDecoded").get<std::uint64_t>())
            fail("cps","current Native link lacks actual decoded installed archive input evidence");
    }
    if(compiled || linked.linked)transaction.commit();
    const auto executable=linked.linked?transaction.published(linked.app):linked.app;
    Json units=Json::array(),package_objects=Json::object();
    bool saved=true;
    for(std::size_t i=0;i<products.size();++i) {
        auto& objects=package_objects[plan.order[i]]=Json::array();
        for(auto& unit:products[i].units) {
            if(unit.hit) {
                cache.remember(unit.id,*unit.hit);
                unit.proof["state"]="reused";unit.proof["microseconds"]=0;
            }else {
                unit.object=transaction.published(unit.object);unit.depfile=transaction.published(unit.depfile);
                unit.proof["state"]="compiled";
                if(unit.deps->cacheable && !opt.typed_facts && !opt.diagnostic_facts)
                    saved=cache.record(unit.id,unit.action,unit.deps->observed_inputs,unit.deps->absent_paths,
                        {{"object",unit.object},{"dependencies",unit.depfile}},unit.proof)&&saved;
                else { /* actual noncacheable or requested current facts */ }
            }
            unit.proof["object"]=u8(unit.object);unit.proof["dependencyReport"]=u8(unit.depfile);
            objects.push_back(u8(unit.object));units.push_back(std::move(unit.proof));
        }
    }
    saved=native_incremental_record_link(cache,linked,executable)&&saved;
    // Only a completed, cacheable current graph becomes the new receipt.
    saved=cache.commit()&&saved;
    Json data={{"schema",1},{"compiler",cc.data()},{"plan",plan.data()},
               {"status",linked.linked?"linked":"reused"},
               {"compiled",compiled},{"cached",reused},{"nativePackageMode","ordinary-native"},
               {"nativeSchedule",std::move(receipt)},{"packageActionGraph",graph},
               {"packageObjects",package_objects},{"units",units},{"outputs",{{root_id,u8(executable)}}},
               {"links",linked.linked?Json{{root_id,linked.args}}:Json::object()},
               {"linkDetails",{{root_id,linked.details}}},
               {"incremental",native_incremental_work("ordinary-native",compiled,compiled,reused,linked.linked,0,saved)},
               {"timings",{{"buildUs",std::chrono::duration_cast<std::chrono::microseconds>(
                       std::chrono::steady_clock::now()-started).count()}}}};
    data["incremental"]["cacheWork"]=cache.work();
    if(cps_selected)data["nativeCps"]=std::move(cps_material);
    if(opt.command=="run")return launch(executable,native_app_run_options(config,opt),plan.root,data);
    if(opt.command=="test") {
        Suite suite{plan,opt,cc};suite.run_native(root_node,executable,u8(executable));return suite.finish("",&data);
    }
    if(opt.json)build_event(opt,data);
    else std::cout<<u8(executable)<<"\n";
    return 0;
}
} // namespace

int execute(const Plan &plan, const Compiler &cc, const Options &opt) {
    if(ordinary_native_dag(opt))return execute_native_package_dag(plan,cc,opt);
    if(native_sdk_module_requested(plan))return execute_native_sdk_module(plan,cc,opt);
    if(native_strict_module_requested(plan,opt))return execute_native_strict_module_program(plan,cc,opt);
    if(native_module_batch_requested(plan))return execute_native_module_batch(plan,cc,opt);
    if(opt.execution_mode=="strict-program"){
        if(!native_cxc_sdk(cc) || !native_strict_request(opt))fail("ownership","strict-program requires CXCfronted");
        return execute_native_strict_program(plan,cc,opt);
    }
    if(native_cxc_sdk(cc) && native_strict_request(opt) && native_module_provider_requested(plan)) {
        if(native_module_importer_requested(plan)) return execute_native_importer(plan,cc,opt);
        return execute_native_provider(plan,cc,opt);
    }
    const bool native_modules = std::any_of(plan.nodes.begin(), plan.nodes.end(),
                                            [](const auto &entry) { return named_native(entry.second); });
    auto special = std::count_if(plan.roots.begin(), plan.roots.end(), [&](const auto &id) {
        return plan.nodes.at(id).cfg.contains("native");
    });
    if (special && !native_modules) {
        if (opt.command == "test" && !opt.modules.empty())
            fail("test", "--module requires a CX package with a module import graph");
        if (!opt.entry.empty())
            fail("entry", "a native source set declares its entry in [native]");
        if (static_cast<size_t>(special) != plan.roots.size())
            fail("mode", "select native source sets and module packages separately");
        return execute_native(plan, cc, opt);
    }
    if (native_modules) {
        if (opt.command == "test" && !opt.modules.empty())
            fail("test", "native test targets do not expose per-unit module selection");
        validate_named_natives(plan, cc, opt);
    }
    const auto started = std::chrono::steady_clock::now();
    bool split = bool(cc.generator);
    Inputs inputs(plan.root, cc, split && opt.jobs != 1);
    EvidenceInputs evidence(plan, opt);
    Builder builder(plan, cc, opt, inputs);
    Json generator_cc;
    std::set<string> tool_roots;
    for (const auto &[_, n] : plan.nodes)
        for (const auto &[label, gen] : n.cfg.at("generate").items())
            tool_roots.insert("host:" + gen.at("tool").get<string>());
    if (split) {
        Options host_options = opt;
        host_options.target = host().id;
        host_options.target_root.clear();
        auto &native = *cc.generator;
        host_options.compiler = native.family;
        Inputs native_inputs(plan.root, native);
        Builder generators(plan, native, host_options, native_inputs);
        for (const auto &id : plan.order)
            if (tool_roots.contains(id))
                generators.tools[id] = generators.build(id);
        evidence.include(native_inputs);
        generator_cc = native.data();
        builder.tools = std::move(generators.tools);
        builder.hits = generators.hits;
        builder.compiled = generators.compiled;
        builder.graph = std::move(generators.graph);
        builder.database = std::move(generators.database);
        builder.link_details = std::move(generators.link_details);
        builder.native_artifacts = std::move(generators.native_artifacts);
    } else {
        for (const auto &id : plan.order)
            if (tool_roots.contains(id))
                builder.tools[id] = builder.build(id);
    }
    inputs.ready();
    Path program;
    for (const auto &id : plan.roots)
        program = builder.build(id);
    if (list_tests(opt))
        return builder.suite.finish();
    auto summary = Json{{"schema", 1},
                        {"host", host().id},
                        {"compiler", cc.data()},
                        {"plan", plan.data()},
                        {"units", builder.graph},
                        {"outputs", builder.outputs},
                        {"linkDetails", builder.link_details},
                        {"compiled", builder.compiled},
                        {"cached", builder.hits}};
    publish_compile_facts(plan.root,opt,summary);
    if (opt.command == "build" && !builder.native_artifacts.products.empty())
        summary["artifactReport"] = native_artifact_report(plan, cc, opt,
            builder.native_artifacts.products, builder.native_artifacts.link_status);
    if (!builder.programs.empty())
        summary["programs"] = builder.programs;
    if (opt.command == "call")
        summary["omitted"] = builder.omitted;
    if (split)
        summary["hostCompiler"] = generator_cc;
    auto scans = std::count_if(builder.graph.begin(), builder.graph.end(),
                               [](const Json &item) { return item.at("scanCached").get<bool>(); });
    summary["timings"] = {{"units", builder.graph.size()},
                          {"scanHits", scans},
                          {"scheduler", "ready-critical-depth"},
                          {"buildUs", std::chrono::duration_cast<std::chrono::microseconds>(
                                          std::chrono::steady_clock::now() - started)
                                          .count()},
                          {"hashed", inputs.reads.load()},
                          {"digestHits", inputs.hits.load()},
                          {"dependencyBlockHits", inputs.block_hits.load()},
                          {"dependencyBlockMisses", inputs.block_misses.load()},
                          {"reusedInputRecords", inputs.reused_paths.load()},
                          {"prefetchHints", inputs.prefetched.load()}};
    if (opt.timings || !env("CX_TIMINGS").empty())
        std::cerr << " Timings  " << summary.at("timings").dump() << "\n";
    if (opt.command == "call" && opt.interaction) {
        auto &step = *opt.interaction;
        step.compiler = cc.data();
        step.build = {{"compiled", builder.compiled},
                      {"cached", builder.hits},
                      {"omitted", builder.omitted},
                      {"timings", summary.at("timings")}};
        step.run(program, opt);
        return 0;
    }
    if (opt.json)
        build_diagnostics(summary);
    const bool semantic_capture =
        cc.clang && ((clang_index(opt) && opt.command != "lsp") || opt.command == "call");
    Json observed_workspace;
    evidence.record(inputs, opt, summary, semantic_capture ? &observed_workspace : nullptr);
    auto index_request = opt;
    if (semantic_capture)
        index_request.semantic_inputs = observe_semantic_inputs(
            plan.root, cc.data(), observed_workspace, Json::object(), inputs.project);
    write(artifact_root(plan.root) / "compile_commands.json", builder.database.dump(2) + "\n");
    build_event(opt, summary);
    std::cerr << "Finished  " << builder.compiled << " compiled, " << builder.hits << " cached\n";
    if (opt.command == "boundary")
        return examine_boundary(plan, cc, opt, builder.boundary_products);
    if (opt.command == "call")
        return record_call(plan, cc, index_request, summary, program);
    if (!case_directory(opt).empty()) {
        int status = opt.doc_test && builder.suite.results.empty()
                         ? 0
                         : builder.suite.finish(summary.value("sourceInputId", ""));
        summary["examples"] = builder.suite.results;
        if (opt.command != "doc")
            return status;
    }
    if (opt.command == "graph" || opt.command == "inspect" || opt.command == "query" ||
        opt.command == "expand" || opt.command == "diff" || opt.command == "trace" ||
        opt.command == "lsp" || opt.command == "doc")
        return analyze(plan, cc, index_request, summary);
    if (opt.command == "pack")
        return package_output(plan, opt, program);
    if (opt.command == "run" && plan.roots.size() == 1) {
        const auto &config = plan.nodes.at(plan.roots.front()).cfg;
        if (config.contains("native") && config.at("native").contains("api")) {
            const auto &native = config.at("native");
            const auto settings = native_app_run_options(native, opt);
            summary["nativeApi"] = {{"provider", "cx-api"}, {"configuration", native_api_configuration(native)},
                                    {"arguments", settings.passthrough}};
            return launch(program, settings, plan.root, summary);
        }
    }
    if (opt.command == "run" || opt.command == "debug" || opt.command == "profile")
        return launch(program, opt, plan.root, summary);
    return 0;
}
} // namespace cx
