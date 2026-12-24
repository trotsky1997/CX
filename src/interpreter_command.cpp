// SPDX-License-Identifier: Apache-2.0
#include "interpreter_command.hpp"
#include <algorithm>

namespace cx {
namespace {
Path repl_component() {
    const auto declared = env("CX_CXC_REPL");
    if (!declared.empty()) {
        const auto file = path(declared);
        if (!file.is_absolute() || !fs::is_regular_file(file))
            fail("interpreter", "CX_CXC_REPL must name an absolute local component executable");
        return file.lexically_normal();
    }
    if (!env("CX_CXC").empty()) {
        const auto compiler = tool("cxc");
        const auto component = binary(compiler.parent_path() / "cxc-repl");
        if (!fs::is_regular_file(component)) fail("interpreter", "the explicitly selected CXC prefix has no cxc-repl component");
        return component;
    }
    const auto home = this_exe().parent_path();
    for (const auto& candidate : {home / "cxc-repl", home.parent_path() / "lib/cxc/bin/cxc-repl", home.parent_path() / "cxc/bin/cxc-repl"}) {
        const auto component = binary(candidate);
        if (fs::is_regular_file(component)) return component.lexically_normal();
    }
    return tool("cxc-repl");
}
}

InterpreterCommand interpreter_command(const Options& options, const InteractiveOptions& request, const Path& component, const Path& cwd) {
    if (options.command != "eval" && options.command != "repl") fail("interpreter", "interpret mode accepts eval or repl");
    if (options.execution_mode != "interpret") fail("interpreter", "the interpreter route requires --mode interpret");
    if (request.type) fail("interpreter", "interpret mode does not provide a type-only query");
    if (!request.engine.empty() && request.engine != "native") fail("interpreter", "interpret mode uses the cxc-repl component");
    if (!options.compiler.empty() && options.compiler != "cxc") fail("interpreter", "interpret mode requires the CXC execution component");
    if (request.project || !options.selector.empty() || !request.headers.empty() || !request.imports.empty() || !request.dependencies.empty())
        fail("interpreter", "the current scalar REPL does not import project, header, module or dependency contexts");
    if (options.locked || !options.features.empty() || !options.experiment.empty() || !options.index_dir.empty() || options.allow_tools)
        fail("interpreter", "project build and registry options are unavailable in the scalar interpreter session");
    if (!options.save.empty()) fail("interpreter", "the scalar interpreter session does not export a compiled source file");
    if (!options.compile_device.empty()) fail("interpreter", "the scalar REPL has no compilation execution device");
    if (!options.passthrough.empty()) fail("interpreter", "the scalar session does not pass arguments to a compiled program");
    if (options.interpreter_argv || !options.interpreter_argv0.empty())
        fail("interpreter", "owned program argv is available through run --mode interpret");
    if (options.isolated || options.timeout || options.jobs || !options.runtime.empty() || options.cpp || options.release || !options.profile.empty())
        fail("interpreter", "compiler, runtime, job and sandbox options are unavailable in the scalar interpreter session");
    if (options.verified || options.strict || options.portable || !options.safety_mode.empty() || options.verifier)
        fail("interpreter", "the scalar session does not issue CXC Strict or verified compilation results");
    if (options.command == "eval" && (trim(options.arg).empty() == request.script.empty()))
        fail("arguments", "use eval --mode interpret EXPRESSION or eval --mode interpret --script FILE");
    if (options.command == "repl" && !options.arg.empty()) fail("arguments", "repl input comes from its session stream or --script");
    InterpreterCommand command;
    command.executable = component;
    command.directory = cwd;
    command.json_lines = options.json;
    if (options.json) command.arguments.push_back("--jsonl");
    if (!request.script.empty()) {
        const auto file = request.script == "-" ? string("-") : u8((path(request.script).is_absolute() ? path(request.script) : cwd / path(request.script)).lexically_normal());
        command.arguments.insert(command.arguments.end(), {"--no-prompt", "--script", file});
    } else if (options.command == "eval") command.arguments.insert(command.arguments.end(), {"--eval", options.arg});
    return command;
}
int interpret_interactive(const Options& options, const InteractiveOptions& request) {
    // Unsupported combinations fail before a tool is selected or started.
    auto command = interpreter_command(options, request, {}, fs::current_path());
    command.executable = repl_component();
    return run_process(command.executable, command.arguments, command.directory, false).status;
}
}
