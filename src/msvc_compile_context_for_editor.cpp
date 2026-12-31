// SPDX-License-Identifier: Apache-2.0
#include "msvc_compile_context_for_editor.hpp"
#include "filesystem.hpp"
#include "msvc_config_material_roles.hpp"
#include "msvc_project_include_context.hpp"
#include <algorithm>
#include <map>
#include <set>

namespace cx::msvc {
namespace {

string string_field(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key) || !object.at(key).is_string()) return {};
    return object.at(key).get<string>();
}

string resolve(const string& value, const Path& directory) {
    if (value.empty()) return {};
    const auto p = path(value);
    return u8((p.is_absolute() ? p : directory / p).lexically_normal());
}

void append_unique(Json& list, const string& value) {
    if (!value.empty() && std::find(list.begin(), list.end(), Json(value)) == list.end())
        list.push_back(value);
}

bool string_array(const Json& value) {
    if (!value.is_array()) return false;
    for (const auto& item : value) if (!item.is_string()) return false;
    return true;
}

Json project_arguments(const Json& argv, const Path& directory) {
    Json result = {
        {"includeDirectories", Json::array()}, {"externalIncludeDirectories", Json::array()},
        {"defines", Json::array()}, {"undefines", Json::array()},
        {"forcedIncludes", Json::array()}, {"ifcDirectories", Json::array()},
        {"moduleReferences", Json::array()}, {"headerUnits", Json::array()},
        {"otherArguments", Json::array()}, {"complete", true}
    };
    const auto take = [&](size_t& index, const string& suffix) -> string {
        if (!suffix.empty()) return suffix;
        if (index + 1 >= argv.size()) {
            result["complete"] = false;
            return {};
        }
        return argv.at(++index).get<string>();
    };
    for (size_t i = 0; i < argv.size(); ++i) {
        const auto arg = argv.at(i).get<string>();
        if (!arg.empty() && arg[0] == '@') {
            result["complete"] = false;
            result["otherArguments"].push_back(arg);
            continue;
        }
        if (arg.size() < 2 || (arg[0] != '/' && arg[0] != '-')) {
            result["otherArguments"].push_back(arg);
            continue;
        }
        const auto option = arg.substr(1);
        if (option == "MD" || option == "MDd" || option == "MT" || option == "MTd" ||
            option == "LD" || option == "LDd") {
            if (option[0] == 'M') result["runtimeOption"] = option;
            else result["otherArguments"].push_back(arg);
            continue;
        }
        const auto starts = [&](const char* prefix) { return option.rfind(prefix, 0) == 0; };
        const auto consume = [&](const char* prefix, const char* field, bool is_path) {
            const auto value = take(i, option.substr(string(prefix).size()));
            if (value.empty()) { result["complete"] = false; return; }
            append_unique(result[field], is_path ? resolve(value, directory) : value);
        };
        if (starts("external:I")) consume("external:I", "externalIncludeDirectories", true);
        else if (starts("ifcSearchDir")) {
            auto value = option.substr(string("ifcSearchDir").size());
            if (!value.empty() && value[0] == ':') value.erase(0, 1);
            value = take(i, value);
            if (value.empty()) result["complete"] = false;
            else append_unique(result["ifcDirectories"], resolve(value, directory));
        }
        else if (option == "reference" || starts("reference:")) {
            auto value = take(i, option == "reference" ? string{} : option.substr(10));
            if (value.empty()) result["complete"] = false;
            else {
                const auto equal = value.find('=');
                Json ref = {{"argument", value}};
                if (equal != string::npos) {
                    ref["name"] = value.substr(0, equal);
                    ref["path"] = resolve(value.substr(equal + 1), directory);
                } else ref["path"] = resolve(value, directory);
                result["moduleReferences"].push_back(ref);
            }
        }
        else if (option == "headerUnit:angle" || option == "headerUnit:quote") {
            const auto value = take(i, {});
            if (value.empty()) result["complete"] = false;
            else {
                Json unit = {{"kind", option.substr(11)}, {"argument", value}};
                const auto equal = value.find('=');
                if (equal != string::npos) unit["ifc"] = resolve(value.substr(equal + 1), directory);
                result["headerUnits"].push_back(unit);
            }
        }
        else if (starts("FI")) consume("FI", "forcedIncludes", true);
        else if (starts("I")) consume("I", "includeDirectories", true);
        else if (starts("D")) consume("D", "defines", false);
        else if (starts("U")) consume("U", "undefines", false);
        else result["otherArguments"].push_back(arg);
    }
    return result;
}

