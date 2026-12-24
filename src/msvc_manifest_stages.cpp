// SPDX-License-Identifier: Apache-2.0
#include "msvc_manifest_stages.hpp"
#include "msvc_manifest_modules.hpp"
#include "msvc_header_units.hpp"
#include "msvc_std_module.hpp"
#include "msvc_pch_configuration.hpp"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace cx::msvc {
namespace {
string absolute(const Path& root, const string& name) {
    const auto input = path(name);
    return u8((input.is_absolute() ? input : root/input).lexically_normal());
}
string include_line(const Path& root, const string& name) {
    if (name.size() > 2 && name.front() == '<' && name.back() == '>') {
        const auto inner = name.substr(1, name.size()-2);
        if (inner.find("..") != string::npos || !std::all_of(inner.begin(), inner.end(), [](unsigned char c) {
            return std::isalnum(c) || c == '_' || c == '.' || c == '/' || c == '+' || c == '-';
        })) fail("msvc_pch", "invalid standard header spelling: " + name);
        return "#include " + name + "\n";
    }
    const auto file = absolute(root, name);
    if (!inside(root, path(file)) || file.find_first_of("\"\r\n") != string::npos)
        fail("msvc_pch", "PCH project headers must stay inside the workspace");
    return "#include \"" + file + "\"\n";
}
Json precompiled(const Path& root, Json units, const Json& declaration, const Path& output_directory) {
    std::map<string, Json> assignments;
    std::set<string> available;
    for (const auto& unit : units) available.insert(unit.at("sourceName").get<string>());
    if (declaration.is_object()) {
        for (const auto& name : available) assignments[name] = declaration.at("headers");
        for (const auto& excluded : declaration.value("exclude", Strings{}))
            if (!assignments.erase(excluded)) fail("msvc_pch", "unknown or duplicate PCH exclusion: " + excluded);
    } else if (declaration.is_array()) {
        for (const auto& group : declaration)
            for (const auto& name : group.at("sources").get<Strings>()) {
                if (!available.contains(name)) fail("msvc_pch", "PCH group selects an undeclared source: " + name);
                if (!assignments.emplace(name, group.at("headers")).second) fail("msvc_pch", "multiple PCH groups select " + name);
            }
    } else fail("msvc_pch", "native.precompile requires a header group or an array of groups");
    Json files = Json::array(), creators = Json::array();
    std::map<string, Json> variants;
    for (auto& unit : units) {
        const auto name = unit.at("sourceName").get<string>();
        if (!assignments.contains(name)) continue;
        // /Z7 keeps PCH consumers independent of a shared compiler PDB. The
        // creator object supplies the corresponding debug records at link.
        if (unit.value("language", string("c++")) == "c++" && unit.value("debug", false)) unit.erase("pdb");
        const auto& headers = assignments.at(name);
        if (!headers.is_array() || headers.empty()) fail("msvc_pch", "a PCH group requires at least one header");
        string prefix = "#pragma once\n";
        for (const auto& header : headers) {
            if (!header.is_string()) fail("msvc_pch", "PCH header names must be strings");
            prefix += include_line(root, header.get<string>());
        }
        auto identity = unit;
        for (const char* field : {"source", "sourceName", "object", "pdb", "dependencyFile"}) identity.erase(field);
        const auto key = Json::array({headers, identity}).dump();
        if (!variants.contains(key)) {
            const auto directory = output_directory / "pch" / ("group-" + std::to_string(variants.size()));
            const auto header = u8(directory / "prefix.hpp"), source = u8(directory / "create.cpp");
            Json descriptor{{"header", header}, {"output", u8(directory / "prefix.pch")}, {"forceInclude", true}};
            files.push_back({{"path", header}, {"text", prefix}});
            if (unit.value("language", string("c++")) == "c++") {
                files.push_back({{"path", source}, {"text", "#include \"" + header + "\"\n"}});
                auto creator = unit;
                creator["source"] = source; creator["sourceName"] = source;
                creator["object"] = u8(directory / "create.obj");
                creator["pch"] = descriptor; creator["pch"]["mode"] = "create"; creator["pch"]["forceInclude"] = false;
                creator["pchCreator"] = true;
                if (creator.contains("pdb")) creator["pdb"] = u8(directory / "create.pdb");
                if (creator.contains("dependencyFile")) creator["dependencyFile"] = u8(directory / "create.deps.json");
                creators.push_back(std::move(creator));
            }
            variants[key] = std::move(descriptor);
        }
        const auto& descriptor = variants.at(key);
        if (unit.value("language", string("c++")) == "c++") { unit["pch"] = descriptor; unit["pch"]["mode"] = "use"; }
        else {
            if (!unit.contains("forceIncludes")) unit["forceIncludes"] = Json::array();
            unit["forceIncludes"].push_back(descriptor.at("header"));
            unit["prefixMode"] = "textual-c";
        }
    }
    for (auto& unit : units) creators.push_back(std::move(unit));
    return {{"units", creators}, {"materializations", files}};
}
Json declared_pch(const Path& root,Json units,const Json& request,const Json& abi,
                  const Path& output_directory,const Json& toolchain) {
    if(!request.is_object() || !request.contains("header") || !request.at("header").is_string() ||
       !request.contains("creator") || !request.at("creator").is_string())
        fail("msvc_pch","native.msvc.pch requires header and creator strings");
    const auto header=request.at("header").get<string>();
    // This stage accepts explicit project headers. It never chooses an
    // arbitrary output path or synthesizes a source for the caller's creator.
    (void)include_line(root,header);
    if(header.starts_with('<')) fail("msvc_pch","explicit PCH header must name a project header");
    if(request.contains("forceInclude") && !request.at("forceInclude").is_boolean())
        fail("msvc_pch","native.msvc.pch.forceInclude must be boolean");
    Json normalized=Json::array();
    for(auto& unit:units) {
        if(unit.contains("cpp2Frontend"))
            fail("msvc_pch","explicit creator PCH and staged Cpp2 require separate project targets");
        if(unit.value("language",string("c++"))=="c++" && unit.value("debug",false)) unit.erase("pdb");
        auto selected=unit;
        selected["flags"]=Json::array();
        if(unit.value("language",string("c++"))=="c++") {
            // Derive the effective switches using the actual action builder.
            // Only per-source output/dependency spellings are normalized.
            auto identity=unit;
            identity.erase("dependencyFile"); identity.erase("pdb");
            identity["source"]=u8(output_directory/"pch"/"identity.cpp");
            identity["object"]=u8(output_directory/"pch"/"identity.obj");
            const auto action=compile_action(toolchain,identity);
            const auto source=action.at("metadata").at("source").get<string>();
            for(const auto& argument:action.at("arguments")) {
                const auto value=argument.get<string>();
                if(value!=source && !value.starts_with("/Fo")) selected["flags"].push_back(value);
            }
        }
        normalized.push_back(std::move(selected));
    }
    Json configuration{{"target",u8(output_directory.filename())},{"architecture",abi.at("target")},
        {"configuration",abi.at("configuration")},{"runtime",abi.at("runtime")},
        {"header",header},{"creator",absolute(root,request.at("creator").get<string>())},
        {"outputDirectory",u8(output_directory/"pch"/"declared")},
        {"forceInclude",request.value("forceInclude",true)}};
    const auto planned=plan_pch_configuration(root,configuration,normalized);
    if(!planned.value("ok",false)) {
        const auto& errors=planned.at("errors");
        const auto error=errors.empty()?Json::object():errors.front();
        fail("msvc_pch",error.value("source",string{})+": "+
            error.value("field",string("pch"))+": "+error.value("message",string("PCH configuration is incompatible")));
    }
    Json ordered=Json::array(),consumers=Json::array();
    for(std::size_t index=0;index<units.size();++index) {
        auto unit=std::move(units[index]);
        if(planned.at("units").at(index).contains("pch")) {
            unit["pch"]=planned.at("units").at(index).at("pch");
            if(unit.at("pch").at("mode")=="create") {
                unit["pchCreator"]=true; unit["pchDeclaredSource"]=true;
                // The explicit creator source contains the /Yc include.
                unit["pch"]["forceInclude"]=false;
                ordered.push_back(std::move(unit)); continue;
            }
        }
        consumers.push_back(std::move(unit));
    }
    for(auto& unit:consumers) ordered.push_back(std::move(unit));
    return {{"units",std::move(ordered)},{"materializations",Json::array()},
        {"additionalObjects",Json::array()},{"deferredModules",false},{"pchGroups",planned.at("groups")}};
}
}

