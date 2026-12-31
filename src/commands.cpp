#include "native_sdk_module.hpp"
#include <iostream>
#include "native_module_batch.hpp"
#include "native_strict_module_execution.hpp"
#include "native_package_dag.hpp"
#include "native_strict_bootstrap.hpp"
#include "project_model_work.hpp"
#include "project_selection.hpp"
#include "native_cxc_profile.hpp"
#include "native_link_profile.hpp"
#include "native_sdk_discovery.hpp"
#include "native_module_provider.hpp"
#include "native_module_importer.hpp"
#include "native_ownership_profile.hpp"
#include "native_production_facts.hpp"
#include "native_cpp2_profile.hpp"
#include "build_state.hpp"
#include "msvc_backend.hpp"
#include "resolutions.hpp"
#include "interactive.hpp"
#include "interpreter_run.hpp"
#include "compile_device.hpp"
#include "analyzer_project.hpp"
#include "cxdbg_materials.hpp"
#include "native_sources.hpp"
#include "runtime_archive.hpp"
#include "cxlib_wait.hpp"
#include "cross.hpp"
#include "cuda.hpp"
#include "wasm.hpp"
#include "package.hpp"
#include "manifest.hpp"
#include "logging_config.hpp"
#include "native_api.hpp"
#include "service.hpp"
#include "sdk.hpp"
#include "upstream.hpp"
#include "safety.hpp"
#include "cppfront.hpp"
#include "inputs.hpp"
#include "scenario.hpp"
#include "output.hpp"
#include "package_action_graph.hpp"
#include "remote.hpp"
#include <algorithm>
#include <regex>
#include "windows.hpp"

