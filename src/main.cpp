#include "build_state.hpp"
#include "sdk.hpp"
#include "output.hpp"
#include <CLI/CLI.hpp>
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include "windows.hpp"
#include <fcntl.h>
#include <io.h>
#endif

namespace {
bool protocol(const std::string &name) {
    static const std::set<std::string> manual = {"serve", "mcp", "dap", "lsp", "repl", "debug"};
    return manual.contains(name);
}
cx::Json describe_cli(const CLI::App &app, const std::string &selection) {
    auto commands = cx::Json::array();
    for (auto *command : app.get_subcommands({})) {
        auto name = command->get_name();
        if (!selection.empty() && name != selection)
            continue;
        auto options = cx::Json::array();
        for (auto *option : command->get_options()) {
            cx::Strings names;
            for (auto &alias : option->get_snames())
                names.push_back("-" + alias);
            for (auto &alias : option->get_lnames())
                names.push_back("--" + alias);
            if (option->get_positional())
                names.push_back(option->get_name(true));
            options.push_back(
                {{"names", names},
                 {"positional", option->get_positional()},
                 {"type", option->get_expected_max() == 0 ? "flag" : option->get_type_name()},
                 {"required", option->get_required()},
                 {"description", option->get_description()}});
        }
        bool watch = command->get_option_no_throw("--watch") || name == "dev";
        commands.push_back({{"name", name},
                            {"description", command->get_description()},
                            {"json", !protocol(name)},
                            {"jsonLines", watch},
                            {"options", std::move(options)}});
    }
    if (commands.empty())
        cx::fail("arguments", "unknown command: " + selection);
    return {{"format", "cx-cli/1"},
            {"schema", 1},
            {"version", CX_VERSION},
            {"commands", std::move(commands)}};
}
int cli(cx::Strings args, bool machine) {
    cx::Options options;
    if (args.size() > 1 && args[1].starts_with("+") && args[1] != "+preview") {
        cx::exec_sdk(args[1].substr(1), cx::Strings(args.begin() + 2, args.end()));
    }
    if (args.size() > 1 && args[1] == "+preview") {
        options.channel_preview = true;
        args.erase(args.begin() + 1);
    }
    CLI::App app{"CX | Build and run modern C++ projects from cx.toml", "cx"};
    app.set_version_flag("--version", std::string("cx ") + CX_VERSION);
    app.require_subcommand(1, 1);
    app.footer("Try: cx new aurora   |   cx run hello.cpp   |   cx plan --json");
    auto sub = [&](const std::string &name, const std::string &description) {
        auto s = app.add_subcommand(name, description);
        s->add_flag("-v,--verbose", cx::verbose, "Show subprocess invocations");
        if (name != "search" && name != "info" && name != "index" && name != "new" &&
            name != "init" && name != "worker" && name != "registry")
            s->add_option("--compiler", options.compiler,
                          "C++ frontend (CXC by default, GCC or Clang when selected)")
                ->check(CLI::IsMember({"cxc", "gcc", "clang"}));
        s->callback([&, name] { options.command = name; });
        return s;
    };
    auto gpu_options = [&](CLI::App *s) {
        s->add_flag("--cuda", options.cuda, "Use the optional NVIDIA CUDA toolkit");
        s->add_option("--cuda-arch", options.cuda_arch, "CUDA code targets, e.g. 80,89")
            ->delimiter(',');
        s->add_flag("--cudnn", options.cudnn, "Include cuDNN in the CUDA link");
        s->add_flag("--cublas", options.cublas, "Include cuBLAS in the CUDA link");
    };
    auto wasm_runtime = [&](CLI::App *s) {
        s->add_option("--invoke", options.wasm_invoke, "Call a WebAssembly core export by name");
        s->add_option("--wasi-dir", options.wasi_dirs,
                      "Grant HOST::/guest directory access, including writes")
            ->expected(1)
            ->allow_extra_args(false)
            ->take_all();
        s->add_option("--wasi-env", options.wasi_env, "Pass NAME=VALUE into the guest")
            ->expected(1)
            ->allow_extra_args(false)
            ->take_all();
        s->add_option("--wasm-fuel", options.wasm_fuel, "Limit guest instruction fuel")
            ->check(CLI::PositiveNumber);
        s->add_option("--wasm-memory", options.wasm_memory, "Limit guest linear memory in bytes")
            ->check(CLI::PositiveNumber);
    };
    auto wasm = sub("wasm", "Inspect, validate, run or translate Wasm modules and WASI components");
    wasm->add_option("action", options.action)
        ->required()
        ->check(CLI::IsMember({"inspect", "validate", "run", "assemble", "disassemble"}));
    wasm->add_option("file", options.arg)->required();
    wasm->add_option("--out", options.out, "New output file for assemble or disassemble");
    wasm->add_option("--target", options.target, "Check target compatibility");
    wasm->add_option("--timeout", options.timeout, "Guest execution time in seconds")
        ->check(CLI::Range(1, 86400));
    wasm->add_flag("--sandbox", options.isolated, "Disallow preopened directories");
    wasm_runtime(wasm);
    auto cuda = sub("cuda", "Inspect or exercise the CUDA device toolchain");
    cuda->add_option("action", options.action, "info or probe")
        ->check(CLI::IsMember({"info", "probe"}));
    cuda->add_flag("--json", options.json);
    gpu_options(cuda);
    for (std::string name : {"clean", "cache"}) {
        auto s = sub(name, name == "cache"
                               ? "Inspect, verify and exchange the local build cache"
                               : "Remove generated build products, retaining locks and evidence");
        s->add_flag("--json", options.json);
        s->add_flag("--dry-run", options.dry, "Show changes without modifying cache contents");
        if (name == "cache") {
            s->add_option("action", options.action)
                ->check(CLI::IsMember({"stats", "verify", "prune", "clear", "export", "import"}));
            s->add_option("--from", options.source,
                          "Trusted cache directory, including a mounted read-only cache");
            s->add_option("--out", options.out, "Create a new cache directory");
            s->add_option("--sha256", options.expected, "Required cache.json digest for imports");
            s->add_flag("--repair", options.apply,
                        "Quarantine corrupt objects and discard their action records");
            s->add_option("--max-bytes", options.arg,
                          "Prune complete cached actions to this object budget, e.g. 512MiB");
        }
    }
    auto add = [&](const std::string &name, const std::string &description) {
        auto s = sub(name, description);
        s->add_option("-p,--package", options.selector, "Workspace member alias");
        s->add_option("--feature", options.features,
                      "Enable a declared package feature or set FLAG=false")
            ->expected(1)
            ->take_all();
        s->add_option("--target", options.target, "Target preset, e.g. linux-arm64");
        s->add_option("--experiment", options.experiment,
                      "Apply a named workspace experiment to target packages");
        s->add_option("--cpp", options.cpp, "Require a C++ mode")
            ->check(CLI::IsMember({23, 26, 29}));
        return s;
    };
    for (auto name : {"new", "init"}) {
        auto s = sub(name, std::string(name) == "new" ? "Create a new project"
                                                      : "Initialize the current directory");
        gpu_options(s);
        auto a = s->add_option("name", options.arg, "Package name");
        s->add_option("--cpp", options.cpp, "Set the project's C++ mode")
            ->check(CLI::IsMember({23, 26, 29}));
        if (std::string(name) == "new")
            a->required();
        s->add_option(
             "--safety", options.safety_mode,
             "Project safety profile (new defaults to strict, init preserves legacy projects)")
            ->check(CLI::IsMember({"legacy", "strict", "verified"}));
        s->add_flag("--strict", options.strict, "Create a project that requires CXC Strict");
        s->add_option("--runtime", options.runtime, "Select a CXC runtime for the new package")
            ->check(CLI::IsMember({"auto", "static", "shared", "freestanding"}));
        auto lib = s->add_flag("--lib", options.lib, "Start with a C++ module and a test");
        s->add_flag("--workspace", options.workspace, "Start with an app and a library")
            ->excludes(lib);
    }
    sub("schema", "Print the embedded JSON Schema for cx.toml");
    auto doctor = sub("doctor", "Check the manifest parser and run a C++23 toolchain probe");
    doctor->add_flag("--json", options.json);
    doctor->add_option("--target", options.target, "Check an installed cross compiler and runner");
    for (std::string name : {"search", "info"}) {
        auto s = sub(name, name == "search" ? "Search the public package catalog"
                                            : "Inspect a package without running its recipe");
        s->add_option(name == "search" ? "query" : "package", options.arg)->required();
        s->add_option("-r,--registry", options.registry, "Index to query (default all)");
        s->add_flag("--offline", options.offline,
                    "Query local indexes and cached registry snapshots only");
        s->add_option("--index-dir", options.index_dir,
                      "Read a local data/ snapshot with networking disabled");
        s->add_flag("--json", options.json);
        if (name == "search")
            s->add_option("--limit", options.limit, "Number of matches (default 15)")
                ->check(CLI::Range(1, 100));
    }
    auto reg =
        sub("registry", "Manage Git and Conan v2 registries and standalone registry projects");
    reg->add_option("action", options.action)
        ->required()
        ->check(CLI::IsMember({"init", "check", "add", "remove", "list", "sync", "link", "audit"}));
    reg->add_option("name-or-dir", options.arg,
                    "Alias, project directory or Git repository for link");
    reg->add_option("repository", options.git_url,
                    "Git or Conan v2 URL for add, or Git source URL for link");
    reg->add_option("--name", options.project_id, "Registry project name");
    reg->add_option("--owner", options.owner, "Package owner for link");
    reg->add_option("--index-dir", options.index_dir, "Registry directory for check or link");
    reg->add_option("--ref", options.git_ref, "Tag, branch or full Git commit");
    reg->add_option("--path", options.git_path, "Select a repository subdirectory");
    reg->add_option("--scope", options.source, "Conan v2 user/channel");
    reg->add_option("--format", options.registry_format, "Registry layout or conan-v2 remote")
        ->check(CLI::IsMember(
            {"auto", "cx", "cx-index", "vcpkg", "bcr", "xmake", "conan", "conan-v2"}));
    reg->add_flag("--offline", options.offline);
    reg->add_flag("--dry-run", options.dry);
    auto index = sub("index", "Validate or extend a local native metadata index");
    index->add_option("action", options.arg)
        ->required()
        ->check(CLI::IsMember({"check", "add", "bind", "yank"}));
    index->add_option("spec", options.source,
                      "For bind, REGISTRY:NAME@VERSION. For yank, NAME@VERSION");
    index->add_option("--to", options.with, "The exact verified CX package NAME@VERSION");
    index->add_option("--catalog-dir", options.label, "Use a local external catalog snapshot");
    index->add_option("--reason", options.expected, "Reason for withdrawing a release");
    index->add_flag("--dry-run", options.dry);
    index->add_option("--index-dir", options.index_dir, "Directory containing index.json");
    index->add_option("--owner", options.owner, "Package owner for a local addition");
    index->add_option("--project", options.project_id, "Source checkout identifier");
    index->add_option("-p,--package", options.selector,
                      "Only this member and its library dependencies");
    for (std::string name : {"toolchain", "target", "capabilities"}) {
        auto s = sub(name, name == "target"      ? "List available platform presets"
                           : name == "toolchain" ? "Show the active compiler, scanner and TOML"
                                                 : "Probe language and library features");
        s->add_flag("--json", options.json);
        if (name == "capabilities") {
            s->add_option("-j,--jobs", options.jobs, "Maximum concurrent capability probes")
                ->check(CLI::Range(1, 256));
            auto pick =
                s->add_option(
                     "--probe", options.probes,
                     "Require a feature name or WG21 revision in addition to project requirements")
                    ->expected(1)
                    ->take_all();
            auto reuse = s->add_flag(
                "--cached", options.reuse_probes,
                "Reuse successful project probes after checking compiler and header inputs");
            s->add_flag("--list", options.list_probes,
                        "List available probes without running a compiler")
                ->excludes(pick)
                ->excludes(reuse);
            s->add_option("--target", options.target, "Probe an installed target");
            s->add_option("--experiment", options.experiment, "Select a workspace experiment");
            s->add_option("-p,--package", options.selector);
            s->add_flag("--workspace", options.workspace);
            s->add_option("--feature", options.features)->expected(1)->take_all();
        } else {
            if (name == "target") {
                s->add_option("action", options.action)
                    ->check(CLI::IsMember({"list", "add", "verify"}));
                s->add_option("preset", options.target);
                s->add_option("--from", options.source, "Unpacked target pack directory");
            } else {
                s->add_option("action", options.action)
                    ->check(CLI::IsMember({"list", "install", "verify"}));
                s->add_option("bundle", options.source, "Unpacked SDK path or installed id");
                s->add_option("--target", options.target, "Inspect an installed target toolchain");
            }
            s->add_option("--sha256", options.expected, "Trusted SHA-256 of toolchain.json");
        }
    }
    auto pin = sub("pin", "Pin the compiler version in a managed TOML fragment");
    pin->add_flag("--sdk", options.lib, "Also pin the currently active SDK manifest id");
    pin->add_option("--target", options.target,
                    "Pin this target without changing other toolchains");
    pin->add_option("family", options.arg)->check(CLI::IsMember({"cxc", "gcc", "clang"}));
    for (std::string name : {"eval", "repl"}) {
        auto s = sub(name, name == "eval" ? "Compile and evaluate a C++ expression"
                                          : "Start the native Clang REPL");
        if (name == "eval")
            s->add_option("expression", options.arg)->required();
        s->add_option("--with", options.with, "Pre-include a local header");
        s->add_option("--cpp", options.cpp)->check(CLI::IsMember({23, 26, 29}));
    }
    auto format = sub("fmt", "Format project C++ and TOML files");
    format->add_option("-p,--package", options.selector);
    format->add_flag("--check", options.format_check,
                     "Report pending changes without rewriting files");
    format->add_flag("--workspace", options.workspace);
    format->add_option("-j,--jobs", options.jobs, "Parallel formatting workers")
        ->check(CLI::Range(1, 64));
    auto pub = sub("publish", "Validate a publication or append to a local native index");
    pub->add_option("--owner", options.owner);
    pub->add_option("--project", options.project_id);
    pub->add_option("-p,--package", options.selector);
    pub->add_option("--index-dir", options.index_dir);
    pub->add_flag("--dry-run", options.dry);
    pub->add_flag("--json", options.json);
    pub->add_flag("--locked", options.locked, "Require a matching locked plan");
    pub->add_flag("--require-license", options.strict, "Reject missing license metadata");
    pub->add_option("-j,--jobs", options.jobs)->check(CLI::Range(1, 256));
    pub->add_option("--api-since", options.baseline,
                    "Reject incompatible changes from an API snapshot");
    auto downstream_file =
        pub->add_option("--consumer", options.with, "Verify this downstream C++ program");
    pub->add_flag("--run-consumer", options.allow_tests, "Run the consumer offline in a sandbox")
        ->needs(downstream_file);
    auto config = add("config", "Show resolved settings, validate TOML or explain a field");
    auto check_config =
        config->add_flag("--check", options.format_check,
                         "Check manifests and the selected configuration without building");
    auto authored = config
                        ->add_flag("--toml", options.preview,
                                   "Print merged authored TOML without editing files")
                        ->excludes(check_config);
    auto detail = config
                      ->add_option("--explain", options.query,
                                   "Trace a resolved TOML field to its definitions")
                      ->excludes(authored)
                      ->excludes(check_config);
    config
        ->add_flag("--workspace", options.workspace, "Check all members or print the root manifest")
        ->excludes(detail);
    config->add_flag("--json", options.json, "Machine-readable results")->excludes(authored);
    auto plan = add("plan", "Preview package resolution, host tools and unmet requirements");
    plan->add_flag("--dev", options.dev_dependencies,
                   "Include dependencies for tests, examples and benchmarks");
    plan->add_flag("--json", options.json, "Emit machine-readable plans");
    plan->add_flag("--all-targets", options.all_targets, "Read the release matrix");
    plan->add_flag("--workspace", options.workspace, "Plan all local members");
    auto tree = add("tree", "Show local dependencies");
    tree->add_flag("--workspace", options.workspace);
    auto why = add("why", "Explain dependencies, rebuilds and slow tasks");
    why->add_option("member", options.arg)->required();
    why->add_option("subject", options.label, "Filter rebuilds by package or source path");
    why->add_flag("--json", options.json);
    for (auto *s : {plan, tree, why}) {
        if (s != plan)
            s->add_flag("--dev", options.dev_dependencies, "Include development dependencies");
        s->add_flag("--offline", options.offline, "Use the local index and cached sources only");
        s->add_flag("--locked", options.locked, "Use previously selected dependency versions only");
    }

    auto job = [&](const std::string &name, const std::string &description) {
        auto s = add(name, description);
        gpu_options(s);
        s->add_option("--wasm-export", options.wasm_exports,
                      "Export a Wasm symbol, repeat for more")
            ->expected(1)
            ->allow_extra_args(false)
            ->take_all();
        s->add_flag("--wasm-exceptions", options.wasm_exceptions,
                    "Enable C++ exceptions in WASI code");
        s->add_flag("--wasm-simd", options.wasm_simd, "Enable WebAssembly SIMD128");
        s->add_flag("--wasm-reactor", options.wasm_reactor, "Build a WASI Preview 1 reactor");
        if (name == "run" || name == "test" || name == "bench" || name == "pack")
            wasm_runtime(s);
        if (name == "lock" || name == "update" || name == "fetch" || name == "check" ||
            name == "build" || name == "run" || name == "test" || name == "graph" ||
            name == "pack" || name == "audit" || name == "ci" || name == "dev" ||
            name == "diagnostics" || name == "safety" || name == "change" || name == "compare")
            s->add_option("--runtime", options.runtime, "CXC runtime selection")
                ->check(CLI::IsMember({"auto", "static", "shared", "freestanding"}));
        if (name != "run")
            s->add_flag("--workspace", options.workspace, "Select all workspace members");
        if (name == "lock" || name == "update" || name == "fetch") {
            s->add_flag("--dev", options.dev_dependencies, "Include development dependencies");
            s->add_option("--index-dir", options.index_dir,
                          "Local registry snapshot or parent of named snapshots");
        }
        s->add_flag("--offline", options.offline, "Use verified sources from disk only");
        s->add_flag("--locked", options.locked, "Require an existing matching lock entry");
        if (name != "lock") {
            s->add_flag("--release", options.release, "Use optimized compilation");
            s->add_option("--timeout", options.timeout, "Seconds per program or test")
                ->check(CLI::Range(1, 86400));
            s->add_flag("--sandbox", options.isolated,
                        "Use a read-only filesystem view and unshare the network");
            bool semantic = name == "check" || name == "build" || name == "run" || name == "test" ||
                            name == "safety" || name == "ci" || name == "verify";
            s->add_flag("--strict", options.strict,
                        semantic ? "Require the CXC strict subset and treat warnings as errors"
                                 : "Treat compiler warnings as errors");
            if (semantic || name == "lint" || name == "fix" || name == "diagnostics") {
                s->add_flag("--deny-warnings", options.deny_warnings,
                            "Treat warnings as errors under the current safety policy");
                const bool report = name == "safety";
                auto base = s->add_option(report ? "--baseline" : "--safety-baseline",
                                          options.safety_baseline, "Reviewed safety evidence");
                s->add_option(report ? "--baseline-sha256" : "--safety-baseline-sha256",
                              options.safety_digest,
                              "Pin the reviewed evidence to a trusted SHA-256")
                    ->needs(base);
                s->add_flag("--verified", options.verified,
                            "Check the project with no unsafe grants");
                s->add_flag("--portable", options.portable, "Require portable checked operations");
            }
            s->add_flag("--asan", options.asan, "Address sanitizer");
            s->add_flag("--ubsan", options.ubsan, "Check undefined behavior");
            s->add_flag("--tsan", options.tsan, "Thread sanitizer");
            s->add_option("-j,--jobs", options.jobs, "Parallel compile jobs")
                ->check(CLI::Range(1, 64));
            s->add_flag("--allow-tools", options.allow_tools,
                        "Permit declared local build tools to run");
            if (name != "audit")
                s->add_flag("--rebuild", options.force,
                            "Recompile even if local products are current");
        }
        return s;
    };
    for (std::string name : {"add", "remove"}) {
        auto s = sub(name, name == "add" ? "Declare a native dependency and verify its sources"
                                         : "Detach a CX-managed dependency");
        s->add_option("dependency", options.arg)->required();
        if (name == "add") {
            s->add_option("--git", options.git_url, "Read this dependency from a Git project");
            s->add_option("--ref", options.git_ref, "Tag, branch or full Git commit");
            s->add_option("--path", options.git_path,
                          "Package directory within the Git repository");
            s->add_flag("--direct", options.direct,
                        "Use the requested upstream even if a verified CX binding exists");
            s->add_option("--as", options.dependency_alias,
                          "Declare the upstream package under a local dependency name");
            s->add_option("--archive", options.archive,
                          "Read the release archive from disk and verify its upstream digest");
            s->add_option("--index-dir", options.index_dir,
                          "Local registry snapshot or parent of named snapshots");
            auto dev = s->add_flag("--dev", options.dev_dependencies,
                                   "Add a dependency used only in tests and development");
            s->add_flag("--private", options.private_dependency,
                        "Use a dependency from implementation units only")
                ->excludes(dev);
        }
        s->add_option("-p,--package", options.selector);
        s->add_flag("--dry-run", options.dry);
        s->add_flag("--offline", options.offline,
                    "Require local sources, local Git or cached snapshots");
    }
    job("lock", "Resolve packages and record the local toolchain");
    auto update = job("update", "Reconsider pinned versions within the declared constraints");
    update->add_option("dependency", options.arg, "Only unlock the selected registry package");
    update->add_flag("--dry-run", options.dry);
    auto fetch = job("fetch", "Verify and cache resolved sources and exchange offline bundles");
    auto from =
        fetch->add_option("--from", options.source,
                          "Restore packages from an offline bundle matching the project lock");
    auto archive_for = fetch
                           ->add_option("--archive-for", options.arg,
                                        "Exact registry coordinate supplied by --archive")
                           ->excludes(from);
    auto source_archive =
        fetch
            ->add_option(
                "--archive", options.archive,
                "Read one dependency from a local archive and verify it against its registry")
            ->needs(archive_for)
            ->excludes(from);
    archive_for->needs(source_archive);
    auto bundle_out =
        fetch
            ->add_option("--out", options.out,
                         "Write a self-contained dependency bundle to a new directory")
            ->excludes(from);
    fetch
        ->add_flag("--with-sdk", options.with_sdk,
                   "Include the active SDK and selected cross compiler in the offline bundle")
        ->needs(bundle_out);
    auto bundle_digest =
        fetch->add_option("--sha256", options.expected, "Expected SHA-256 of bundle.json")
            ->needs(from);
    fetch
        ->add_flag("--install-sdk", options.install_sdk,
                   "Install the exact tools from a trusted offline bundle")
        ->needs(from)
        ->needs(bundle_digest);
    auto pack =
        job("pack", "Archive an application or a native library and its dependency metadata");
    pack->add_option("--out", options.out, "Directory for the archive");
    pack->add_flag("--dry-run", options.dry);
    auto smoke = pack->add_flag("--smoke", options.smoke,
                                "Run the unpacked application with no project mounts or network");
    pack->add_option("--expect-stdout", options.expected_stdout, "Compare captured bytes to a file")
        ->needs(smoke);
    pack->add_flag("--split-debug", options.split_debug,
                   "Export application debug information and a GNU debug link");
    pack->add_flag("--static-runtime", options.static_runtime,
                   "Link the C++ and compiler runtimes statically");
    pack->add_option("--api-since", options.baseline,
                     "Check the exported module surface with Clang before packaging");
    pack->add_flag("--json", options.json);
    pack->add_option("--consumer", options.with,
                     "Compile and link a downstream entry after importing all public modules");
    pack->add_flag("--run-consumer", options.allow_tests,
                   "Also execute the linked downstream program with a 30 s sandbox limit");
    auto trace =
        job("trace", "Measure compilation of one source or module with compiler-provided evidence");
    trace->add_option("source", options.source)->required();
    trace->add_option("--match", options.filter, "Filter event names or instantiation details");
    trace->add_option("--save", options.save, "Store a named trace");
    trace->add_option("--since", options.baseline, "Compare to a named trace");
    trace->add_option("--out", options.out,
                      "Write the full compiler trace or GCC timing log to a new file");
    trace->add_option("--limit", options.limit, "Maximum displayed events")
        ->check(CLI::Range(1, 100000));
    trace->add_flag("--json", options.json);
    auto remote = add("remote", "Request a locked action on a preprovisioned worker");
    remote->add_option("action", options.action)
        ->required()
        ->check(CLI::IsMember({"check", "build", "test"}));
    remote->add_option("--via", options.source,
                       "Absolute path of an authenticated stdio transport program");
    remote->add_flag("--dry-run", options.dry,
                     "Inspect the exact request without contacting a worker");
    remote->add_flag("--workspace", options.workspace);
    remote->add_flag("--release", options.release);
    remote->add_flag("--strict", options.strict);
    remote->add_flag("--allow-tools", options.allow_tools);
    remote->add_option("--timeout", options.timeout, "Transport deadline in seconds")
        ->check(CLI::Range(1, 86400));
    remote->add_option("--out", options.out, "Save verified build outputs to a new directory");
    auto worker =
        sub("worker", "Serve one locked, isolated, JSON build request from standard input");
    worker->add_flag("--allow-build", options.allow_build,
                     "Allow compilation from this worker's checkout");
    worker->add_flag("--allow-tests", options.allow_tests, "Also allow isolated tests");
    worker->add_flag("--allow-tools", options.allow_tools, "Also allow declared build tools");
    worker->add_flag("--allow-artifacts", options.ci_artifacts,
                     "Allow returning up to 8 MiB of application artifacts");
    worker->add_option("-j,--jobs", options.jobs, "Worker compile budget")
        ->check(CLI::Range(1, 64));
    worker->add_option("--timeout", options.timeout, "Worker deadline in seconds")
        ->check(CLI::Range(1, 86400));
    auto audit = job("audit", "Compare incremental and independent clean builds");
    audit->add_flag("--tests", options.include_tests, "Execute and compare isolated test results");
    audit->add_flag("--semantic", options.semantic,
                    "Compare compiler-selected declarations, calls and layouts with Clang");
    audit->add_option("--out", options.out,
                      "Save both normalized snapshots and a report in a new directory");
    audit->add_flag(
        "--repair", options.apply,
        "On disagreement rebuild local products and recheck against the independent result");
    auto build = job("build", "Build the selected package or workspace");
    build->add_option("--save", options.save, "Name this build for a later cx diff");
    build->add_flag("--all-targets", options.all_targets);
    build->add_flag("--timings", options.timings);
    build->add_flag("--json", options.json);
    auto check = job("check", "Compile and validate modules without linking applications");
    check->add_option("file", options.arg, "Standalone C++ source");
    check->add_flag("--watch", options.watch);
    for (std::string name : {"lint", "fix"}) {
        auto s = job(name, name == "lint" ? "Analyze the project with clang-tidy"
                                          : "Preview safe clang-tidy replacements");
        s->add_flag("--json", options.json);
        s->add_option("--checks", options.label, "clang-tidy checks expression");
        if (name == "fix") {
            s->add_flag("--safe", options.safe_fixes,
                        "Limit fixes to reviewed rules and recheck with CXC");
            auto apply = s->add_flag("--apply", options.apply, "Apply replacements and rebuild");
            s->add_flag("--preview", options.preview,
                        "Print the patch without writing files (default)")
                ->excludes(apply);
        }
    }
    auto safety = job("safety", "Explain, collect or enforce compiler safety evidence");
    safety->add_option("action", options.action, "audit, report or explain")
        ->check(CLI::IsMember({"audit", "report", "explain"}));
    safety->add_option("code", options.arg, "Stable CXC diagnostic id");
    safety->add_flag("--json", options.json);
    job("diagnostics", "Collect structured compiler diagnostics")->add_flag("--json", options.json);
    job("verify", "Check formatting, reject warnings, lint and run instrumented tests")
        ->add_flag("--json", options.json);
    auto ci = job("ci", "Build the locked project and collect comparable, redacted evidence");
    ci->add_option("--out", options.out, "Write a new evidence directory");
    auto previous_ci =
        ci->add_option("--since", options.baseline, "Compare to the previous evidence directory");
    ci->add_option("--report-sha256", options.expected,
                   "Trusted SHA-256 of the baseline report.json")
        ->needs(previous_ci);
    auto frozen_ci =
        ci->add_option("--frozen", options.arg,
                       "Replay this named change baseline with its original tests and inputs");
    ci->add_option("--frozen-id", options.tag, "Trusted identifier printed by cx change save")
        ->needs(frozen_ci);
    ci->add_option("--scenario", options.replays, "Also require a pinned scenario")
        ->expected(1)
        ->take_all();
    ci->add_flag("--lint", options.ci_lint, "Require clang-tidy in addition to compiler checks");
    ci->add_flag("--artifacts", options.ci_artifacts,
                 "Include executable and library products in the evidence directory");
    auto build_only =
        ci->add_flag("--build-only", options.no_run, "Do not launch tests or scenarios");
    ci->add_flag("--record-baseline", options.record_baseline,
                 "Measure a first relative budget baseline without claiming a comparison")
        ->excludes(previous_ci)
        ->excludes(build_only);
    ci->add_flag("--json", options.json);
    auto test = job("test", "Build and run tests/*.cpp and declared scenario runners");
    test->add_flag("--watch", options.watch);
    test->add_flag("--affected", options.affected);
    test->add_option("--filter", options.filter, "Only matching case paths");
    test->add_option("--tag", options.tag, "Run cases carrying a declared scenario tag");
    test->add_option("--save", options.save,
                     "Save named evidence, recording relative peaks when --since is omitted");
    auto compare_tests = test->add_option(
        "--since", options.baseline,
        "Require the same test inputs, criteria and measurement profile and check peak increases");
    test->add_flag("--observe", options.record_baseline,
                   "Measure relative peaks for an external comparison without claiming a pass")
        ->excludes(compare_tests);
    test->add_flag("--json", options.json);
    auto compare = job("compare", "Replay cases and compare to named test evidence");
    compare->add_option("baseline", options.baseline)->required();
    compare->add_flag("--json", options.json);
    compare->add_option("--filter", options.filter);
    compare
        ->add_option("--candidate", options.candidates,
                     "Compare one or more source trees against a frozen change baseline")
        ->expected(1)
        ->take_all();
    compare->add_option("--overlay", options.overlay,
                        "Unsaved edits as a path → contents JSON object");
    compare->add_flag("--semantic", options.semantic);
    compare->add_option("--out", options.out, "Optional local HTML comparison report");
    auto change =
        job("change", "Freeze trusted inputs or compare proposed edits in isolated snapshots");
    change->add_option("action", options.action)
        ->required()
        ->check(CLI::IsMember({"save", "compare", "show", "apply"}));
    change->add_option("baseline", options.baseline)->required();
    change->add_option("--require-id", options.expected,
                       "Require this exact frozen identifier before executing code");
    change->add_option("--candidate", options.candidates, "Source checkout(s)")
        ->expected(1)
        ->take_all();
    change->add_option("--overlay", options.overlay, "Unsaved edits JSON file");
    change->add_option("--out", options.out);
    change->add_option("--filter", options.filter);
    change->add_flag("--semantic", options.semantic);
    change->add_flag("--json", options.json);
    auto run = job("run", "Build and run an app or a standalone file [-- arguments...]");
    run->add_option("file", options.arg, "Standalone C++ source");
    run->add_flag("--watch", options.watch);
    auto dev = job("dev", "Watch edits and rerun checks, tests or the program");
    dev->add_option("mode", options.arg)->check(CLI::IsMember({"run", "test", "check", "all"}));
    dev->add_option("--session", options.session,
                    "Restore application-owned state across successful starts");
    dev->add_option("--scenario", options.replays, "Replay a saved scenario before each iteration")
        ->expected(1)
        ->take_all();
#ifdef _WIN32
    cx::Strings watch_control;
    dev->add_option("--control", watch_control, "Watch PID and pause, retry or stop")->expected(2);
    dev->add_flag("--pause-on-error", options.pause_on_error,
                  "Pause until a watch control message");
#else
    dev->add_flag("--pause-on-error", options.pause_on_error,
                  "Wait for SIGUSR1 or SIGUSR2 after a failure");
#endif
    dev->add_flag("--once", options.once, "Do one iteration without watching");
    job("debug", "Open the selected application in GDB");
    job("profile", "Run an instrumented application and report gprof samples");
    auto boundary = job(
        "boundary", "Generate and compare a C ABI, in-process plugin and isolated process adapter");
    boundary->add_option("interface", options.label, "Name in [boundary]")->required();
    boundary->add_option("--mode", options.action, "builtin, plugin, process or all")
        ->check(CLI::IsMember({"builtin", "plugin", "process", "all"}));
    boundary->add_option("--out", options.out, "Export all validated adapters to a new directory");
    boundary->add_option("--since", options.baseline,
                         "Require the same public contract as a previous bundle");
    boundary->add_flag("--json", options.json);
    auto tune = job(
        "tune", "Measure approved cases for several backends and pin a reviewed dispatch policy");
    tune->add_option("driver", options.label, "Driver under benches/ declared in [tuning]")
        ->required();
    tune->add_option("--repeat", options.repeat, "Samples per backend and bucket (default 21)")
        ->check(CLI::Range(3, 4096));
    tune->add_option("--warmup", options.warmup)->check(CLI::Range(0, 256));
    tune->add_option("--approve", options.source, "Install a reviewed measurement by its SHA-256");
    tune->add_flag("--show", options.dry, "Verify and display the active policy");
    tune->add_flag("--json", options.json);
    auto bench = job("bench", "Time independent programs under benches/");
    bench->add_option("--repeat", options.repeat)->check(CLI::Range(1, 10000));
    bench->add_option("--filter", options.filter);
    bench->add_option("--warmup", options.warmup, "Discard this many warm-up runs")
        ->check(CLI::Range(0, 1000));
    bench->add_option("--save", options.save, "Name a benchmark baseline");
    bench->add_option("--since", options.baseline,
                      "Compare median, p95 and variation with recorded measurements");
    bench->add_flag("--json", options.json);
    auto fuzz = job("fuzz", "Exercise fuzz/*.cpp with Clang libFuzzer");
    fuzz->add_option("--runs", options.repeat)->check(CLI::Range(1, 10000000));
    fuzz->add_option("--filter", options.filter);
    fuzz->add_option("--seed", options.seed)->check(CLI::PositiveNumber);
    job("coverage", "Run instrumented tests and report gcov line counts")
        ->add_flag("--json", options.json);
    auto migrate = app.add_subcommand(
        "migrate",
        "Compile CMake or Ninja sources to CX, inspect a File API reply or verify a candidate");
    migrate->add_option("kind", options.arg)
        ->required()
        ->check(CLI::IsMember(
            {"cmake", "ninja", "verify", "diff", "apply", "rollback", "finalize", "refresh"}));
    migrate->add_option("root", options.source,
                        "Original source directory, entry file or exported candidate");
    migrate->add_option("--file", options.migration_entry,
                        "Entry file relative to the source or Ninja build directory");
    migrate
        ->add_option("-D,--define", options.migration_defines,
                     "Set a frontend variable NAME=VALUE. Repeat as needed")
        ->expected(1)
        ->take_all();
    migrate
        ->add_option("--from-build", options.from_builds,
                     "CMake File API build tree or the directory containing a separate Ninja graph")
        ->expected(1)
        ->take_all();
    migrate
        ->add_option("--target", options.migration_targets,
                     "Targets with dependencies. Repeat or separate by comma")
        ->delimiter(',')
        ->expected(1)
        ->take_all();
    migrate->add_option("--config", options.profile, "Filter build configuration");
    migrate->add_option("--rules", options.rules_file, "TOML selection and package naming rules");
    migrate->add_option("--out", options.out,
                        "Export into a new directory, outside the original project");
    migrate->add_option("--plan", options.baseline, "Expected candidate digest before applying");
    migrate->add_option("--version-of-project", options.with, "Explicit migration package version");
    migrate->add_flag("--allow-build", options.allow_build,
                      "Allow building the CX candidate for verification");
    migrate->add_flag("--allow-tests", options.allow_tests, "Allow executing candidate tests");
    migrate->add_flag("--check", options.format_check, "Check without deleting old files");
    migrate->add_option("-j,--jobs", options.jobs)->check(CLI::Range(1, 64));
    migrate->add_flag("--json", options.json);
    migrate->callback([&] { options.command = "migrate"; });
    auto call =
        job("call", "Evaluate an expression against actual package modules without an app entry");
    call->add_option("expression", options.arg)->required();
    call->add_option("--import", options.modules,
                     "Import specific modules (default all public modules)");
    call->add_option("--expect", options.expected, "Separate acceptance condition, in JSON");
    call->add_option("--save", options.save, "Remember the expression as a local scenario");
    call->add_flag("--json", options.json);
    call->add_option("--evaluation", options.evaluation,
                     "Evaluate at runtime, at compile time, or compare both")
        ->check(CLI::IsMember({"runtime", "constexpr", "both"}));
    call->add_option("--tolerance", options.tolerance, "Absolute tolerance for numeric results")
        ->check(CLI::NonNegativeNumber);
    auto scenario =
        job("scenario", "Pin and replay a call, inspect history or exchange a portable sample");
    scenario->add_option("action", options.action)
        ->required()
        ->check(CLI::IsMember({"pin", "replay", "list", "show", "export", "import", "history",
                               "derive", "forget", "compare", "steps", "preview", "verify"}));
    scenario->add_option("name", options.label, "Scenario name or path to import");
    scenario->add_option("expression", options.arg, "Expression for pin");
    scenario->add_option("--expect", options.expected,
                         "Expected JSON value. Kept independent of observations");
    scenario->add_option("--import", options.modules, "Module to import");
    scenario->add_option("--out", options.out);
    scenario
        ->add_option("--at", options.repeat,
                     "Choose one recorded step or exported observation (1-based)")
        ->check(CLI::Range(1, 4096));
    scenario->add_option("--evaluation", options.evaluation)
        ->check(CLI::IsMember({"runtime", "constexpr", "both"}));
    auto tolerance =
        scenario->add_option("--tolerance", options.tolerance)->check(CLI::NonNegativeNumber);
    for (auto *s : {call, scenario})
        s->add_option("--input", options.input_files, "Pin a package-relative data file by digest")
            ->expected(1)
            ->take_all();
    scenario->add_flag("--evidence", options.evidence,
                       "Export one selected public observation with the contract");
    scenario
        ->add_option("--attach", options.attach_files,
                     "Explicitly include one pinned sample file in the exchange")
        ->expected(1)
        ->take_all();
    scenario->add_option("--sha256", options.trusted_digest,
                         "Verify the exact bytes received for import");
    scenario->add_option("--overlay", options.overlay,
                         "Preview a map of edited C++ files as JSON (or - for stdin)");
    scenario->add_flag("--full", options.full,
                       "Also build the complete workspace in the trial directory");
    scenario->add_flag("--reproduce", options.reproduce,
                       "Verify that the imported failure recurs, separately from the assertion");
    scenario->add_option("--from", options.derive_from, "Prior scenario for derive");
    scenario->add_option("--reason", options.reason, "Record the reason for a changed contract");
    scenario->add_flag("--history-only", options.history_only, "Forget only recorded observations");
    scenario->add_flag("--json", options.json);
    scenario->add_flag("--watch", options.watch, "Replay after edits");
    auto structural =
        add("ast", "Search C++ structure with ast-grep. Rewrites are previewed by default");
    structural->add_option("pattern", options.arg)->required();
    structural->add_option("path", options.source, "Directory or file to inspect");
    structural->add_option("-r,--rewrite", options.label,
                           "Replacement with ast-grep metavariables");
    structural->add_option("--symbol", options.query,
                           "Only calls resolved to this qualified name or Clang USR");
    structural->add_flag("--apply", options.apply, "Apply, then build and run package tests");
    structural->add_flag("--allow-tools", options.allow_tools);
    structural->add_flag("--workspace", options.workspace);
    structural->add_flag("--json", options.json);
    auto metadata = add("metadata", "Describe configured workspace packages and platforms");
    metadata->add_flag("--json", options.json);
    metadata->add_flag("--workspace", options.workspace);
    for (std::string name : {"graph", "inspect", "expand", "query", "diff", "lsp", "explain"}) {
        auto s =
            job(name, name == "graph" ? "Inspect the compiler-scanned module graph"
                      : name == "query"
                          ? "Query names, uses, implementations, callers or affected packages"
                      : name == "diff"    ? "Compare compiled snapshots"
                      : name == "inspect" ? "Collect Clang AST facts from real build arguments"
                      : name == "expand"  ? "Print a preprocessed translation unit"
                      : name == "lsp" ? "Serve clangd over standard I/O"
                                      : "Explain a compiler diagnostic using captured evidence");
        if (name != "lsp")
            s->add_flag("--json", options.json);
        if (name == "query") {
            s->add_option("kind", options.query)
                ->required()
                ->check(CLI::IsMember({"symbol", "references", "implementations", "calls",
                                       "callers", "callees", "overloads", "layout", "constants",
                                       "constraints", "annotations", "importers", "affected"}));
            s->add_option("name", options.arg)->required();
        } else if (name == "inspect" || name == "graph") {
            s->add_option("--save", options.save);
        } else if (name == "diff") {
            s->add_option("--since", options.baseline)->required();
            s->add_flag("--semantic", options.semantic);
        } else if (name == "expand")
            s->add_option("file", options.source)->required();
        else if (name == "explain")
            s->add_option("diagnostic", options.arg)->required();
    }
    auto serve =
        app.add_subcommand("serve", "Read cached project facts through JSON-RPC on standard I/O");
    serve->add_flag("--stdio", options.once);
    serve
        ->add_option("--allow-preview", options.replays,
                     "Explicitly allow isolated preview of a trusted scenario via local RPC")
        ->expected(1)
        ->take_all();
    serve->callback([&] { options.command = "serve"; });
    auto mcp = app.add_subcommand(
        "mcp", "Expose read-only project queries to a local MCP client over stdio");
    mcp->add_flag("--stdio", options.once);
    mcp->callback([&] { options.command = "mcp"; });
    auto dap =
        app.add_subcommand("dap", "Start GDB's Debug Adapter Protocol interpreter on standard I/O");
    dap->callback([&] { options.command = "dap"; });
    auto doc = job("doc", "Generate searchable HTML, Markdown and JSON API documentation");
    doc->add_option("--out", options.out);
    doc->add_option("--save", options.save, "Keep an API snapshot in the local evidence database");
    auto api_since = doc->add_option(
        "--since", options.baseline,
        "Compare public declarations and type layouts against a snapshot or api.json");
    doc->add_flag("--deny-breaking", options.deny_breaking,
                  "Fail on removed public declarations or incompatible layouts")
        ->needs(api_since);
    doc->add_flag("--json", options.json);
    doc->add_flag("--test", options.doc_test,
                  "Compile and run examples and marked documentation snippets");
    doc->add_flag("--private", options.include_tests,
                  "Include private declarations in the API index");
    for (auto *command : app.get_subcommands({})) {
        if (!protocol(command->get_name()) && !command->get_option_no_throw("--json"))
            command->add_flag("--json", options.json, "Machine-readable output");
    }
    if (machine) {
        auto end = std::find(args.begin(), args.end(), "--");
        bool help = std::find(args.begin(), end, "--help") != end ||
                    std::find(args.begin(), end, "-h") != end;
        bool version = std::find(args.begin(), end, "--version") != end;
        if (args.size() == 2 || help || (args.size() == 3 && version)) {
            std::string selection;
            for (auto it = args.begin() + 1; it != end; ++it)
                if (!it->starts_with('-')) {
                    selection = *it;
                    break;
                }
            if (version && selection.empty())
                std::cout << cx::json_text({{"format", "cx-version/1"},
                                            {"schema", 1},
                                            {"name", "cx"},
                                            {"version", CX_VERSION},
                                            {"host", cx::host().id},
                                            {"manifest", "TOML 1.0"}});
            else
                std::cout << cx::json_text(describe_cli(app, selection));
            return 0;
        }
        if (args.at(1) == "--json")
            std::rotate(args.begin() + 1, args.begin() + 2, args.begin() + 3);
        if (protocol(args.at(1)))
            cx::fail("arguments", args.at(1) + " uses an interactive or dedicated stream protocol");
    }
    if (args.size() >= 3 && args[1] == "explain") {
        if (args[2] == "--")
            args.erase(args.begin() + 2);
        for (size_t i = 2; i < args.size(); ++i)
            if (args[i].starts_with("-W"))
                args[i].erase(0, 1);
    }
    auto sep = std::find(args.begin(), args.end(), "--");
    bool pass = sep != args.end();
    if (pass) {
        options.passthrough = {sep + 1, args.end()};
        args.erase(sep, args.end());
    }
    if (args.size() == 1) {
        std::cout << app.help();
        return 0;
    }
    std::vector<char *> av;
    for (auto &s : args)
        av.push_back(s.data());
    av.push_back(nullptr);
    try {
        app.parse(static_cast<int>(args.size()), av.data());
    } catch (const CLI::ParseError &e) {
        if (machine) {
            int code = e.get_exit_code() ? e.get_exit_code() : 2;
            std::cout << cx::json_text(
                cx::failure(args.size() > 1 ? args[1] : "cx", "arguments", e.what(), code));
            return code;
        }
        return app.exit(e);
    }
    if (machine && !options.json)
        cx::fail("arguments", "--json was not parsed as an output flag");
#ifdef _WIN32
    if (!watch_control.empty()) {
        if (watch_control.size() != 2)
            cx::fail("arguments", "--control expects PID and pause, retry or stop");
        auto result = cx::windows_watch_signal(watch_control[0], watch_control[1]);
        if (options.json)
            std::cout << cx::json_text(cx::Json{{"format", "cx-watch-control/1"},
                                                {"pid", watch_control[0]},
                                                {"operation", watch_control[1]},
                                                {"ok", result == 0}});
        return result;
    }
#endif
    if (options.target == "wasm32-wasip1")
        options.target = "wasm32-wasi";
    if (!options.wasm_exports.empty()) {
        cx::Strings names;
        for (auto &arg : options.wasm_exports) {
            size_t start = 0;
            for (;;) {
                auto next = arg.find(',', start);
                auto name = arg.substr(start, next - start);
                if (name.empty())
                    cx::fail("arguments", "empty --wasm-export symbol");
                names.push_back(name);
                if (next == std::string::npos)
                    break;
                start = next + 1;
            }
        }
        std::sort(names.begin(), names.end());
        names.erase(std::unique(names.begin(), names.end()), names.end());
        options.wasm_exports = std::move(names);
    }
    options.tolerance_explicit = tolerance->count() > 0;
    if (options.command == "fetch" && !options.source.empty())
        options.offline = options.locked = true;
    if (options.channel_preview && !options.cpp)
        options.cpp = 26;
    std::sort(options.features.begin(), options.features.end());
    if (options.workspace && !options.features.empty())
        cx::fail("feature", "select one package when setting features");
    if (pass && options.command != "run" && options.command != "debug" &&
        options.command != "profile" && options.command != "dev" &&
        !(options.command == "wasm" && options.action == "run") &&
        !(options.command == "pack" && options.smoke))
        cx::fail("arguments", "this command does not accept -- arguments");
    if ((options.command == "fuzz" || options.command == "doc" || options.command == "inspect" ||
         options.command == "lsp" ||
         ((options.command == "diff" || options.command == "audit") && options.semantic) ||
         (options.command == "query" && options.query != "importers" &&
          options.query != "affected")) &&
        options.compiler.empty())
        options.compiler = "clang";
    if (options.command == "boundary") {
        if (options.workspace)
            cx::fail("boundary", "select one package with -p");
        if (options.action.empty())
            options.action = "all";
        if (!options.out.empty() && options.action != "all")
            cx::fail("boundary", "a bundle requires all modes");
        if (!options.timeout)
            options.timeout = 15;
    }
    if (options.command == "tune") {
        if (options.workspace)
            cx::fail("tune", "select one package with -p");
        if (options.asan || options.ubsan || options.tsan)
            cx::fail("tune", "instrumented programs are ineligible for release selection");
        if (options.dry && !options.source.empty())
            cx::fail("tune", "choose --show or --approve");
        options.dev_dependencies = true;
        options.release = true;
    }
    if (options.command == "bench" || options.command == "profile" || options.command == "pack")
        options.release = true;
    if (options.command == "call" && options.workspace)
        cx::fail("call", "select a single package for an expression");
    if (options.workspace && !options.selector.empty())
        cx::fail("arguments", "choose -p or --workspace");
    if (options.all_targets &&
        (options.workspace || !options.selector.empty() || !options.target.empty()))
        cx::fail("arguments", "--all-targets uses the release matrix. Do not combine it with "
                              "--target, --workspace or -p.");
    if (options.tsan && options.asan)
        cx::fail("arguments", "ASan and TSan cannot run together");
    return cx::dispatch(options);
}
} // namespace
int main(int argc, char **argv) {
    bool machine = false;
    std::string command = "cx";
    try {
        cx::Strings args;
#ifdef _WIN32
        (void)argc;
        (void)argv;
        cx::windows_environment();
        if (!_isatty(0))
            _setmode(0, _O_BINARY);
        if (!_isatty(1))
            _setmode(1, _O_BINARY);
        if (!_isatty(2))
            _setmode(2, _O_BINARY);
        int count = 0;
        auto wide = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!wide)
            cx::fail("arguments", "cannot read Unicode arguments");
        for (int i = 0; i < count; ++i) {
            auto s = std::filesystem::path(wide[i]).u8string();
            args.emplace_back(reinterpret_cast<const char *>(s.data()), s.size());
        }
        LocalFree(wide);
        if (args.size() >= 4 && args[1] == "__trial") {
            auto id = args[2];
            if (id.size() != 24 || id.find_first_not_of("0123456789abcdef") != std::string::npos ||
                (args[3] != "build" && args[3] != "inspect" && args[3] != "test" &&
                 args[3] != "+preview"))
                cx::fail("audit", "invalid build namespace");
            cx::windows_trial = "audit-" + id;
            args.erase(args.begin() + 1, args.begin() + 3);
        }
        if (args.size() >= 2 && args[1] == "__winjob")
            return cx::windows_job(args);

#else
        args.assign(argv, argv + argc);
#endif
        auto end = std::find(args.begin() + 1, args.end(), "--");
        machine = std::find(args.begin() + 1, end, "--json") != end;
        for (auto it = args.begin() + 1; it != end; ++it)
            if (!it->starts_with('+') && !it->starts_with('-')) {
                command = *it;
                break;
            }
        if (args.size() > 2 && args[1] == "--json" && args[2].starts_with('+'))
            std::swap(args[1], args[2]);
        return cli(std::move(args), machine);
    } catch (const cx::Error &e) {
        if (machine) {
            auto event = cx::failure(command, e.code, e.what());
            if (e.evidence.is_object()) {
                event[command == "migrate" ? "migration" : "safety"] = e.evidence;
                if (!e.evidence.value("diagnostics", cx::Json::array()).empty())
                    event["diagnostics"] = e.evidence.at("diagnostics");
            }
            std::cout << cx::json_text(event);
        }
        std::cerr << "cx[" << e.code << "] " << e.what() << "\n";
    } catch (const std::exception &e) {
        if (machine)
            std::cout << cx::json_text(cx::failure(command, "error", e.what()));
        std::cerr << "cx[error] " << e.what() << "\n";
    }
    return 1;
}
