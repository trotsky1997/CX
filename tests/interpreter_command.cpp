// SPDX-License-Identifier: Apache-2.0
#include "../src/interpreter_command.hpp"
#include "../src/interpreter_run.hpp"
#include <algorithm>
#include <functional>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class Action> void rejected(Action action) {
    try { action(); }
    catch (const internal::Failure& error) {
        require(error.code == "interpreter" || error.code == "arguments", "unexpected error category");
        return;
    }
    throw std::runtime_error("expected unsupported interpreter combination");
}
Options session_options(const char* name = "eval") {
    Options options;
    options.command = name;
    options.execution_mode = "interpret";
    options.arg = name == string("eval") ? "6 * 7" : "";
    return options;
}
void scalar_sessions(const Path& cwd) {
    const auto component = cwd / "bin/cxc-repl";
    auto options = session_options();
    auto invocation = interpreter_command(options, {}, component, cwd);
    require(invocation.executable == component && invocation.directory == cwd, "actual component and cwd retained");
    require(invocation.arguments == Strings({"--eval", "6 * 7"}), "expression is one argv value");
    options.json = true;
    invocation = interpreter_command(options, {}, component, cwd);
    require(invocation.arguments == Strings({"--jsonl", "--eval", "6 * 7"}), "JSONL forwards through actual route");
    options.arg.clear();
    InteractiveOptions script;
    script.script = "scripts/空格.cxr";
    invocation = interpreter_command(options, script, component, cwd);
    require(invocation.arguments == Strings({"--jsonl", "--no-prompt", "--script", u8(cwd / path(script.script))}), "script resolved from invocation cwd");
    script.script = "-";
    invocation = interpreter_command(options, script, component, cwd);
    require(invocation.arguments.back() == "-", "stdin script remains stdin");
    options = session_options("repl");
    require(interpreter_command(options, {}, component, cwd).arguments.empty(), "live session owns inherited stdio");
}
void scalar_rejections(const Path& cwd) {
    auto base = session_options();
    const std::vector<std::function<void(Options&)>> options = {
        [](Options& x) { x.execution_mode = "compile"; },
        [](Options& x) { x.compiler = "clang"; },
        [](Options& x) { x.strict = true; },
        [](Options& x) { x.verified = true; },
        [](Options& x) { x.isolated = true; },
        [](Options& x) { x.timeout = 5; },
        [](Options& x) { x.locked = true; },
        [](Options& x) { x.save = "compiled.cpp"; },
        [](Options& x) { x.passthrough = {"program-argument"}; },
        [](Options& x) { x.interpreter_argv = true; },
    };
    for (const auto& modify : options) {
        auto changed = base; modify(changed);
        rejected([&] { interpreter_command(changed, {}, {}, cwd); });
    }
    for (const auto& modify : std::vector<std::function<void(InteractiveOptions&)>>{
            [](InteractiveOptions& x) { x.type = true; },
            [](InteractiveOptions& x) { x.project = true; },
            [](InteractiveOptions& x) { x.headers = {"<vector>"}; },
            [](InteractiveOptions& x) { x.imports = {"std"}; },
            [](InteractiveOptions& x) { x.dependencies = {"fmt=registry:fmt"}; },
            [](InteractiveOptions& x) { x.engine = "clang-repl"; }}) {
        InteractiveOptions changed; modify(changed);
        rejected([&] { interpreter_command(base, changed, {}, cwd); });
    }
}
void source_mode_and_overrides(const Path& cwd) {
    Options options;
    options.command = "run";
    const Json config = {{"cpp", 23}, {"execution", {
        {"mode", "interpret"}, {"entry", "calculate"}, {"directory", "work"},
        {"limits", {{"steps", 17}, {"depth", 3}, {"memory", 64}, {"objects", 4}, {"output", 8}}}
    }};
    require(run_execution_mode(options, config) == "interpret", "manifest supplies default execution mode");
    auto request = interpreter_run_request(options, config, path("main.cpp"), cwd, cwd / "caller");
    require(request.entry == "calculate" && request.steps == 17 && request.depth == 3, "manifest entry and budgets consumed");
    require(request.directory == cwd / "work" && request.source == cwd / "main.cpp", "manifest directory and source bases remain distinct");
    options.interpreter_entry = "main";
    options.interpreter_cwd = "chosen";
    options.interpreter_steps = 0;
    options.interpreter_output = 2;
    options.interpreter_overrides = {"entry", "cwd", "steps", "output"};
    request = interpreter_run_request(options, config, path("main.cpp"), cwd, cwd / "caller");
    require(request.entry == "main" && request.steps == 0 && request.output == 2, "explicit zero budget does not become an unset default");
    require(request.depth == 3 && request.memory == 64, "unspecified budgets retain configuration");
    require(request.directory == cwd / "caller/chosen", "CLI cwd is relative to invocation");
    options.json = true;
    const auto command = interpreter_run_command(options, request, cwd / "bin/cxc");
    require(command.executable == cwd / "bin/cxc" && command.directory == request.directory, "actual compiler process planned");
    require(command.arguments.front() == "--interpret", "native lowering uses explicit interpreter mode");
    require(std::find(command.arguments.begin(), command.arguments.end(), "--backend=native") != command.arguments.end(), "GNU backend cannot be selected implicitly");
    require(std::find(command.arguments.begin(), command.arguments.end(), "--json") != command.arguments.end(), "JSON result remains component JSON");
    require(command.arguments.back() == u8(cwd / "main.cpp"), "absolute selected source is a single argument");
    options.execution_mode_explicit = true;
    options.execution_mode = "compile";
    require(run_execution_mode(options, config) == "compile", "explicit compile selection overrides project interpretation default");
}
void source_rejections_and_default(const Path& cwd) {
    auto options = session_options();
    options.command = "run";
    const auto cpp2=interpreter_run_request(options,Json::object(),path("main.cpp2"),cwd,cwd);
    require(cpp2.cpp2 && cpp2.source.extension()==".cpp2","Cpp2 selects the built-in translation route");
    rejected([&] { interpreter_run_request(options, Json::object(), path("main.h2"), cwd, cwd); });
    rejected([&] { interpreter_run_request(options, {{"dependencies", {{"lib", "registry:lib"}}}}, path("main.cpp"), cwd, cwd); });
    rejected([&] { interpreter_run_request(options, {{"toolchain", {{"compiler", "clang"}}}}, path("main.cpp"), cwd, cwd); });
    rejected([&] { interpreter_run_request(options, {{"toolchain", {{"version", "pinned"}}}}, path("main.cpp"), cwd, cwd); });
    options.passthrough = {"argc"};
    rejected([&] { interpreter_run_request(options, Json::object(), path("main.cpp"), cwd, cwd); });
    options.passthrough.clear();
    options.strict = true;
    rejected([&] { interpreter_run_request(options, Json::object(), path("main.cpp"), cwd, cwd); });
    options = Options{};
    options.command = "run";
    options.arg = "file-that-need-not-exist.cpp";
    require(!interpret_run(options).has_value(), "compile default returns to old standalone dispatch without selecting a tool");
    options.execution_mode_explicit = true;
    options.interpreter_overrides = {"steps"};
    rejected([&] { interpret_run(options); });

    options=Options{};options.command="run";options.execution_mode="ordinary-module";
    options.execution_mode_explicit=true;
    require(!interpret_run(options,cwd/"no-manifest-needed").has_value(),
            "explicit ordinary module run belongs to compiled project dispatch without interpreter lookup");
    options.interpreter_overrides={"steps"};rejected([&]{interpret_run(options);});
    options.interpreter_overrides.clear();options.arg="standalone.cpp";rejected([&]{interpret_run(options);});
    options.arg.clear();options.execution_mode_explicit=false;rejected([&]{interpret_run(options);});
}
void c_sources_and_typed_function_arguments(const Path& cwd) {
    auto options=session_options("run"); options.arg="main.c";
    auto request=interpreter_run_request(options,Json::object(),path("main.c"),cwd,cwd);
    require(request.c_source && request.c_standard==23 && !request.gnu_c,"standalone C selects the actual C23 frontend by default");
    auto invocation=interpreter_run_command(options,request,cwd/"bin/cxc");
    require(std::find(invocation.arguments.begin(),invocation.arguments.end(),"-std=c23")!=invocation.arguments.end() &&
        std::find(invocation.arguments.begin(),invocation.arguments.end(),"c")!=invocation.arguments.end() &&
        std::none_of(invocation.arguments.begin(),invocation.arguments.end(),[](const string& value){return value.starts_with("-std=c++");}),
        "C source is not relabeled as a C++ lowering request");
    Json config={{"cpp",29},{"native",{{"kind","app"},{"cStandard",11},{"gnuC",true}}},
        {"execution",{{"mode","interpret"},{"entry","add"}}}};
    options.passthrough={"i32:20","i32:22"};
    request=interpreter_run_request(options,config,path("calculate.c"),cwd,cwd);
    invocation=interpreter_run_command(options,request,cwd/"bin/cxc");
    require(request.c_source && request.c_standard==11 && request.gnu_c && request.entry_arguments==options.passthrough,
        "native C standard, GNU dialect and explicit function arguments are retained independently of package C++ mode");
    require(std::find(invocation.arguments.begin(),invocation.arguments.end(),"-std=gnu11")!=invocation.arguments.end() &&
        std::count(invocation.arguments.begin(),invocation.arguments.end(),"--interpret-arg")==2 && invocation.arguments.back()==u8(cwd/"calculate.c"),
        "actual CXC invocation passes each typed parameter separately before the sole source operand");
    config["native"]["cxxForC"]=true;
    request=interpreter_run_request(options,config,path("calculate.c"),cwd,cwd);
    invocation=interpreter_run_command(options,request,cwd/"bin/cxc");
    require(!request.c_source && std::find(invocation.arguments.begin(),invocation.arguments.end(),"-std=c++29")!=invocation.arguments.end() &&
        std::find(invocation.arguments.begin(),invocation.arguments.end(),"c++")!=invocation.arguments.end(),
        "existing explicit cxx-for-c override selects a real C++ language mode");
    config["native"].erase("cxxForC"); config["native"]["cStandard"]=19;
    rejected([&]{interpreter_run_request(options,config,path("calculate.c"),cwd,cwd);});
    options.passthrough={"ptr:4096"};
    rejected([&]{interpreter_run_request(options,Json::object(),path("main.c"),cwd,cwd);});
}
void owned_program_arguments(const Path& cwd) {
    auto options = session_options("run");
    options.interpreter_argv = true;
    options.passthrough = {"", "two words", "-flag", "i32:20", "\xc3\xa9"};
    auto request = interpreter_run_request(options, Json::object(), path("program.c"), cwd, cwd);
    require(request.argv_mode && request.program_name == "program.c" && request.entry_arguments.empty() &&
        request.program_arguments == options.passthrough, "argv mode keeps strings and scalar-looking text intact");
    auto invocation = interpreter_run_command(options, request, cwd / "bin/cxc");
    require(std::find(invocation.arguments.begin(), invocation.arguments.end(), "--interpret-argv") != invocation.arguments.end() &&
        std::find(invocation.arguments.begin(), invocation.arguments.end(), "--interpret-program-name=program.c") != invocation.arguments.end() &&
        std::find(invocation.arguments.begin(), invocation.arguments.end(), "--interpret-program-arg=") != invocation.arguments.end() &&
        std::find(invocation.arguments.begin(), invocation.arguments.end(), "--interpret-program-arg=-flag") != invocation.arguments.end() &&
        std::find(invocation.arguments.begin(), invocation.arguments.end(), "--interpret-arg") == invocation.arguments.end(),
        "actual argv invocation separates string mode from typed scalar flags and preserves empty/dash values");
    options.interpreter_argv0 = "named program";
    request = interpreter_run_request(options, Json::object(), path("program.cpp"), cwd, cwd);
    require(request.program_name == "named program", "explicit argv[0] reaches the owning request");
    options.interpreter_argv0.clear(); options.interpreter_overrides = {"argv0"};
    request = interpreter_run_request(options, Json::object(), path("program.cpp"), cwd, cwd);
    require(request.program_name.empty(), "an explicitly empty argv[0] stays empty");
    options.interpreter_argv = false;
    rejected([&] { interpreter_run_request(options, Json::object(), path("program.cpp"), cwd, cwd); });
    options.interpreter_argv = true; options.interpreter_overrides.clear();
    options.passthrough = {string("a\0b", 3)};
    rejected([&] { interpreter_run_request(options, Json::object(), path("program.c"), cwd, cwd); });
    options.passthrough = Strings(257, "");
    rejected([&] { interpreter_run_request(options, Json::object(), path("program.c"), cwd, cwd); });
    options = Options{}; options.command = "run"; options.execution_mode_explicit = true;
    options.execution_mode = "compile"; options.interpreter_argv = true; options.interpreter_overrides = {"argv"};
    rejected([&] { interpret_run(options); });
}
void multisource_requests_and_input_budget(const Path& cwd) {
    auto options=session_options("run"); options.interpreter_argv=true;
    const Json config={{"execution",{{"mode","interpret"},{"limits",{{"input",7}}}}}};
    auto request=interpreter_run_request(options,config,
        std::vector<Path>{path("main.cpp"),path("helper.cpp")},cwd,cwd);
    require(request.source==cwd/"main.cpp" && request.sources==std::vector<Path>{cwd/"main.cpp",cwd/"helper.cpp"},
        "multi-TU request owns normalized paths and preserves the primary source");
    require(request.program_name=="main.cpp" && request.input==7,"primary argv name and shared input budget are retained");
    auto invocation=interpreter_run_command(options,request,cwd/"bin/cxc");
    require(invocation.arguments[invocation.arguments.size()-2]==u8(cwd/"main.cpp") &&
            invocation.arguments.back()==u8(cwd/"helper.cpp"),"all TUs reach the actual CXC source route");
    require(std::count(invocation.arguments.begin(),invocation.arguments.end(),u8(cwd/"main.cpp"))==1 &&
            std::count(invocation.arguments.begin(),invocation.arguments.end(),u8(cwd/"helper.cpp"))==1,
            "source operands are not duplicated");
    auto budget=std::find(invocation.arguments.begin(),invocation.arguments.end(),"--interpret-max-input");
    require(budget!=invocation.arguments.end() && budget+1!=invocation.arguments.end() && *(budget+1)=="7",
        "manifest input budget reaches the real driver");
    request=interpreter_run_request(options,Json::object(),
        std::vector<Path>{path("main.c"),path("helper.c")},cwd,cwd);
    require(request.c_source && request.c_standard==23,"homogeneous C TU sets use native C23");
    const Json cxx_for_c={{"native",{{"cxxForC",true}}}};
    request=interpreter_run_request(options,cxx_for_c,
        std::vector<Path>{path("main.cpp"),path("helper.c")},cwd,cwd);
    require(!request.c_source,"explicit cxxForC applies to every TU");
    invocation=interpreter_run_command(options,request,cwd/"bin/cxc");
    require(std::find(invocation.arguments.begin(),invocation.arguments.end(),"c++")!=invocation.arguments.end(),
        "cxxForC emits an explicit global C++ frontend language");
    const auto rejected_sources=[&](std::vector<Path> sources) {
        rejected([&]{interpreter_run_request(options,Json::object(),sources,cwd,cwd);});
    };
    rejected_sources({});
    rejected_sources({path("main.c"),path("helper.cpp")});
    rejected_sources({path("main.cpp"),path("./main.cpp")});
    rejected_sources({path("main.cpp2"),path("helper.cpp2")});
    std::vector<Path> too_many;
    for(unsigned i=0;i<257;++i)too_many.push_back(path("unit-"+std::to_string(i)+".cpp"));
    rejected_sources(std::move(too_many));
    rejected([&]{interpreter_run_request(options,
        Json{{"execution",{{"limits",{{"input",-1}}}}}},path("main.cpp"),cwd,cwd);});
}
void module_source_intent_keeps_real_frontend_operands(const Path& cwd) {
    auto options=session_options("run");
    const Json cfg={{"native",{{"modules",true},{"moduleInterfaces",{{"math.cppm","PUBLIC"}}}}}};
    auto request=interpreter_run_request(options,cfg,
        std::vector<Path>{path("math.cppm"),path("main.cpp"),path("detail.ixx")},cwd,cwd);
    require(!request.cpp2 && !request.c_source && request.sources.size()==3,
        "module source suffixes reach the real native C++ route rather than being rewritten");
    auto invocation=interpreter_run_command(options,request,cwd/"bin/cxc");
    require(invocation.arguments[invocation.arguments.size()-3]==u8(cwd/"math.cppm") &&
        invocation.arguments.back()==u8(cwd/"detail.ixx"),"actual module paths remain the source operands");
    require(std::none_of(invocation.arguments.begin(),invocation.arguments.end(),[](const string& argument) {
        return argument.starts_with("-fmodule") || argument=="-include";
    }),"interpreter command does not manufacture a hosted mapper or preinclude for module intent");
}
}
int main() {
    using namespace cx;
    try {
        const auto cwd = fs::absolute(path("interpreter-fixture")).lexically_normal();
        scalar_sessions(cwd);
        scalar_rejections(cwd);
        source_mode_and_overrides(cwd);
        source_rejections_and_default(cwd);
        c_sources_and_typed_function_arguments(cwd);
        owned_program_arguments(cwd);
        multisource_requests_and_input_budget(cwd);
        module_source_intent_keeps_real_frontend_operands(cwd);
        std::cout << "interpreter invocation units\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