Json manifest_stages(const Path& root, Json units, const Json& native, const Json& settings,
                     const Json& abi, const Path& output_directory, int standard, bool pending_generators,
                     const Json& toolchain) {
    Json result{{"units", Json::array()}, {"materializations", Json::array()}, {"deferredModules", false}, {"additionalObjects", Json::array()}};
    if(settings.contains("pch")) {
        if(native.contains("precompile")) fail("msvc_pch","choose native.precompile or native.msvc.pch for one target");
        if(native.value("modules",false))
            fail("msvc_pch","explicit PCH creator and named modules/header units require separate project targets");
        return declared_pch(root,std::move(units),settings.at("pch"),abi,output_directory,toolchain);
    }
    if (!native.value("modules", false)) {
        if (settings.contains("standardLibrary") || settings.contains("moduleStandard") || !settings.value("headerUnits", Json::array()).empty())
            fail("msvc_modules", "MSVC header/standard-library module declarations require native.modules");
        if (native.contains("precompile")) return precompiled(root, std::move(units), native.at("precompile"), output_directory);
        result["units"] = std::move(units); return result;
    }
    if (standard < 20) fail("msvc_modules_standard", "native.modules requires C++20 or newer");
    if (native.contains("precompile")) fail("msvc_header_units", "declare explicit native.msvc.headerUnits for MSVC header units; native.precompile is not substituted by a PCH");
    Json mode = settings.value("moduleStandard", Json(standard));
    if (settings.contains("standardLibrary")) {
        if (!settings.at("standardLibrary").is_object()) fail("msvc_std_module", "standardLibrary must be an explicit source descriptor");
        if (standard != 23) fail("msvc_std_module", "standard library named modules require package cpp=23");
        const auto requested = settings.at("standardLibrary").value("standard", settings.value("moduleStandard", Json("latest")));
        if (settings.contains("moduleStandard") && requested != mode) fail("msvc_modules_standard", "standardLibrary.standard differs from moduleStandard");
        mode = requested;
    }
    if (mode != Json(standard) && !(standard == 23 && mode == Json("latest")))
        fail("msvc_modules_standard", "moduleStandard must match package cpp, or explicitly select latest for package cpp=23");
    Json profile = Json::object();
    for (auto& unit : units) if (unit.value("language", string("c++")) == "c++") {
        unit["standard"] = mode;
        if (profile.empty()) profile = unit;
    }
    if (profile.empty()) profile = {{"language", "c++"}, {"standard", mode}, {"runtime", abi.at("runtime")},
        {"configuration", abi.at("configuration")}, {"debug", abi.at("configuration") == "dev"},
        {"exceptions", settings.value("exceptions", string("sc"))}, {"rtti", settings.value("rtti", true)}};
    const auto declared_headers = settings.value("headerUnits", Json::array());
    if (!declared_headers.is_array()) fail("msvc_header_units", "native.msvc.headerUnits must be an array");
    if (!declared_headers.empty() || settings.contains("standardLibrary"))
        for (const auto& unit : units) if (unit.value("language", string("c++")) == "c++")
            for (const char* field : {"defines", "undefines", "includes", "systemIncludes", "options", "forceIncludes", "exceptions", "rtti", "standard", "runtime", "configuration"})
                if (unit.value(field, Json()) != profile.value(field, Json()))
                    fail("msvc_modules_profile", string("header/standard-module consumers require one explicit compile profile; differing field ") + field + " in " + unit.at("source").get<string>());
    Json modules{{"directory", u8(root)}, {"outputDirectory", u8(output_directory / "modules")},
        {"runtime", abi.at("runtime")}, {"configuration", abi.at("configuration")}, {"standard", mode}, {"unitTemplate", profile},
        {"units", Json::array()}, {"externalModules", settings.value("externalModules", Json::array())}};
    Json header_plan{{"exports", Json::array()}};
    if (!declared_headers.empty()) {
        modules["headerUnits"] = declared_headers;
        header_plan = header_unit_plan(toolchain, {{"directory", u8(root)}, {"outputDirectory", modules.at("outputDirectory")},
            {"runtime", abi.at("runtime")}, {"configuration", abi.at("configuration")}, {"standard", mode},
            {"unitTemplate", profile}, {"units", declared_headers}});
        for (const auto& material : header_plan.at("exports")) result["additionalObjects"].push_back(material.at("object"));
    }
    if (settings.contains("standardLibrary")) {
        auto request = settings.at("standardLibrary");
        request["directory"] = u8(root); request["outputDirectory"] = modules.at("outputDirectory");
        request["runtime"] = abi.at("runtime"); request["configuration"] = abi.at("configuration");
        request["standard"] = mode; request["unitTemplate"] = profile;
        const auto library = std_module_plan(toolchain, request);
        for (const auto& material : library.at("exports")) result["additionalObjects"].push_back(material.at("object"));
        modules["standardLibrary"] = std::move(request);
    }
    auto folded = [](string value) {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return c == '\\' ? '/' : char(std::tolower(c)); });
        return value;
    };
    for (auto& unit : units) {
        if (unit.value("language", string("c++")) == "c") { result["units"].push_back(std::move(unit)); continue; }
        if (pending_generators) { result["deferredModules"] = true; continue; }
        const auto source = path(unit.at("source").get<string>());
        if (!inside(root, source) || fs::is_symlink(source) || !fs::is_regular_file(source))
            fail("msvc_modules_source", "module scan requires a regular workspace source: " + u8(source));
        Json scan;
        try { scan = scan_manifest_module(read(source)); }
        catch (const std::exception& error) { fail("msvc_modules_source", u8(source) + ": " + error.what()); }
        unit["headerUnits"] = Json::array();
        std::map<string, Json> header_materials;
        for (const auto& material : header_plan.at("exports")) header_materials[material.at("name").get<string>()] = material;
        std::set<string> selected_headers;
        auto add_header = [&](auto&& self, const string& name) -> void {
            if (!selected_headers.insert(name).second) return;
            const auto& material = header_materials.at(name);
            for (const auto& dependency : material.at("imports")) self(self, dependency.template get<string>());
            unit["headerUnits"].push_back(material);
        };
        for (const auto& imported : scan.at("headerImports")) {
            const auto spelling = imported.at("header").get<string>();
            const bool angle = !spelling.empty() && spelling.front() == '<';
            const auto name = spelling.size() >= 2 ? spelling.substr(1, spelling.size()-2) : string{};
            std::set<string> candidates{folded(absolute(root, name)), folded(u8((source.parent_path()/path(name)).lexically_normal()))};
            for (const auto& include : unit.value("includes", Json::array())) candidates.insert(folded(u8((path(include.get<string>())/path(name)).lexically_normal())));
            for (const auto& include : unit.value("systemIncludes", Json::array())) candidates.insert(folded(u8((path(include.get<string>())/path(name)).lexically_normal())));
            string selected;
            for (const auto& [logical, material] : header_materials)
                if (material.at("kind") == (angle ? "angle" : "quote") &&
                    (folded(material.at("header").get<string>()) == folded(name) || (!angle && candidates.contains(folded(material.at("path").get<string>()))))) {
                    if (!selected.empty() && selected != logical) fail("msvc_header_units", u8(source) + ": ambiguous header-unit declaration for " + spelling);
                    selected = logical;
                }
            if (selected.empty()) fail("msvc_header_units", u8(source) + ": byte " + std::to_string(imported.at("offset").get<std::size_t>()) +
                ": header import " + spelling + " requires an explicit MSVC header-unit material");
            add_header(add_header, selected);
        }
        if (!unit.at("headerUnits").empty()) for (const auto& imported : scan.at("imports"))
            if (imported.at("resolved") == "std" || imported.at("resolved") == "std.compat")
                fail("msvc_header_units", u8(source) + ": this profile does not mix standard named modules and header-unit imports in one translation unit");
        unit["id"] = unit.at("sourceName");
        unit["name"] = scan.at("declaration").is_null() ? Json("") : scan.at("declaration").at("name");
        unit["interface"] = scan.at("interface");
        unit["implementation"] = !scan.at("module").is_null() && !scan.at("interface").get<bool>();
        unit["moduleDeclaration"] = !scan.at("declaration").is_null();
        unit["imports"] = Json::array();
        for (const auto& imported : scan.at("imports")) unit["imports"].push_back(imported.at("resolved"));
        unit["moduleScan"] = scan;
        modules["units"].push_back(std::move(unit));
    }
    result["modules"] = std::move(modules);
    return result;
}
} // namespace cx::msvc
