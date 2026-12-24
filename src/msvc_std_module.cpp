// SPDX-License-Identifier: Apache-2.0
#include "msvc_std_module.hpp"
#include "msvc_backend.hpp"
#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>

namespace cx::msvc {
namespace {
[[noreturn]] void invalid(const string& message) { fail("msvc_std_module",message); }
string required(const Json& object,const char* key) {
    if (!object.is_object() || !object.contains(key) || !object.at(key).is_string()) invalid(string("expected string field '")+key+"'");
    auto value=object.at(key).get<string>();
    if (value.empty() || value.find_first_of("\r\n")!=string::npos || value.find('\0')!=string::npos) invalid(string("invalid field '")+key+"'");
    return value;
}
string component(const string& value) {
    if (value.empty() || value=="." || value==".." || !std::all_of(value.begin(),value.end(),[](unsigned char c){return std::isalnum(c)||c=='.'||c=='-'||c=='_';}))
        invalid("invalid standard-module identity component");
    return value;
}
string absolute(const string& value,const Path& directory) {
    const auto input=path(value); return u8(fs::absolute(input.is_absolute()?input:directory/input).lexically_normal());
}
string folded(string value) {
    std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return c=='\\' ? '/' : char(std::tolower(c));}); return value;
}
}
Json std_module_plan(const Json& toolchain,const Json& request) {
    if (toolchain.value("format",string{})!="cx-msvc-toolchain/1" || toolchain.value("family",string{})!="msvc") invalid("expected cx-msvc-toolchain/1");
    if (!request.is_object()) invalid("standard library module request must be an object");
    int major=0,minor=0; char dot=0; std::istringstream version(required(toolchain,"toolsetVersion")); version>>major>>dot>>minor;
    if (dot!='.' || major<14 || (major==14 && minor<35) || !toolchain.value("capabilities",Json::object()).value("standardLibraryModules",true))
        invalid("standard library modules require an explicitly selected MSVC 14.35 or newer toolset");
    const auto directory=fs::absolute(path(required(request,"directory"))).lexically_normal();
    const auto source_directory=absolute(required(request,"moduleSourceDirectory"),directory);
    const auto std_source=absolute(required(request,"stdIxx"),directory);
    const auto standard=request.value("standard",Json("latest"));
    if (standard!=Json("latest") && standard!=Json(23)) invalid("standard library modules require explicit latest or C++23 preview mode");
    const auto runtime=request.value("runtime",string("MD"));
    if (runtime!="MD" && runtime!="MDd" && runtime!="MT" && runtime!="MTd") invalid("runtime must be MD, MDd, MT or MTd");
    const auto configuration=required(request,"configuration");
    Strings names=request.value("modules",request.contains("stdCompatIxx") ? Strings{"std","std.compat"} : Strings{"std"});
    std::set<string> selected;
    for (const auto& name:names) if ((name!="std" && name!="std.compat") || !selected.insert(name).second) invalid("modules must contain unique std/std.compat names");
    if (selected.empty()) invalid("standard library module selection must not be empty");
    if (selected.contains("std.compat")) selected.insert("std");
    const auto compat_source=selected.contains("std.compat") ? absolute(required(request,"stdCompatIxx"),directory) : string{};
    if (!compat_source.empty() && folded(std_source)==folded(compat_source)) invalid("std.ixx and std.compat.ixx must be distinct files");
    if (request.contains("availableFiles")) {
        if (!request.at("availableFiles").is_array()) invalid("availableFiles must be an array when supplied");
        std::set<string> available;
        for (const auto& value:request.at("availableFiles")) {
            if (!value.is_string() || value.get<string>().empty()) invalid("availableFiles must contain paths");
            available.insert(folded(absolute(value.get<string>(),directory)));
        }
        for (const auto& source:Strings{std_source,compat_source}) if (!source.empty() && !available.contains(folded(source)))
            invalid("declared standard module source is absent from availableFiles: "+source);
    }
    Json identity{{"family","msvc"},{"target",required(toolchain,"target")},{"runtime",runtime},{"configuration",configuration},
        {"toolsetVersion",required(toolchain,"toolsetVersion")},{"sdkVersion",required(toolchain,"sdkVersion")},{"standard",standard}};
    auto output=path(absolute(required(request,"outputDirectory"),directory))/"standard-library";
    for (const char* key:{"toolsetVersion","sdkVersion","target","runtime","configuration"}) output/=component(identity.at(key).get<string>());
    output/=standard==Json("latest") ? "latest" : "cxx23preview";
    const auto std_ifc=u8(output/"std.ifc");
    Json actions=Json::array(),units=Json::array(),exports=Json::array();
    for (const auto& name:Strings{"std","std.compat"}) {
        if (!selected.contains(name)) continue;
        auto unit=request.value("unitTemplate",Json::object());
        if (!unit.is_object()) invalid("unitTemplate must be an object");
        for (const char* field:{"pch","headerUnit","pdb","dependencyFile","sourceName","syntaxOnly"}) unit.erase(field);
        unit["directory"]=u8(directory); unit["source"]=name=="std"?std_source:compat_source;
        unit["object"]=u8(output/(name+".obj")); unit["ifc"]=u8(output/(name+".ifc"));
        unit["language"]="c++"; unit["standard"]=standard; unit["runtime"]=runtime; unit["configuration"]=configuration;
        unit["id"]="@standard-library:"+name; unit["name"]=name; unit["interface"]=true; unit["standardLibraryModule"]=true;
        unit["imports"]=name=="std" ? Json::array() : Json::array({"std"});
        if (unit.value("exceptions",string("sc"))=="none") invalid("standard library module profile requires C++ exceptions");
        if (!unit.contains("systemIncludes")) unit["systemIncludes"]=Json::array();
        unit["systemIncludes"].push_back(source_directory);
        Json module{{"interface",true},{"ifc",unit.at("ifc")},{"references",Json::object()}};
        if (name=="std.compat") module["references"]["std"]=std_ifc;
        unit["module"]=module;
        if (toolchain.value("capabilities",Json::object()).value("sourceDependencies",false)) unit["dependencyFile"]=u8(output/(name+".deps.json"));
        auto action=compile_action(toolchain,unit);
        action["metadata"]["standardLibraryModule"]=name;
        actions.push_back(std::move(action));
        units.push_back(unit);
        exports.push_back({{"name",name},{"ifc",unit.at("ifc")},{"object",unit.at("object")},{"abi",identity}});
    }
    return {{"format","cx-msvc-std-module-plan/1"},{"identity",identity},{"actions",actions},{"units",units},{"exports",exports}};
}
} // namespace cx::msvc
