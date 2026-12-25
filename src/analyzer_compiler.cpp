// SPDX-License-Identifier: Apache-2.0
#include "analyzer_compiler.hpp"
#include <algorithm>
#include <set>
namespace cx {
namespace {
bool local_argument(std::string_view text) {
    return text.find('\0') == string::npos && text.find("://") == string::npos && !text.starts_with("//") && !text.starts_with("\\\\");
}
bool local_path(const Path& value) {
    const auto text = value.u8string();
    return local_argument({reinterpret_cast<const char*>(text.data()), text.size()});
}
Path absolute(const Path& file, const Path& directory) { return (file.is_absolute() ? file : directory / file).lexically_normal(); }
bool cpp_source(const Path& source) {
    const auto extension = u8(source.extension());
    return extension == ".cpp" || extension == ".cc" || extension == ".cxx" || extension == ".cppm" || extension == ".ixx" || extension == ".mpp" || extension == ".hpp" || extension == ".hxx" || extension == ".h";
}
}
Json AnalyzerInvocation::data() const {
    return {{"available", available}, {"executable", u8(executable)}, {"directory", u8(directory)}, {"source", u8(source)},
        {"arguments", arguments}, {"reason", reason}, {"compileDevice", compile_device}, {"provider", "CXC-native-semantic"}, {"compilerExecuted", false}};
}
AnalyzerInvocation analyzer_semantic_invocation(const Path& executable, const Strings& arguments, const Path& directory, const Path& source, const string& compile_device) {
    AnalyzerInvocation invocation; invocation.compile_device = compile_device; invocation.executable = executable; invocation.directory = directory;
    invocation.source = absolute(source, directory);
    const auto reject = [&](const string& reason) { invocation.reason = reason; return invocation; };
    if (!directory.is_absolute() || !executable.is_absolute() || !local_path(executable) || !local_path(directory) || !local_path(source)) return reject("explicit-local-absolute-CXC-and-working-directory-required");
    if (compile_device != "cpu" && compile_device != "gpu" && compile_device != "auto")
        return reject("unsupported-semantic-compile-device");
    const auto name = u8(executable.filename());
    if (name != "cxc" && name != "cxc.exe" && name != "cxc-cuda" && name != "cxc-cuda.exe") return reject("existing-command-does-not-select-CXC");
    if (!cpp_source(invocation.source)) return reject(u8(source.extension()) == ".cpp2" ? "Cpp2-requires-its-existing-generated-C++-compile-context" : "native-semantic-refresh-requires-a-C++-translation-unit");
    if (arguments.size() > 8192) return reject("compile-argument-budget-exceeded");
    for (const auto& argument : arguments) if (argument.find('\0') != string::npos) return reject("invalid-compile-argument");
    const std::set<string> output_values{"-o", "--output", "-MF", "-MT", "-MQ", "-MJ", "-fdeps-file", "-fdeps-target", "--compile-facts", "--link-facts"};
    const std::set<string> retained_values{"-I", "-isystem", "-iquote", "-idirafter", "-include", "-imacros", "-isysroot", "--sysroot", "-x", "--target", "-target", "-D", "-U"};
    const std::set<string> actions{"-c", "-S", "-E", "-fsyntax-only", "--syntax-only", "-MD", "-MMD", "-MP", "-M", "-MM", "-MG", "-emit-llvm"};
    // Native CXC handles module syntax directly. Driver-specific module inputs,
    // such as a module mapper or a prebuilt BMI, still reach the native driver.
    const std::set<string> driver_only{"-fmodules", "-fdiagnostics-plain-output",
        "-fcolor-diagnostics", "-fno-color-diagnostics"};
    invocation.arguments = {"emit", "editor-facts"};
    bool found_source = false;
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const auto& argument = arguments[index];
        if (!index && argument == u8(executable)) continue;
        if (argument.empty() || argument.find('\0') != string::npos) return reject("invalid-compile-argument");
        if (argument.starts_with('@')) return reject("response-file-context-is-not-expanded-for-semantic-refresh");
        if (argument.starts_with("-o") && argument != "-o") return reject("concatenated-output-option-is-not-supported-for-semantic-refresh");
        if (argument == "--") continue;
        if (output_values.contains(argument) || argument == "--backend" || argument == "--compile-device") {
            if (index + 1 == arguments.size()) return reject("compile-option-is-missing-its-value");
            ++index; continue;
        }
        if (actions.contains(argument) || driver_only.contains(argument) || argument.starts_with("-fdiagnostics-color=") ||
            argument.starts_with("--backend=") || argument.starts_with("--compile-device=") ||
            argument.starts_with("--output=") || argument.starts_with("-fdeps-") ||
            argument.starts_with("-fcx-diagnostic-facts=") || argument.starts_with("-fcx-overload-report=") || argument.starts_with("-fcx-safety-report=") ||
            argument.starts_with("-MF") || argument.starts_with("-MT") || argument.starts_with("-MQ") || argument.starts_with("-MJ")) continue;
        if (retained_values.contains(argument)) {
            if (index + 1 == arguments.size()) return reject("compile-option-is-missing-its-value");
            if ((argument == "-I" || argument == "-isystem" || argument == "-iquote" || argument == "-idirafter" || argument == "-include" || argument == "-imacros" || argument == "-isysroot" || argument == "--sysroot") && !local_argument(arguments[index + 1])) return reject("remote-compiler-input-is-not-supported");
            invocation.arguments.push_back(argument); invocation.arguments.push_back(arguments[++index]); continue;
        }
        for (const char* prefix : {"-I", "-isystem", "-iquote", "-idirafter", "--sysroot="}) if (argument.starts_with(prefix) && argument.size() > string(prefix).size() && !local_argument(std::string_view(argument).substr(string(prefix).size()))) return reject("remote-compiler-input-is-not-supported");
        if (!argument.starts_with('-')) {
            const auto file = absolute(path(argument), directory);
            if (file == invocation.source) {
                if (found_source) return reject("duplicate-translation-unit-input");
                found_source = true; continue;
            }
            return reject("additional-positional-input-is-not-a-single-translation-unit-context");
        }
        invocation.arguments.push_back(argument);
    }
    if (!found_source) return reject("compile-context-does-not-contain-the-requested-source");
    invocation.arguments.insert(invocation.arguments.end(), {"--backend=native", "--compile-device=" + compile_device, u8(invocation.source)});
    invocation.available = true; return invocation;
}
Json collect_analyzer_semantics(const AnalyzerInvocation& invocation) {
    Json material{{"status", "unsupported"}, {"context", invocation.data()}, {"directory", u8(invocation.directory)}, {"source", u8(invocation.source)}, {"compilerExecuted", false}};
    if (!invocation.available) { material["reason"] = invocation.reason; return material; }
    if (!fs::is_regular_file(invocation.executable) || !fs::is_regular_file(invocation.source) || fs::file_size(invocation.source) > 16u * 1024u * 1024u) {
        material["reason"] = "explicit-CXC-or-bounded-source-is-unavailable"; return material;
    }
    const auto source_text = read(invocation.source);
    const auto result = run_process(invocation.executable, invocation.arguments, invocation.directory);
    material["compilerExecuted"] = true; material["exitCode"] = result.status;
    if (!fs::is_regular_file(invocation.source) || fs::file_size(invocation.source) > 16u * 1024u * 1024u || read(invocation.source) != source_text) {
        material["status"] = "stale"; material["reason"] = "source-changed-during-semantic-collection"; return material;
    }
    if (result.status || result.out.size() > 32u * 1024u * 1024u) {
        material["reason"] = result.status ? "native-CXC-did-not-produce-a-successful-semantic-report" : "semantic-report-budget-exceeded";
        material["compilerOutput"] = result.err.substr(0, 8192); return material;
    }
    auto report = Json::parse(result.out, nullptr, false);
    if (!report.is_object() || report.value("format", string{}) != "cxc.editor-facts.v1") { material["reason"] = "compiler-output-is-not-cxc.editor-facts.v1"; return material; }
    material["status"] = "collected"; material["sourceText"] = source_text; material["report"] = std::move(report);
    return material;
}
Json collect_analyzer_semantics(const Compiler& compiler, const Path& directory, const Path& source, const Strings& arguments, const string& compile_device) {
    if (compiler.family != "cxc") return {{"status", "unsupported"}, {"compilerExecuted", false}, {"reason", "selected-compiler-is-not-CXC"}};
    return collect_analyzer_semantics(analyzer_semantic_invocation(compiler.exe, arguments, directory, source, compile_device));
}
}
