// SPDX-License-Identifier: Apache-2.0
#include "interpreter_run.hpp"
#include "interpreter_cpp2.hpp"
#include "manifest.hpp"
#include "native_sources.hpp"
#include "programs.hpp"
#include "runner.hpp"
#include <algorithm>

namespace cx {
namespace {
void unsupported(const string& field, const string& reason) {
    internal::Failure error("interpreter", field + ": " + reason);
    error.evidence = {{"field", field}, {"mode", "interpret"}};
    throw error;
}
void no_content(const Json& cfg, const char* field, const char* reason) {
    if (cfg.contains(field) && !cfg.at(field).empty()) unsupported(field, reason);
}
string interpreter_device(const Options& options, const Json& cfg) {
    const auto toolchain = cfg.value("toolchain", Json::object());
    return options.compile_device.empty()
        ? toolchain.value("compileDevice", toolchain.value("compile-device", string{})) : options.compile_device;
}
void compiler_options(const Options& options, const Json& cfg, bool cpp2) {
    const auto device = interpreter_device(options, cfg);
    if (!device.empty() && device != "cpu")
        unsupported("compile-device", "this interpreted source entry uses native CPU lowering; select cpu or the normal compiled build/check/run path");
    const auto toolchain = cfg.value("toolchain", Json::object());
    const auto selected = options.compiler.empty() ? toolchain.value("compiler", string("cxc")) : options.compiler;
    if (!selected.empty() && selected != "cxc") unsupported("toolchain.compiler", "interpret mode requires CXC native lowering");
    if (options.verified || options.portable || options.verifier ||
        (!cpp2 && (options.strict || !options.safety_mode.empty())) ||
        (cpp2 && !options.safety_mode.empty() && options.safety_mode != "strict"))
        unsupported("safety", "interpret mode does not issue portable or verified compilation results");
    if (!cpp2) no_content(cfg, "safety", "this interpreter route does not consume compilation safety policies");
    else if (cfg.contains("safety") && cfg.at("safety").value("mode",string("strict")) != "strict")
        unsupported("safety", "interpreted Cpp2 requires the hosted Strict precondition");
    for (const char* pin : {"version", "sdk", "targetSdk"})
        if (toolchain.contains(pin)) unsupported(string("toolchain.") + pin, "this native execution route cannot satisfy a pinned compilation identity");
    const auto runtime = options.runtime.empty() ? toolchain.value("runtime", string("auto")) : options.runtime;
    if (!runtime.empty() && runtime != "auto") unsupported("toolchain.runtime", "the interpreter uses its own bounded memory and explicit host services");
    if (options.release || !options.profile.empty() || options.asan || options.ubsan || options.tsan)
        unsupported("compiler", "release, profiling and native instrumentation do not apply to interpreted execution");
    if (!options.target_root.empty() || (!options.target.empty() && options.target != host().id))
        unsupported("target", "interpret mode executes the local CPU model");
    if (!cpp2 && (options.cpp2 || cfg.contains("cpp2") || cfg.contains("cppfront")))
        unsupported("cpp2", "select one explicit .cpp2 interpretation source");
    if (options.cuda || cfg.contains("cuda") || !options.cuda_arch.empty())
        unsupported("cuda", "device programs are unavailable in the CPU interpreter");
    if (options.locked || options.allow_tools || !options.index_dir.empty())
        unsupported("project", "interpret mode does not resolve locks, registries or project build tools");
    if (!options.interpreter_argv && (!options.interpreter_argv0.empty() || options.interpreter_overrides.contains("argv0")))
        unsupported("arguments", "--argv0 requires explicit --argv mode");
    if (options.interpreter_argv0.find('\0') != string::npos)
        unsupported("arguments", "argv[0] contains an embedded NUL");
    if(options.passthrough.size()>256) unsupported("arguments","interpret mode accepts at most 256 entry arguments");
    for(const auto& argument:options.passthrough) {
        if (argument.find('\0') != string::npos) unsupported("arguments", "entry argument contains an embedded NUL");
        if (options.interpreter_argv) continue;
        const auto colon=argument.find(':');
        const auto kind=argument.substr(0,colon);
        if(colon==string::npos || colon+1==argument.size() || argument.find('\0')!=string::npos ||
            (kind!="i1" && kind!="i8" && kind!="u8" && kind!="i16" && kind!="u16" && kind!="i32" && kind!="u32" && kind!="i64" && kind!="f32" && kind!="f64"))
            unsupported("arguments","use scalar KIND:VALUE arguments or explicit --argv for owned C main arguments");
    }
    if (options.workspace || options.all_targets) unsupported("workspace", "select one local program in one package");
    if (options.watch) unsupported("watch", "interpret mode currently performs one explicit execution");
    if (options.no_run || !options.out.empty() || !options.save.empty())
        unsupported("output", "interpret mode returns a value and does not create a compiled product");
    no_content(cfg, "dependencies", "dependency packages require the compile path");
    no_content(cfg, "privateDependencies", "dependency packages require the compile path");
    no_content(cfg, "devDependencies", "dependency packages require the compile path");
    no_content(cfg, "buildDependencies", "build tools are unavailable in interpret mode");
    no_content(cfg, "generate", "project generators are unavailable in interpret mode");
    no_content(cfg, "exports", "module packages require the compile path");
    no_content(cfg, "boundary", "FFI adapters are unavailable in interpret mode");
}
std::uint64_t limit(const Json& limits, const char* name, std::uint64_t fallback) {
    if (!limits.contains(name)) return fallback;
    const auto& value = limits.at(name);
    if (!value.is_number_unsigned() && (!value.is_number_integer() || value.get<std::int64_t>() < 0))
        unsupported(string("execution.limits.") + name, "expected a nonnegative integer");
    return value.get<std::uint64_t>();
}
Path relative_directory(const Path& base, const string& supplied) {
    const auto directory = path(supplied);
    return (directory.is_absolute() ? directory : base / directory).lexically_normal();
}
void append_frontend(InterpreterRunRequest& request, const Json& group, const Path& root, const string& field) {
    if (!group.is_object()) unsupported(field, "expected frontend option fields");
    for (const auto& [key, value] : group.items()) {
        if (key != "flags" && key != "defines" && key != "includes" && key != "systemIncludes")
            unsupported(field + "." + key, "this option has no interpretation-stage consumer");
        if (!value.is_array()) unsupported(field + "." + key, "expected a list");
        for (const auto& item : value) {
            if (!item.is_string()) unsupported(field + "." + key, "expected a string");
            const auto text = item.get<string>();
            if (text.empty() || text.find('\0') != string::npos || text == "--") unsupported(field + "." + key, "invalid frontend argument");
            if (key == "flags") {
                validate_native_option(text, false);
                request.frontend_arguments.push_back(text);
            } else if (key == "defines") {
                if (text.find_first_of("\n\r") != string::npos) unsupported(field + ".defines", "invalid macro");
                request.frontend_arguments.push_back("-D" + text);
            }
            else {
                const auto include = text == "." ? root : local(root, text, field + "." + key);
                if (!fs::is_directory(include)) unsupported(field + "." + key, "the include directory does not exist");
                request.frontend_arguments.insert(request.frontend_arguments.end(),
                    {key == "systemIncludes" ? "-isystem" : "-I", u8(include)});
            }
        }
    }
}
std::vector<Path> project_sources(const Options& options, const Json& cfg, const Project& project, const Path& directory) {
    const auto execution = cfg.value("execution", Json::object());
    if (!options.entry.empty() || options.examples) {
        if (cfg.contains("native")) unsupported("native", "--bin and --example select ordinary package programs");
        return {Programs(directory, cfg, options.examples).select(options.entry, options.examples).file};
    }
    if (cfg.contains("native")) {
        const auto& native = cfg.at("native");
        if (native.value("kind", string("app")) != "app") unsupported("native.kind", "interpret mode selects an application source set");
        const auto& sources = native_sources(native, false);
        if (!sources.is_array() || sources.empty() || sources.size() > 256)
            unsupported("native.sources", "declare between 1 and 256 same-language translation units");
        std::vector<Path> selected;
        for (std::size_t i=0;i<sources.size();++i) {
            if(!sources[i].is_string())unsupported("native.sources", "source entries must be paths");
            selected.push_back(local(project.root,sources[i].get<string>(),"native.sources["+std::to_string(i)+"]"));
        }
        if (execution.contains("source")) {
            const auto declared = local(directory, execution.at("source").get<string>(), "execution.source");
            auto found=std::find(selected.begin(),selected.end(),declared);
            if(found==selected.end())unsupported("execution.source", "the entry source must belong to native.sources");
            std::rotate(selected.begin(),found,found+1);
        }
        return selected;
    }
    if (execution.contains("source")) return {local(directory, execution.at("source").get<string>(), "execution.source")};
    const auto selected = Programs(directory, cfg, false).select({}, false);
    if (selected.file.empty()) unsupported("execution.source", "declare one source or select a package program");
    return {selected.file};
}
int execute_source(const Options& options, const InterpreterRunRequest& request) {
    if(request.sources.empty()) {
        if(!fs::is_regular_file(request.source))unsupported("execution.source", "the selected local source does not exist");
    } else for(const auto& source:request.sources)
        if(!fs::is_regular_file(source))unsupported("execution.source", "selected local source does not exist: "+u8(source));
    if (!fs::is_directory(request.directory)) unsupported("execution.directory", "the selected working directory does not exist");
    if (request.cpp2) {
        Compiler compiler("cxc", request.project_root);
        Temp scratch;
        auto translated = prepare_interpreter_cpp2(compiler,
            {request.project_root,request.package_directory,request.source,request.directory,
             scratch.dir,request.configuration,request.cpp,request.frontend_arguments});
        auto prepared = request;
        prepared.source = translated.generated;
        prepared.sources = {translated.generated};
        prepared.cpp2 = false;
        prepared.frontend_arguments = std::move(translated.frontend_arguments);
        if (!prepared.frontend_arguments.empty() && prepared.frontend_arguments.front().starts_with("-std="))
            prepared.frontend_arguments.erase(prepared.frontend_arguments.begin());
        register_cpp2(options,*translated.translation,request.directory);
        const auto command=interpreter_run_command(options,prepared,compiler.exe);
        return run_job(command.executable,command.arguments,command.directory,options,false).status;
    }
    const auto command = interpreter_run_command(options, request, tool("cxc"));
    // Existing platform sandbox and timeout behavior controls both native
    // lowering and the child interpreter. Stdio and Unicode argv use the same
    // process entry as other CX jobs.
    return run_job(command.executable, command.arguments, command.directory, options, false).status;
}
}

string run_execution_mode(const Options& options, const Json& cfg) {
    const auto execution = cfg.value("execution", Json::object());
    const auto mode = options.execution_mode_explicit || options.execution_mode != "compile"
        ? options.execution_mode : execution.value("mode", string("compile"));
    if (mode != "compile" && mode != "interpret") unsupported("execution.mode", "choose compile or interpret");
    return mode;
}

InterpreterRunRequest interpreter_run_request(const Options& options, const Json& cfg,
        const std::vector<Path>& sources, const Path& package_directory, const Path& invocation_directory) {
    InterpreterRunRequest request;
    if(sources.empty()||sources.size()>256)unsupported("execution.source", "select between 1 and 256 translation units");
    for(const auto& source:sources) {
        auto normalized=(source.is_absolute()?source:package_directory/source).lexically_normal();
        if(std::find(request.sources.begin(),request.sources.end(),normalized)!=request.sources.end())
            unsupported("execution.source", "duplicate translation unit: "+u8(normalized));
        request.sources.push_back(std::move(normalized));
    }
    request.source = request.sources.front();
    const auto suffix = request.source.extension();
    request.cpp2=suffix==".cpp2";
    const auto native=cfg.value("native",Json::object());
    if(!native.is_object()) unsupported("native","expected native source settings");
    const bool cxx_for_c=native.value("cxxForC",native.value("cxx-for-c",false));
    request.c_source=suffix==".c" && !cxx_for_c;
    request.package_directory=package_directory; request.project_root=package_directory; request.configuration=cfg;
    if (request.cpp2 && cfg.empty()) { request.package_directory=request.source.parent_path(); request.project_root=request.package_directory; }
    compiler_options(options,cfg,request.cpp2);
    request.compile_device = interpreter_device(options, cfg);
    if(request.cpp2&&request.sources.size()!=1)unsupported("execution.source", "Cpp2 interpretation currently selects one translation unit");
    for(const auto& source:request.sources) {
        const auto extension=source.extension();
        if(extension==".cpp2"&&request.sources.size()==1)continue;
        const bool c=extension==".c"&&!cxx_for_c;
        const bool cpp=extension==".cpp"||extension==".cc"||extension==".cxx"||extension==".C"||extension==".c++"||extension==".CPP"||
            extension==".cppm"||extension==".ixx"||extension==".mpp"||extension==".cxxm"||(extension==".c"&&cxx_for_c);
        if(!c&&!cpp)unsupported("execution.source", "select local C or C++ translation units");
        if(c!=request.c_source)unsupported("native.sources", "mixed C and C++ interpretation is unsupported; select one language");
    }
    request.c_standard=native.value("cStandard",native.value("c-standard",23));
    request.gnu_c=native.value("gnuC",native.value("gnu-c",false));
    if(request.c_source && request.c_standard!=90 && request.c_standard!=99 && request.c_standard!=11 && request.c_standard!=17 && request.c_standard!=23)
        unsupported("native.c-standard","choose C90, C99, C11, C17 or C23");
    request.argv_mode = options.interpreter_argv;
    if (request.argv_mode) {
        request.program_name = !options.interpreter_argv0.empty() || options.interpreter_overrides.contains("argv0")
            ? options.interpreter_argv0 : u8(request.source.filename());
        request.program_arguments = options.passthrough;
    } else request.entry_arguments=options.passthrough;
    const auto execution = cfg.value("execution", Json::object());
    request.entry = execution.value("entry", string("main"));
    request.directory = execution.contains("directory")
        ? relative_directory(package_directory, execution.at("directory").get<string>()) : invocation_directory;
    const auto limits = execution.value("limits", Json::object());
    request.steps = limit(limits, "steps", request.steps);
    request.depth = limit(limits, "depth", request.depth);
    request.memory = limit(limits, "memory", request.memory);
    request.objects = limit(limits, "objects", request.objects);
    request.output = limit(limits, "output", request.output);
    request.input = limit(limits, "input", request.input);
    const auto& supplied = options.interpreter_overrides;
    if (!options.interpreter_entry.empty() || supplied.contains("entry")) request.entry = options.interpreter_entry;
    if (!options.interpreter_cwd.empty() || supplied.contains("cwd")) request.directory = relative_directory(invocation_directory, options.interpreter_cwd);
    if (supplied.contains("steps")) request.steps = options.interpreter_steps;
    if (supplied.contains("depth")) request.depth = options.interpreter_depth;
    if (supplied.contains("memory")) request.memory = options.interpreter_memory;
    if (supplied.contains("objects")) request.objects = options.interpreter_objects;
    if (supplied.contains("output")) request.output = options.interpreter_output;
    if (request.entry.empty() || request.entry.find('\0') != string::npos) unsupported("execution.entry", "entry must be nonempty text");
    request.cpp = options.cpp ? options.cpp : cfg.value("cpp", 23);
    return request;
}

InterpreterRunRequest interpreter_run_request(const Options& options,const Json& cfg,
    const Path& source,const Path& package_directory,const Path& invocation_directory) {
    return interpreter_run_request(options,cfg,std::vector<Path>{source},package_directory,invocation_directory);
}

InterpreterCommand interpreter_run_command(const Options& options, const InterpreterRunRequest& request, const Path& compiler) {
    InterpreterCommand command;
    command.executable = compiler;
    command.directory = request.directory;
    const auto standard=request.c_source ? string(request.gnu_c ? "gnu" : "c")+std::to_string(request.c_standard)
                                        : string("c++")+std::to_string(request.cpp);
    // Interpret failures report source locations from the same frontend's
    // LowIR. Later explicit frontend flags retain their normal precedence.
    command.arguments = {"--interpret", "--backend=native", "-std="+standard, "-g",
        "--interpret-entry", request.entry,
        "--interpret-max-steps", std::to_string(request.steps),
        "--interpret-max-depth", std::to_string(request.depth),
        "--interpret-max-memory", std::to_string(request.memory),
        "--interpret-max-objects", std::to_string(request.objects),
        "--interpret-max-output", std::to_string(request.output),
        "--interpret-max-input", std::to_string(request.input)};
    if (request.compile_device == "cpu") command.arguments.push_back("--compile-device=cpu");
    if(request.c_source) command.arguments.insert(command.arguments.end(),{"-x","c"});
    else if(std::any_of(request.sources.begin(),request.sources.end(),[](const auto& source){return source.extension()==".c";})||
            (request.sources.empty()&&request.source.extension()==".c"))
        command.arguments.insert(command.arguments.end(),{"-x","c++"});
    if (request.argv_mode) {
        command.arguments.insert(command.arguments.end(), {"--interpret-argv", "--interpret-program-name=" + request.program_name});
        for (const auto& argument : request.program_arguments)
            command.arguments.push_back("--interpret-program-arg=" + argument);
    } else for(const auto& argument:request.entry_arguments) command.arguments.insert(command.arguments.end(),{"--interpret-arg",argument});
    if (options.json) command.arguments.push_back("--json");
    command.arguments.insert(command.arguments.end(), request.frontend_arguments.begin(), request.frontend_arguments.end());
    if(request.sources.empty())command.arguments.push_back(u8(request.source));
    else for(const auto& source:request.sources)command.arguments.push_back(u8(source));
    return command;
}

std::optional<int> interpret_run(const Options& options, const Path& manifest_directory) {
    if (options.command != "run") return std::nullopt;
    // An explicit ordinary module importer is a compiled project action,
    // whose dependency and safety contract belongs to the Native module
    // builder. Never interpret it or take a compiled fallback for a
    // manifest-selected interpreter execution.
    if (options.execution_mode == "ordinary-module" || options.execution_mode == "strict-program") {
        if (!options.execution_mode_explicit || !options.arg.empty())
            unsupported("execution.mode", "selected mode requires explicit local project execution");
        if (!options.interpreter_overrides.empty())
            unsupported("execution.mode", "interpreter options require interpret mode");
        return std::nullopt;
    }
    if (options.execution_mode_explicit && options.execution_mode == "compile") {
        if (!options.interpreter_overrides.empty()) unsupported("execution.mode", "interpreter options require interpret mode");
        return std::nullopt;
    }
    if (!options.arg.empty()) {
        if (options.execution_mode == "compile") {
            if (!options.interpreter_overrides.empty()) unsupported("execution.mode", "interpreter options require interpret mode");
            return std::nullopt;
        }
        if (run_execution_mode(options, Json::object()) != "interpret") return std::nullopt;
        if (!options.selector.empty() || !options.experiment.empty() || !options.features.empty() || !options.entry.empty())
            unsupported("arguments", "a standalone interpreted source cannot select a package or project features");
        const auto cwd = fs::current_path();
        return execute_source(options, interpreter_run_request(options, Json::object(), path(options.arg), cwd, cwd));
    }
    Project project(manifest_directory.empty() ? fs::current_path() : manifest_directory);
    const auto alias = options.selector.empty() ? project.current : options.selector;
    const auto cfg = project.package(alias, options.target.empty() ? host() : machine(options.target),
                                     options.cpp, options.experiment, options.features);
    if (run_execution_mode(options, cfg) == "compile") {
        if (!options.interpreter_overrides.empty()) unsupported("execution.mode", "interpreter options require interpret mode");
        return std::nullopt;
    }
    const auto directory = project.dirs.at(alias);
    const auto sources = project_sources(options, cfg, project, directory);
    auto request = interpreter_run_request(options, cfg, sources, directory, fs::current_path());
    request.project_root=project.root;
    if (cfg.contains("native")) {
        const auto& native = cfg.at("native");
        for (const char* field : {"link", "linkDev", "linkRelease", "generators", "generatorsDev", "generatorsRelease", "generateHeader",
                                  "libraries", "precompile", "runtime", "manifest", "resources", "arguments", "target"})
            if (native.contains(field) && !native.at(field).empty())
                unsupported(string("native.") + field, "native link, target profile, resource, precompile, argument and generator actions require compile mode");
        if (native.value("modules", false) && (request.c_source || request.cpp2))
            unsupported("native.modules", "module declarations require ordinary C++ source; the native frontend reports unsupported imports with source locations");
        // Interface annotations describe intent. The real native parser owns
        // whether the source is interpretable; no BMI/mapper or source rewrite
        // is substituted here for missing module semantics.
        if(native.contains("moduleInterfaces")) {
            const auto& interfaces=native.at("moduleInterfaces");
            if(!interfaces.is_object())unsupported("native.moduleInterfaces", "expected source-to-PUBLIC/PRIVATE mapping");
            for(const auto& [file,scope]:interfaces.items()) {
                if(scope!="PUBLIC" && scope!="PRIVATE")unsupported("native.moduleInterfaces", "interface scope must be PUBLIC or PRIVATE");
                const auto selected=local(project.root,file,"native.moduleInterfaces");
                if(std::find(sources.begin(),sources.end(),selected)==sources.end())
                    unsupported("native.moduleInterfaces", "an interface must belong to the selected native.sources");
            }
        }
        const auto frontend_root = project.root;
        if (native.contains("common")) append_frontend(request, native.at("common"), frontend_root, "native.common");
        if (native.contains("dev")) append_frontend(request, native.at("dev"), frontend_root, "native.dev");
        Strings selected_options;
        bool first=true;
        for(const auto& source:sources) {
            auto individual=request;
            individual.frontend_arguments.clear();
            const auto source_key=u8(source.lexically_relative(project.root));
            for(const char* field:{"perFile","perFileDev"})
                if(native.contains(field)&&native.at(field).contains(source_key))
                    append_frontend(individual,native.at(field).at(source_key),frontend_root,string("native.")+field+"."+source_key);
            if(!first&&individual.frontend_arguments!=selected_options)
                unsupported("native.perFile", "multi-source interpretation requires the same per-file frontend settings; move shared settings to native.common or native.dev");
            selected_options=std::move(individual.frontend_arguments);
            first=false;
        }
        request.frontend_arguments.insert(request.frontend_arguments.end(),selected_options.begin(),selected_options.end());
    }
    return execute_source(options, request);
}
}