namespace cx {
namespace {
void create(const Options &opt) {
    Path dir=fs::current_path();
    const string name=opt.arg.empty()?u8(dir.filename()):opt.arg;
    static const std::regex valid("^[a-z][a-zA-Z0-9_-]{0,54}$");
    if(!std::regex_match(name,valid))
        fail("name","use 1-55 letters, digits, '_' or '-' and begin with a lowercase letter");
    if(opt.cpp2 || cuda_requested(opt) || (!opt.runtime.empty() && opt.runtime!="auto") ||
       opt.strict || !opt.safety_mode.empty() || (opt.lib && opt.workspace))
        fail("arguments","choose the current Native application, provider-only library, or workspace scaffold");
    const int cpp=opt.cpp?opt.cpp:26;
    if(cpp!=23 && cpp!=26 && cpp!=29)fail("arguments","Native scaffold requires C++23, 26 or 29");
    if(opt.command=="new"){
        dir/=name;
        if(fs::exists(dir) || fs::is_symlink(dir))fail("exists",u8(dir)+" already exists. Try cx init.");
    }
    std::map<Path,string> files;
    const auto package=[&](const string& n){
        return "[package]\nname = \""+n+"\"\nversion = \"0.1.0\"\ncpp = "+std::to_string(cpp)+"\n";
    };
    const string toolchain="\n[toolchain]\ncompiler = \"cxc\"\n";
    const auto app=[&](const Path& relative,const string& package_name,const string& kind){
        files[relative/"cx.toml"]=package(package_name)+toolchain+
            "\n[native]\nkind = \""+kind+"\"\nmodules = false\noutput = \""+package_name+
            "\"\nsources = [\""+u8(relative/"src/main.cpp")+"\"]\n";
        const auto source=relative/"src/main.cpp";
        if(opt.command=="init" && relative.empty() && fs::exists(dir/source)){
            if(fs::is_symlink(dir/source) || !fs::is_regular_file(dir/source) || !inside(dir,dir/source))
                fail("exists","refusing unsafe existing application source: "+u8(dir/source));
            return;
        }
        files[source]="int answer() noexcept { return 42; }\nint main() { return answer()==42 ? 0 : 1; }\n";
    };
    if(opt.workspace){
        files["cx.toml"]="[workspace]\ndefault = \"app\"\n\n[workspace.members]\napp = \"apps/app\"\nchecks = \"tests/checks\"\n";
        app("apps/app",name,"app");
        app("tests/checks",name=="checks"?"unit-checks":"checks","test");
    }else if(opt.lib){
        string module="pkg_"+name;
        std::replace(module.begin(),module.end(),'-','_');
        files["cx.toml"]=package(name)+"exports = [\""+module+"\"]\n"+toolchain+
            "\n[native]\nkind = \"static\"\nmodules = true\noutput = \""+name+
            "\"\nsources = [\"src/provider.cppm\"]\n\n[native.module-interfaces]\n\"src/provider.cppm\" = \"PUBLIC\"\n";
        files["src/provider.cppm"]="export module "+module+";\nexport extern \"C\" int answer() noexcept { return 42; }\n";
    }else app({},name,"app");
    if(!fs::exists(dir/".gitignore"))files[".gitignore"]=".cx/\n";
    for(const auto& [file,content]:files){
        (void)content;
        const auto candidate=dir/file;
        if(fs::exists(candidate) || fs::is_symlink(candidate) || !inside(dir,candidate))
            fail("exists","refusing to replace or write outside this project: "+u8(candidate));
    }
    if(opt.command=="new" && !fs::create_directory(dir))fail("exists",u8(dir)+" already exists");
    for(const auto& [file,content]:files)write(dir/file,content);
    const Strings next={"cx",opt.lib?"build":"run","--offline"};
    if(opt.json){
        Strings created;
        for(const auto& [file,content]:files){(void)content;created.push_back(u8(file));}
        std::cout << json_text({{"format","cx-project/1"},{"schema",1},{"command",opt.command},{"status","created"},
                           {"name",name},{"root",u8(dir)},{"kind",opt.lib?"module-provider":opt.workspace?"workspace":"application"},
                           {"manifest","cx.toml"},{"files",created},{"next",next}});
    }else{
        std::cout << "Created  " << u8(dir) << "\n";
        if(opt.command=="new")std::cout << "  cd " << name << "\n";
        std::cout << "  cx " << next[1] << " --offline\n";
    }
}

Plan standalone(const Options &opt) {
    if (!opt.selector.empty() || !opt.experiment.empty() || opt.locked || opt.allow_tools)
        fail("arguments", "a standalone file has no package, experiment, build tools or lockfile");
    auto file = path(opt.arg);
    if (!fs::is_regular_file(file))
        fail("source", "no such file: " + opt.arg);
    file = fs::canonical(file);
    if (file.extension() != ".cpp" && file.extension() != ".cc" && file.extension() != ".cxx" &&
        file.extension() != ".cu" && file.extension() != ".cpp2" &&
        !(opt.command == "check" && file.extension() == ".h2"))
        fail("source", "expected a .cpp, .cc, .cxx, .cu or .cpp2 file (cx check also accepts .h2)");
    auto target = opt.target.empty() ? host() : machine(opt.target);
    if (!target_installed(target.id))
        fail("target", "missing target pack for " + target.id);
    Json cfg = {{"name", "single"},
                {"cpp", opt.cpp ? opt.cpp : 23},
                {"generate", Json::object()},
                {"requires", {{"reflection", false}}},
                {"file", u8(file)}};
    if (file.extension() == ".cu")
        cfg["cuda"] = Json::object();
    Node n = {"single", "single", file.parent_path(), false, cfg, {}, {}};
    select_cpp2(n);
    return {file.parent_path(), target, {"single"}, {"single"}, {{"single", n}}, {}};
}
int work(const Plan &plan,const Options &opt,bool single);
int work_impl(const Plan &plan, const Options &opt, bool single) {
    if (!plan.issues.empty())
        fail("blocked", join(plan.issues, "\n  "));
    if (opt.command != "lock" && opt.command != "update" && opt.command != "fetch" && opt.command != "sync" &&
        !opt.allow_tools) {
        for (const auto &[id, node] : plan.nodes)
            if (!node.cfg.at("generate").empty())
                fail("permission", id + " runs a project build tool. Review 'cx plan' and pass "
                                        "--allow-tools for trusted code.");
    }
    if((opt.command=="lock" || opt.command=="sync" || opt.command=="update") &&
       package_only_resolution(plan)){
        if(!opt.offline || !plan.missing_sources.empty())
            fail("offline","package-only resolution requires already available local source material");
        const auto graph=package_action_graph(plan,plan.lock_request);
        if(graph.at("status")!="resolved")fail("graph","cannot lock or sync an unclosed package action graph");
        const auto file=plan.root/"cx.lock";
        if(fs::is_symlink(file))fail("lock","refusing a symlinked lock");
        const string before=opt.json && fs::is_regular_file(file)?read(file):string{};
        if(!opt.dry){
            const auto cache=plan.root/".cx";
            if(fs::is_symlink(cache) || !inside(plan.root,cache))fail("path",".cx must be inside the project");
            fs::create_directories(cache);
            Lock guard(cache/"build.lock");
            // Revalidate the selected context and commit/compare the
            // package-only lock, with no compiler execution admission.
            update_package_lock(plan,opt);
        }
        if(opt.json)std::cout << json_text(resolution_event(plan,opt,nullptr,before,&graph));
        else std::cout << "Package-only " << opt.command << " for " << join(plan.roots,", ") << "\n";
        return 0;
    }
    auto compiler = compiler_for(plan, opt);
    if (opt.replay_spec.is_object()) {
        const auto &spec = opt.replay_spec;
        if (plan.roots.size() != 1 || plan.roots.front() != spec.at("package").get<string>() ||
            compiler.family != spec.at("compiler").get<string>() ||
            plan.target.id != spec.at("target").get<string>() ||
            plan.nodes.at(plan.roots.front()).cfg.at("cpp") != spec.at("cpp"))
            fail("scenario", "the project defaults no longer match this scenario. Use scenario "
                             "derive to review changes.");
    }
    bool resolving = opt.command == "update" || opt.command == "fetch" || opt.command == "lock" || opt.command == "sync";
    auto lock_bytes = [&] {
        auto file = plan.root / "cx.lock";
        if (fs::is_symlink(file))
            fail("lock", "refusing to read a symlinked lock");
        return fs::is_regular_file(file) ? read(file) : string{};
    };
    if (opt.command == "update" && opt.dry) {
        if (opt.json)
            std::cout << json_text(resolution_event(plan, opt, compiler, lock_bytes()));
        else
            show(plan, opt);
        return 0;
    }
    auto cache = plan.root / ".cx";
    if (fs::is_symlink(cache) || !inside(plan.root, cache))
        fail("path", ".cx must be inside the project");
    fs::create_directories(cache);
    auto effective = opt;
    if (opt.command == "call") {
        if (opt.asan && opt.tsan)
            fail("scenario", "cannot combine ASan and TSan");
        effective.input_hashes =
            scenario_inputs(plan.nodes.at(plan.roots.at(0)).dir, opt.input_hashes, opt.input_files);
    }
    if (opt.command == "pack" && !opt.baseline.empty()) {
        auto preflight = opt;
        preflight.command = "doc";
        preflight.compiler = "clang";
        preflight.doc_test = false;
        preflight.deny_breaking = true;
        preflight.api_check = std::make_shared<Json>();
        if (work(plan, preflight, single) || !preflight.api_check->contains("comparison"))
            fail("api", "public API or record layout changed incompatibly. Review cx doc --since " +
                            opt.baseline);
        effective.api_check = std::move(preflight.api_check);
    }
    Lock lock(cache / "build.lock");
    auto before = resolving && opt.json ? lock_bytes() : string{};
    effective.target = plan.target.id;
    effective.target_root = compiler.target_root;
    if (opt.command == "coverage" && compiler.family == "cxc") {
        effective.coverage_tool = binary(compiler.exe.parent_path() / "gcov");
        if (!fs::is_regular_file(effective.coverage_tool))
            fail("coverage", "the active CXC SDK is missing its matching gcov");
    }
    if (!native_ordinary_bootstrap(opt) && std::any_of(plan.nodes.begin(), plan.nodes.end(),
                    [](auto &p) { return p.second.cfg.contains("safety"); })) {
        auto policy = safety_policy(plan, compiler, effective);
        if (!policy.at("blockers").empty())
            fail("safety", join(policy.at("blockers").get<Strings>(), "\n"));
    }
    enforce_features(plan, compiler, effective);
    bool preview = opt.dry && (opt.command == "pack" || opt.api_check);
    if (!single && (!preview || opt.locked)) {
        if(ordinary_native_dag(opt) || native_strict_bootstrap(opt) || native_module_batch_requested(plan) || native_sdk_module_requested(plan))update_package_lock(plan,opt);
        else update_lock(plan, compiler, opt);
    }
    if (opt.command == "fetch" || opt.command == "update" || opt.command == "sync") {
        cache_sources(plan);
        if (opt.command == "fetch")
            export_bundle(plan, opt);
        if (opt.json)
            std::cout << json_text(resolution_event(plan, opt, compiler, before));
        return 0;
    }
    if (opt.command == "lock") {
        if (opt.json)
            std::cout << json_text(resolution_event(plan, opt, compiler, before));
        else
            std::cout << "Lock verified for " << join(plan.roots, ", ") << "\n";
        return 0;
    }
    // A validated S40 graph records categorized dependency policies in
    // deferredSafety. Running a Strict audit here would change build to
    // check, discarding the selected module graph and runtime ABI.
    if(native_strict_bootstrap(effective))return execute_native_strict_bootstrap(plan,compiler,effective);
    if(native_ordinary_bootstrap(effective))return execute(plan,compiler,effective);
    return run_checked(plan, compiler, effective);
}
int work(const Plan& plan,const Options& opt,bool single) {
    Json logging=opt.project_logging;
    Path directory=plan.root;
    if(!plan.roots.empty() && plan.nodes.contains(plan.roots.front())) {
        const auto& node=plan.nodes.at(plan.roots.front());
        if(node.cfg.contains("logging")) { logging=node.cfg["logging"]; directory=node.dir; }
    }
    return logging_config::logged_operation(logging,directory,opt.command,plan.target.id,[&] {
        return work_impl(plan,opt,single);
    });
}
} // namespace

int build_interaction(const Plan &plan, const Options &opt) { return work(plan, opt, false); }

string compiler_tool(const string &family) {
    if (family == "cxc")
        return "cxc";
    if (family == "clang")
        return "clang++";
    if (!family.empty() || !env("CX_CXX").empty())
        return "g++";
    if (!env("CX_CXC").empty())
        return "cxc";
    // Older installations can still bootstrap CX before CXC is installed.
    try {
        tool("cxc");
        return "cxc";
    } catch (const internal::Failure &e) {
        if (e.code != "tool")
            throw;
    }
    return "g++";
}

void language_flags(Strings &flags, const Compiler &cc, const Json &cfg) {
    const auto &required = cfg.at("requires");
    if (required.contains("proposals"))
        for (const auto &id : required.at("proposals"))
            if (id == "P2688R7") {
                if (cc.clang)
                    fail("feature", "select CXC to enable P2688R7 pattern matching");
                flags.emplace_back("-fpattern-matching");
                break;
            }
    if (required.value("reflection", false)) {
        if (cc.clang)
            fail("feature", "select CXC or GCC to use reflection");
        flags.emplace_back("-freflection");
    }
    if (required.value("contracts", false)) {
        if (cc.clang)
            fail("feature", "select CXC or GCC to use contracts");
        flags.emplace_back("-fcontracts");
        flags.emplace_back("-fcontract-evaluation-semantic=enforce");
    }
}

string choose_compiler(const Plan &plan, const Options &opt) {
    string selected = native_strict_request(opt) ? "cxc" : opt.compiler;
    const auto device = requested_compile_device(plan, opt);
    if (windows_cross(plan.target.id)) {
        if (!selected.empty() && selected != "cxc")
            fail("target", "the Windows x64 target pack supplies CXC");
        selected = "cxc";
        if (opt.isolated)
            fail("target", "Linux isolation cannot contain Windows probes or tests");
        if (opt.asan || opt.ubsan || opt.tsan || opt.command == "coverage" ||
            opt.command == "profile" || opt.command == "fuzz" || opt.command == "boundary")
            fail("target", "this Windows target pack does not provide cross instrumentation");
        for (const auto &[id, node] : plan.nodes) {
            if (node.is_host)
                continue;
            auto safety = node.cfg.value("safety", Json::object());
            for (auto rule : {"bounds", "lifetime", "undefinedBehavior"})
                if (safety.value(rule, "") == "runtime")
                    fail("safety", id + " requires sanitizer runtimes unavailable for this target");
        }
    }
    if (wasm_target(plan.target.id)) {
        if (semantic_safety(plan, opt))
            fail("safety", "WASI SDK Clang cannot enforce CXC Strict. Use a separate reviewed "
                           "legacy target or build with CXC on a supported host.");
        if (!selected.empty() && selected != "clang")
            fail("target", "the installed WebAssembly pack supplies Clang");
        selected = "clang";
    }
    if (semantic_safety(plan, opt)) {
        if (!selected.empty() && selected != "cxc" && !(selected == "clang" && clang_index(opt)))
            fail("safety", "the semantic safety profile requires CXC");
        selected = "cxc";
    }
    for (const auto &[id, n] : plan.nodes) {
        if (n.is_host && plan.target.id != host().id)
            continue;
        auto tc = n.cfg.value("toolchain", Json::object());
        string required = tc.value("compiler", "");
        if (!required.empty()) {
            if (!selected.empty() && selected != required)
                fail("pin", id + " requires " + required + " but " + selected + " was selected");
            selected = required;
        }
    }
#ifdef _WIN32
    bool sanitizer = opt.asan || opt.ubsan;
    for (const auto &[id, n] : plan.nodes) {
        if (n.is_host || !n.cfg.contains("safety"))
            continue;
        for (auto rule : {"lifetime", "bounds", "undefinedBehavior"})
            sanitizer |= n.cfg["safety"].value(rule, "") == "runtime";
    }
    if (opt.tsan)
        fail("safety", "ThreadSanitizer has no runtime in the Windows x64 SDK");
    if (sanitizer) {
        if (!selected.empty() && selected != "clang")
            fail("safety", "ASan and UBSan require the Clang runtime on Windows. Use --compiler "
                           "clang and a matching toolchain pin.");
        selected = "clang";
    }
#endif
    if ((device == "gpu" || opt.compile_facts) && selected.empty()) selected = "cxc";
    if ((!device.empty() || opt.compile_facts) && !selected.empty())
        (void)select_compile_device(compile_device_request(plan, opt, selected));
    return selected;
}

const Strings &bundled_modules() {
    static const Strings names{"cx.async", "cx.http",    "cx.json",
                               "cx.net",   "cx.process", "cx.testing"};
    return names;
}

namespace {
void identify_extensions(Compiler &cc) {
    if (cc.family != "cxc")
        return;
    const auto prefix = cc.exe.parent_path().parent_path();
    const auto inventory = prefix / "share/cxc/sdk.json";
    if (!fs::is_regular_file(inventory))
        return;
    if (fs::is_symlink(inventory) || !inside(prefix, fs::canonical(inventory)))
        fail("sdk", "unexpected CXC inventory location");
    const auto metadata = Json::parse(read(inventory));
    const auto inc = "include/c++/" + cc.engine_version + "/cx/";
    if (!metadata.at("files").contains(inc + "testing.cppm"))
        return; // Older hosted seeds have no extension modules.
    if (metadata.value("schema", "") != "cxc.sdk.v1" || metadata.value("triple", "") != cc.triple)
        fail("sdk", "CXC target and extension inventory differ");
    Json entries = Json::object();
    for (const auto &module : bundled_modules()) {
        for (auto suffix : {".hpp", ".cppm"}) {
            auto name = inc + module.substr(3) + suffix;
            auto f = prefix / path(name);
            if (!fs::is_regular_file(f) || fs::is_symlink(f) || !inside(prefix, fs::canonical(f)))
                fail("sdk", "missing CXC module input " + name);
            auto digest = file_hash(f);
            if (metadata.at("files").value(name, "") != digest)
                fail("sdk", "changed CXC module input " + name);
            entries[name] = digest;
        }
    }
    cc.extensions_digest = hash(entries.dump());
}

void select_runtime(Compiler &cc, const Plan &plan, const Options &opt) {
    auto runtime = opt.runtime.empty() ? "auto" : opt.runtime;
    for (const auto &[id, node] : plan.nodes) {
        if (node.is_host)
            continue;
        auto mode = node.cfg.value("toolchain", Json::object()).value("runtime", "auto");
        if (mode == "auto")
            continue;
        if (runtime != "auto" && runtime != mode)
            fail("runtime", id + " requires " + mode + " but " + runtime + " was selected");
        runtime = mode;
    }
    if (runtime == "auto")
        return;
    if (cc.family != "cxc")
        fail("runtime", "select CXC for --runtime " + runtime);
    if (opt.static_runtime && runtime != "static")
        fail("runtime", "--static-runtime conflicts with --runtime " + runtime);
    cc.runtime = runtime;
    if (!cc.freestanding())
        return;
    if (opt.asan || opt.ubsan || opt.tsan || opt.command == "coverage" ||
        opt.command == "profile" || opt.command == "fuzz" || opt.command == "boundary")
        fail("runtime", "instrumented and boundary builds require hosted libraries");
    for (const auto &[id, node] : plan.nodes) {
        if (node.is_host)
            continue;
        if (node.cfg.value("native", Json::object()).value("kind", "") == "shared")
            fail("runtime", id + " is a shared library and requires a hosted runtime");
        const auto safety = node.cfg.value("safety", Json::object());
        for (auto check : {"bounds", "lifetime", "undefinedBehavior"})
            if (safety.value(check, "") == "runtime")
                fail("runtime", id + " requires a hosted sanitizer runtime");
    }
    const Path prefix = cc.exe.parent_path().parent_path();
    const auto file = prefix / "share/cxc/sdk.json";
    if (!fs::is_regular_file(file) || fs::is_symlink(file))
        fail("runtime", "CXC is missing its freestanding runtime inventory");
    auto sdk = Json::parse(read(file));
    if (sdk.value("schema", "") != "cxc.sdk.v1" || sdk.value("triple", "") != cc.triple)
        fail("runtime", "CXC target and runtime inventory differ");
    auto dir = "lib/gcc/" + cc.triple + "/" + cc.engine_version + "/";
    auto inc = "include/c++/" + cc.engine_version + "/cx/";
    Json digests = Json::object();
    Strings components{inc + "freestanding.hpp", inc + "runtime.cppm"};
    for (auto archive : Compiler::runtime_archives)
        components.push_back(dir + archive);
    // All target archives and the corresponding standard headers belong to
    // the same pinned compiler. An incomplete sysroot must not fall back to
    // headers from the machine running CX.
    const auto standard = "include/c++/" + cc.engine_version + "/";
    for (auto header : Compiler::cxlib_headers)
        components.emplace_back(standard + header);
    const bool waits = require_wait_headers(components, prefix, sdk.at("files"), standard);
    cc.freestanding_std = prefix / path(inc + "std.cppm");
    for (const auto &name : components) {
        auto f = prefix / path(name);
        if (!fs::is_regular_file(f) || fs::is_symlink(f) || !inside(prefix, fs::canonical(f)))
            fail("runtime", "missing CXC runtime component " + name);
        auto digest = file_hash(f);
        if (sdk.at("files").value(name, "") != digest)
            fail("runtime", "CXC runtime component was changed: " + name);
        digests[name] = digest;
    }
    if (!cc.freestanding_std.empty())
        check_cxlib_abi(prefix / path(dir), waits);
    cc.runtime_digest = hash(digests.dump());
}
} // namespace

Compiler compiler_for(const Plan &plan, const Options &opt) {
    if (opt.impact_facts && !native_ordinary_bootstrap(opt))
        fail("facts","--impact requires the offline ordinary Native bootstrap without --typed-facts");
    if (!opt.bootstrap_stage.empty() && !native_bootstrap_dag(opt))
        fail("dag","bootstrap requires an offline CPU build: S40 uses --mode ordinary-native (also test), "
                   "S40strict requires --mode compile --compiler cxc --compile-device cpu");
    const bool cpp2=native_cpp2_requested(plan,opt);
    if(cpp2) {
        if(!native_strict_request(opt) && !ordinary_native_dag(opt))
            fail("cpp2","explicit .cpp2 requires the built-in Native CXCfronted source-only route");
        if(opt.command=="check")
            fail("cpp2","the current built-in Cpp2 scope requires an actual object compile; syntax-only check is unsupported");
        if(opt.execution_mode=="strict-program" || opt.execution_mode=="ordinary-module" ||
           opt.cpp2_index_replay || opt.compile_facts || opt.analyzer_collect_semantic ||
           !opt.modules.empty())
            fail("cpp2","the current built-in Cpp2 scope admits individual source-only TUs, not modules, grouped proof or legacy translation");
    }
    const bool runtime_obligations=native_runtime_obligation_requested(plan);
    if(runtime_obligations)(void)native_strict_program(plan,opt);
    const bool sdk_headers=native_sdk_headers_requested(plan);
    if(sdk_headers)native_sdk_header_application(plan,opt);
    const bool sdk_system=native_sdk_system_requested(plan);
    if(sdk_system)native_sdk_system_application(plan,opt);
    const bool sdk_network=native_sdk_network_requested(plan);
    if(sdk_network)native_sdk_network_application(plan,opt);
    if(ordinary_native_dag(opt) || native_strict_bootstrap(opt))validate_native_package_dag(plan,opt);
    const auto sdk_module_component=native_sdk_module_component(plan);
    const bool sdk_module=!sdk_module_component.empty();
    if(sdk_module)(void)native_sdk_module_application(plan,opt);
    // S40 handles named interfaces and source packages in a single DAG.
    const bool module_batch=!native_bootstrap_dag(opt) && native_module_batch_requested(plan);
    const bool strict_module_group=!native_strict_bootstrap(opt) && native_strict_module_requested(plan,opt);
    if(module_batch&&!strict_module_group)(void)native_module_batch_application(plan,opt);
    const auto selected=choose_compiler(plan,opt);
    Compiler target(sdk_module?(sdk_module_component=="core-module"?"native-sdk-core-module":"native-sdk-modules"):
                    (runtime_obligations||native_bootstrap_dag(opt))?"native-sdk-freestanding-runtime":sdk_headers?"native-sdk-core-headers":sdk_system?"native-sdk-system":sdk_network?"native-sdk-network":native_strict_request(opt)?"native-strict":selected,
                    plan.root,plan.target.id);
    const bool independent_native=native_cxc_sdk(target);
    if(runtime_obligations&&(!independent_native||!native_runtime_obligation_capability(target.native_sdk_discovery)))
        fail("ownership","selected CXCfronted lacks matching scoped runtime obligations");
    if(cpp2 && (!independent_native || !native_cpp2_capability(target.native_sdk_discovery)))
        fail("cpp2","selected CXCfronted SDK lacks native-cpp2-scalar-v1");
    if (native_strict_request(opt) && !independent_native)
        fail("compiler","the Native-safe product requires an independent CXCfronted SDK");
    if(strict_module_group&&!native_strict_module_capability(target.native_sdk_discovery))
        reject_unproved_module_graph(strict_module_graph_preflight(plan,target,opt));
    if(ordinary_native_dag(opt) && !independent_native)
        fail("compiler","ordinary-native requires the independent CXCfronted SDK");
    if (native_strict_bootstrap(opt) && (!independent_native || cpp2 || sdk_module || sdk_headers ||
        sdk_system || sdk_network || runtime_obligations ||
        target.native_sdk_discovery.at("capabilities").at("strictScope")!="native-runtime-scope-v1"))
        fail("safety","S40strict requires the independent Native runtime SDK and explicit C++ source inputs");
    if (independent_native && !ordinary_native_dag(opt) && !native_strict_bootstrap(opt) && !module_batch && !sdk_module && !strict_module_group) {
        const bool importer=native_module_importer_requested(plan);
        const bool provider=native_module_provider_requested(plan);
        const bool single=provider || importer || opt.command=="run" ||
                          opt.execution_mode=="strict-program";
        const bool supported_action=opt.command=="build" || opt.command=="check" ||
            opt.command=="run" || opt.command=="test" || opt.command=="lock" || opt.command=="sync";
        if (plan.target.id != host().id || plan.roots.empty() ||
            (single && plan.roots.size()!=1) ||
            (!importer && plan.nodes.size()!=plan.roots.size()) || !supported_action)
            fail("compiler", "native CXC currently supports selected local source-only project targets");
        const auto selected_device = requested_compile_device(plan, opt);
        if((opt.typed_facts || opt.diagnostic_facts) && (opt.compile_facts || opt.analyzer_collect_semantic))
            fail("facts","Native production facts are distinct from LowIR or analyzer collection");
        if((opt.typed_facts || opt.diagnostic_facts) && provider && !importer)
            fail("facts","Primary module provider uses its separate Native provider proof");
        if(opt.execution_mode=="strict-program") (void)native_strict_program(plan,opt);
        if(importer) (void)native_module_importer(plan,opt);
        else if(provider) (void)native_module_provider(plan,opt);
        if(opt.execution_mode=="ordinary-module" && !importer)
            fail("module","ordinary-module mode requires the explicit local module importer application");
        bool selected_test=false;
        for (const auto& id : plan.roots) {
            const auto &node = plan.nodes.at(id);
            const auto model = node.cfg.value("native", Json::object());
            const auto required = node.cfg.value("requires", Json::object());
            const auto runtime = node.cfg.value("toolchain", Json::object()).value("runtime", string("auto"));
            const auto kind=model.value("kind",string{});
            selected_test |= kind=="test";
            if (node.is_host || !node.registry.is_null() || (!importer && (!node.deps.empty() || !node.dev_deps.empty() ||
                              !node.private_deps.empty() || !node.tools.empty())) ||
                (!provider && ((kind!="app" && kind!="test") ||
                               (opt.command=="run" && kind!="app") || model.value("modules", false))) ||
                model.contains("precompile") ||
                (model.contains("sdkComponent") && model.value("sdkComponent",string{})!="core-headers" && !runtime_obligations) || model.contains("generators") ||
                model.contains("generatorsDev") || model.contains("generatorsRelease") || model.contains("generateHeader") ||
                model.contains("api") || model.contains("resources") || node.cfg.contains("cuda") ||
                required.value("reflection", false) || required.value("contracts", false) ||
                !required.value("proposals", Json::array()).empty() ||
                (!selected_device.empty() && selected_device != "cpu") ||
                runtime != "auto" || (!opt.runtime.empty() && opt.runtime != "auto") ||
                opt.cuda || opt.asan || opt.ubsan || opt.tsan || opt.static_runtime)
                fail("compiler", "requested configuration is outside the independent native CXC source-only scope");
            for (const auto &file : native_sources(model, opt.release).get<Strings>()) {
                const auto ext = path(file).extension();
                if (!provider && ext != ".cpp" && ext != ".cc" && ext != ".cxx" &&
                    !(cpp2 && ext==".cpp2" && !importer))
                    fail("compiler", "native CXC source-only scope requires C++ or supported built-in Cpp2 translation units");
            }
        }
        if(opt.command=="test" && !selected_test)
            fail("test","select a local native test target");
    }

    if (wants_resolutions(opt))
        require_resolutions(target);
    if (!native_bootstrap_dag(opt) && semantic_safety(plan, opt) && !target.has_safety)
        fail("safety", "CXC lacks the cxc.safety.v1 frontend. Install the matching CXC SDK.");
    if (!target.target_root.empty()) {
        bool need_host = false;
        string family;
        for (auto &[id, n] : plan.nodes)
            if (n.is_host) {
                need_host = true;
                string required = n.cfg.value("toolchain", Json::object()).value("compiler", "");
                if (required.empty())
                    continue;
                if (!family.empty() && family != required)
                    fail("pin", "incompatible host compilers at " + id);
                family = required;
            }
        const auto host_device = requested_compile_device(plan, opt, true);
        if (host_device == "gpu" && family.empty()) family = "cxc";
        if (!host_device.empty() && !family.empty())
            (void)select_compile_device(compile_device_request(plan, opt, family, true));
        if (need_host)
            target.generator = std::make_shared<Compiler>(family, plan.root);
    }
    if (!independent_native)
        configure_compile_device(target, select_compile_device(compile_device_request(plan, opt, target.family)));
    if (target.generator)
        configure_compile_device(*target.generator,
            select_compile_device(compile_device_request(plan, opt, target.generator->family, true)));
    for (const auto &[id, n] : plan.nodes) {
        auto &compiler = n.is_host && target.generator ? *target.generator : target;
        if (!compiler.clang && compiler.c_frontend_digest.empty()) {
            auto has_c = [&](const Json &model) {
                if (!model.contains("sources") || model.value("cxxForC", false))
                    return false;
                return std::ranges::any_of(
                    native_sources(model, opt.release), [](const Json &source) {
                        return source.get_ref<const string &>().ends_with(".c");
                    });
            };
            if ((imported_source(n) && has_c(n.registry.at("interface"))) ||
                (n.cfg.contains("native") && has_c(n.cfg.at("native")))) {
                auto pass = path(trim(invoke(compiler.exe, {"-print-prog-name=cc1"}, plan.root,
                                             "identify C frontend")));
                if (!pass.is_absolute() || !fs::is_regular_file(pass))
                    fail("compiler", "cannot locate C frontend for " + id);
                compiler.c_frontend_digest = file_hash(pass);
            }
        }
        if (n.cfg.value("cpp", 23) >= 29 && compiler.family == "gcc" &&
            compiler.version.starts_with("16."))
            fail("compiler",
                 id + " requires a C++29 compiler. Install the CXC SDK or select GCC 17.");
        if (n.cfg.contains("toolchain") && n.cfg.at("toolchain").contains("targetSdk") &&
            n.cfg.at("toolchain").at("targetSdk") != compiler.target_id)
            fail("pin", id + " requires target pack " +
                            n.cfg.at("toolchain").at("targetSdk").get<string>());
        if (n.cfg.contains("toolchain") && n.cfg.at("toolchain").contains("sdk")) {
            auto required = n.cfg.at("toolchain").at("sdk").get<string>();
            if (required != active_sdk())
                fail("pin", "this project requires SDK " + required + ". Select cx +" + required +
                                " " + opt.command);
        }
        if (n.cfg.contains("toolchain") && n.cfg.at("toolchain").contains("version") &&
            n.cfg.at("toolchain").at("version") != compiler.version)
            fail("pin", id + " requires compiler " +
                            n.cfg.at("toolchain").at("version").get<string>() + ", found " +
                            compiler.version);
    }
    if (independent_native) return target;
    configure_wasm(target, plan, opt);
    select_runtime(target, plan, opt);
    select_cuda(target, plan, opt);
    if (!target.freestanding())
        identify_extensions(target);
    if (target.generator)
        identify_extensions(*target.generator);
    return target;
}

NativeSdkSelection discover_native_sdk(const Path& driver,const string& target,const Strings& requested) {
    const auto selected=native_sdk_components(requested);
    if(host().id!="linux-x64" || (!target.empty() && target!="linux-x64"))
        fail("compiler","the Native SDK assembly supports only the local Linux x64 target");
    const auto probe=run_process(driver,{"--backend=native","--version","--json"},fs::current_path());
    const auto info=probe.status ? Json{} : Json::parse(probe.out,nullptr,false);
    auto identity=native_cxc_identity(info,host().id);
    if(!identity)
        fail("compiler","the Native-safe product requires an independent CXCfronted SDK");
    if(!native_runtime_strict_capability(info))
        fail("safety","CXCfronted lacks native-runtime-scope-v1 with native-language-rules-v1");
    if(!native_link_capability(info))
        fail("link","CXCfronted lacks native-link-scope-v1");
    if(!native_module_provider_capability(info))
        fail("module","CXCfronted lacks native-module-provider-v1");
    if(!native_module_importer_capability(info))
        fail("module","CXCfronted lacks native-module-importer-v1");
    if(!native_module_batch_capability(info))
        fail("module","CXCfronted lacks native-module-batch-v1");
    if(info.value("tuDependencyScope",string{})!="native-tu-dependencies-v1")
        fail("compiler","CXCfronted lacks native-tu-dependencies-v1");
    if(!native_production_facts_capability(info))
        fail("facts","CXCfronted lacks native-typed-facts-v1 or native-production-diagnostics-v1");
    if(!native_ownership_capability(info))
        fail("ownership","CXCfronted lacks native-interprocedural-ownership-v1");
    if(!native_sdk_capability(info))
        fail("sdk","CXCfronted lacks native-sdk-components-v1 with native-core-package-v1");
    if(native_sdk_selected(selected,"system") &&
       info.value("systemFoundationScope",string{})!="native-system-foundation-v1")
        fail("sdk","CXCfronted lacks native-system-foundation-v1");
    if(native_sdk_selected(selected,"network") &&
       info.value("networkFoundationScope",string{})!="native-loopback-foundation-v1")
        fail("sdk","CXCfronted lacks native-loopback-foundation-v1");
    if(selected==native_selected_runtime_components() &&
       info.value("nativeRuntimeObligationScope",string{})!=native_runtime_obligation_scope)
        fail("sdk","CXCfronted lacks selected runtime-obligation capability");
    const auto prefix=native_sdk_prefix(driver);
    if(!prefix)
        fail("sdk","the Native SDK driver must be a canonical PREFIX/bin/cxc");
    Strings inspect={"sdk","inspect","--root",u8(*prefix),"--target",host().id,"--json"};
    const auto component=selected==native_selected_runtime_components()?string("freestanding-runtime"):selected.back();
    if(component!="core")inspect.insert(inspect.end(),{"--component",component});
    const auto discovery=run_process(driver,inspect,fs::current_path());
    if(discovery.status)
        fail("sdk","Native SDK discovery failed (exit "+std::to_string(discovery.status)+")\n"+
             trim(discovery.err+"\n"+discovery.out));
    auto inspected=native_sdk_report(discovery.out,*prefix,driver,identity->version,selected);
    if(!inspected)
        fail("sdk","CXCfronted returned invalid or mismatched native SDK discovery");
    const auto cpp2_version=info.find("cpp2FrontendScope");
    const auto& capabilities=inspected->at("capabilities");
    if(selected==native_selected_runtime_components() &&
       capabilities.at("nativeRuntimeObligationScope")!=info.at("nativeRuntimeObligationScope"))
        fail("sdk","CXCfronted runtime-obligation capability mismatch");
    const auto cpp2_discovery=capabilities.find("cpp2FrontendScope");
    if((cpp2_version==info.end())!=(cpp2_discovery==capabilities.end()) ||
       (cpp2_version!=info.end() && (!cpp2_version->is_string()||*cpp2_version!=*cpp2_discovery)))
        fail("sdk","CXCfronted returned inconsistent built-in Cpp2 capability");
    const auto strict_module_version=info.find("strictModuleProgramScope");
    const auto strict_module_discovery=capabilities.find("strictModuleProgramScope");
    if((strict_module_version!=info.end())!=(strict_module_discovery!=capabilities.end()) ||
       (strict_module_version!=info.end()&&(!strict_module_version->is_string()||*strict_module_version!=*strict_module_discovery)))
        fail("sdk","CXCfronted returned inconsistent Strict module program capability");
    const auto strict_chain_version=info.find("strictModuleChainScope");
    const auto strict_chain_discovery=capabilities.find("strictModuleChainScope");
    if((strict_chain_version!=info.end())!=(strict_chain_discovery!=capabilities.end()) ||
       (strict_chain_version!=info.end()&&(!strict_chain_version->is_string()||*strict_chain_version!=*strict_chain_discovery)))
        fail("sdk","CXCfronted returned inconsistent Strict module chain capability");
    const auto strict_groups_version=info.find("strictModuleGroupsScope");
    const auto strict_groups_discovery=capabilities.find("strictModuleGroupsScope");
    if((strict_groups_version!=info.end())!=(strict_groups_discovery!=capabilities.end()) ||
       (strict_groups_version!=info.end()&&(!strict_groups_version->is_string()||*strict_groups_version!=*strict_groups_discovery)))
        fail("sdk","CXCfronted returned inconsistent Strict module source group capability");
    return {std::move(*identity),std::move(*inspected)};
}

Compiler::Compiler(const string &selection, const Path &root, const string &target) {
    const bool native_required=selection=="native-strict" || selection=="native-sdk-modules" ||
                               selection=="native-sdk-core-headers" || selection=="native-sdk-core-module" || selection=="native-sdk-system" || selection=="native-sdk-network" || selection=="native-sdk-freestanding-runtime";
    const auto selected=native_required ? string("cxc") : selection;
    if(native_required && !target.empty() && target!=host().id)
        fail("compiler","the Native-safe stage requires the local Linux x64 target");
    target_root = target_bundle(target, target_id);
    if (wasm_target(target)) {
        if (!selected.empty() && selected != "clang")
            fail("target", "the WebAssembly pack supplies Clang. An explicit compiler or CXC "
                           "safety requirement cannot be silently replaced.");
        wasm_compiler(*this, target);
        return;
    }
    if (!target_root.empty() && windows_cross(target)) {
        if (!selected.empty() && selected != "cxc")
            fail("target", "the Windows x64 target pack supplies CXC");
        exe = target_root / "bin/cxc";
    } else if (!target_root.empty()) {
        if (!selected.empty() && selected != "gcc")
            fail("target", "the selected Linux ARM64 target pack supplies GCC 16");
        exe = target_root / "bin/aarch64-linux-gnu-g++-16";
    } else
        exe = tool(compiler_tool(selected));
    // A PATH shim may expose just the CXC driver. Locate gcov and the SDK
    // inventory relative to its real directory, without changing clang++'s argv[0].
    if (!native_required && exe.filename() == binary("cxc") && fs::is_symlink(exe))
        exe = fs::canonical(exe);
#ifdef _WIN32
    // The first probe and every reused probe must see the same executable search path.
    auto dirs = env("PATH");
    auto head = dirs.substr(0, dirs.find(';'));
    if (head.size() > 1 && head.front() == '"' && head.back() == '"')
        head = head.substr(1, head.size() - 2);
    auto folder = exe.parent_path().lexically_normal();
    if (_wcsicmp(path(head).lexically_normal().c_str(), folder.c_str()) != 0)
        set_windows_env("PATH", u8(folder) + ";" + dirs);
#endif
    if (native_required) {
        if(!target_root.empty())fail("compiler","the Native-safe SDK requires local Linux x64");
        Strings components;
        if(selection=="native-sdk-modules")components={"modules"};
        else if(selection=="native-sdk-core-headers")components={"core-headers"};
        else if(selection=="native-sdk-core-module")components={"core-module"};
        else if(selection=="native-sdk-system")components={"system"};
        else if(selection=="native-sdk-network")components={"network"};
        else if(selection=="native-sdk-freestanding-runtime")components={"freestanding-runtime"};
        auto discovered=discover_native_sdk(exe,target,components);
        native_sdk_discovery=std::move(discovered.report);
        family="cxc";version=discovered.identity.version;triple=native_sdk_discovery.at("triple").get<string>();
        frontend=exe;driver_digest=file_hash(exe);frontend_digest=driver_digest;
        compile_device_backend="native";compile_device_requested="cpu";compile_device="cpu";
        compile_device_reason="independent CXCfronted Native runtime safety";
        return;
    }
    Path record;
    if (!root.empty()) {
        auto identity =
            hash(Json::array({"driver-6", u8(exe), file_identity(exe), selected, env("CX_SCANNER"),
                              env("PATH"), env("GCC_EXEC_PREFIX"), env("COMPILER_PATH"),
                              file_identity("/usr/lib/gcc"), file_identity("/usr/lib/clang")})
                     .dump());
        record = artifact(root, "driver/" + identity, "compiler cache");
        if (fs::is_regular_file(record) && !fs::is_symlink(record)) {
            auto payload = read(record);
            if (payload.size() > 64 && payload.substr(0, 64) == hash(payload.substr(64))) {
                auto r = Json::parse(payload.substr(64));
                if ((r.at("family") != "cxc" ||
                     (r.contains("frontendId") && file_identity(path(r.at("frontendPath"))) ==
                                                      r.at("frontendId").get<string>())) &&
                    file_identity(path(r.at("scanner"))) == r.at("scanId").get<string>() &&
                    file_identity(path(r.at("std"))) == r.at("stdId").get<string>() &&
                    (r.at("family") != "clang" ||
                     path(r.at("scanner")) == tool("clang-scan-deps"))) {
                    family = r.at("family");
                    version = r.at("version");
                    triple = r.at("triple");
                    scanner = path(r.at("scanner"));
                    std_module = path(r.at("std"));
                    clang = family == "clang";
                    if (family == "cxc") {
                        frontend = path(r.at("frontendPath"));
                        frontend_digest = r.at("frontendSha256");
                        driver_digest = r.at("driverSha256");
                        has_safety = r.value("hasSafety", false);
                        has_diagnostic_facts = r.value("hasDiagnosticFacts", false);
                        engine_version = r.at("engineVersion");
                    }
                    return;
                }
            }
        }
    }
    auto query = [&](const string &arg) {
        return trim(invoke(exe, {arg}, fs::current_path(), "query " + arg));
    };
    string banner = query("--version");
    clang = banner.contains("clang version");
    family = banner.starts_with("CXC ") ? "cxc" : clang ? "clang" : "gcc";
    if (!selected.empty() && family != selected)
        fail("compiler", u8(exe) + " does not match --compiler " + selected);
    if (clang) {
        std::smatch m;
        if (!std::regex_search(banner, m, std::regex(R"(clang version ([0-9.]+))")))
            fail("compiler", "cannot identify " + u8(exe));
        version = m[1].str();
        scanner = tool("clang-scan-deps");
        auto scan_version =
            invoke(scanner, {"--version"}, fs::current_path(), "identify module scanner");
        if (!scan_version.contains("version " + version))
            fail("compiler", "Clang and clang-scan-deps must have matching versions");
        if (!version.starts_with("22.") && !version.starts_with("23."))
            fail("compiler", "this backend needs Clang 22.x or 23.x, found " + version);
    } else if (family == "cxc") {
        auto info =
            Json::parse(invoke(exe, {"--version", "--json"}, fs::current_path(), "identify CXC"));
        if (info.value("backend", "") == "native") {
            auto identity = native_cxc_identity(info, host().id);
            if (!identity || !target_root.empty() || (!target.empty() && target != host().id))
                fail("compiler", "unsupported independent native CXC target/identity");
            version = identity->version;
            triple = NativeCxcIdentity::target_triple();
            // The native frontend lives inside the same driver executable.
            // No GNU version, pass executable or std-module path is implied.
            frontend = exe;
            driver_digest = file_hash(exe);
            frontend_digest = driver_digest;
            compile_device_backend = "native";
            compile_device_requested = "cpu";
            compile_device = "cpu";
            compile_device_reason = "independent native CXC SDK";
            return;
        }
        if (info.value("schema", "") != "cxc.driver.v1" || info.value("backend", "") != "gcc")
            fail("compiler", "unsupported CXC compiler SDK identity");
        has_safety =
            info.contains("safetyFrontend") && info.at("safetyFrontend") == "cxc.safety.v1";
        has_diagnostic_facts = info.contains("diagnosticFacts") &&
                               info.at("diagnosticFacts") == "cxc.diagnostic-facts.v1";
        version = info.at("version");
        engine_version = query("-dumpfullversion");
        frontend = path(query("-print-prog-name=cc1plus"));
        if (!frontend.is_absolute() || !fs::is_regular_file(frontend))
            fail("compiler", "CXC SDK does not contain its C++ frontend");
        frontend = fs::canonical(frontend);
        frontend_digest = file_hash(frontend);
        driver_digest = file_hash(exe);
    } else {
        version = query("-dumpfullversion");
        if (!version.starts_with("16.") && !version.starts_with("17."))
            fail("compiler", "this backend needs GCC 16.x or 17.x, found " + version);
    }
    triple = query("-dumpmachine");
    auto expected = target.empty() ? host() : machine(target);
    if (!triple.starts_with(expected.arch) ||
        (expected.os == "windows" && !triple.contains("mingw") &&
         !triple.contains("windows-gnu")) ||
        (expected.os == "linux" && triple.find("linux") == string::npos) ||
        (expected.os == "macos" && triple.find("darwin") == string::npos))
        fail("compiler", triple + " cannot execute " + expected.id + " here");
    auto info = path(query("-print-file-name=libstdc++.modules.json"));
    if (info.is_absolute() && fs::is_regular_file(info)) {
        auto spec = Json::parse(read(info));
        for (const auto &m : spec.at("modules")) {
            if (m.at("logical-name") == "std") {
                auto p = info.parent_path() / path(m.at("source-path"));
                if (fs::is_regular_file(p))
                    std_module = fs::canonical(p);
            }
        }
    }
    if (!record.empty()) {
        auto r = data();
        if (family == "cxc") {
            r["frontendPath"] = u8(frontend);
            r["frontendId"] = file_identity(frontend);
            r["hasSafety"] = has_safety;
            r["hasDiagnosticFacts"] = has_diagnostic_facts;
        }
        r["scanner"] = u8(scanner);
        r["scanId"] = file_identity(scanner);
        r["std"] = u8(std_module);
        r["stdId"] = file_identity(std_module);
        auto payload = r.dump();
        write(record, hash(payload) + payload);
    }
}
Json Compiler::data() const {
    Json result = {{"family", family}, {"version", version}, {"triple", triple}};
    if (family == "cxc") {
        result["engine"] = compile_device_backend.empty() ? string("gcc") : compile_device_backend;
        result["engineVersion"] = compile_device_backend == "native" ? Json(nullptr) : Json(engine_version);
        if (native_cxc_sdk(*this)) {
            result["frontendIdentityScope"] = "native-cxc-in-process";
            result["frontend"] = "CXCfronted";
            if (!native_sdk_discovery.is_null()) result["nativeSdk"] = native_sdk_discovery;
        } else if (compile_device_backend == "native") {
            result["hostedEngineVersion"] = engine_version;
            result["frontendIdentityScope"] = "hosted-cxx";
        }
        result["frontendSha256"] = frontend_digest;
        result["driverSha256"] = driver_digest;
    }
    if (!compile_device.empty())
        result["compileDevice"] = compile_device_data({compile_device_requested, family, compile_device,
            compile_device_backend, compile_device_reason});
    if (generator && !generator->compile_device.empty())
        result["hostCompileDevice"] = compile_device_data({generator->compile_device_requested, generator->family,
            generator->compile_device, generator->compile_device_backend, generator->compile_device_reason});
    if (!c_frontend_digest.empty())
        result["cFrontendSha256"] = c_frontend_digest;
    if (runtime != "auto")
        result["runtime"] = runtime;
    if (cuda)
        result["cuda"] = cuda->identity;
    if (!runtime_digest.empty())
        result["runtimeSha256"] = runtime_digest;
    if (!freestanding_std.empty())
        result["freestandingStd"] = cxlib_profile;
    if (!extensions_digest.empty()) {
        result["extensionModules"] = bundled_modules();
        result["extensionsSha256"] = extensions_digest;
    }
    if (!target_id.empty()) {
        result["targetPack"] = target_id;
        result["runner"] = windows_cross(*this) ? "external" : wasm ? "wasmtime" : "qemu-aarch64";
        if (wasm)
            result["wasm"] = wasm->identity;
    }
    return result;
}

int dispatch(const Options &requested) { return dispatch(requested, {}); }
int dispatch(const Options &requested, const Path &manifest_directory) {
    const auto& command=requested.command;
    ProjectModelScope model(command=="config"||command=="metadata"||command=="build"||
                        command=="check"||command=="run"||command=="test");
    if (!manifest_directory.empty() && requested.command != "config" && requested.command != "metadata" &&
        requested.command != "build" && requested.command != "run" &&
        requested.command != "check" && requested.command != "test" && requested.command != "lock" &&
        requested.command != "sync" && requested.command != "add" && requested.command != "remove" &&
        requested.command != "tree" && requested.command != "plan" && requested.command != "update" && requested.command != "why")
        fail("manifest-path","manifest selection is not supported by this command");
    auto opt = requested;
    opt.explicit_project_manifest = !manifest_directory.empty();
    if (opt.command == "sync") opt.locked = true;
    if (!manifest_directory.empty() && (opt.command == "run" || opt.command == "check") && !opt.arg.empty())
        fail("manifest-path","--manifest-path selects a project, not a standalone source");
    if (opt.command == "debug" && opt.arg == "symbols") {
        const auto directory = opt.debug_directory.empty() ? fs::current_path()
            : fs::absolute(path(opt.debug_directory));
        return logging_config::logged_tool(directory,"cxdbg.symbols",host().id,[&] { return debug::symbols_command(opt); });
    }
    if (opt.command == "debug" && (!opt.debug_program.empty() || !opt.debug_symbols.empty() ||
        !opt.debug_source.empty() || !opt.debug_offset.empty() || !opt.debug_directory.empty() || opt.debug_line || opt.debug_column))
        fail("debug_symbols", "explicit offline material options require cx debug symbols");
    if (opt.command == "run")
        if (const auto status = interpret_run(opt, manifest_directory)) return *status;
    if (opt.command == "wasm")
        return wasm_command(opt);
    if (opt.command == "cuda")
        return cuda_command(opt);
    if (opt.command == "safety") {
        if (opt.action == "explain")
            return explain_safety(opt);
        if (!opt.arg.empty() || (opt.action.empty() && !opt.safety_baseline.empty()))
            fail("arguments", "use cx safety explain CODE, audit or report");
    }
    if (opt.command == "remote" || opt.command == "worker")
        return remote_command(opt);
    if (opt.command == "serve" || opt.command == "mcp" || opt.command == "dap")
        return project_service(opt);
    if (opt.command == "change" ||
        (opt.command == "compare" && (!opt.candidates.empty() || !opt.overlay.empty())))
        return review_command(opt);
    if (opt.command == "scenario")
        return scenario_command(opt);
    if (opt.command == "migrate")
        return migrate_cmake(opt);
    if (opt.command == "ast")
        return ast_command(opt);
    if (opt.command == "explain")
        return explain_diagnostic(opt);
    if (opt.watch || opt.command == "dev")
        return monitor(opt);
    if (opt.command == "diagnostics" || opt.command == "verify" || opt.command == "ci")
        return diagnose(opt);
    if (opt.command == "lint" || opt.command == "fix")
        return logging_config::logged_tool(fs::current_path(),"cxlint."+opt.command,host().id,[&] { return lint_project(opt); });
    if (opt.command == "registry")
        return registry_command(opt);
    if (opt.command == "index")
        return maintain_index(opt);
    if (opt.command == "publish")
        return publish(opt);
    if (opt.command == "capabilities")
        return capabilities(opt);
    if (opt.command == "toolchain" || opt.command == "target" || opt.command == "pin")
        return environment(opt);
    if (opt.command == "add" || opt.command == "remove")
        return edit_dependency(opt, manifest_directory);
    if (opt.command == "search" || opt.command == "info")
        return catalog(opt);
    if (opt.command == "new" || opt.command == "init") {
        create(opt);
        return 0;
    }
    if (opt.command == "schema") {
        std::cout << manifest_schema().dump(2) << "\n";
        return 0;
    }
    if (opt.command == "doctor") {
        auto probe_config =
            check_manifest(parse_toml("[package]\nname = \"probe\"\n", "doctor"), "cx.toml", false);
        if (probe_config.at("name") != "probe")
            fail("doctor", "manifest self-check failed");
        Compiler c(opt.compiler, {}, opt.target);
        Temp scratch;
        write(scratch.dir / "probe.cpp",
              "#include <expected>\n#include <print>\n"
              "int main() { std::expected<int,int> ok(23); std::println(\"{}\", *ok); }\n");
        auto probe = c.wasm             ? scratch.dir / "probe.wasm"
                     : windows_cross(c) ? scratch.dir / "probe.exe"
                                        : binary(scratch.dir / "probe");
        auto settings = opt;
        settings.target_root = c.target_root;
        settings.timeout = c.wasm ? 15 : 0;
        Strings argv = {"-std=c++23", "probe.cpp", "-o", u8(probe)};
        if (c.wasm) {
            if (c.wasm->bare) {
                write(scratch.dir / "probe.cpp", "extern \"C\" int version(){return 23;}\n");
                settings.wasm_invoke = "version";
                argv.emplace_back("-Wl,--export=version");
            }
            wasm_compile(c, argv);
            // The single-driver probe uses both target and link options.
            for (auto &arg : c.wasm->link)
                if (std::find(argv.begin(), argv.end(), arg) == argv.end())
                    argv.push_back(arg);
        } else {
            argv.emplace_back("-lstdc++exp");
#ifdef _WIN32
            if (c.clang)
                argv.emplace_back("-fuse-ld=lld");
            argv.emplace_back("-static");
#endif
        }
        invoke(c.exe, argv, scratch.dir, "C++23 probe");
        if (c.wasm)
            validate_wasm(c.target_root, probe, opt.target);
        const auto execution = target_runner(opt.target);
        const bool can_run = execution != "unavailable";
        if (windows_cross(c))
            stage_pe_runtime(c, probe);
        if (can_run) {
            auto rc = run_job(probe, {}, scratch.dir, settings, true);
            if (rc.status || trim(rc.out) != "23")
                fail("doctor",
                     "C++23 probe failed with exit " + std::to_string(rc.status) +
                         ". Expected 23, received " + trim(rc.out).substr(0, 256) +
                         (rc.err.empty() ? string{} : "\n" + trim(rc.err).substr(0, 1024)));
        }
        if (opt.json) {
            Json summary = {
                {"cx", CX_VERSION},     {"execution", execution}, {"ran", can_run},
                {"host", host().id},    {"manifest", "TOML 1.0"}, {"parser", manifest_parser_name},
                {"compiler", c.data()}, {"cxx", u8(c.exe)},       {"stdModule", u8(c.std_module)},
                {"cpp23", true}};
            std::cout << summary.dump(2) << "\n";
        } else {
            std::cout << "CX " << CX_VERSION << "  " << host().id << "\n"
                 << "  TOML 1.0      " << manifest_parser_name << " (built in)\n"
                 << "  " << c.family << " " << c.version << "    " << u8(c.exe) << "  (" << c.triple
                 << ")\n"
                 << (can_run ? "  C++23         compile, link, run OK\n"
                             : "  C++23         compile, link OK (no runner, execution skipped)\n")
                 << "  std module    " << (c.std_module.empty() ? "not located" : u8(c.std_module))
                 << "\n";
        }
        return 0;
    }
    if ((opt.command == "run" || opt.command == "check") && !opt.arg.empty()) {
        if (opt.workspace)
            fail("arguments", "a standalone file cannot select --workspace");
        return work(standalone(opt), opt, true);
    }
    if (opt.command == "config")
        return config_command(opt, manifest_directory);
    if (opt.command == "cache" && opt.action == "modules")
        return cache_command(fs::current_path(), opt);
    bool cache = (opt.command == "build" || opt.command == "check" || opt.command == "run" ||
                  opt.command == "test" || opt.command == "inspect" || opt.command == "graph" ||
                  opt.command == "doc" || opt.command == "query");
    Project project(manifest_directory.empty() ? fs::current_path() : manifest_directory, cache);
    auto logging_options=opt;
    if(project.meta.contains("logging")) logging_options.project_logging=project.meta["logging"];
    if (opt.command == "build" || opt.command == "check" || opt.command == "run" || opt.command == "test" || opt.command == "debug") {
        const auto alias=opt.selector.empty() ? project.current : opt.selector;
        if (!project.dirs.contains(alias)) fail("member","unknown selected native package");
        const auto declared = check_manifest(read_manifest(project.dirs.at(alias)), project.dirs.at(alias) / "cx.toml", false);
        const auto hint = opt.compiler.empty() ? declared.value("toolchain", Json::object()).value("compiler", string{}) : opt.compiler;
        const auto target=opt.target.empty() ? (hint == "msvc" ? machine("windows-x64-msvc") : host()) : machine(opt.target);
        auto configuration=project.package(alias,target,opt.cpp,opt.experiment,opt.features);
        model.finish_snapshot();
        opt = analyzer_check_options(opt, configuration, project.dirs.at(alias), alias, target.id);
        logging_options.project_analyzer = opt.project_analyzer;
        logging_options.analyzer_project_context = opt.analyzer_project_context;
        logging_options.analyzer_collect_semantic = opt.analyzer_collect_semantic;
        logging_options.compile_facts = opt.compile_facts;
        if(opt.require_native_api) require_native_api_application(configuration);
        const auto selected=opt.compiler.empty() ? configuration.value("toolchain",Json::object()).value("compiler",string()) : opt.compiler;
        if (selected=="msvc") {
            if (!opt.project_analyzer.empty()) fail("analyzer_backend", "Normal MSVC check does not emit CXC semantic facts; use a CXC project configuration or explicit analyzer materials");
            const auto logging=configuration.value("logging",logging_options.project_logging);
            const auto directory=configuration.contains("logging")?project.dirs.at(alias):project.root;
            return logging_config::logged_operation(logging,directory,opt.command,target.id,[&] {
                return msvc::project_command(project,alias,opt);
            });
        }
    }

    if (opt.command == "audit")
        return audit_build(project, opt);
    if (opt.command == "cache" || opt.command == "clean")
        return cache_command(project.root, opt);
    if (opt.command == "fmt")
        return logging_config::logged_operation(logging_options.project_logging,project.root,"cxfmt",host().id,[&] { return format_project(project,opt); });
    if (opt.command == "metadata") {
        auto doc = project.meta;
        doc["schema"] = 1;
        doc["root"] = u8(project.root);
        doc["current"] = project.current;
        auto target = opt.target.empty() ? host() : machine(opt.target);
        for (const auto &[alias, dir] : project.dirs) {
            if (!opt.selector.empty() && alias != opt.selector)
                continue;
            doc["packages"][alias] = project.package(
                alias, target, opt.cpp, opt.experiment,
                (alias == (opt.selector.empty() ? project.current : opt.selector)) ? opt.features
                                                                                   : Strings{});
        }
        if (!opt.selector.empty() && !doc.contains("packages"))
            fail("member", "unknown package " + opt.selector);
        std::cout << doc.dump(2) << "\n";
        return 0;
    }
    if (opt.command == "fetch" && !opt.source.empty()) {
        auto cache = local(project.root, ".cx", "cache");
        fs::create_directories(cache);
        Lock lock(cache / "build.lock");
        auto manifest = import_bundle(project.root, opt);
        if (opt.install_sdk) {
            if (opt.json) {
                std::cout << json_text({{"format", "cx-restore/1"},
                                   {"schema", 1},
                                   {"status", "restored"},
                                   {"request", manifest.at("request")},
                                   {"bundleSha256", opt.expected},
                                   {"sources", manifest.at("sources")},
                                   {"tools", manifest.at("tools")}});
            }
            return 0;
        }
    }
    auto resolved = plans(project, opt);
    if (opt.command == "safety") {
        if (opt.action.empty())
            return describe_safety(resolved.at(0), opt);
        if (resolved.size() != 1)
            fail("safety", "select one target for the safety report");
        return work(resolved.at(0), opt, false);
    }
    if (opt.command == "why" && (opt.arg == "rebuild" || opt.arg == "slow")) {
        show(resolved.at(0), opt);
        return 0;
    }
    if(opt.command=="plan" || opt.command=="tree" || opt.command=="why"){
        if(opt.json){
            if(opt.command=="tree" || opt.command=="why"){
                const auto graph=dependency_graph(resolved.at(0),opt);
                std::cout << json_text(graph);
                return graph.at("status")=="blocked"?1:0;
            }
            Json result=Json::array();
            int failed=0;
            for(const auto& plan:resolved){
                auto graph=plan_preview(plan,opt,ToolDiscovery::deferred);
                if(graph.at("status")=="blocked")failed=1;
                result.push_back(std::move(graph));
            }
            std::cout << (opt.all_targets?result:result.at(0)).dump(2) << "\n";
            return failed;
        }
        int failed=0;
        for(const auto& plan:resolved)failed|=show(plan,opt);
        return failed?1:0;
    }
    if (opt.all_targets) {
        int failed = 0;
        Json results = Json::array();
        for (const auto &plan : resolved) {
            Json item = {{"target", plan.target.id}, {"roots", plan.roots}};
            auto request = logging_options;
            if (opt.json)
                request.target_report = &item;
            try {
                auto code = work(plan, request, false);
                item["exitCode"] = code;
                item["status"] = code ? "failed" : "passed";
                failed += code != 0;
            } catch (const std::exception &e) {
                auto *err = dynamic_cast<const internal::Failure *>(&e);
                auto issue = failure("build", err ? err->code : "error", e.what());
                item.update(issue);
                std::cerr << "cx[" << plan.target.id << "] " << e.what() << "\n";
                ++failed;
            }
            results.push_back(std::move(item));
        }
        if (opt.json)
            std::cout << json_text({{"format", "cx-build-matrix/1"},
                               {"schema", 1},
                               {"ok", !failed},
                               {"failed", failed},
                               {"passed", results.size() - failed},
                               {"targets", std::move(results)}});
        return failed ? 1 : 0;
    }
    return work(resolved.at(0), logging_options, false);
}
} // namespace cx
