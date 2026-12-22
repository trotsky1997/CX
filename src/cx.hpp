#pragma once
#include <nlohmann/json.hpp>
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
class Cpp2IndexReplay;
class SemanticInputs;
struct Options {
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
    string compiler, runtime, profile, filter, out, baseline, save, query, with, entry, source,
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
    Json data() const;
};
std::vector<Plan> plans(Project &, const Options &);
void show(const Plan &, const Options &);
struct CudaBackend;
struct WasmBackend;
struct Compiler {
    std::shared_ptr<const CudaBackend> cuda;
    std::shared_ptr<const WasmBackend> wasm;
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
    bool freestanding() const { return runtime == "freestanding"; }
    void runtime_flags(Strings &args) const {
        if (runtime != "auto")
            args.push_back("--runtime=" + runtime);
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
Json native_index(const Path &directory);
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
