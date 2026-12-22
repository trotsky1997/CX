#include "build_state.hpp"
#include "diagnostic.hpp"
#include "sdk.hpp"
#include "output.hpp"
#include "arguments.hpp"
#include "doc_reference.hpp"
#include "interactive.hpp"
#include "programs.hpp"
#include "locked_sources.hpp"
#include "migration_install.hpp"
#include "service.hpp"
#include "review_dependencies.hpp"
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include "windows.hpp"
#include <fcntl.h>
#include <io.h>
#endif

namespace {
bool json_argument(std::string_view arg) { return arg == "--json" || arg.starts_with("--json="); }
struct JsonOutput {
    bool enabled = false;
    bool invalid = false;
};
JsonOutput json_output(const cx::Strings &args) {
    JsonOutput result;
    for (auto it = args.begin() + 1; it != args.end() && *it != "--"; ++it) {
        if (*it == "--json")
            result.enabled = true;
        else if (it->starts_with("--json=")) {
            if (!cx::cli::boolean_value(std::string_view(*it).substr(7), result.enabled))
                result.invalid = true;
        }
    }
    // An invalid output request still needs a machine-readable argument error.
    if (result.invalid)
        result.enabled = true;
    return result;
}
void command_before_json(cx::Strings &args) {
    auto first = args.begin() + 1;
    auto command = std::find_if_not(first, args.end(), json_argument);
    if (command != args.end() && *command != "--")
        std::rotate(first, command, command + 1);
}
bool protocol(const std::string &name) {
    static const std::set<std::string> manual = {"serve", "mcp", "dap", "lsp", "repl", "debug"};
    return manual.contains(name);
}

cx::Json describe_cli(const cx::cli::Catalog &app, const std::string &selection) {
    auto commands = cx::Json::array();
    for (const auto &command : app.commands) {
        if (!selection.empty() && command.name != selection)
            continue;
        auto fields = cx::Json::array();
        bool watch = command.name == "dev";
        for (const auto &field : command.fields) {
            cx::Strings names;
            if (!field.alias.empty())
                names.push_back(field.alias);
            names.push_back(field.name);
            if (field.name == "--watch")
                watch = true;
            fields.push_back({{"names", names},
                              {"positional", field.positional()},
                              {"type", field.type()},
                              {"required", field.mandatory},
                              {"description", field.description}});
        }
        commands.push_back({{"name", command.name},
                            {"description", command.description},
                            {"json", !protocol(command.name)},
                            {"jsonLines", watch},
                            {"options", std::move(fields)}});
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
    command_before_json(args);
    bool version_request = std::find(args.begin() + 1, args.end(), "--version") != args.end() &&
                           std::all_of(args.begin() + 1, args.end(), [](const auto &arg) {
                               return arg == "--version" || json_argument(arg);
                           });
    bool output_only = std::all_of(args.begin() + 1, args.end(), json_argument);
    if (!machine && version_request) {
        std::cout << "cx " << CX_VERSION << '\n';
        return 0;
    }
    // Discard inactive commands as they are declared. Full catalog construction
    // is reserved for top-level help and command discovery.
    cx::cli::Catalog app{args.size() > 1 && !args[1].starts_with('-') ? std::string_view(args[1])
                                                                      : std::string_view{}};
    auto sub = [&](const std::string &name, const std::string &description) {
        auto s = app.command(name, description);
        s->flag("-v,--verbose", cx::verbose, "Show subprocess invocations");
        if (name != "search" && name != "info" && name != "show" && name != "index" &&
            name != "new" && name != "init" && name != "worker" && name != "registry" &&
            name != "cppfront")
            s->option("--compiler", options.compiler,
                      "C++ frontend (CXC by default, GCC or Clang when selected)")
                ->choices({"cxc", "gcc", "clang"});
        return s;
    };
    auto gpu_options = [&](cx::cli::Command *s) {
        s->flag("--cuda", options.cuda, "Use the optional NVIDIA CUDA toolkit");
        s->option("--cuda-arch", options.cuda_arch, "CUDA code targets, e.g. 80,89")
            ->split(',')
            ->list();
        s->flag("--cudnn", options.cudnn, "Include cuDNN in the CUDA link");
        s->flag("--cublas", options.cublas, "Include cuBLAS in the CUDA link");
    };
    auto wasm_runtime = [&](cx::cli::Command *s) {
        s->option("--invoke", options.wasm_invoke, "Call a WebAssembly core export by name");
        s->option("--wasi-dir", options.wasi_dirs,
                  "Grant HOST::/guest directory access, including writes")
            ->repeat();
        s->option("--wasi-env", options.wasi_env, "Pass NAME=VALUE into the guest")->repeat();
        s->option("--wasm-fuel", options.wasm_fuel, "Limit guest instruction fuel")->positive();
        s->option("--wasm-memory", options.wasm_memory, "Limit guest linear memory in bytes")
            ->positive();
    };
    auto wasm = sub("wasm", "Inspect, validate, run or translate Wasm modules and WASI components");
    wasm->option("action", options.action)
        ->required()
        ->choices({"inspect", "validate", "run", "assemble", "disassemble"});
    wasm->option("file", options.arg)->required();
    wasm->option("--out", options.out, "New output file for assemble or disassemble");
    wasm->option("--target", options.target, "Check target compatibility");
    wasm->option("--timeout", options.timeout, "Guest execution time in seconds")
        ->between(1, 86400);
    wasm->flag("--sandbox", options.isolated, "Disallow preopened directories");
    wasm_runtime(wasm);
    auto cppfront = sub("cppfront", "Inspect the CX Cpp2 frontend and its support headers");
    cppfront->option("action", options.action, "Show frontend version and SHA-256")
        ->choices({"info"});
    cppfront->flag("--json", options.json);
    auto cuda = sub("cuda", "Inspect or exercise the CUDA device toolchain");
    cuda->option("action", options.action, "info or probe")->choices({"info", "probe"});
    cuda->flag("--json", options.json);
    gpu_options(cuda);
    for (std::string name : {"clean", "cache"}) {
        auto s = sub(name, name == "cache"
                               ? "Inspect, verify and exchange the local build cache"
                               : "Remove generated build products, retaining locks and evidence");
        s->flag("--json", options.json);
        s->flag("--dry-run", options.dry, "Show changes without modifying cache contents");
        if (name == "cache") {
            s->option("action", options.action)
                ->choices({"stats", "modules", "verify", "prune", "clear", "export", "import"});
            s->option("--from", options.source,
                      "Trusted cache directory, including a mounted read-only cache");
            s->option("--out", options.out, "Create a new cache directory");
            s->option("--sha256", options.expected, "Required cache.json digest for imports");
            s->flag("--repair", options.apply,
                    "Quarantine corrupt objects and discard their action records");
            s->option("--max-bytes", options.arg,
                      "Prune complete cached actions to this object budget, e.g. 512MiB");
        }
    }
    auto add = [&](const std::string &name, const std::string &description) {
        auto s = sub(name, description);
        s->option("-p,--package", options.selector, "Workspace member alias");
        s->option("--feature", options.features,
                  "Enable a declared package feature or set FLAG=false")
            ->list();
        s->option("--target", options.target, "Target preset, e.g. linux-arm64");
        s->option("--experiment", options.experiment,
                  "Apply a named workspace experiment to target packages");
        s->option("--cpp", options.cpp, "Require a C++ mode")->choices({"23", "26", "29"});
        return s;
    };
    for (auto name : {"new", "init"}) {
        auto s = sub(name, std::string(name) == "new" ? "Create a new project"
                                                      : "Initialize the current directory");
        gpu_options(s);
        auto a = s->option("name", options.arg, "Package name");
        s->option("--cpp", options.cpp, "Set the project's C++ mode")->choices({"23", "26", "29"});
        if (std::string(name) == "new")
            a->required();
        s->option("--safety", options.safety_mode,
                  "Project safety profile (new defaults to strict, init preserves legacy projects)")
            ->choices({"legacy", "strict", "verified"});
        s->flag("--strict", options.strict, "Create a project that requires CXC Strict");
        s->option("--runtime", options.runtime, "Select a CXC runtime for the new package")
            ->choices({"auto", "static", "shared", "freestanding"});
        s->flag("--cpp2", options.cpp2, "Start a CX Cpp2 project with Strict checks");
        auto lib = s->flag("--lib", options.lib, "Start with a C++ module and a test");
        s->flag("--workspace", options.workspace, "Start with an app and a library")->excludes(lib);
    }
    sub("schema", "Print the embedded JSON Schema for cx.toml");
    auto doctor = sub("doctor", "Check the manifest parser and run a C++23 toolchain probe");
    doctor->flag("--json", options.json);
    doctor->option("--target", options.target, "Check an installed cross compiler and runner");
    for (std::string name : {"search", "info", "show"}) {
        auto s = sub(name, name == "search" ? "Search the public package catalog"
                                            : "Inspect a package without running its recipe");
        auto query = s->option(name == "search" ? "query" : "package", options.arg);
        if (name != "search")
            query->required();
        s->option("--provides", options.modules, "Require a declared C++ module, repeat for more")
            ->list();
        s->option("--for-dependency", options.dependency_alias,
                  "Suggest replacement arguments for an existing project dependency");
        s->option("-r,--registry", options.registry, "Index to query (default all)");
        s->option("--target", options.target, "Select registry metadata for a target platform");
        s->flag("--offline", options.offline,
                "Query local indexes and cached registry snapshots only");
        s->option("--index-dir", options.index_dir,
                  "Read a local data/ snapshot with networking disabled");
        s->flag("--json", options.json);
        if (name == "search")
            s->option("--limit", options.limit, "Number of matches (default 15)")->between(1, 100);
    }
    auto reg = sub("registry", "Manage Git, HTTPS and standalone package registries");
    reg->option("action", options.action)
        ->required()
        ->choices({"init", "check", "add", "remove", "list", "sync", "link", "audit"});
    reg->option("name-or-dir", options.arg, "Alias, project directory or Git repository for link");
    reg->option("repository", options.git_url,
                "Git or HTTPS URL for add, or Git source URL for link");
    reg->option("--name", options.project_id, "Registry project name");
    reg->option("--owner", options.owner, "Package owner for link");
    reg->option("--index-dir", options.index_dir, "Registry directory or local catalog snapshot");
    reg->option("--target", options.target, "Select registry metadata for a target platform");
    reg->option("--ref", options.git_ref, "Tag, branch or full Git commit");
    reg->option("--path", options.git_path, "Select a repository subdirectory");
    reg->option("--scope", options.source, "Conan v2 user/channel");
    reg->option("--format", options.registry_format, "Git layout or remote registry protocol")
        ->choices({"auto",
                   "cx",
                   "cx-index",
                   "vcpkg",
                   "bcr",
                   "xmake",
                   "conan",
                   "conan-v2",
                   "homebrew",
                   "linuxbrew",
                   "conda-forge",
                   "winget",
                   "scoop",
                   "choco",
                   "chocolatey",
                   "homebrew-api",
                   "conda-forge-api",
                   "winget-api",
                   "scoop-api",
                   "choco-api"});
    reg->flag("--offline", options.offline);
    reg->flag("--dry-run", options.dry);
    auto index = sub("index", "Validate or extend a local native metadata index");
    index->option("action", options.arg)->required()->choices({"check", "add", "bind", "yank"});
    index->option("spec", options.source,
                  "For bind, REGISTRY:NAME@VERSION. For yank, NAME@VERSION");
    index->option("--to", options.with, "The exact verified CX package NAME@VERSION");
    index->option("--catalog-dir", options.label, "Use a local external catalog snapshot");
    index->option("--reason", options.expected, "Reason for withdrawing a release");
    index->flag("--dry-run", options.dry);
    index->option("--index-dir", options.index_dir, "Directory containing index.json");
    index->option("--owner", options.owner, "Package owner for a local addition");
    index->option("--project", options.project_id, "Source checkout identifier");
    index->option("-p,--package", options.selector,
                  "Only this member and its library dependencies");
    for (std::string name : {"toolchain", "target", "capabilities"}) {
        auto s = sub(name, name == "target"      ? "List available platform presets"
                           : name == "toolchain" ? "Show the active compiler, scanner and TOML"
                                                 : "Probe language and library features");
        s->flag("--json", options.json);
        if (name == "capabilities") {
            s->option("-j,--jobs", options.jobs, "Maximum concurrent capability probes")
                ->between(1, 256);
            auto pick =
                s->option(
                     "--probe", options.probes,
                     "Require a feature name or WG21 revision in addition to project requirements")
                    ->list();
            auto reuse = s->flag(
                "--cached", options.reuse_probes,
                "Reuse successful project probes after checking compiler and header inputs");
            s->flag("--list", options.list_probes,
                    "List available probes without running a compiler")
                ->excludes(pick)
                ->excludes(reuse);
            s->option("--target", options.target, "Probe an installed target");
            s->option("--experiment", options.experiment, "Select a workspace experiment");
            s->option("-p,--package", options.selector);
            s->flag("--workspace", options.workspace);
            s->option("--feature", options.features)->list();
        } else {
            if (name == "target") {
                s->option("action", options.action)->choices({"list", "add", "verify"});
                s->option("preset", options.target);
                s->option("--from", options.source, "Unpacked target pack directory");
            } else {
                s->option("action", options.action)->choices({"list", "install", "verify"});
                s->option("bundle", options.source, "Unpacked SDK path or installed id");
                s->option("--target", options.target, "Inspect an installed target toolchain");
            }
            s->option("--sha256", options.expected, "Trusted SHA-256 of toolchain.json");
        }
    }
    auto pin = sub("pin", "Pin the compiler version in a managed TOML fragment");
    pin->flag("--sdk", options.lib, "Also pin the currently active SDK manifest id");
    pin->option("--target", options.target, "Pin this target without changing other toolchains");
    pin->option("family", options.arg)->choices({"cxc", "gcc", "clang"});
    cx::InteractiveOptions interactive;
    for (std::string name : {"eval", "repl"}) {
        auto s =
            add(name, name == "eval" ? "Evaluate a C++ expression or session"
                                     : "Start a native C++ session (enter :help for commands)");
        if (name == "eval") {
            s->option("expression", options.arg);
            s->flag("--type", interactive.type, "Report the expression type without evaluating it");
        } else
            s->option("--engine", interactive.engine,
                      "Use the built-in session or external Clang REPL")
                ->choices({"native", "clang-repl"});
        s->option("--script", interactive.script, "Read session lines from FILE or - for stdin");
        s->option("--with", interactive.headers,
                  "Include a local file or <header> from the selected environment")
            ->repeat();
        s->option("--import", interactive.imports, "Import a module, e.g. std")->repeat();
        s->option("--save", options.save, "Write accepted inputs as a new ordinary C++ file");
        s->flag("--project", interactive.project, "Use this package's modules and dependencies");
        s->option("--dep", interactive.dependencies,
                  "Temporary dependency, e.g. fmt=conda-forge:fmt")
            ->repeat();
        s->option("--index-dir", options.index_dir, "Directory of local registry snapshots");
        s->flag("--offline", options.offline, "Use verified sources from disk only");
        s->flag("--locked", options.locked, "Require a matching project lock");
        s->flag("--allow-tools", options.allow_tools, "Allow trusted project build tools");
        s->flag("--sandbox", options.isolated, "Run in a read-only view without network access");
        s->option("--timeout", options.timeout, "Seconds per execution")->between(1, 86400);
        s->option("-j,--jobs", options.jobs, "Parallel compile jobs")->between(1, 64);
    }
    auto format = sub("fmt", "Format project C++ and TOML files");
    format->option("-p,--package", options.selector);
    format->flag("--check", options.format_check, "Report pending changes without rewriting files");
    format->flag("--workspace", options.workspace);
    format->option("-j,--jobs", options.jobs, "Parallel formatting workers")->between(1, 64);
    auto pub = sub("publish", "Validate a publication or append to a local native index");
    pub->option("--owner", options.owner);
    pub->option("--project", options.project_id);
    pub->option("-p,--package", options.selector);
    pub->option("--index-dir", options.index_dir);
    pub->flag("--dry-run", options.dry);
    pub->flag("--json", options.json);
    pub->flag("--locked", options.locked, "Require a matching locked plan");
    pub->flag("--require-license", options.strict, "Reject missing license metadata");
    pub->option("-j,--jobs", options.jobs)->between(1, 256);
    pub->option("--api-since", options.baseline,
                "Reject incompatible changes from an API snapshot");
    auto downstream_file =
        pub->option("--consumer", options.with, "Verify this downstream C++ program");
    pub->flag("--run-consumer", options.allow_tests, "Run the consumer offline in a sandbox")
        ->needs(downstream_file);
    auto config = add("config", "Show resolved settings, validate TOML or explain a field");
    auto check_config =
        config->flag("--check", options.format_check,
                     "Check manifests and the selected configuration without building");
    auto authored =
        config->flag("--toml", options.preview, "Print merged authored TOML without editing files")
            ->excludes(check_config);
    auto detail =
        config->option("--explain", options.query, "Trace a resolved TOML field to its definitions")
            ->excludes(authored)
            ->excludes(check_config);
    config->flag("--workspace", options.workspace, "Check all members or print the root manifest")
        ->excludes(detail);
    config->flag("--json", options.json, "Machine-readable results")->excludes(authored);
    auto plan = add("plan", "Preview package resolution, host tools and unmet requirements");
    plan->flag("--dev", options.dev_dependencies,
               "Include dependencies for tests, examples and benchmarks");
    plan->flag("--release", options.release, "Preview release inputs and compilation");
    plan->flag("--json", options.json, "Emit machine-readable plans");
    plan->flag("--all-targets", options.all_targets, "Read the release matrix");
    plan->flag("--workspace", options.workspace, "Plan all local members");
    auto tree = add("tree", "Show local dependencies");
    tree->flag("--workspace", options.workspace);
    auto why = add("why", "Explain dependencies, rebuilds and slow tasks");
    why->option("member", options.arg)->required();
    why->option("subject", options.label, "Filter rebuilds by package or source path");
    why->flag("--json", options.json);
    for (auto *s : {plan, tree, why}) {
        if (s != plan)
            s->flag("--dev", options.dev_dependencies, "Include development dependencies");
        s->flag("--offline", options.offline, "Use the local index and cached sources only");
        s->flag("--locked", options.locked, "Use previously selected dependency versions only");
    }

    auto job = [&](const std::string &name, const std::string &description) {
        auto s = add(name, description);
        gpu_options(s);
        s->option("--wasm-export", options.wasm_exports, "Export a Wasm symbol, repeat for more")
            ->repeat();
        s->flag("--wasm-exceptions", options.wasm_exceptions, "Enable C++ exceptions in WASI code");
        s->flag("--wasm-simd", options.wasm_simd, "Enable WebAssembly SIMD128");
        s->flag("--wasm-reactor", options.wasm_reactor, "Build a WASI Preview 1 reactor");
        if (name == "run" || name == "test" || name == "bench" || name == "pack")
            wasm_runtime(s);
        if (name == "lock" || name == "update" || name == "fetch" || name == "check" ||
            name == "build" || name == "run" || name == "test" || name == "graph" ||
            name == "pack" || name == "audit" || name == "ci" || name == "dev" ||
            name == "diagnostics" || name == "safety" || name == "change" || name == "compare")
            s->option("--runtime", options.runtime, "CXC runtime selection")
                ->choices({"auto", "static", "shared", "freestanding"});
        if (name != "run")
            s->flag("--workspace", options.workspace, "Select all workspace members");
        if (name == "lock" || name == "update" || name == "fetch") {
            s->flag("--dev", options.dev_dependencies, "Include development dependencies");
            s->option("--index-dir", options.index_dir,
                      "Local registry snapshot or parent of named snapshots");
        }
        s->flag("--offline", options.offline, "Use verified sources from disk only");
        s->flag("--locked", options.locked, "Require an existing matching lock entry");
        if (name != "lock") {
            s->flag("--release", options.release, "Use optimized compilation");
            s->option("--timeout", options.timeout, "Seconds per program or test")
                ->between(1, 86400);
            s->flag("--sandbox", options.isolated,
                    "Use a read-only filesystem view and unshare the network");
            bool semantic = name == "check" || name == "build" || name == "run" || name == "test" ||
                            name == "safety" || name == "ci" || name == "verify";
            s->flag("--strict", options.strict,
                    semantic ? "Require the CXC strict subset and treat warnings as errors"
                             : "Treat compiler warnings as errors");
            if (semantic || name == "lint" || name == "fix" || name == "diagnostics") {
                s->flag("--deny-warnings", options.deny_warnings,
                        "Treat warnings as errors under the current safety policy");
                const bool report = name == "safety";
                auto base = s->option(report ? "--baseline" : "--safety-baseline",
                                      options.safety_baseline, "Reviewed safety evidence");
                s->option(report ? "--baseline-sha256" : "--safety-baseline-sha256",
                          options.safety_digest, "Pin the reviewed evidence to a trusted SHA-256")
                    ->needs(base);
                s->flag("--verified", options.verified, "Check the project with no unsafe grants");
                s->flag("--portable", options.portable, "Require portable checked operations");
            }
            s->flag("--asan", options.asan, "Address sanitizer");
            s->flag("--ubsan", options.ubsan, "Check undefined behavior");
            s->flag("--tsan", options.tsan, "Thread sanitizer");
            s->option("-j,--jobs", options.jobs, "Parallel compile jobs")->between(1, 64);
            s->flag("--allow-tools", options.allow_tools,
                    "Permit declared local build tools to run");
            if (name != "audit")
                s->flag("--rebuild", options.force, "Recompile even if local products are current");
        }
        return s;
    };
    for (std::string name : {"add", "remove"}) {
        auto s = sub(name, name == "add" ? "Declare a native dependency and verify its sources"
                                         : "Detach a CX-managed dependency");
        s->option("dependency", options.arg)->required();
        if (name == "add") {
            s->option("--target", options.target, "Select a dependency for a target platform");
            s->option("--git", options.git_url, "Read this dependency from a Git project");
            s->option("--ref", options.git_ref, "Tag, branch or full Git commit");
            s->option("--path", options.git_path, "Package directory within the Git repository");
            s->flag("--direct", options.direct,
                    "Use the requested upstream even if a verified CX binding exists");
            s->option("--as", options.dependency_alias,
                      "Declare the upstream package under a local dependency name");
            s->option("--archive", options.archive,
                      "Read the release archive from disk and verify its upstream digest");
            s->option("--index-dir", options.index_dir,
                      "Local registry snapshot or parent of named snapshots");
            auto dev = s->flag("--dev", options.dev_dependencies,
                               "Add a dependency used only in tests and development");
            s->flag("--private", options.private_dependency,
                    "Use a dependency from implementation units only")
                ->excludes(dev);
        }
        s->option("-p,--package", options.selector);
        s->flag("--dry-run", options.dry);
        s->flag("--offline", options.offline,
                "Require local sources, local Git or cached snapshots");
    }
    auto lock_command = job("lock", "Resolve packages and record the local toolchain");
    bool prune_stale = false;
    auto prune = lock_command->flag("--prune-stale", prune_stale,
                                    "Remove obsolete lock selections after local manifest changes");
    lock_command->flag("--dry-run", options.dry, "Preview stale selections without writing files")
        ->needs(prune);
    lock_command->option("--plan-sha256", options.expected, "Require a reviewed prune plan")
        ->needs(prune);
    auto update = job("update", "Reconsider pinned versions within the declared constraints");
    update->option("dependency", options.arg, "Only unlock the selected registry package");
    update->flag("--dry-run", options.dry);
    auto fetch = job("fetch", "Verify and cache resolved sources and exchange offline bundles");
    cx::LockedSources sources;
    fetch->flag("--check", sources.check,
                "Check all locked package sources in this selection without writing files");
    fetch->flag("--all-locked", sources.all,
                "Recover or exchange every cx.lock selection locally without a compiler");
    auto from = fetch->option("--from", options.source,
                              "Restore packages from an offline bundle matching the project lock");
    auto archive_for = fetch
                           ->option("--archive-for", options.arg,
                                    "Exact registry coordinate supplied by --archive")
                           ->excludes(from);
    auto source_archive =
        fetch
            ->option("--archive", options.archive,
                     "Read one dependency from a local archive and verify it against its registry")
            ->needs(archive_for)
            ->excludes(from);
    archive_for->needs(source_archive);
    auto bundle_out = fetch
                          ->option("--out", options.out,
                                   "Write a self-contained dependency bundle to a new directory")
                          ->excludes(from);
    fetch
        ->flag("--with-sdk", options.with_sdk,
               "Include the active SDK and selected cross compiler in the offline bundle")
        ->needs(bundle_out);
    auto bundle_digest =
        fetch->option("--sha256", options.expected, "Expected SHA-256 of bundle.json")->needs(from);
    fetch
        ->flag("--install-sdk", options.install_sdk,
               "Install the exact tools from a trusted offline bundle")
        ->needs(from)
        ->needs(bundle_digest);
    auto pack =
        job("pack", "Archive an application or a native library and its dependency metadata");
    pack->option("--out", options.out, "Directory for the archive");
    pack->flag("--dry-run", options.dry);
    auto smoke = pack->flag("--smoke", options.smoke,
                            "Run the unpacked application with no project mounts or network");
    pack->option("--expect-stdout", options.expected_stdout, "Compare captured bytes to a file")
        ->needs(smoke);
    pack->flag("--split-debug", options.split_debug,
               "Export application debug information and a GNU debug link");
    pack->flag("--static-runtime", options.static_runtime,
               "Link the C++ and compiler runtimes statically");
    pack->option("--api-since", options.baseline,
                 "Check the exported module surface with Clang before packaging");
    pack->flag("--json", options.json);
    pack->option("--consumer", options.with,
                 "Compile and link a downstream entry after importing all public modules");
    pack->flag("--run-consumer", options.allow_tests,
               "Also execute the linked downstream program with a 30 s sandbox limit");
    auto trace =
        job("trace", "Measure compilation of one source or module with compiler-provided evidence");
    trace->option("source", options.source)->required();
    trace->option("--match", options.filter, "Filter event names or instantiation details");
    trace->option("--save", options.save, "Store a named trace");
    trace->option("--since", options.baseline, "Compare to a named trace");
    trace->option("--out", options.out,
                  "Write the full compiler trace or GCC timing log to a new file");
    trace->option("--limit", options.limit, "Maximum displayed events")->between(1, 100000);
    trace->flag("--json", options.json);
    auto remote = add("remote", "Request a locked action on a preprovisioned worker");
    remote->option("action", options.action)->required()->choices({"check", "build", "test"});
    remote->option("--via", options.source,
                   "Absolute path of an authenticated stdio transport program");
    remote->flag("--dry-run", options.dry, "Inspect the exact request without contacting a worker");
    remote->flag("--workspace", options.workspace);
    remote->flag("--release", options.release);
    remote->flag("--strict", options.strict);
    remote->flag("--allow-tools", options.allow_tools);
    remote->option("--timeout", options.timeout, "Transport deadline in seconds")
        ->between(1, 86400);
    remote->option("--out", options.out, "Save verified build outputs to a new directory");
    auto worker =
        sub("worker", "Serve one locked, isolated, JSON build request from standard input");
    worker->flag("--allow-build", options.allow_build,
                 "Allow compilation from this worker's checkout");
    worker->flag("--allow-tests", options.allow_tests, "Also allow isolated tests");
    worker->flag("--allow-tools", options.allow_tools, "Also allow declared build tools");
    worker->flag("--allow-artifacts", options.ci_artifacts,
                 "Allow returning up to 8 MiB of application artifacts");
    worker->option("-j,--jobs", options.jobs, "Worker compile budget")->between(1, 64);
    worker->option("--timeout", options.timeout, "Worker deadline in seconds")->between(1, 86400);
    auto audit = job("audit", "Compare incremental and independent clean builds");
    audit->flag("--tests", options.include_tests, "Execute and compare isolated test results");
    audit->flag("--semantic", options.semantic,
                "Compare compiler-selected declarations, calls and layouts with Clang");
    audit->option("--out", options.out,
                  "Save both normalized snapshots and a report in a new directory");
    audit->flag(
        "--repair", options.apply,
        "On disagreement rebuild local products and recheck against the independent result");
    auto build = job("build", "Build the selected package or workspace");
    build->option("--save", options.save, "Name this build for a later cx diff");
    build->flag("--all-targets", options.all_targets);
    build->flag("--timings", options.timings);
    build->flag("--json", options.json);
    auto check = job("check", "Compile and validate modules without linking applications");
    check->option("file", options.arg, "Standalone C++ source, .cpp2 or .h2");
    check->flag("--watch", options.watch);
    for (std::string name : {"lint", "fix"}) {
        auto s = job(name, name == "lint" ? "Analyze the project with clang-tidy"
                                          : "Preview safe clang-tidy replacements");
        s->flag("--json", options.json);
        s->option("--checks", options.label, "clang-tidy checks expression");
        if (name == "fix") {
            s->flag("--safe", options.safe_fixes,
                    "Limit fixes to reviewed rules and recheck with CXC");
            auto apply = s->flag("--apply", options.apply, "Apply replacements and rebuild");
            s->flag("--preview", options.preview, "Print the patch without writing files (default)")
                ->excludes(apply);
        }
    }
    auto safety = job("safety", "Explain, collect or enforce compiler safety evidence");
    safety->option("action", options.action, "audit, report or explain")
        ->choices({"audit", "report", "explain"});
    safety->option("code", options.arg, "Stable CXC diagnostic id");
    safety->flag("--json", options.json);
    job("diagnostics", "Collect structured compiler diagnostics")->flag("--json", options.json);
    job("verify", "Check formatting, reject warnings, lint and run instrumented tests")
        ->flag("--json", options.json);
    auto ci = job("ci", "Build the locked project and collect comparable, redacted evidence");
    ci->option("--out", options.out, "Write a new evidence directory");
    auto previous_ci =
        ci->option("--since", options.baseline, "Compare to the previous evidence directory");
    ci->option("--report-sha256", options.expected, "Trusted SHA-256 of the baseline report.json")
        ->needs(previous_ci);
    auto frozen_ci =
        ci->option("--frozen", options.arg,
                   "Replay this named change baseline with its original tests and inputs");
    ci->option("--frozen-id", options.tag, "Trusted identifier printed by cx change save")
        ->needs(frozen_ci);
    ci->option("--scenario", options.replays, "Also require a pinned scenario")->list();
    ci->flag("--feedback", options.ci_feedback,
             "Time one pinned scenario before and after the full checks");
    ci->option("--feedback-summary", options.feedback_summary,
               "Summarize an independent failure handoff list without running code");
    ci->flag("--lint", options.ci_lint, "Require clang-tidy in addition to compiler checks");
    ci->flag("--artifacts", options.ci_artifacts,
             "Include executable and library products in the evidence directory");
    auto build_only = ci->flag("--build-only", options.no_run, "Do not launch tests or scenarios");
    ci->flag("--record-baseline", options.record_baseline,
             "Measure a first relative budget baseline without claiming a comparison")
        ->excludes(previous_ci)
        ->excludes(build_only);
    ci->flag("--json", options.json);
    auto test = job("test", "Build and run C++ and Cpp2 tests and declared scenario runners");
    bool list_tests = false;
    test->flag("--list", list_tests,
               "Show selected cases and import evidence without running tests");
    test->option("-m,--module", options.modules, "Match direct or transitive module imports")
        ->repeat();
    test->option("--case", options.label, "Match the exact package/test[/case] identifier");
    test->flag("--watch", options.watch);
    test->flag("--affected", options.affected);
    test->option("--filter", options.filter, "Only matching case paths");
    test->option("--tag", options.tag, "Run cases carrying a declared scenario tag");
    test->option("--save", options.save,
                 "Save named evidence, recording relative peaks when --since is omitted");
    auto compare_tests = test->option(
        "--since", options.baseline,
        "Require the same test inputs, criteria and measurement profile and check peak increases");
    test->flag("--observe", options.record_baseline,
               "Measure relative peaks for an external comparison without claiming a pass")
        ->excludes(compare_tests);
    test->flag("--json", options.json);
    auto compare = job("compare", "Replay cases and compare to named test evidence");
    compare->option("baseline", options.baseline)->required();
    compare->flag("--json", options.json);
    compare->option("--filter", options.filter);
    compare
        ->option("--candidate", options.candidates,
                 "Compare one or more source trees against a frozen change baseline")
        ->list();
    compare->option("--overlay", options.overlay, "Unsaved edits as a path → contents JSON object");
    compare->flag("--semantic", options.semantic);
    compare->option("--out", options.out, "Optional local HTML comparison report");
    auto change =
        job("change", "Freeze trusted inputs or compare proposed edits in isolated snapshots");
    change->option("action", options.action)
        ->required()
        ->choices({"save", "compare", "show", "apply"});
    change->option("baseline", options.baseline)->required();
    change->option("--require-id", options.expected,
                   "Require this exact frozen identifier before executing code");
    change->option("--candidate", options.candidates, "Source checkout(s)")->list();
    cx::DependencySelection alternatives;
    auto dependency = change
                          ->option("--dependency", alternatives.requests,
                                   "Freeze or select ALIAS=REGISTRY:NAME@VERSION or ALIAS=git@REF")
                          ->list();
    change
        ->flag("--all-dependencies", alternatives.all,
               "Compare every dependency alternative authorized at save time")
        ->excludes(dependency);
    change->option("--index-dir", options.index_dir,
                   "Registry snapshot for resolving dependency alternatives at save time");
    change->option("--overlay", options.overlay, "Unsaved edits JSON file");
    change->option("--out", options.out);
    change->option("--filter", options.filter);
    auto required_call = change
                             ->option("--scenario", options.replays,
                                      "On save, also freeze this pinned call with its criterion")
                             ->list();
    change
        ->flag("--scenarios-only", options.no_run,
               "On save, require only the named calls and omit the test suite")
        ->needs(required_call);
    change->flag("--semantic", options.semantic);
    change->flag("--json", options.json);
    auto run = job("run", "Build and run an app or a standalone file [-- arguments...]");
    run->option("file", options.arg, "Standalone C++ source or .cpp2");
    run->flag("--watch", options.watch);
    bool list_programs = false;
    run->flag("--list", list_programs, "List named programs and examples without compiling");
    auto dev = job("dev", "Watch edits and rerun checks, tests or the program");
    for (auto *command : {run, build, check, dev}) {
        auto program = command->option("--bin", options.entry, "Select a package program by name");
        command
            ->option("--example", options.entry,
                     "Select an example and its development dependencies")
            ->excludes(program);
    }
    dev->option("mode", options.arg)->choices({"run", "test", "check", "all"});
    dev->option("--session", options.session,
                "Restore application-owned state across successful starts");
    dev->option("--scenario", options.replays, "Replay a saved scenario before each iteration")
        ->list();
#ifdef _WIN32
    cx::Strings watch_control;
    dev->option("--control", watch_control, "Watch PID and pause, retry or stop")->times(2);
    dev->flag("--pause-on-error", options.pause_on_error, "Pause until a watch control message");
#else
    dev->flag("--pause-on-error", options.pause_on_error,
              "Wait for SIGUSR1 or SIGUSR2 after a failure");
#endif
    dev->flag("--once", options.once, "Do one iteration without watching");
    job("debug", "Open the selected application in GDB");
    job("profile", "Run an instrumented application and report gprof samples");
    auto boundary = job(
        "boundary", "Generate and compare a C ABI, in-process plugin and isolated process adapter");
    boundary->option("interface", options.label, "Name in [boundary]")->required();
    boundary->option("--mode", options.action, "builtin, plugin, process or all")
        ->choices({"builtin", "plugin", "process", "all"});
    boundary->option("--out", options.out, "Export all validated adapters to a new directory");
    boundary->option("--since", options.baseline,
                     "Require the same public contract as a previous bundle");
    boundary->flag("--json", options.json);
    auto tune = job(
        "tune", "Measure approved cases for several backends and pin a reviewed dispatch policy");
    tune->option("driver", options.label, "Driver under benches/ declared in [tuning]")->required();
    tune->option("--repeat", options.repeat, "Samples per backend and bucket (default 21)")
        ->between(3, 4096);
    tune->option("--warmup", options.warmup)->between(0, 256);
    tune->option("--approve", options.source, "Install a reviewed measurement by its SHA-256");
    tune->flag("--show", options.dry, "Verify and display the active policy");
    tune->flag("--json", options.json);
    auto bench = job("bench", "Time independent programs under benches/");
    bench->option("--repeat", options.repeat)->between(1, 10000);
    bench->option("--filter", options.filter);
    bench->option("--warmup", options.warmup, "Discard this many warm-up runs")->between(0, 1000);
    bench->option("--save", options.save, "Name a benchmark baseline");
    bench->option("--since", options.baseline,
                  "Compare median, p95 and variation with recorded measurements");
    bench->flag("--json", options.json);
    auto fuzz = job("fuzz", "Exercise fuzz/*.cpp with Clang libFuzzer");
    fuzz->option("--runs", options.repeat)->between(1, 10000000);
    fuzz->option("--filter", options.filter);
    fuzz->option("--seed", options.seed)->positive();
    job("coverage", "Run instrumented tests and report gcov line counts")
        ->flag("--json", options.json);
    auto migrate = app.command(
        "migrate",
        "Migrate CMake, Ninja or xmake.lua, verify a candidate or compare staged install files");
    migrate->option("kind", options.arg)
        ->required()
        ->choices({"cmake", "ninja", "xmake", "verify", "diff", "apply", "rollback", "finalize",
                   "refresh", "install-check"});
    migrate->option("root", options.source,
                    "Original source directory, entry file or exported candidate");
    cx::migration::InstallInputs install;
    migrate->option("--reference-prefix", install.reference_prefix,
                    "Original staged directory for read-only install-check");
    migrate->option("--candidate-prefix", install.candidate_prefix,
                    "Candidate staged directory for read-only install-check");
    migrate->option("--reference-manifest", install.reference_manifest,
                    "Optional original install_manifest.txt or relative file list");
    migrate->option("--candidate-manifest", install.candidate_manifest,
                    "Optional candidate install_manifest.txt or relative file list");
    migrate->option("--file", options.migration_entry,
                    "Entry file relative to the source or Ninja build directory");
    migrate
        ->option("-D,--define", options.migration_defines,
                 "Set a frontend variable NAME=VALUE. Repeat as needed")
        ->list();
    migrate
        ->option("--from-build", options.from_builds,
                 "CMake File API build tree or the directory containing a separate Ninja graph")
        ->list();
    migrate
        ->option("--reference-commands", options.input_files,
                 "Verify against an existing compile_commands.json file. Repeat CONFIG=FILE for "
                 "separate profiles. Commands in these records are never run")
        ->list();
    migrate
        ->option("--target", options.migration_targets,
                 "Targets with dependencies. Repeat or separate by comma")
        ->split(',')
        ->list();
    migrate
        ->option("--preset", options.candidates,
                 "Read a shared CMake configure preset statically. Repeat for Debug and Release")
        ->list();
    migrate->option("--config", options.profile, "Filter build configuration");
    migrate->option("--rules", options.rules_file, "TOML selection and package naming rules");
    migrate->option("--out", options.out,
                    "Export into a new directory, outside the original project");
    migrate->option("--plan", options.baseline, "Expected candidate digest before applying");
    migrate->option("--version-of-project", options.with, "Explicit migration package version");
    migrate->flag("--allow-build", options.allow_build,
                  "Allow building the CX candidate for verification");
    migrate->flag("--allow-tests", options.allow_tests, "Allow executing candidate tests");
    migrate->flag("--check", options.format_check, "Check without deleting old files");
    migrate->option("-j,--jobs", options.jobs)->between(1, 64);
    migrate->flag("--json", options.json);
    auto call =
        job("call", "Evaluate an expression against actual package modules without an app entry");
    call->option("expression", options.arg)->required();
    call->option("--import", options.modules,
                 "Import specific modules (default all public modules)")
        ->list();
    call->option("--expect", options.expected, "Separate acceptance condition, in JSON");
    call->option("--save", options.save, "Remember the expression as a local scenario");
    call->flag("--json", options.json);
    call->option("--evaluation", options.evaluation,
                 "Evaluate at runtime, at compile time, or compare both")
        ->choices({"runtime", "constexpr", "both"});
    call->option("--tolerance", options.tolerance, "Absolute tolerance for numeric results")
        ->nonnegative();
    auto scenario =
        job("scenario", "Pin and replay a call, inspect history or exchange a portable sample");
    scenario->option("action", options.action)
        ->required()
        ->choices({"pin", "replay", "list", "show", "export", "import", "history", "derive",
                   "forget", "compare", "steps", "preview", "verify"});
    scenario->option("name", options.label, "Scenario name or path to import");
    scenario->option("expression", options.arg, "Expression for pin");
    scenario->option("--expect", options.expected,
                     "Expected JSON value. Kept independent of observations");
    scenario->option("--import", options.modules, "Module to import")->list();
    scenario->option("--out", options.out);
    scenario
        ->option("--at", options.repeat,
                 "Choose one recorded step or exported observation (1-based)")
        ->between(1, 4096);
    scenario->option("--evaluation", options.evaluation)->choices({"runtime", "constexpr", "both"});
    auto tolerance = scenario->option("--tolerance", options.tolerance)->nonnegative();
    for (auto *s : {call, scenario})
        s->option("--input", options.input_files, "Pin a package-relative data file by digest")
            ->list();
    scenario->flag("--evidence", options.evidence,
                   "Export one selected public observation with the contract");
    scenario
        ->option("--attach", options.attach_files,
                 "Explicitly include one pinned sample file in the exchange")
        ->list();
    scenario->option("--sha256", options.trusted_digest,
                     "Verify the exact bytes received for import");
    scenario->option("--overlay", options.overlay,
                     "Preview a map of edited C++ files as JSON (or - for stdin)");
    scenario->flag("--full", options.full,
                   "Also build the complete workspace in the trial directory");
    scenario->flag("--reproduce", options.reproduce,
                   "Verify that the imported failure recurs, separately from the assertion");
    scenario->option("--from", options.derive_from, "Prior scenario for derive");
    scenario->option("--reason", options.reason, "Record the reason for a changed contract");
    scenario->flag("--history-only", options.history_only, "Forget only recorded observations");
    scenario->flag("--json", options.json);
    scenario->flag("--watch", options.watch, "Replay after edits");
    auto structural =
        add("ast", "Search C++ structure with ast-grep. Rewrites are previewed by default");
    structural->option("pattern", options.arg)->required();
    structural->option("path", options.source, "Directory or file to inspect");
    structural->option("-r,--rewrite", options.label, "Replacement with ast-grep metavariables");
    structural->option("--symbol", options.query,
                       "Only calls resolved to this qualified name or Clang USR");
    structural->flag("--apply", options.apply, "Apply, then build and run package tests");
    structural->flag("--allow-tools", options.allow_tools);
    structural->flag("--workspace", options.workspace);
    structural->flag("--json", options.json);
    auto metadata = add("metadata", "Describe configured workspace packages and platforms");
    metadata->flag("--json", options.json);
    metadata->flag("--workspace", options.workspace);
    cx::CachedQuery cached_query;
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
            s->flag("--json", options.json);
        if (name == "query") {
            s->option("kind", options.query)
                ->required()
                ->choices({"symbol", "references", "implementations", "calls", "callers", "callees",
                           "overloads", "resolutions", "layout", "constants", "constraints",
                           "annotations", "importers", "affected"});
            s->option("name", options.arg)->required();
            s->option("--save", options.save, "Save CXC resolutions for all names");
            s->option("--since", options.baseline, "Compare CXC resolutions to a named snapshot");
            auto cached = s->flag("--cached", cached_query.enabled,
                                  "Read the last graph or index without running a compiler");
            s->flag("--require-match", cached_query.require_match,
                    "Fail if the recorded project inputs cannot be confirmed")
                ->needs(cached);
            s->option("--overlay", options.overlay,
                      "Check unsaved C++ files from JSON or stdin (-)")
                ->needs(cached);
            s->option("--limit", cached_query.limit, "Maximum number of cached rows")
                ->between(1, 1000)
                ->needs(cached);
        } else if (name == "inspect" || name == "graph") {
            s->option("--save", options.save);
        } else if (name == "diff") {
            s->option("--since", options.baseline)->required();
            s->flag("--semantic", options.semantic);
        } else if (name == "expand")
            s->option("file", options.source)->required();
        else if (name == "explain")
            s->option("diagnostic", options.arg)->required();
    }
    auto serve = app.command("serve", "Read cached project facts through JSON-RPC on standard I/O");
    serve->flag("--stdio", options.once);
    serve
        ->option("--allow-preview", options.replays,
                 "Explicitly allow isolated preview of a trusted scenario via local RPC")
        ->list();
    auto mcp =
        app.command("mcp", "Expose read-only project queries to a local MCP client over stdio");
    mcp->flag("--stdio", options.once);
    app.command("dap", "Start GDB's Debug Adapter Protocol interpreter on standard I/O");
    cx::reference::Request reference;
    auto doc =
        job("doc", "Generate API documentation or look up a symbol with doc reference SYMBOL");
    auto reference_mode =
        doc->option("action", options.action, "Look up a symbol without a compiler")
            ->choices({"reference"});
    doc->option("symbol", reference.symbol, "A qualified name or a name with parameter types");
    auto scope = doc->option("path", reference.input, "Optional source file or directory");
    auto reference_path =
        doc->option("--path", reference.input, "Limit reference lookup to a directory or file")
            ->needs(reference_mode)
            ->excludes(scope);
    doc->option("--file", reference.input, "Read a standalone file")
        ->needs(reference_mode)
        ->excludes(scope)
        ->excludes(reference_path);
    doc->option("--api", reference.api, "Read api.json from cx doc or its output directory")
        ->needs(reference_mode);
    doc->option("--source", reference.source, "Restrict the kinds of references to search")
        ->choices(
            {"auto", "all", "local", "api", "declaration", "comment", "markdown", "cppreference"})
        ->needs(reference_mode);
    doc->option("--cppreference", reference.book,
                "Local HTML book, Doxygen tag file or book archive")
        ->needs(reference_mode);
    doc->flag("--refresh", reference.refresh,
              "Rescan sources and refresh the public standard library book for standard queries")
        ->needs(reference_mode);
    doc->option("--limit", reference.limit, "Maximum number of reference matches")
        ->between(1, 200)
        ->needs(reference_mode);
    doc->option("--out", options.out);
    doc->option("--save", options.save, "Keep an API snapshot in the local evidence database");
    auto api_since =
        doc->option("--since", options.baseline,
                    "Compare public declarations and type layouts against a snapshot or api.json");
    doc->flag("--deny-breaking", options.deny_breaking,
              "Fail on removed public declarations or incompatible layouts")
        ->needs(api_since);
    doc->flag("--json", options.json);
    doc->flag("--test", options.doc_test,
              "Compile and run examples and marked documentation snippets");
    doc->flag("--private", options.include_tests, "Include private declarations in the API index");
    for (auto &command : app.commands) {
        if (!protocol(command.name) && !command.find("--json"))
            command.flag("--json", options.json, "Machine-readable output");
    }
    if (machine) {
        auto end = std::find(args.begin(), args.end(), "--");
        bool help = std::find(args.begin(), end, "--help") != end ||
                    std::find(args.begin(), end, "-h") != end;
        bool version = std::find(args.begin(), end, "--version") != end;
        if (output_only || help || version_request) {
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
    if (args.size() == 1 || output_only || args[1] == "-h" || args[1] == "--help") {
        std::cout << app.usage();
        return 0;
    }
    try {
        auto &selected = app.selected(args[1]);
        options.command = selected.name == "show" ? "info" : selected.name;
        if (!selected.parse(args)) {
            if (machine)
                std::cout << cx::json_text(describe_cli(app, selected.name));
            else
                std::cout << selected.usage();
            return 0;
        }
    } catch (const cx::cli::Invalid &e) {
        if (machine)
            std::cout << cx::json_text(cx::failure(args[1], "arguments", e.message, e.status));
        else
            std::cerr << e.message << "\nRun with --help for more information.\n";
        return e.status;
    }
    if (machine && !options.json)
        cx::fail("arguments", "--json was not parsed as an output flag");
    if (options.command == "doc" && options.action == "reference") {
        if (pass || options.doc_test || options.deny_breaking || !options.save.empty() ||
            !options.out.empty() || !options.baseline.empty())
            cx::fail("arguments",
                     "reference lookup cannot generate, test or compare documentation");
        return cx::reference::lookup(reference, options);
    }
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
    if (!options.target.empty())
        options.target = cx::machine(options.target).id;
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
    options.tolerance_explicit = tolerance->given();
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
    if (options.command == "query" && (!options.save.empty() || !options.baseline.empty()) &&
        (options.query != "resolutions" || cached_query.enabled))
        cx::fail("arguments", "--save and --since require a live query resolutions command");
    if (options.command == "query" && options.query == "resolutions" && !cached_query.enabled &&
        options.compiler.empty())
        options.compiler = "cxc";
    if (options.command == "query" && cached_query.enabled)
        return cx::cached_query(options, cached_query);
    if ((options.command == "fuzz" || options.command == "doc" || options.command == "inspect" ||
         options.command == "lsp" ||
         ((options.command == "diff" || options.command == "audit") && options.semantic) ||
         (options.command == "query" && options.query != "importers" &&
          options.query != "affected" && options.query != "resolutions")) &&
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
    if (options.command == "run" || options.command == "check" || options.command == "build" ||
        options.command == "dev") {
        auto &active = app.selected(options.command);
        if (active.find("--example")->given())
            options.examples = options.dev_dependencies = true;
        if (options.examples || active.find("--bin")->given()) {
            if (options.entry.empty() || options.workspace || options.all_targets ||
                (options.command == "dev" ? options.arg == "test" : !options.arg.empty()))
                cx::fail("arguments", "choose one named program or example in a single package");
        }
        if (list_programs) {
            if (!options.entry.empty() || !options.arg.empty() || pass || options.watch)
                cx::fail("arguments",
                         "use --list without a file, selected entry, --watch or program arguments");
            return cx::list_programs(options);
        }
    }
    if (options.command == "test") {
        if (list_tests) {
            if (options.watch || options.affected || !options.save.empty() ||
                !options.baseline.empty() || options.record_baseline)
                cx::fail("arguments",
                         "--list is an inventory and cannot watch, replay or save a run");
            options.action = "list";
        }
        std::sort(options.modules.begin(), options.modules.end());
        options.modules.erase(std::unique(options.modules.begin(), options.modules.end()),
                              options.modules.end());
        if (std::find(options.modules.begin(), options.modules.end(), "") != options.modules.end())
            cx::fail("arguments", "--module requires a module name");
        if (app.selected("test").find("--case")->given() && options.label.empty())
            cx::fail("arguments", "--case requires a case identifier");
    }
    if (options.command == "migrate") {
        auto &active = app.selected("migrate");
        for (auto flag : {"--reference-prefix", "--candidate-prefix", "--reference-manifest",
                          "--candidate-manifest"}) {
            if (active.find(flag)->given() && options.arg != "install-check")
                cx::fail("arguments", "use installation options with migrate install-check");
        }
        if (options.arg == "install-check") {
            if ((active.find("--reference-manifest")->given() &&
                 install.reference_manifest.empty()) ||
                (active.find("--candidate-manifest")->given() &&
                 install.candidate_manifest.empty()))
                cx::fail("arguments", "a supplied installation manifest needs a file name");
            return cx::migration::install_check(options, install);
        }
    }
    if (options.command == "change" && (alternatives.selected() || !options.index_dir.empty()))
        return cx::review_command(options, alternatives);
    if (options.command == "lock" && prune_stale)
        return cx::prune_locked_sources(options);
    if (options.command == "fetch" && (sources.check || sources.all))
        return cx::locked_sources(options, sources);
    if (options.command == "eval" || options.command == "repl")
        return cx::interactive(options, interactive);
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
        auto output = json_output(args);
        machine = output.enabled;
        auto end = std::find(args.begin() + 1, args.end(), "--");
        for (auto it = args.begin() + 1; it != end; ++it)
            if (!it->starts_with('+') && !it->starts_with('-')) {
                command = *it;
                break;
            }
        if (output.invalid)
            throw cx::cli::Invalid{104, "--json expects true or false"};
        command_before_json(args);
        return cli(std::move(args), machine);
    } catch (const cx::cli::Invalid &e) {
        if (machine)
            std::cout << cx::json_text(cx::failure(command, "arguments", e.message, e.status));
        else
            std::cerr << e.message << "\nRun with --help for more information.\n";
        return e.status;
    } catch (const cx::internal::Failure &e) {
        auto records = e.diagnostics;
        if (records.empty() &&
            (e.code == "compiler" || e.code == "cppfront" || e.code == "precompile")) {
            try {
                records = cx::diagnostic_rows(e.code, e.what());
            } catch (const std::exception &) {
                records = nullptr;
            }
        }
        bool rich = cx::user_diagnostic(e.code, records);
        if (machine) {
            auto event = cx::failure(
                command, e.code, rich && !cx::verbose ? cx::diagnostic_summary(records) : e.what());
            if (records.is_array() && !records.empty()) {
                event["diagnosticSchema"] = "cx.diagnostics.v1";
                event["diagnostics"] = records;
            }
            if (e.evidence.is_object()) {
                event[command == "migrate"                              ? "migration"
                      : e.code == "entry" || e.code == "test-selection" ? "selection"
                                                                        : "safety"] = e.evidence;
                if (!e.evidence.value("diagnostics", cx::Json::array()).empty())
                    event["diagnostics"] = e.evidence.at("diagnostics");
            }
            std::cout << cx::json_text(event);
        }
        if (rich && !cx::verbose) {
            if (!machine)
                cx::print_diagnostics(records);
        } else
            std::cerr << "cx[" << e.code << "] " << e.what() << "\n";
    } catch (const std::exception &e) {
        if (machine)
            std::cout << cx::json_text(cx::failure(command, "error", e.what()));
        std::cerr << "cx[error] " << e.what() << "\n";
    }
    return 1;
}
