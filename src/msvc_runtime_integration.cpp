// SPDX-License-Identifier: Apache-2.0
#include "msvc_runtime_integration.hpp"
#include "msvc_runtime_dll_stage.hpp"
#include "msvc_pe_runtime_selection.hpp"
#include "msvc_pe_imports.hpp"
#include <fstream>
#include <algorithm>
#include <cctype>
#include <map>
namespace cx::msvc {
namespace {
Path local(const Json& value, const Path& base, const char* field) {
    if (!value.is_string() || value.get_ref<const string&>().empty()) fail("msvc_runtime_stage", string(field) + " requires an explicit local path");
    const auto text = value.get<string>();
    if (text.find('\0') != string::npos || text.find("://") != string::npos || text.starts_with("//") || text.starts_with("\\\\"))
        fail("msvc_runtime_stage", string(field) + " must be a local path");
    auto selected = path(text);
    if (selected.has_root_name() && !selected.is_absolute()) fail("msvc_runtime_stage", string(field) + " cannot be drive-relative");
    return (selected.is_absolute() ? selected : base / selected).lexically_normal();
}

string pe_architecture(debug::PeArchitecture architecture) {
    switch (architecture) {
    case debug::PeArchitecture::x86: return "x86";
    case debug::PeArchitecture::x64: return "x64";
    case debug::PeArchitecture::arm: return "arm";
    case debug::PeArchitecture::arm64: return "arm64";
    default: return {};
    }
}

PeImportInfo artifact_imports(const Path& program) {
    std::ifstream stream(program, std::ios::binary | std::ios::ate);
    if (!stream) fail("msvc_runtime_stage", "cannot open built PE artifact: " + u8(program));
    const auto size = stream.tellg();
    constexpr std::streamoff max_bytes = 256 * 1024 * 1024;
    if (size < 0 || size > max_bytes) fail("msvc_runtime_stage", "PE artifact exceeds the import metadata bound");
    string bytes(static_cast<std::size_t>(size), '\0');
    stream.seekg(0);
    if (!stream || (!bytes.empty() && !stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))))
        fail("msvc_runtime_stage", "cannot read built PE artifact: " + u8(program));
    auto parsed = parse_pe_imports(bytes);
    if (!parsed) fail("msvc_runtime_stage", parsed.error);
    return std::move(*parsed.info);
}
}
Json runtime_stage_request(const Json& target) {
    Json result{{"format", "cx-msvc-runtime-stage-request/1"}, {"enabled", false}, {"files", Json::array()}};
    if (!target.contains("runtimeStage")) return result;
    if (target.value("kind", string{}) != "app") fail("msvc_runtime_stage", "runtime-stage belongs to an application run target");
    const auto& settings = target.at("runtimeStage");
    if (!settings.is_object()) fail("msvc_runtime_stage", "runtimeStage must be an explicit object");
    const auto root = fs::absolute(path(target.value("directory", string(".")))).lexically_normal();
    const auto program = local(target.at("output"), root, "output");
    auto destination = program.parent_path();
    if (settings.contains("directory")) destination = local(settings.at("directory"), root, "runtime-stage.directory");
    if (settings.contains("replace") && !settings.at("replace").is_boolean()) fail("msvc_runtime_stage", "runtime-stage.replace must be boolean");
    result["enabled"] = true; result["directory"] = u8(destination); result["replace"] = settings.value("replace", false);
    const auto declarations = target.value("runtimeDllDeclarations", Json::array());
    if (!declarations.is_array()) fail("msvc_runtime_stage", "runtimeDllDeclarations must be an array");
    if (!declarations.empty()) {
        for (const auto& row : declarations) {
            if (!row.is_object() || !row.contains("source") || !row.contains("dependency") || !row.at("dependency").is_string() || row.at("dependency").get_ref<const string&>().empty())
                fail("msvc_runtime_stage", "each runtime DLL needs an explicit source and dependency identity");
            result["files"].push_back({{"source", u8(local(row.at("source"), root, "runtime DLL"))}, {"dependency", row.at("dependency")}});
        }
    } else {
        const auto files = target.value("runtimeFiles", Json::array());
        if (!files.is_array()) fail("msvc_runtime_stage", "runtimeFiles must be an array");
        for (const auto& file : files) result["files"].push_back({{"source", u8(local(file, root, "runtime DLL"))}, {"dependency", target.value("name", string("declared-material"))}});
    }
    if(settings.contains("selection")) {
        const auto& requested=settings.at("selection");
        const auto abi=target.value("abi",Json::object());
        if(!requested.is_object() || abi.value("family",string{})!="msvc" ||
           !abi.contains("target") || !abi.contains("configuration"))
            fail("msvc_runtime_stage","runtime selection requires the actual MSVC target/configuration ABI");
        PeRuntimeSelectionInput input;
        input.architecture=abi.at("target").get<string>(); input.configuration=abi.at("configuration").get<string>();
        const auto names=[&](const char* field,bool required) {
            Strings selected;
            if(!requested.contains(field)) {
                if(required) fail("msvc_runtime_stage",string("runtime selection requires ")+field);
                return selected;
            }
            if(!requested.at(field).is_array()) fail("msvc_runtime_stage",string(field)+" must be an array of DLL names");
            for(const auto& value:requested.at(field)) {
                if(!value.is_string()) fail("msvc_runtime_stage","runtime import names must be strings");
                const auto name=value.get<string>();
                if(name.empty() || name.find_first_of("/\\:\r\n")!=string::npos || name.find('\0')!=string::npos)
                    fail("msvc_runtime_stage","runtime import must name a DLL basename");
                selected.push_back(name);
            }
            return selected;
        };
        input.system_dlls=names("systemDlls",false);
        for(const auto& [field,value]:requested.items())
            if(field!="imports" && field!="systemDlls" && field!="source")
                fail("msvc_runtime_stage","unsupported runtime selection field: "+field);
        const auto source=requested.value("source",string("explicit"));
        if(source=="pe-artifact") {
            if(requested.contains("imports")) fail("msvc_runtime_stage","PE artifact selection supplies its own import names");
            result["selection"]={{"source","pe-artifact"},{"status","deferred"},{"architecture",input.architecture},
                {"configuration",input.configuration},{"systemDlls",input.system_dlls},{"candidates",result.at("files")}};
        } else {
        if(source!="explicit") fail("msvc_runtime_stage","unsupported runtime selection source: "+source);
        input.imports=names("imports",true);
        std::map<string,std::size_t> components;
        for(const auto& file:result.at("files")) {
            const auto dependency=file.at("dependency").get<string>();
            auto [position,inserted]=components.emplace(dependency,input.components.size());
            if(inserted) input.components.push_back({dependency,input.architecture,input.configuration,{},{}});
            auto& component=input.components.at(position->second);
            const auto source=path(file.at("source").get<string>());
            component.imported_dlls.push_back(u8(source.filename()));
            component.runtime_dlls.push_back({source,dependency});
        }
        const auto selected=select_pe_runtime_dlls(input);
        if(!selected.ok) {
            const auto message=selected.diagnostics.empty()?string("runtime DLL selection failed"):
                selected.diagnostics.front().value("message",string("runtime DLL selection failed"))+
                ": "+selected.diagnostics.front().value("import",string{});
            fail("msvc_runtime_stage",message);
        }
        result["files"]=Json::array();
        for(const auto& file:selected.declarations)
            result["files"].push_back({{"source",u8(file.source)},{"dependency",file.dependency}});
        result["selection"]={{"source","explicit-import-metadata"},{"architecture",selected.architecture},
            {"configuration",selected.configuration},{"systemImports",selected.system_imports},
            {"diagnostics",selected.diagnostics}};
        }
    }
    if (result.at("files").size() > 10000) fail("msvc_runtime_stage", "runtime DLL declaration bound exceeded");
    for (const auto& file : result.at("files")) {
        auto suffix = u8(path(file.at("source").get<string>()).extension());
        std::transform(suffix.begin(), suffix.end(), suffix.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (suffix != ".dll") fail("msvc_runtime_stage", "runtime DLL staging accepts declared .dll files only: " + file.at("source").get<string>());
    }
    if(result.contains("selection") && result.at("selection").value("status",string{})=="deferred")
        result["files"]=Json::array();
    return result;
}
Json stage_run_runtime(Json& target) {
    auto request = runtime_stage_request(target);
    if (!request.at("enabled").get<bool>()) return {{"format", "cx-msvc-run-runtime/1"}, {"enabled", false}, {"ok", true}, {"copied", Json::array()}};
    if(request.contains("selection") && request.at("selection").value("status",string{})=="deferred") {
        const auto root=fs::absolute(path(target.value("directory",string(".")))).lexically_normal();
        const auto program=local(target.at("output"),root,"output");
        const auto metadata=artifact_imports(program);
        if(pe_architecture(metadata.architecture)!=request.at("selection").at("architecture").get<string>())
            fail("msvc_runtime_stage","built PE architecture does not match the MSVC target");
        Json imported=Json::array();
        Strings imports;
        for(const auto& module:metadata.modules) {
            imports.push_back(module.dll);
            imported.push_back({{"dll",module.dll},{"delayed",module.delayed}});
        }
        auto resolved_target=target;
        auto& selection=resolved_target["runtimeStage"]["selection"];
        selection["source"]="explicit";
        selection["imports"]=std::move(imports);
        request=runtime_stage_request(resolved_target);
        request["selection"]["source"]="pe-artifact";
        request["selection"]["status"]="resolved";
        request["selection"]["artifact"]=u8(program);
        request["selection"]["imports"]=std::move(imported);
    }
    std::vector<RuntimeDllDeclaration> files;
    for (const auto& row : request.at("files")) files.push_back({path(row.at("source").get<string>()), row.at("dependency").get<string>()});
    const RuntimeDllStageOptions selected{path(request.at("directory").get<string>()), request.at("replace").get<bool>()};
    auto report = stage_runtime_dlls(plan_runtime_dlls(files, selected));
    report["format"] = "cx-msvc-run-runtime/1"; report["enabled"] = true; report["request"] = request;
    if (report.at("ok").get<bool>()) {
        auto directories = target.value("runtimeDirectories", Json::array());
        if (!directories.is_array()) fail("msvc_runtime_stage", "runtimeDirectories must be an array");
        Json ordered = Json::array({request.at("directory")});
        for (const auto& directory : directories) if (directory != request.at("directory")) ordered.push_back(directory);
        target["runtimeDirectories"] = std::move(ordered);
        target["stagedRuntimeFiles"] = Json::array();
        for (const auto& file : report.at("copied")) target["stagedRuntimeFiles"].push_back(file.at("destination"));
    }
    return report;
}
}