Json dependency_data(const Json& report, const Path& directory) {
    Json result = {{"available", false}, {"includes", Json::array()},
                   {"importedModules", Json::array()}, {"importedHeaderUnits", Json::array()}};
    if(report.is_object() && report.value("format",string{})=="cx-msvc-dependencies/1") {
        if(!report.contains("source") || !report.at("source").is_string() ||
           !report.contains("includes") || !report.at("includes").is_array())return result;
        result["source"]=resolve(report.at("source").get<string>(),directory);
        result["includes"]=report.at("includes");
        result["importedModules"]=report.value("modules",Json::array());
        result["importedHeaderUnits"]=report.value("headerUnits",Json::array());
        result["available"]=true;
        return result;
    }
    if (!report.is_object() || !report.contains("Data") || !report.at("Data").is_object()) return result;
    const auto& data = report.at("Data");
    const auto source = string_field(data, "Source");
    if (source.empty()) return result;
    result["source"] = resolve(source, directory);
    if (data.contains("Includes")) {
        if (!string_array(data.at("Includes"))) return result;
        for (const auto& include : data.at("Includes"))
            append_unique(result["includes"], resolve(include.get<string>(), directory));
    }
    for (const char* key : {"ImportedModules", "ImportedHeaderUnits"}) {
        if (!data.contains(key)) continue;
        if (!data.at(key).is_array()) return result;
        for (const auto& entry : data.at(key)) {
            if (!entry.is_object()) return result;
            Json item = entry;
            for (const char* field : {"BMI", "Header"}) {
                const auto value = string_field(entry, field);
                if (!value.empty()) item[field] = resolve(value, directory);
            }
            result[key[0] == 'I' && string(key) == "ImportedModules" ? "importedModules" : "importedHeaderUnits"].push_back(item);
        }
    }
    const auto provided = string_field(data, "ProvidedModule");
    if (!provided.empty()) result["providedModule"] = provided;
    result["available"] = true;
    return result;
}

} // namespace

Json compile_context_for_editor(const Json& plan, const Json& captures, const Json& execution) {
    Json result = {{"format", "cx-msvc-editor-project-context/1"},
                   {"contexts", Json::array()}, {"records", Json::array()},
                   {"project", string_field(plan, "root")},
                   {"materialRoles", config_material_roles(plan, execution)}};
    if (!plan.is_object() || string_field(plan, "format") != "cx-msvc-plan/1" ||
        !plan.contains("actions") || !plan.at("actions").is_array()) return result;
    std::size_t index=0;
    for (const auto& action : plan.at("actions")) {
        const auto action_index=index++;
        if (!action.is_object() || !action.contains("metadata") || !action.at("metadata").is_object()) continue;
        const auto& metadata = action.at("metadata");
        const auto source = string_field(metadata, "source");
        if (source.empty()) continue;
        const auto dir = string_field(action, "directory");
        auto id = string_field(action, "id");
        if(id.empty())id=std::to_string(action_index);
        Json record = {{"action", id}, {"supported", false}, {"reason", "missing action directory or capture"}};
        if (dir.empty() || id.empty() || !captures.is_object() || !captures.contains(id) || !captures.at(id).is_object()) {
            result["records"].push_back(record);
            continue;
        }
        const auto directory = path(dir);
        const auto& capture = captures.at(id);
        record["source"] = resolve(source, directory);
        if (!capture.contains("argv") || !string_array(capture.at("argv")) || capture.at("argv").empty()) {
            record["reason"] = "compiler argv unavailable";
            result["records"].push_back(record);
            continue;
        }
        auto arguments = project_arguments(capture.at("argv"), directory);
        auto dependencies = dependency_data(capture.value("sourceDependencies", Json::object()), directory);
        if (!arguments.at("complete").get<bool>() || !dependencies.at("available").get<bool>() ||
            dependencies.value("source", string{}) != resolve(source, directory)) {
            record["reason"] = "incomplete arguments or missing or mismatched source dependencies";
            record["arguments"] = arguments;
            record["dependencies"] = dependencies;
            result["records"].push_back(record);
            continue;
        }
        Json context = {{"target", string_field(metadata, "package")},
                        {"configuration", string_field(metadata, "configuration")},
                        {"source", resolve(source, directory)}, {"supported", true}};
        if (context.at("target").get<string>().empty() || context.at("configuration").get<string>().empty()) {
            record["reason"] = "target or configuration identity unavailable";
            result["records"].push_back(record);
            continue;
        }
        Json compile = arguments;
        compile["directory"] = dir;
        compile["argv"] = capture.at("argv");
        compile["executable"] = capture.at("argv").at(0);
        auto include_argv = capture.at("argv").get<std::vector<std::string>>();
        include_argv.erase(include_argv.begin());
        compile["includeContext"] = project_include_context(directory, path(source), include_argv);
        compile["dependencies"] = dependencies;
        compile["action"] = id;
        const auto translation = metadata.value("cpp2Translation", Json::object());
        const auto original = string_field(translation, "source");
        const auto generated = string_field(translation, "generatedSource");
        if (!original.empty() && !generated.empty() && resolve(generated, directory) == resolve(source, directory)) {
            context["source"] = resolve(original, directory);
            compile["generatedSource"] = resolve(generated, directory);
        }
        context["compileContext"] = compile;
        record["supported"] = true;
        record.erase("reason");
        result["records"].push_back(record);
        result["contexts"].push_back(context);
    }
    return result;
}

} // namespace cx::msvc
