// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include <iostream>
#include "msvc_abi_component_compatibility.hpp"
#include "native_api_service.hpp"
#include "runner.hpp"
#include "backend_extensions.hpp"
#include "manifest.hpp"
#include "config_patterns.hpp"
#include "native_workflow.hpp"
#include "msvc_incremental.hpp"
#include "msvc_incremental_explain.hpp"
#include "msvc_compile_context_for_editor.hpp"
#include "msvc_link_argument_roles.hpp"
#include "editor_msvc_report_context.hpp"
#include "msvc_project_changed_inputs.hpp"
#include "msvc_dependency_report_merge.hpp"
#include "msvc_cpp2.hpp"
#include "msvc_test.hpp"
#include "cps_project.hpp"
#include "msvc_resource_dependencies.hpp"
#include "msvc_response_import.hpp"
#include "msvc_dependency_report.hpp"
#include "msvc_module_batch_apply.hpp"
#include "msvc_dependency_integration.hpp"
#include "msvc_linker_diagnostic_context.hpp"
#include "msvc_native_diagnostic_links.hpp"
#include "msvc_config_material_roles.hpp"
#include "msvc_runtime_integration.hpp"
#include "msvc_debug_launch_inputs.hpp"
#include "msvc_pdb_artifact_report.hpp"
#include "msvc_library_kind.hpp"
#include "msvc_artifacts.hpp"
#include "cxdap.hpp"
#include <algorithm>
#include <array>
#include <climits>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <string_view>
#include <thread>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace cx::msvc {
namespace {
Json read_input(const Path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) fail("msvc_input", "cannot open the declared MSVC input");
    string text;
    std::array<char, 8192> chunk{};
    while (input) {
        input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const auto size = static_cast<std::size_t>(input.gcount());
        if (size > 16u*1024u*1024u-text.size()) fail("msvc_input", "MSVC input exceeds 16 MiB");
        text.append(chunk.data(), size);
    }
    if (!input.eof()) fail("msvc_input", "cannot read the declared MSVC input");
    try { return Json::parse(text); }
    catch (const Json::exception&) { fail("msvc_input", "MSVC input is not valid JSON"); }
}
Path resolved(const Path& root, const string& value) {
    auto result = path(value);
    return (result.is_absolute() ? result : root/result).lexically_normal();
}
Json from_manifest(const Path& root, const Options& options, const Json* evaluated = nullptr) {
    if (evaluated) {
        for (const auto& dependency : evaluated->value("dependencies", Json::object()))
            if (!cps::project::is_cps_dependency(dependency))
                fail("msvc_project", "workspace dependencies require the workspace MSVC entry");
        return project_input(root, *evaluated, options);
    }
    Project project(root);
    const auto selected = options.selector.empty() ? project.current : options.selector;
    return workspace_input(project, selected, options);
}
void preparation(Json& plan, const Json& input) {
    for (const char* field : {"generators", "materializations", "manifestRequest", "deferredModules", "compileDevice"})
        if (input.contains(field)) plan[field] = input.at(field);
    plan["incremental"] = input.value("incremental", false);
    if (input.contains("generators")) plan["generators"] = generator_plan(path(plan.at("root").get<string>()), input.at("generators"));
    plan["phases"] = Json::array();
    if (input.contains("generators")) plan["phases"].push_back({{"kind", "generators"}, {"requiresAllowTools", true}});
    if (input.value("deferredModules", false)) plan["phases"].push_back({{"kind", "rescan-generated-modules"}});
    if (plan.value("deferredCpp2",false)) {
        plan["phases"].push_back({{"kind","builtin-cpp2-translation"}});
        plan["phases"].push_back({{"kind","cxc-strict-precondition"},{"required",true},
            {"scope","local-hosted-generated-cxx-precondition"},{"msvcTargetProof",false}});
    }
    if (!input.value("materializations", Json::array()).empty()) plan["phases"].push_back({{"kind", "generated-prefix-files"}});
    plan["phases"].push_back({{"kind", "compiler-actions"}});
}
Json assemble_plan(const Path& root, const Json& input, bool syntax_only) {
    if (!input.is_object()) fail("msvc_input", "an MSVC action request must be an object");
    if (input.value("strict", false) || input.value("safety", Json::object()).value("mode", string("legacy")) != "legacy")
        fail("msvc_strict", "MSVC does not provide CXC Strict");
    if (input.value("cpp2", false)) fail("msvc_cpp2", "MSVC does not provide the Cpp2/CXC Strict frontend path");
    auto toolchain = input.contains("descriptor") ? input.at("descriptor") : discover(root,input.value("toolchain",Json::object()));
    if (!toolchain.is_object() || toolchain.value("format", string{}) != "cx-msvc-toolchain/1" || toolchain.value("family", string{}) != "msvc")
        fail("msvc_toolchain", "an MSVC project requires an explicit MSVC toolchain descriptor");
    Json actions = Json::array();
    Json graph = Json::object();
    Json target = Json::object();
    if (input.contains("target")) {
        target = input.at("target");
        const auto directory = resolved(root, target.value("directory", u8(root)));
        target["directory"] = u8(directory);
        target["output"] = u8(resolved(directory, target.at("output").get<string>()));
    }
    if (input.value("deferredModules", false)) {
        if (!input.contains("manifestRequest") || !input.contains("generators")) fail("msvc_modules_source", "deferred module scans require a manifest request and generator plan");
        Json deferred{{"format", "cx-msvc-plan/1"}, {"root", u8(root)}, {"toolchain", toolchain}, {"actions", Json::array()},
            {"mode", syntax_only ? "syntax-only" : "build"}, {"execution", "not-started"},
            {"planning", "awaiting-generated-module-sources"}, {"target", target},
            {"identity", input.value("abi", target.value("abi", Json::object()))},
            {"outputDirectory", u8(resolved(root, input.at("outputDirectory").get<string>()))}, {"strict", "not-provided-by-msvc"}};
        if (input.contains("graph")) deferred["declaredGraph"] = input.at("graph");
        preparation(deferred, input);
        return deferred;
    }
    if (has_cpp2_stages(input)) {
        if (!input.contains("outputDirectory")) fail("msvc_cpp2","a Cpp2 staged project requires an identity output directory");
        auto request=input; request["descriptor"]=toolchain;
        Json deferred{{"format","cx-msvc-plan/1"},{"root",u8(root)},{"toolchain",toolchain},{"actions",Json::array()},
            {"mode",syntax_only?"syntax-only":"build"},{"execution","not-started"},
            {"planning","awaiting-cpp2-strict-preconditions"},{"deferredCpp2",true},{"cpp2FrontendRequest",request},
            {"cpp2Stages",cpp2_stage_plan(root,request)},{"target",target},
            {"identity",input.value("abi",target.value("abi",Json::object()))},
            {"outputDirectory",u8(resolved(root,input.at("outputDirectory").get<string>()))},
            {"strict","cxc-hosted-precondition-pending"}};
        if (input.contains("graph")) deferred["declaredGraph"]=input.at("graph");
        preparation(deferred,input);
        return deferred;
    }
    if (input.contains("modules")) {
        if (input.contains("graph")) fail("msvc_graph", "module projects belong inside their graph package");
        auto module_request = input.at("modules");
        module_request["directory"] = u8(resolved(root, module_request.value("directory", u8(root))));
        module_request["syntaxOnly"] = syntax_only;
        auto module_plan = module_actions(toolchain,module_request);
        for (const auto& action : module_plan.at("actions")) actions.push_back(action);
    }
    if (input.contains("graph")) {
        auto declaration = input.at("graph");
        declaration["directory"] = u8(resolved(root, declaration.value("directory", u8(root))));
        declaration["syntaxOnly"] = syntax_only;
        declaration["incremental"] = input.value("incremental", false);
        graph = native_graph(toolchain,declaration);
        if (graph.is_array()) for (const auto& action : graph) actions.push_back(action);
        else if (graph.contains("actions")) for (const auto& action : graph.at("actions")) actions.push_back(action);
        else fail("msvc_graph", "native graph did not return an action sequence");
    } else {
        for (auto unit : input.value("units",Json::array())) {
            if (syntax_only && unit.value("pch", Json::object()).value("mode", string{}) == "create" &&
                !unit.value("pchDeclaredSource",false)) continue;
            if (syntax_only && unit.contains("pch")) {
                if (unit.at("pch").value("forceInclude", false)) {
                    if (!unit.contains("forceIncludes")) unit["forceIncludes"] = Json::array();
                    unit["forceIncludes"].push_back(unit.at("pch").at("header"));
                }
                unit.erase("pch");
            }
            unit["syntaxOnly"] = syntax_only;
            unit["directory"] = u8(resolved(root, unit.value("directory", u8(root))));
            actions.push_back(compile_action(toolchain,unit));
        }
        if (!syntax_only && !target.empty()) for (const auto& action : link_actions(toolchain,target)) actions.push_back(action);
    }
    Json result{{"format","cx-msvc-plan/1"},{"root",u8(root)},
                {"toolchain",toolchain},{"actions",actions},{"mode",syntax_only ? "syntax-only" : "build"},
                {"execution","not-started"},{"strict","not-provided-by-msvc"}};
    if (!target.empty()) result["target"] = std::move(target);
    if (!graph.empty()) {
        result["graph"] = graph;
        result["target"] = graph.at("target");
    }
    if (result.contains("target") && result.at("target").contains("runtimeStage"))
        result["runtimeStaging"] = runtime_stage_request(result.at("target"));
    if (actions.empty()) fail("msvc_input", syntax_only ? "no C/C++ units were declared for syntax checking" : "no MSVC actions were declared");
    Json identity = result.contains("target") ? result.at("target").value("abi", Json::object()) : Json::object();
    for (const auto& action : actions) {
        const auto facts = action.value("metadata", Json::object()).value("abi", Json::object());
        if (facts.empty()) continue;
        if (identity.empty()) identity = facts;
        if (!graph.empty() || !result.contains("target")) continue;
        for (const char* field : {"family", "target", "toolsetVersion", "sdkVersion", "runtime", "configuration"})
            if (identity.contains(field) && (!facts.contains(field) || identity.at(field) != facts.at(field)))
                fail("msvc_abi", string("compile and link target differ in ") + field);
    }
    result["identity"] = identity;
    if (input.contains("outputDirectory")) result["outputDirectory"] = u8(resolved(root, input.at("outputDirectory").get<string>()));
    else {
        auto component = [](const string& value) {
            if (value.empty()) return string("unspecified");
            if (path(value).has_parent_path() || value == "." || value == ".." || value.find_first_of("\\/:\r\n") != string::npos)
                fail("msvc_identity", "invalid output identity component");
            return value;
        };
        const auto directory = root / ".cx" / "msvc" /
            path(component(toolchain.value("toolsetVersion", string{}))) /
            path(component(toolchain.value("sdkVersion", string{}))) /
            path(component(toolchain.value("target", string{}))) /
            path(component(identity.value("runtime", string{}))) /
            path(component(identity.value("configuration", string{}))) / "actions";
        result["outputDirectory"] = u8(directory);
    }
    preparation(result, input);
    result["debugArtifacts"] = pdb_artifact_report(result);
    return result;
}
#ifdef _WIN32
std::wstring wide(const string& input) {
    if (input.find('\0') != string::npos || input.size() > static_cast<std::size_t>(INT_MAX)) fail("msvc_environment","invalid child environment string");
    if (input.empty()) return {};
    const auto count = MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input.data(),static_cast<int>(input.size()),nullptr,0);
    if (!count) fail("msvc_environment","child environment is not UTF-8");
    std::wstring output(static_cast<std::size_t>(count),L'\0');
    if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,input.data(),static_cast<int>(input.size()),output.data(),count)) fail("msvc_environment","cannot encode child environment");
    return output;
}
struct EnvironmentLess {
    bool operator()(const std::wstring& a,const std::wstring& b) const {
        return CompareStringOrdinal(a.data(),static_cast<int>(a.size()),b.data(),static_cast<int>(b.size()),TRUE)==CSTR_LESS_THAN;
    }
};
struct Handle { HANDLE value=nullptr; ~Handle(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);} };
int launch(const Json& action, string* captured = nullptr, bool* truncated = nullptr,
           string* separate_errors = nullptr, bool* errors_truncated = nullptr, std::uint32_t* native_exit_code = nullptr) {
    const auto program = path(action.at("program").get<string>());
    const auto directory = path(action.at("directory").get<string>());
    const auto arguments = action.at("arguments").get<Strings>();
    auto command_line = win_command_line(program, arguments);
    if (command_line.size() >= 32760) fail("msvc_arguments", "this action exceeds the Windows command line limit");
    std::map<std::wstring, std::wstring, EnvironmentLess> environment;
    const auto inherited = GetEnvironmentStringsW();
    if (!inherited) fail("msvc_environment", "cannot read the inherited child environment");
    for (auto entry = inherited; *entry;) {
        std::wstring value(entry);
        const auto split = value.find(L'=', value.starts_with(L'=') ? 1 : 0);
        if (split != std::wstring::npos) environment[value.substr(0, split)] = value.substr(split + 1);
        entry += value.size() + 1;
    }
    FreeEnvironmentStringsW(inherited);
    for (const auto& [key, value] : action.value("environment", Json::object()).items()) {
        if (key.empty() || key.find('=') != string::npos || !value.is_string())
            fail("msvc_environment", "invalid child environment entry");
        environment[wide(key)] = wide(value.get<string>());
    }
    std::vector<wchar_t> block;
    for (const auto& [key, value] : environment) {
        block.insert(block.end(), key.begin(), key.end()); block.push_back(L'=');
        block.insert(block.end(), value.begin(), value.end()); block.push_back(L'\0');
    }
    block.push_back(L'\0'); if (block.size() == 1) block.push_back(L'\0');
    for (const auto& output : action.value("outputs", Json::array())) {
        const auto parent = path(output.get<string>()).parent_path();
        if (!parent.empty()) fs::create_directories(parent);
    }
    Handle reader, writer, error_reader, error_writer;
    if (captured) {
        SECURITY_ATTRIBUTES attributes{}; attributes.nLength = sizeof(attributes); attributes.bInheritHandle = TRUE;
        if (!CreatePipe(&reader.value, &writer.value, &attributes, 0) ||
            !SetHandleInformation(reader.value, HANDLE_FLAG_INHERIT, 0))
            fail("msvc_process", "cannot create a compiler output pipe");
    }
    if (separate_errors) {
        SECURITY_ATTRIBUTES attributes{}; attributes.nLength = sizeof(attributes); attributes.bInheritHandle = TRUE;
        if (!CreatePipe(&error_reader.value, &error_writer.value, &attributes, 0) ||
            !SetHandleInformation(error_reader.value, HANDLE_FLAG_INHERIT, 0))
            fail("msvc_process", "cannot create a separate test stderr pipe");
    }
    STARTUPINFOW startup{}; startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW; startup.wShowWindow = SW_HIDE;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = captured ? writer.value : GetStdHandle(STD_ERROR_HANDLE);
    startup.hStdError = separate_errors ? error_writer.value : startup.hStdOutput;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(program.c_str(), command_line.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, block.data(), directory.c_str(), &startup, &process))
        fail("msvc_process", "cannot start the declared MSVC action (Win32 " + std::to_string(GetLastError()) + ")");
    Handle running{process.hProcess}, thread{process.hThread};
    std::jthread error_pump;
    if (separate_errors) {
        CloseHandle(error_writer.value); error_writer.value = nullptr;
        try { error_pump = std::jthread([&] {
            constexpr std::size_t maximum = 65536;
            std::array<char, 8192> bytes{};
            DWORD count = 0; bool retaining = true; BOOL read = FALSE;
            while ((read = ReadFile(error_reader.value, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr)) && count) {
                const auto remaining = maximum - std::min(maximum, separate_errors->size());
                const auto retained = retaining ? std::min(remaining, static_cast<std::size_t>(count)) : 0;
                try { separate_errors->append(bytes.data(), retained); }
                catch (...) { retaining = false; if (errors_truncated) *errors_truncated = true; }
                if (retained < count && errors_truncated) *errors_truncated = true;
            }
            if (!read && GetLastError() != ERROR_BROKEN_PIPE && errors_truncated) *errors_truncated = true;
        }); } catch (const std::exception&) {
            TerminateProcess(running.value, 1); WaitForSingleObject(running.value, INFINITE);
            fail("msvc_process", "cannot start separate test stderr capture");
        }
    }
    if (captured) {
        CloseHandle(writer.value); writer.value = nullptr;
        const std::size_t maximum = (separate_errors ? 16u : 8u) * 1024 * 1024;
        std::array<char, 8192> bytes{};
        DWORD count = 0; bool retaining = true; BOOL read = FALSE;
        while ((read = ReadFile(reader.value, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr)) && count) {
            const auto remaining = maximum - std::min(maximum, captured->size());
            const auto retained = retaining ? std::min(remaining, static_cast<std::size_t>(count)) : 0;
            try { captured->append(bytes.data(), retained); }
            catch (...) {
                if (!separate_errors) throw;
                retaining = false; if (truncated) *truncated = true;
            }
            if (retained < count && truncated) *truncated = true;
        }
        if (separate_errors && !read && GetLastError() != ERROR_BROKEN_PIPE && truncated) *truncated = true;
    }
    if (WaitForSingleObject(running.value, INFINITE) != WAIT_OBJECT_0) {
        TerminateProcess(running.value, 1); WaitForSingleObject(running.value, INFINITE);
        fail("msvc_process", "cannot wait for the MSVC action");
    }
    if (error_pump.joinable()) error_pump.join();
    DWORD status = 1;
    if (!GetExitCodeProcess(running.value, &status)) fail("msvc_process", "cannot read the MSVC exit status");
    if (native_exit_code) *native_exit_code = status;
    return status > static_cast<DWORD>(INT_MAX) ? 1 : static_cast<int>(status);
}
#else
int launch(const Json&, string* = nullptr, bool* = nullptr, string* = nullptr, bool* = nullptr, std::uint32_t* = nullptr) {
    fail("msvc_host", "MSVC execution requires a native Windows host");
}
#endif

