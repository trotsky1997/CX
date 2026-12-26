#pragma once
#include <cx/json_profile.hpp>
#include "filesystem.hpp"
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace cx {
#ifdef _WIN32
inline constexpr char path_separator = ';';
#else
inline constexpr char path_separator = ':';
#endif
using Path = fs::path;
using Json = nlohmann::json;
using Strings = std::vector<std::string>;
using std::cerr;
using std::cout;
using std::string;

namespace internal {
struct Failure : std::runtime_error {
    string code;
    Json evidence, diagnostics;
    Failure(string id, const string &msg) : std::runtime_error(msg), code(std::move(id)) {}
};
struct ProcessResult {
    int status;
    string out, err;
};
} // namespace internal
[[noreturn]] inline void fail(const string &id, const string &message) {
    throw internal::Failure(id, message);
}
string u8(const Path &);
Path path(const string &);
string trim(string);
string join(const Strings &, const string &);
string env(const char *);
string read(const Path &);
void write(const Path &, const string &);
string hash(const string &);
string file_hash(const Path &);
string nonce();
Path this_exe();
Path binary(const Path &);
Path tool(const string &);
#ifdef _WIN32
std::wstring win_command_line(const Path &, const Strings &);
void windows_environment();
#endif
bool inside(const Path &parent, const Path &candidate);
Path local(const Path &base, const string &relative, const string &field);
struct Temp {
    Path dir;
    Temp();
    ~Temp();
    Temp(const Temp &) = delete;
};
struct Lock {
    explicit Lock(const Path &path);
    ~Lock();
    Lock(const Lock &) = delete;
    intptr_t handle = -1;
};
extern bool verbose;
internal::ProcessResult run_process(const Path &program, const Strings &args, const Path &dir,
                                    bool capture = true);
string invoke(const Path &program, const Strings &args, const Path &dir, const string &action,
              string *diagnostics = nullptr);

struct SafetySession;
struct InteractiveBuild;
struct NativeApiService;
class Cpp2IndexReplay;
class SemanticInputs;
struct Options {
    // Set by dispatch after validated explicit project manifest selection.
    bool explicit_project_manifest = false;
    string pattern_operation = "explain", pattern_input, pattern_directory;
    string pattern_selector, pattern_path, catalog_export_format;
    string msvc_operation = "plan", msvc_input, msvc_directory;
    string ipc_operation = "capabilities";
    bool require_native_api = false;
    string api_operation = "serve", api_directory;
    Strings api_arguments, api_environment;
    // Owning launch context issued by the explicit API command, never by CLI input.
    std::shared_ptr<const NativeApiService> api_service;
    Json project_logging;
    string protocol_operation = "serve", protocol_kind = "lsp", protocol_facts,
        protocol_directory, protocol_input, protocol_method = "cx/capabilities",
        protocol_backend = "cxdap", protocol_adapter, protocol_transport = "stdio", protocol_endpoint;
    std::size_t protocol_read_only_connections=0;
    string debug_backend = "cxdbg";
    string debug_symbol, debug_symbol_prefix, debug_type_index, debug_die_offset;
    string debug_program, debug_symbols, debug_source, debug_offset, debug_directory;
    string debug_dwarf_ranges, debug_dwarf_table;
    std::uint64_t debug_dwarf_index=0;
    std::uint64_t debug_range_base = 0;
    std::uint32_t debug_line = 0, debug_column = 0;
    string capnp_operation = "parse", capnp_input, capnp_namespace = "cx_generated", capnp_import_root;
    string capnp_against, capnp_module_mode;
    string capnp_generic_name, capnp_specialized_name;
    string capnp_data, capnp_type;
    Strings capnp_type_arguments;
    string tensor_operation = "capabilities", tensor_input, tensor_backend = "cpu";
    Strings tensor_shards;
    string cps_operation = "inspect", cps_input, cps_name, cps_version, cps_configuration,
        cps_backend = "cxc", cps_language = "cpp", cps_platform, cps_artifacts, cps_installation;
    Strings cps_components, cps_paths, cps_prefixes, cps_files;
    bool cps_exact = false;
    string cps_runtime_destination, cps_cmake_target, cps_cmake_prefix;
    string cps_cmake_prefix_from_include = ".";
    bool capnp_packed = false;
    string execution_mode = "compile";
    bool execution_mode_explicit = false;
    string interpreter_entry, interpreter_cwd, interpreter_argv0;
    bool interpreter_argv = false;
    std::uint64_t interpreter_steps = 1000000, interpreter_depth = 128,
        interpreter_memory = 16777216, interpreter_objects = 65536, interpreter_output = 1048576;
    std::set<string> interpreter_overrides;
    string lsp_provider = "cxlsp";
    string tsp_provider = "cxtsp";
    string analyzer_operation = "analyze", analyzer_directory, analyzer_input, analyzer_documents, analyzer_query;
    Strings analyzer_facts, analyzer_sources;
    bool analyzer_project = false, analyzer_refresh = false, analyzer_collect_semantic = false;
    Json project_analyzer = Json::object();
    Json analyzer_project_context = Json::object();
    string lint_backend = "cxlint", lint_typed_facts, lint_source_version;
    Strings lint_files;
    bool lint_source_only = false, lint_list_checks = false, lint_format_after_fix = false;
    bool compile_facts = false;
    bool typed_facts = false, diagnostic_facts = false;
    string format_backend = "cxfmt", format_config;
    Strings format_files;
    bool format_write = false, format_generated = false;
    int format_start = -1, format_end = -1;
    Strings catalog_inputs;
    string catalog_operation = "search", catalog_store, catalog_provider, catalog_registry,
        catalog_name, catalog_version, catalog_id, catalog_role,
        catalog_request, catalog_database, catalog_state, catalog_snapshot, catalog_scope;
    int catalog_limit = 25;
    bool catalog_include_package = false;
    std::shared_ptr<InteractiveBuild> interaction;
    std::shared_ptr<SafetySession> verifier;
    bool cpp2 = false;
    bool cuda = false, cudnn = false, cublas = false;
    Strings cuda_arch;
    Strings wasm_exports, wasi_dirs, wasi_env;
    string wasm_invoke;
    bool wasm_exceptions = false, wasm_simd = false, wasm_reactor = false;
    std::uint64_t wasm_fuel = 0, wasm_memory = 0;
    bool portable = false, verified = false, safe_fixes = false, deny_warnings = false;
    std::shared_ptr<const Json> checked_examples;
    // Issued only by a successful CXC action in this process, never by CLI input.
    std::shared_ptr<const Cpp2IndexReplay> cpp2_index_replay;
    // Freshness observations from this build, independent of CXC authorization.
    std::shared_ptr<const SemanticInputs> semantic_inputs;
    string safety_mode, safety_baseline, safety_digest;
    string command, arg, selector, target, experiment;
    Path target_root, coverage_tool;
    string registry = "all", index_dir, owner, project_id, dependency_alias, archive;
    Path registry_base;
    string git_url, git_ref, git_path, registry_format;
    std::map<string, string> git_pins;
    bool direct = false;
    int limit = 15, jobs = 0, repeat = 0, timeout = 0;
    bool offline = false, dry = false, preview = false, watch = false, affected = false,
         format_check = false;
    bool asan = false, ubsan = false, tsan = false, semantic = false, examples = false,
         doc_test = false;
    bool apply = false, diff = false, isolated = false, channel_preview = false, no_run = false;
    bool once = false, include_tests = false, strict = false;
    int seed = 1;
    string test_seed;
    std::uint64_t test_max_invocations = 0;
    string compiler, runtime, compile_device, profile, filter, out, baseline, save, query, with, entry, source,
        label, sanitizer;
    Strings passthrough, from_builds, migration_targets, modules, candidates;
    string expected, action, overlay;
    string rules_file, session, migration_entry;
    Strings migration_defines;
    Json migration_rules = Json::object();
    Json replay_spec;
    Strings replays, input_files, attach_files;
    bool evidence = false, full = false, reproduce = false, tolerance_explicit = false;
    string trusted_digest;
    Json input_hashes = Json::object();
    bool pause_on_error = false, ci_lint = false, ci_artifacts = false;
    bool ci_feedback = false;
    string feedback_summary;
    bool record_baseline = false;
    string evaluation, tag, reason, derive_from;
    double tolerance = 0;
    int warmup = 0;
    bool history_only = false;
    bool deny_breaking = false, with_sdk = false, install_sdk = false;
    bool smoke = false, split_debug = false, static_runtime = false;
    string expected_stdout;
    std::shared_ptr<Json> api_check;
    // Set only by the caller collecting each member of a multi-target build.
    Json *target_report = nullptr;
    bool timings = false, dev_dependencies = false, private_dependency = false;
    Strings features;
    Strings probes;
    bool list_probes = false, reuse_probes = false;
    bool allow_tests = false, allow_build = false;
    int cpp = 0;
    bool all_targets = false, workspace = false, release = false, json = false;
    bool locked = false, allow_tools = false, lib = false, force = false;
};
struct Machine {
    string id, os, arch, abi;
    Json data() const { return {{"os", os}, {"arch", arch}, {"abi", abi}}; }
};
Machine machine(const string &id);
// Static canonical target identities and aliases; no installed/execution claims.
Json target_catalog();
Machine host();

struct Project {
    Path root;
    Json meta;
    string current;
    bool multi = false;
    std::map<string, Path> dirs;
    std::map<string, Json> evaluated;
    explicit Project(const Path &cwd, bool cache = false);
    Json package(const string &alias, const Machine &, int cpp, const string &experiment,
                 const Strings &features = {}, const Json &consumer = nullptr);

  private:
    Json rules = Json::object(), experiments = Json::object();
    std::map<string, Json> documents;
};
struct Node {
    string id, alias;
    Path dir;
    bool is_host = false;
    Json cfg;
    Strings deps, tools;
    Json registry = nullptr;
    Strings dev_deps = {}, private_deps = {};
};
struct Plan {
    Path root;
    Machine target;
    Strings roots, order;
    std::map<string, Node> nodes;
    Strings issues;
    Json missing_sources = Json::object();
    std::shared_ptr<Temp> scratch = {};
    Json resolver_work=Json::object(),dependency_edges=Json::array();
    Json selected_lock_packages = nullptr;
    string lock_request;
    Json data() const;
};
std::vector<Plan> plans(Project &, const Options &);
int show(const Plan &, const Options &);
struct CudaBackend;
struct WasmBackend;
struct Compiler {
    std::shared_ptr<const CudaBackend> cuda;
    std::shared_ptr<const WasmBackend> wasm;
    Json native_sdk_discovery;
    Path exe, std_module, freestanding_std, scanner, target_root, frontend;
    static constexpr const char *cxlib_headers[] = {
        "cx/std.cppm",  "cx/std.hpp",     "cx/memory.hpp", "cx/vector.hpp",  "cx/string.hpp",
        "cx/print.hpp", "cx/decimal.hpp", "cx/ranges.hpp", "cxlib/memory",   "cxlib/vector",
        "cxlib/string", "cxlib/format",   "cxlib/print",   "cxlib/charconv", "cx/thread.hpp",
        "cx/mutex.hpp", "cxlib/thread",   "cxlib/mutex",   "cxlib/cstdlib"};
    static constexpr const char *runtime_archives[] = {
        "libcxlibc.a", "libcxlibcpp.a", "libcxcabi.a", "libcxcrt.a", "libcxcunwind.a"};
    static constexpr const char *cxlib_profile = "cxlibcpp/2";
    string version, triple, family, target_id, engine_version, frontend_digest, driver_digest;
    string runtime = "auto", runtime_digest, extensions_digest, c_frontend_digest;
    string compile_device, compile_device_requested, compile_device_backend, compile_device_reason;
    bool freestanding() const { return runtime == "freestanding"; }
    void runtime_flags(Strings &args) const {
        if (runtime != "auto")
            args.push_back("--runtime=" + runtime);
        if (family == "cxc" && !compile_device.empty()) {
            if (!compile_device_backend.empty()) args.push_back("--backend=" + compile_device_backend);
            args.push_back("--compile-device=" + compile_device);
        }
    }
    std::shared_ptr<Compiler> generator;
    bool clang = false, has_safety = false, has_diagnostic_facts = false;
    explicit Compiler(const string &name = "", const Path &root = {}, const string &target = {});
    Json data() const;
};
const Strings &bundled_modules();
string compiler_tool(const string &);
void language_flags(Strings &, const Compiler &, const Json &);
std::pair<int, Strings> proposal_requirements(const string &);
string choose_compiler(const Plan &, const Options &);
Compiler compiler_for(const Plan &, const Options &);
void update_lock(const Plan &, const Compiler &, const Options &);
bool restore_action(const Path &, const string &, const std::vector<Path> &);
void store_action(const Path &, const string &, const std::vector<Path> &);
void save_snapshot(const Path &, const string &, const Json &);
Json load_snapshot(const Path &, const string &);
int execute_native(const Plan &, const Compiler &, const Options &);
int execute(const Plan &, const Compiler &, const Options &);
string source_digest(const Path &directory);
namespace resolution {struct Work;}
Json native_index(const Path &directory,resolution::Work* work=nullptr);
string request_key(const Machine &, const Strings &, const Options &);
bool satisfies(const string &actual, const string &constraint);
int edit_dependency(const Options &);
void cache_sources(const Plan &);
Path native_source(const Path &root, const Json &release, bool offline);
int package_output(const Plan &, const Options &, const Path &app = {});
int maintain_index(const Options &);
int catalog(const Options &);
int environment(const Options &);
int capabilities(const Options &);
void enforce_features(const Plan &, const Compiler &, const Options &);
void record_build(const Path &, const Options &, const Json &);
int publish(const Options &);
int format_project(const Project &, const Options &);
int analyze(const Plan &, const Compiler &, const Options &, const Json &);
int monitor(const Options &);
Strings forward(const Options &, const string &);
int lint_project(const Options &);
int capnp_command(const Options &);
int tensor_command(const Options &);
int cps_command(const Options &);
int ipc_command(const Options &);
int clang_tidy_project(const Options &);
int migrate_cmake(const Options &);
int generate_candidate(const Path &, const Json &, const Options &);
int migration_action(const Options &);
void validate_native_option(const string &, bool);
int ast_command(const Options &);
int documentation(const Plan &, const Options &, const Json &);
std::map<string, string> documentation_tests(const Path &dir);
int explain_diagnostic(const Options &);
int diagnose(const Options &);
internal::ProcessResult run_job(const Path &, const Strings &, const Path &, const Options &,
                                bool capture);
int scenario_command(const Options &);
string scenario_entry(const Node &, const Options &);
int record_call(const Plan &, const Compiler &, const Options &, const Json &, const Path &);
Json semantic_facts(const Plan &, const Compiler &, const Options &, const Json &);
int review_command(const Options &);
int dispatch(const Options &);
int ci_run(const Options &);
Json compiler_messages(const string &text);
} // namespace cx