FileObservation file_observation(const string& name) {
    FileObservation result; result.path = name;
    std::error_code error;
    const auto file = path(name);
    result.exists = fs::is_regular_file(file, error) && !error && !fs::is_symlink(file, error) && !error;
    if (result.exists) {
        result.size = fs::file_size(file, error);
        if (!error) result.mtime_ticks = static_cast<std::int64_t>(fs::last_write_time(file, error).time_since_epoch().count());
        if (error) { result.exists = false; result.size = 0; result.mtime_ticks = 0; }
    }
    return result;
}
ActionObservation observe_action(const Json& action, const Json& identity, const Strings& dependencies) {
    ActionObservation result;
    result.toolset = identity.value("toolsetVersion", string{}); result.sdk = identity.value("sdkVersion", string{});
    result.target = identity.value("target", string{}); result.configuration = identity.value("configuration", string{});
    result.runtime = identity.value("runtime", string{});
    result.argv = action.at("arguments").get<Strings>(); result.argv.insert(result.argv.begin(), action.at("program").get<string>());
    result.environment = action.value("environment", Json::object()).get<std::map<string, string>>();
    std::set<string> inputs;
    inputs.insert(action.at("program").get<string>());
    for (const auto& input : action.at("inputs")) inputs.insert(input.get<string>());
    inputs.insert(dependencies.begin(), dependencies.end());
    for (const auto& input : inputs) result.inputs.push_back(file_observation(input));
    for (const auto& output : action.at("outputs")) result.outputs.push_back(file_observation(output.get<string>()));
    const auto source = action.value("metadata", Json::object()).value("source", string{});
    if (!source.empty()) result.sources.push_back(source);
    return result;
}
Json read_action_state(const Path& file) {
    try { if (fs::is_regular_file(file) && !fs::is_symlink(file)) return Json::parse(read(file)); }
    catch (const std::exception&) {}
    return Json::object();
}
std::optional<ActionObservation> previous_action(const Json& state) {
    try {
        const auto& value = state.at("observation");
        ActionObservation result;
        result.toolset = value.at("toolset").get<string>(); result.sdk = value.at("sdk").get<string>(); result.target = value.at("target").get<string>();
        result.configuration = value.at("configuration").get<string>(); result.runtime = value.at("runtime").get<string>();
        result.argv = value.at("argv").get<Strings>(); result.environment = value.value("environment", Json::object()).get<std::map<string, string>>();
        result.sources = value.at("sources").get<Strings>(); result.successful = value.at("successful").get<bool>();
        auto files = [](const Json& values, std::vector<FileObservation>& output) {
            for (const auto& file : values) output.push_back({file.at("path").get<string>(), file.at("exists").get<bool>(), file.at("size").get<std::uint64_t>(), file.at("mtime_ticks").get<std::int64_t>()});
        };
        files(value.at("inputs"), result.inputs); files(value.at("outputs"), result.outputs);
        return result;
    } catch (const std::exception&) { return std::nullopt; }
}
Json materialize_prefixes(const Path& root, const Json& files) {
    Json result = Json::array();
    for (const auto& record : files) {
        const auto file = resolved(root, record.at("path").get<string>());
        const auto relative = file.lexically_relative(root / ".cx" / "msvc");
        if (relative.empty() || relative.is_absolute()) fail("msvc_materialization", "generated prefix must stay in the MSVC identity directory");
        for (const auto& part : relative) if (part == "..") fail("msvc_materialization", "generated prefix escapes the MSVC identity directory");
        auto current = root;
        for (const auto& part : file.parent_path().lexically_relative(root)) {
            current /= part;
            if (!fs::exists(current)) fs::create_directory(current);
            if (!fs::is_directory(current) || fs::is_symlink(current)) fail("msvc_materialization", "generated prefix parent must be an ordinary directory");
#ifdef _WIN32
            const auto attributes = GetFileAttributesW(current.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) fail("msvc_materialization", "generated prefix parent traverses a reparse point");
#endif
        }
        if (fs::is_symlink(file) || (fs::exists(file) && !fs::is_regular_file(file))) fail("msvc_materialization", "generated prefix must be an ordinary file");
#ifdef _WIN32
        const auto attributes = GetFileAttributesW(file.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) fail("msvc_materialization", "generated prefix is a reparse point");
#endif
        const auto text = record.at("text").get<string>();
        if (text.size() > 32u*1024*1024) fail("msvc_materialization", "generated prefix exceeds 32 MiB");
        const bool changed = !fs::is_regular_file(file) || read(file) != text;
        if (changed) write(file, text);
        result.push_back({{"path", u8(file)}, {"state", changed ? "written" : "unchanged"}});
    }
    return result;
}
Json execute_plan_report(Json plan, const Options& options) {
    if (plan.contains("generators") && !plan.at("generators").at("actions").empty() && !options.allow_tools)
        fail("tools-not-allowed", "MSVC source generation requires --allow-tools");
#ifndef _WIN32
    fail("msvc_host", "MSVC execution requires a native Windows host");
#endif
    const bool checking = plan.value("mode", string("build")) == "syntax-only";
    const auto directory = path(plan.at("outputDirectory").get<string>());
    fs::create_directories(directory);
    Lock lock(directory / "build.lock");
    Json generator_report, prefix_report = Json::array(), cpp2_report = Json::array();
    Cpp2Translations cpp2_translations;
    string phase = "generators";
    try {
        if (plan.contains("generators") && !plan.at("generators").at("actions").empty()) {
            generator_report = run_generators(path(plan.at("root").get<string>()), plan.at("generators"), options);
            if (!generator_report.value("ok", false)) fail("msvc_generator_failed", "a source generator failed; compiler actions were not started");
        }
        if (plan.value("deferredModules", false)) {
            phase = "module-rescan";
            const auto request = rebuild_manifest_input(path(plan.at("root").get<string>()), plan.at("manifestRequest"), options);
            plan = make_plan(path(plan.at("root").get<string>()), request, checking);
        }
        if (plan.value("deferredCpp2",false)) {
            phase="cpp2-translate-strict";
            const auto root=path(plan.at("root").get<string>());
            const auto prepared=prepare_cpp2_stages(root,plan.at("cpp2FrontendRequest"),options,cpp2_report,cpp2_translations);
            plan=make_plan(root,prepared,checking);
        }
        phase = "generated-prefix-files";
        prefix_report = materialize_prefixes(path(plan.at("root").get<string>()), plan.value("materializations", Json::array()));
    } catch (const internal::Failure& error) {
        Json report{{"format", checking ? "cx-msvc-check/1" : "cx-msvc-build/1"}, {"success", false}, {"status", 1},
            {"execution", "failed"}, {"phase", phase}, {"mode", plan.at("mode")}, {"actions", Json::array()},
            {"producedOutputs", Json::array()}, {"error", {{"code", error.code}, {"message", error.what()}}},
            {"generators", generator_report}, {"generatedText", prefix_report}, {"cpp2Frontends",cpp2_report}};
        if (!error.diagnostics.empty()) report["diagnostics"]=error.diagnostics;
        if (plan.contains("target")) report["target"] = plan.at("target");
        report["identity"] = plan.at("identity");
        report["materialRoles"] = config_material_roles(plan, report);
        write(directory / (checking ? "check-report.json" : "build-report.json"), report.dump(2) + "\n");
        return report;
    }
    const auto database_file = directory / (checking ? "compile_commands.syntax.json" : "compile_commands.json");
    write(database_file, compilation_database(plan).at("commands").dump(2) + "\n");
    const auto responses = directory / "responses";
    fs::create_directories(responses);
    Json completed = Json::array(), produced = Json::array(), reused = Json::array();
    std::map<string,MaterialIncrementalDecision> material_decisions;
    int status = 0;
    std::size_t index = 0;
    for (const auto& original : plan.at("actions")) {
        const auto action_index = index++;
        const auto metadata = original.value("metadata", Json::object());
        const bool incremental = metadata.value("incremental", plan.value("incremental", false));
        const auto state_file = directory / "state" / ((checking ? "check-" : "build-") + std::to_string(action_index) + ".json");
        Json old_state = incremental ? read_action_state(state_file) : Json::object();
        Json row{{"kind", original.at("kind")}, {"outputs", original.at("outputs")},
                 {"package", original.value("metadata", Json::object()).value("package", string{})},
                 {"actionIndex", action_index}};
        if (metadata.contains("cpp2Translation")) row["cpp2Translation"]=metadata.at("cpp2Translation");
        if (status) {
            row["execution"] = "skipped"; row["reason"] = "an earlier action failed";
            completed.push_back(std::move(row)); continue;
        }
        try {
            if (incremental) {
                Strings dependencies;
                try { dependencies = old_state.value("dependencyInputs", Strings{}); }
                catch (const Json::exception&) { old_state = Json::object(); }
                const auto previous = previous_action(old_state);
                if (!previous) old_state = Json::object();
                const auto current = observe_action(original, metadata.value("abi", plan.at("identity")), dependencies);
                const auto evaluated = incremental_material_decision(plan, action_index, previous, current,
                    old_state, completed, options.force);
                material_decisions.emplace(std::to_string(action_index),evaluated);
                const auto& decision = evaluated.decision;
                row["incremental"] = evaluated.explanation;
                if (!decision.rebuild) {
                    row["execution"] = "reused"; row["status"] = 0;
                    if(old_state.contains("dependencyContext")) row["dependencyContext"]=old_state.at("dependencyContext");
                    if(old_state.contains("sourceDependencies")) row["sourceDependencies"]=old_state.at("sourceDependencies");
                    for (const auto& output : original.at("outputs")) reused.push_back(output);
                    completed.push_back(std::move(row)); continue;
                }
            }
            Json action = response_action(original, responses / ("action-" + std::to_string(action_index) + ".rsp"));
            string messages; bool truncated = false;
            const int compiler_status = launch(action, &messages, &truncated);
            row["status"] = compiler_status;
            row["execution"] = compiler_status ? "failed" : "completed";
            row["text"] = messages; row["outputTruncated"] = truncated;
            row["diagnostics"] = diagnostics(messages, path(action.at("directory").get<string>()));
            try {
                NativeDiagnosticContext context;
                context.directory=path(action.at("directory").get<string>());
                if(metadata.contains("source")) context.unit=path(metadata.at("source").get<string>());
                context.target=metadata.value("package",string{});
                if(context.target.empty() && plan.contains("target"))
                    context.target=plan.at("target").value("packageMetadata",Json::object()).value("node",string{});
                for(const auto& link:metadata.value("sourceLinks",Json::array()))
                    context.source_links.push_back({path(link.at("generated").get<string>()),link.at("generatedLine").get<int>(),
                        link.value("generatedColumn",0),path(link.at("original").get<string>()),link.at("originalLine").get<int>(),
                        link.value("originalColumn",0)});
                row["nativeDiagnosticLinks"]=native_diagnostic_links(messages,context);
                row["nativeDiagnosticLinks"]["context"]={{"directory",u8(context.directory)},
                    {"unit",u8(context.unit)},{"target",context.target},{"abi",metadata.value("abi",Json::object())},
                    {"sourceMapping","explicit-exact-coordinates"},{"outputTruncated",truncated},{"actionKind",original.at("kind")}};
                if(metadata.contains("cpp2Translation"))
                    row["nativeDiagnosticLinks"]["context"]["cpp2Translation"]=metadata.at("cpp2Translation");
            } catch(const std::exception& error) {
                row["nativeDiagnosticLinks"]={{"format","cx-msvc-native-diagnostic-links/1"},{"available",false},
                    {"records",Json::array()},{"error",error.what()}};
            }
            if (original.at("kind") == "link" || original.at("kind") == "archive") {
                try { row["linkerContext"] = linker_diagnostic_context(messages, path(action.at("directory").get<string>())); }
                catch (const internal::Failure& error) {
                    row["linkerContext"] = {{"available", false}, {"error", {{"code", error.code}, {"message", error.what()}}}};
                }
            }
            map_cpp2_diagnostics(row["diagnostics"],cpp2_translations,path(action.at("directory").get<string>()));
            if (!messages.empty()) std::cerr << messages;
            if (action.value("metadata", Json::object()).contains("responseFile"))
                row["responseFile"] = action.at("metadata").at("responseFile");
            status = compiler_status;
            if (!status) {
                for (const auto& output : action.at("outputs")) {
                    const auto file = path(output.get<string>());
                    if (!fs::is_regular_file(file) || fs::is_symlink(file))
                        fail("msvc_missing_output", "a successful tool did not produce its declared artifact: " + u8(file));
                    produced.push_back(output);
                }
                if (metadata.contains("dependencyFile")) {
                    row["sourceDependencies"] = source_dependencies(path(metadata.at("dependencyFile").get<string>()), path(action.at("directory").get<string>()));
                    const auto observation=observe_action(original,metadata.value("abi",plan.at("identity")),{});
                    const auto context=action_dependency_context(plan,original,observation);
                    std::optional<DependencyIdentities> previous;
                    try {
                        if(old_state.contains("dependencyIdentities"))
                            previous=old_state.at("dependencyIdentities").get<DependencyIdentities>();
                    } catch(const Json::exception&) { previous.reset(); }
                    row["dependencyContext"]=dependency_context_report(
                        row.at("sourceDependencies").at("dependencyReport"),context,previous);
                }
                if (incremental) {
                    const auto dependencies = row.contains("sourceDependencies")
                        ? incremental_dependency_inputs(row.at("sourceDependencies"), row.value("dependencyContext", Json::object())) : Strings{};
                    auto observation = observe_action(original, metadata.value("abi", plan.at("identity")), dependencies);
                    bool complete = original.at("kind") == "archive" || row.contains("sourceDependencies");
                    if (row.contains("sourceDependencies")) {
                        complete = incremental_dependency_complete(row.at("sourceDependencies"),
                            row.value("dependencyContext", Json::object()));
                    }
                    if(row.contains("dependencyContext")) complete=complete && row.at("dependencyContext").value("complete",false);
                    fs::create_directories(state_file.parent_path());
                    Json persisted{{"format", "cx-msvc-action-state/1"}, {"observation", to_json(observation)},
                        {"dependencyInputs", dependencies}, {"completeDependencies", complete},
                        {"materialContext", action_material_context(plan, action_index)}};
                    if(row.contains("sourceDependencies"))persisted["sourceDependencies"]=row.at("sourceDependencies");
                    if(row.contains("dependencyContext")) {
                        persisted["dependencyContext"]=row.at("dependencyContext");
                        persisted["dependencyIdentities"]=row.at("dependencyContext").at("identities");
                    }
                    write(state_file,persisted.dump(2)+"\n");
                }
            }
        } catch (const internal::Failure& error) {
            status = 1; row["execution"] = "failed";
            row["error"] = {{"code", error.code}, {"message", error.what()}};
        }
        if (status && incremental && old_state.contains("observation")) {
            old_state["observation"]["successful"] = false;
            write(state_file, old_state.dump(2) + "\n");
        }
        completed.push_back(std::move(row));
    }
    Json report{{"format", checking ? "cx-msvc-check/1" : "cx-msvc-build/1"},
                {"mode", plan.at("mode")}, {"success", status == 0}, {"status", status},
                {"execution", status ? "failed" : "completed"}, {"actions", completed},
                {"producedOutputs", produced}, {"compilationDatabase", u8(database_file)},
                {"reusedOutputs", reused},
                {"generators", generator_report}, {"generatedText", prefix_report}, {"cpp2Frontends",cpp2_report},
                {"identity", plan.at("identity")}, {"strict", "not-provided-by-msvc"}};
    report["debugArtifacts"] = pdb_artifact_report(plan);
    for (auto& artifact : report["debugArtifacts"]["artifacts"]) {
        const auto& file = artifact.at("path");
        artifact["state"] = std::find(produced.begin(), produced.end(), file) != produced.end() ? "produced" :
            std::find(reused.begin(), reused.end(), file) != reused.end() ? "reused" : "not-reported-produced";
    }
    if (!cpp2_report.empty()) report["strict"]={{"provider","cxc"},{"mode","strict"},
        {"scope","local-hosted-generated-cxx-precondition"},{"msvcTargetProof",false},
        {"execution","completed"},{"msvcCompilation",status?"failed":"completed"}};
    if (plan.contains("target")) report["target"] = plan.at("target");
    if (plan.contains("graph")) report["dependencyClosure"] = plan.at("graph").at("dependencyClosure");
    if(!checking) report["artifactReport"]=completed_artifact_report(plan,report);
    report["materialRoles"] = config_material_roles(plan, report);
    Json captures=Json::object();
    ChangedInputGraph changed_graph;
    std::map<string,string> output_producers;
    std::vector<ProducerCompletion> completions;
    std::vector<DependencyReportUnit> dependency_reports;
    for(std::size_t i=0;i<plan.at("actions").size();++i) {
        const auto& action=plan.at("actions").at(i);
        const auto id=std::to_string(i);
        changed_graph.actions.push_back(id);
        for(const auto& input:action.value("inputs",Json::array()))if(input.is_string()) {
            const auto spelling=input.get<string>();
            if(const auto producer=output_producers.find(spelling);producer!=output_producers.end())
                changed_graph.edges.push_back({producer->second,id,spelling});
        }
        for(const auto& output:action.value("outputs",Json::array()))if(output.is_string())
            output_producers.emplace(output.get<string>(),id);
        if(i>=completed.size())continue;
        const auto& row=completed.at(i);
        const auto state=row.value("execution",string{});
        completions.push_back({id,state=="reused"?ProducerResult::unchanged:
            state=="failed"?ProducerResult::failed:ProducerResult::unknown,{}});
        if((state=="completed" || state=="reused") && row.contains("sourceDependencies")) {
            Json argv=Json::array({action.at("program")});
            for(const auto& argument:action.at("arguments"))argv.push_back(argument);
            captures[action.value("id",id)]={{"argv",std::move(argv)},{"sourceDependencies",row.at("sourceDependencies")}};
            const auto metadata=action.value("metadata",Json::object());
            const auto& dependencies=row.at("sourceDependencies");
            if(dependencies.contains("dependencyReport"))
                dependency_reports.push_back({metadata.value("package",string{}),
                    metadata.value("configuration",plan.at("identity").value("configuration",string{})),
                    action.value("kind",string{}),path(action.at("directory").get<string>()),
                    dependencies.at("dependencyReport"),path(metadata.value("source",string{}))});
        }
    }
    report["editorCompileContexts"]=compile_context_for_editor(plan,captures,report);
    report["nativeToolchainContexts"]=editor::msvc_report_native_toolchain_rows(report);
    Json link_contexts=Json::array();
    for(const auto& action:plan.at("actions")) {
        if(action.value("kind",string{})!="link" || !action.contains("arguments") || !action.at("arguments").is_array()) continue;
        const auto args=action.at("arguments").get<std::vector<std::string>>();
        Json roles=Json::array();
        for(const auto& role:classify_msvc_link_arguments(args)) {
            const char* names[]={"output","library","search-path","debug-pdb","dependency","machine-runtime","other"};
            roles.push_back({{"role",names[static_cast<std::size_t>(role.role)]},{"index",role.index},
                {"spelling",role.spelling},{"value",role.value},{"missingValue",role.missing_value}});
        }
        link_contexts.push_back({{"action",action.value("id",string{})},{"roles",std::move(roles)}});
    }
    report["linkArgumentRoles"]=std::move(link_contexts);
    report["mergedDependencyReports"]=merge_dependency_reports(dependency_reports);
    const auto changed=explain_project_changed_inputs(changed_graph,material_decisions,completions);
    Json changes=Json::array();
    for(const auto& action:changed.actions) {
        Json reasons=Json::array();
        for(const auto& reason:action.reasons)reasons.push_back({{"kind",reason.kind},{"path",reason.path},{"producer",reason.producer},{"detail",reason.detail}});
        changes.push_back({{"action",action.action},{"status",action.status==ChangedInputStatus::affected?"affected":
            action.status==ChangedInputStatus::unaffected?"unaffected":"unknown"},{"reasons",std::move(reasons)}});
    }
    report["changedInputs"]={{"actions",std::move(changes)},{"graphIssues",changed.graph_issues}};
    write(directory / (checking ? "check-report.json" : "build-report.json"), report.dump(2) + "\n");
    return report;
}
int execute_plan(const Json& plan, const Options& options) {
    const auto report = execute_plan_report(plan, options);
    std::cout << report.dump(2) << '\n';
    return report.at("status").get<int>();
}
int execute_run(const Json& plan, const Strings& arguments, const Options& options) {
    if (!plan.contains("target")) fail("msvc_run", "run requires an explicit executable target");
    (void)run_action(plan.at("toolchain"), plan.at("target"), arguments);
    const auto built = execute_plan_report(plan, options);
    Json report{{"format", "cx-msvc-run/1"}, {"build", built}, {"target", built.value("target", plan.at("target"))},
                {"run", {{"execution", "not-started"}}}, {"status", built.at("status")}, {"success", false}};
    if (built.at("success").get<bool>()) {
        try {
            auto target = built.value("target", plan.at("target"));
            report["runtimeStaging"] = stage_run_runtime(target);
            if (!report.at("runtimeStaging").value("ok", false)) {
                report["run"] = {{"execution", "not-started"}, {"reason", "declared runtime DLL staging failed"}};
                report["status"] = 1;
                std::cout << report.dump(2) << '\n';
                return 1;
            }
            report["target"] = target;
            auto application = run_action(plan.at("toolchain"), target, arguments);
            internal::ProcessResult service_execution{};
            Json worker_report;
            int status;
            if(options.api_service){
                application["arguments"]=options.api_service->arguments;
                const auto executable=path(application.at("program").get<string>());
                const auto directory=path(application.at("directory").get<string>());
                const auto [program,argv]=job_command(executable,options.api_service->arguments,directory,options);
                service_execution=native_api_service_process(executable,program,argv,directory,options,
                    application.at("environment").get<std::map<string,string>>(), &worker_report);
                status=service_execution.status;
            }else status=execute_action(application);
            report["run"] = {{"execution", "completed"}, {"status", status}};
            if(options.api_service){
                report["run"]["service"]=native_api_service_report(*options.api_service);
                if (!worker_report.is_null()) report["run"]["service"]["workerGroup"]=std::move(worker_report);
                if(options.json){report["run"]["stdout"]=service_execution.out;report["run"]["stderr"]=service_execution.err;}
            }
            if (built.value("target", plan.at("target")).contains("api")) {
                report["run"]["api"] = built.value("target", plan.at("target")).at("api");
                report["run"]["arguments"] = application.at("arguments");
            }
            report["status"] = status; report["success"] = status == 0;
        } catch (const internal::Failure& error) {
            report["run"] = {{"execution", "failed"}, {"error", {{"code", error.code}, {"message", error.what()}}}};
            report["status"] = 1;
        }
    }
    std::cout << report.dump(2) << '\n';
    return report.at("status").get<int>();
}
int execute_debug(const Json& plan, const Options& options) {
    if (!plan.contains("target")) fail("msvc_debug", "debug requires an explicit executable target");
    if (!options.target_root.empty()) fail("msvc_debug", "native debugging requires a matching local target");
    (void)debug_launch_inputs(plan.at("toolchain"), plan.at("target"), options.passthrough);
    const auto backend = options.debug_backend.empty() ? string("cxdbg") : options.debug_backend;
    if (backend != "cxdbg" && backend != "gdb" && backend != "lldb") fail("msvc_debug", "choose cxdbg, gdb or lldb explicitly");
    const auto built = execute_plan_report(plan, options);
    Json report{{"format", "cx-msvc-debug/1"}, {"backend", backend}, {"build", built}, {"status", built.at("status")},
        {"debug", {{"execution", "not-started"}}}};
    if (built.at("success").get<bool>()) {
        try {
            auto target = built.value("target", plan.at("target"));
            report["runtimeStaging"] = stage_run_runtime(target);
            if (report.at("runtimeStaging").value("ok", false)) {
                const auto inputs = debug_launch_inputs(plan.at("toolchain"), target, options.passthrough);
                report["launch"] = inputs;
                int status;
                if (backend == "cxdbg") status = debug::cxdbg_cli(debug_launch_options(inputs));
                else {
                    auto action = run_action(plan.at("toolchain"), target, options.passthrough);
                    Strings argv = backend == "gdb" ? Strings{"-nx", "--args", action.at("program").get<string>()} : Strings{"--", action.at("program").get<string>()};
                    for (const auto& argument : action.at("arguments")) argv.push_back(argument.get<string>());
                    action["program"] = u8(tool(backend)); action["arguments"] = std::move(argv);
                    status = execute_action(action);
                }
                report["status"] = status; report["debug"] = {{"execution", "completed"}, {"status", status}};
            } else {
                report["status"] = 1; report["debug"]["reason"] = "declared runtime DLL staging failed";
            }
        } catch (const internal::Failure& error) {
            report["status"] = 1; report["debug"] = {{"execution", "failed"}, {"error", {{"code", error.code}, {"message", error.what()}}}};
        }
    }
    report["success"] = report.at("status") == 0;
    write(path(plan.at("outputDirectory").get<string>()) / "debug-report.json", report.dump(2) + "\n");
    if (options.json) std::cout << report.dump(2) << '\n';
    return report.at("status").get<int>();
}
int execute_tests(const Json& plan, const Options& options) {
    const auto invocations = cx_test_invocations(plan, options);
    if (options.action == "list") {
        const auto report = cx_test_list(plan, invocations);
        if (options.json) std::cout << report.dump(2, ' ', false, Json::error_handler_t::replace) << '\n';
        else for (const auto& invocation : invocations) std::cout << invocation.id << "  configured cx-test runner target\n";
        return 0;
    }
    const auto built = execute_plan_report(plan, options);
    std::vector<CxTestExecution> executions;
    if (built.at("success").get<bool>()) {
        auto actual_plan = plan;
        if (built.contains("target")) actual_plan["target"] = built.at("target");
        for (const auto& invocation : cx_test_invocations(actual_plan, options)) {
            CxTestExecution execution; execution.invocation = invocation;
            try {
                std::uint32_t native_exit_code = 0;
                execution.process.status = launch(invocation.action, &execution.process.out, &execution.stdout_truncated,
                                                   &execution.process.err, &execution.stderr_truncated, &native_exit_code);
                execution.native_exit_code = native_exit_code;
            } catch (const internal::Failure& error) {
                execution.process.status = 1;
                execution.process.err = "cx[" + error.code + "] " + error.what();
            }
            executions.push_back(std::move(execution));
        }
    }
    const auto report = cx_test_report(built, executions);
    if (options.json) std::cout << report.dump(2, ' ', false, Json::error_handler_t::replace) << '\n';
    else {
        if (!built.at("success").get<bool>()) std::cerr << "cx[test-runner] MSVC build failed with status " << built.at("status").dump() << "; no test executable was started\n";
        for (const auto& [id, runner] : report.at("unitRunners").items()) {
            if (!runner.at("problem").get_ref<const string&>().empty()) std::cerr << "cx[test-runner] " << id << ": " << runner.at("problem").get<string>() << '\n';
            if (!runner.at("stderr").get_ref<const string&>().empty()) std::cerr << runner.at("stderr").get<string>();
        }
        std::cerr << "   Tests  " << report.at("passed").dump() << " passed, " << report.at("failed").dump() << " failed, " << report.at("skipped").dump() << " skipped\n";
    }
    return report.at("status").get<int>();
}
} // namespace

Json make_plan(const Path& root, const Json& input, bool syntax_only) {
    const auto absolute = fs::absolute(root).lexically_normal();
    auto reported = [](Json result) {
        result["materialRoles"] = config_material_roles(result);
        return result;
    };
    if (input.contains("manifest")) {
        for (const auto& [_, requirement] : input.at("manifest").value("dependencies", Json::object()).items())
            if (requirement == "workspace") fail("msvc_project", "a single manifest JSON request cannot resolve workspace dependencies; use the workspace entry or explicit graph");
        Options selected;
        selected.release = input.value("release", false);
        selected.strict = input.value("strict", false); selected.cpp2 = input.value("cpp2", false);
        const auto descriptor = input.contains("descriptor") ? input.at("descriptor") : discover(absolute, input.value("toolchain", Json::object()));
        return reported(assemble_plan(absolute, project_input(absolute, input.at("manifest"), selected, &descriptor, input.value("package", string("app"))), syntax_only));
    }
    return reported(assemble_plan(absolute, input, syntax_only));
}
int execute_action(const Json& action) { return launch(action); }

int project_command(const Path& root,const Json& configuration,const Options& options) {
    if(options.command!="build"&&options.command!="check"&&options.command!="run"&&options.command!="test"&&options.command!="debug") fail("msvc_operation","the project adapter supports build, check, run, debug and explicit cx-test targets");
    auto plan=make_plan(root,from_manifest(root,options,&configuration),options.command=="check");
    if (options.command == "debug" && plan.contains("target")) plan["debugLaunch"] = debug_launch_inputs(plan.at("toolchain"), plan.at("target"), options.passthrough);
    if (options.dry) { std::cout << plan.dump(2) << '\n'; return 0; }
    if(options.command=="test") return execute_tests(plan,options);
    if(options.command=="run") return execute_run(plan,options.passthrough,options);
    if(options.command=="debug") return execute_debug(plan, options);
    return execute_plan(plan,options);
}
int project_command(Project& project, const string& selected, const Options& options) {
    if (options.command != "build" && options.command != "check" && options.command != "run" && options.command != "test" && options.command != "debug")
        fail("msvc_operation", "the workspace MSVC entry supports build, check, run, debug and explicit cx-test targets");
    auto plan = make_plan(project.root, workspace_input(project, selected, options), options.command == "check");
    if (options.command == "debug" && plan.contains("target")) plan["debugLaunch"] = debug_launch_inputs(plan.at("toolchain"), plan.at("target"), options.passthrough);
    if (options.dry) { std::cout << plan.dump(2) << '\n'; return 0; }
    if (options.command == "test") return execute_tests(plan, options);
    if (options.command == "run") return execute_run(plan, options.passthrough, options);
    if (options.command == "debug") return execute_debug(plan, options);
    return execute_plan(plan, options);
}
int command(const Options& options) {
    const auto root=options.msvc_directory.empty()?fs::current_path():fs::absolute(path(options.msvc_directory));
    const auto operation=options.msvc_operation;
    if (operation == "library-kind") {
        if (options.msvc_input.empty()) fail("msvc_input", "library-kind requires --from <explicit local .lib>");
        const auto file = resolved(root, options.msvc_input);
        const auto spelling = u8(file);
        if (spelling.find("://") != string::npos || spelling.starts_with("//") || spelling.starts_with("\\\\")) fail("msvc_input", "library-kind requires an explicit local file");
        auto report = classify_library_file(file); report["source"] = spelling;
        if (!options.out.empty()) write(resolved(root, options.out), report.dump(2) + "\n");
        std::cout << report.dump(2) << '\n'; return report.value("complete", false) ? 0 : 1;
    }
    if (operation == "dependency-report") {
        if (options.msvc_input.empty()) fail("msvc_input", "dependency-report needs --from <local MSVC/P1689 JSON>");
        const auto report = parse_dependency_report(read_input(resolved(root, options.msvc_input)), root);
        if (!options.out.empty()) write(resolved(root, options.out), report.dump(2) + "\n");
        std::cout << report.dump(2) << '\n'; return 0;
    }
    if (operation == "module-batch-dependencies") {
        if (options.msvc_input.empty()) fail("msvc_input", "module-batch-dependencies needs --from <local request JSON>");
        const auto request = read_input(resolved(root, options.msvc_input));
        if (!request.is_object() || !request.contains("units") || !request.contains("report"))
            fail("msvc_input", "module batch request requires units and report");
        const auto report = module_batch_apply(request.at("units"), request.at("report"), root);
        if (!options.out.empty()) write(resolved(root, options.out), report.dump(2) + "\n");
        std::cout << report.dump(2) << '\n'; return report.at("status") == "ready" ? 0 : 1;
    }
    if (operation == "response") {
        if (options.msvc_input.empty()) fail("msvc_input", "response needs --from <explicit local .rsp>");
        const auto report = import_response_arguments(Json::array({"@" + u8(resolved(root, options.msvc_input))}), root);
        if (!options.out.empty()) write(resolved(root, options.out), report.dump(2) + "\n");
        std::cout << report.dump(2) << '\n'; return 0;
    }
    if (operation == "resource-dependencies") {
        if (options.msvc_input.empty()) fail("msvc_input", "resource-dependencies needs --from <local request JSON>");
        const auto request = read_input(resolved(root, options.msvc_input));
        if (!request.is_object() || !request.contains("source") || !request["source"].is_string())
            fail("msvc_input", "Resource dependency request requires source and optional searchDirectories");
        const auto report = resource_dependency_closure(resolved(root, request["source"].get<string>()), request.value("searchDirectories", Json::array()));
        if (!options.out.empty()) write(resolved(root, options.out), report.dump(2) + "\n");
        std::cout << report.dump(2) << '\n'; return report.at("diagnostics").empty() ? 0 : 1;
    }
    if(operation=="dependencies") { if(options.msvc_input.empty()) fail("msvc_input","dependencies needs --from"); std::cout<<source_dependencies(resolved(root,options.msvc_input),root).dump(2)<<'\n'; return 0; }
    if(operation=="diagnostics") {
        if(options.msvc_input.empty()) fail("msvc_input","diagnostics needs --from");
        std::ifstream input(resolved(root,options.msvc_input),std::ios::binary); if(!input) fail("msvc_input","cannot read diagnostics input");
        string text; std::array<char,8192> chunk{}; while(input) { input.read(chunk.data(),static_cast<std::streamsize>(chunk.size())); const auto count=static_cast<std::size_t>(input.gcount()); if(count>16u*1024u*1024u-text.size()) fail("msvc_input","diagnostics input exceeds 16 MiB"); text.append(chunk.data(),count); }
        if(!input.eof()) fail("msvc_input","cannot finish reading diagnostics"); std::cout<<diagnostics(text,root).dump(2)<<'\n'; return 0;
    }
    Json input=options.msvc_input.empty()?Json::object():read_input(resolved(root,options.msvc_input));
    if(operation=="discover") { std::cout<<discover(root,input).dump(2)<<'\n'; return 0; }
    if(operation=="abi") {
        auto report=abi_profile(input);
        if(input.contains("components")) {
            if(!input["components"].is_array() || !input.contains("configuration") ||
               !input["configuration"].is_string() || !input.contains("linkRole") ||
               !input["linkRole"].is_string() ||
               (input.contains("declaredAbi") && !input["declaredAbi"].is_string()))
                fail("msvc_input","ABI component selection requires components, configuration and linkRole");
            report["nativeComponentSelection"]=native_abi_component_report(
                input["components"].get<std::vector<Json>>(),report,
                input["configuration"].get<string>(),input["linkRole"].get<string>(),
                input.value("declaredAbi",string{}));
        }
        std::cout<<report.dump(2)<<'\n';
        return 0;
    }
    if(operation=="debug-config") { const auto tc=input.contains("descriptor")?input.at("descriptor"):discover(root,input.value("toolchain",Json::object())); std::cout<<debug_configuration(tc,input.value("target",input)).dump(2)<<'\n'; return 0; }
    if (operation == "pdb-report" && input.value("format", string{}) == "cx-msvc-plan/1") {
        const auto report = pdb_artifact_report(input);
        if (!options.out.empty()) write(resolved(root, options.out), report.dump(2) + "\n");
        std::cout << report.dump(2) << '\n'; return 0;
    }
    if(operation!="plan"&&operation!="build"&&operation!="check"&&operation!="run"&&operation!="run-plan"&&operation!="debug"&&operation!="debug-plan"&&operation!="pdb-report"&&operation!="compdb") fail("msvc_operation","unknown MSVC operation");
    if(options.msvc_input.empty()) input=from_manifest(root,options);
    else if (input.contains("manifest") && !input.contains("release")) input["release"] = options.release;
    const bool checking = operation == "check" || ((operation == "plan" || operation == "compdb") && input.value("mode", string("build")) == "syntax-only");
    auto plan=make_plan(root,input,checking);
    if (operation == "pdb-report") {
        const auto report = pdb_artifact_report(plan);
        if (!options.out.empty()) write(resolved(root, options.out), report.dump(2) + "\n");
        std::cout << report.dump(2) << '\n'; return 0;
    }
    if(operation=="plan" || options.dry) {
        if (!options.out.empty()) write(resolved(root, options.out), plan.dump(2) + "\n");
        std::cout<<plan.dump(2)<<'\n'; return 0;
    }
    if(operation=="compdb") {
        if (plan.value("deferredModules", false)) fail("msvc_compdb_deferred", "generated module sources must be materialized before exporting a complete compilation database; build writes the resolved database");
        if (plan.value("deferredCpp2",false)) fail("msvc_compdb_deferred","Cpp2 translation and its required CXC Strict precondition must complete before exporting replayable generated-C++ commands; build/check writes the resolved database");
        const auto database = compilation_database(plan);
        if (!options.out.empty()) write(resolved(root, options.out), database.at("commands").dump(2) + "\n");
        std::cout<<database.dump(2)<<'\n'; return 0;
    }
    if(operation=="run-plan") {
        if (!plan.contains("target")) fail("msvc_run", "run-plan requires an explicit executable target");
        std::cout<<run_action(plan.at("toolchain"), plan.at("target"), options.passthrough).dump(2)<<'\n'; return 0;
    }
    if(operation=="run") return execute_run(plan,options.passthrough,options);
    if(operation=="debug-plan") {
        if (!plan.contains("target")) fail("msvc_debug", "debug-plan requires an explicit application target");
        const auto launch = debug_launch_inputs(plan.at("toolchain"), plan.at("target"), options.passthrough);
        if (!options.out.empty()) write(resolved(root, options.out), launch.dump(2) + "\n");
        std::cout << launch.dump(2) << '\n'; return 0;
    }
    if(operation=="debug") return execute_debug(plan, options);
    return execute_plan(plan,options);
}
} // namespace cx::msvc

