// SPDX-License-Identifier: Apache-2.0
#include "msvc_pdb_artifact_report.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace cx::msvc {
namespace {

using std::string;

[[noreturn]] void report_error(const string& message) {
    fail("msvc_pdb_artifact_report_invalid", message);
}

string lower(string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool ends_with_ci(const string& value, const string& suffix) {
    const auto a = lower(value), b = lower(suffix);
    return a.size() >= b.size() && a.compare(a.size() - b.size(), b.size(), b) == 0;
}

Json strings(const Json& value, const string& context) {
    if (!value.is_array()) report_error(context + " must be an array");
    Json result = Json::array();
    for (const auto& item : value) {
        if (!item.is_string()) report_error(context + " entries must be strings");
        result.push_back(item);
    }
    return result;
}

string option_value(const Json& arguments, const string& prefix) {
    if (!arguments.is_array()) return {};
    const auto wanted = lower(prefix);
    for (const auto& argument : arguments) {
        if (!argument.is_string()) continue;
        const string text = argument.get<string>();
        const string folded = lower(text);
        if (folded.compare(0, wanted.size(), wanted) == 0 && text.size() > prefix.size())
            return text.substr(prefix.size());
    }
    return {};
}

Json action_summary(const Json& action, const string& package, const string& action_role) {
    if (!action.is_object() || action.value("format", string{}) != "cx-msvc-action/1")
        report_error("planner returned an invalid MSVC action");
    const string kind = action.value("kind", string{});
    const Json args = action.value("arguments", Json::array());
    const Json outputs = strings(action.value("outputs", Json::array()), "action.outputs");
    Json item{{"role", action_role}, {"kind", kind}, {"program", action.value("program", string{})},
              {"directory", action.value("directory", string{})}, {"outputs", outputs}};
    if (!package.empty()) item["package"] = package;
    if (action.contains("metadata")) item["actionMetadata"] = action.at("metadata");

    Json artifacts = Json::array();
    for (const auto& output : outputs) {
        const string path = output.get<string>();
        string type = "other";
        if (ends_with_ci(path, ".pdb")) type = kind == "compile" ? "compiler-pdb" : "program-pdb";
        else if (ends_with_ci(path, ".obj")) type = "object";
        else if (ends_with_ci(path, ".exe")) type = "executable";
        else if (ends_with_ci(path, ".dll")) type = "dynamic-library";
        else if (ends_with_ci(path, ".lib")) type = kind == "archive" ? "static-library" : "import-library";
        else if (ends_with_ci(path, ".res")) type = "resource-object";
        artifacts.push_back(Json{{"path", path}, {"type", type}});
    }
    item["artifacts"] = std::move(artifacts);

    const string pdb = option_value(args, "/Fd");
    if (kind == "compile" && !pdb.empty()) item["compilerPdb"] = pdb;
    const string program_pdb = option_value(args, "/PDB:");
    if (kind == "link" && !program_pdb.empty()) item["programPdb"] = program_pdb;
    return item;
}

void append(Json& destination, const Json& actions, const string& package, const string& role) {
    if (!actions.is_array()) report_error("planner result must be an action array");
    for (const auto& action : actions) destination.push_back(action_summary(action, package, role));
}

Json identity(const Json& toolchain, const Json& package, const Json& target) {
    Json facts = Json::object();
    for (const char* key : {"family", "host", "target", "toolsetVersion", "sdkVersion"})
        if (toolchain.contains(key)) facts[key] = toolchain.at(key);
    for (const char* key : {"runtime", "crt", "configuration"}) {
        if (package.contains(key)) facts[key] = package.at(key);
        else if (package.contains("abi") && package.at("abi").is_object() && package.at("abi").contains(key))
            facts[key] = package.at("abi").at(key);
        else if (target.contains("abi") && target.at("abi").is_object() && target.at("abi").contains(key))
            facts[key] = target.at("abi").at(key);
    }
    return facts;
}

} // namespace

Json pdb_artifact_report(const Json& toolchain, const Json& project) {
    if (!toolchain.is_object() || !project.is_object() ||
        toolchain.value("format", string{}) != "cx-msvc-toolchain/1" ||
        toolchain.value("family", string{}) != "msvc")
        report_error("expected an MSVC toolchain descriptor and project object");
    if (!project.contains("packages") || !project.at("packages").is_array())
        report_error("project.packages must be an array of explicit packages");

    Json report{{"format", "cx-msvc-pdb-artifact-report/1"}, {"toolchain", Json::object()},
                {"packages", Json::array()}, {"actions", Json::array()}, {"artifacts", Json::array()}};
    for (const char* key : {"family", "host", "target", "toolsetVersion", "sdkVersion", "crt", "runtime"})
        if (toolchain.contains(key)) report["toolchain"][key] = toolchain.at(key);

    for (const auto& package : project.at("packages")) {
        if (!package.is_object() || !package.contains("target") || !package.at("target").is_object())
            report_error("each package must declare a target object");
        const string id = package.value("id", string{});
        const Json target = package.at("target");
        Json package_report{{"id", id}, {"identity", identity(toolchain, package, target)},
                            {"target", target.value("output", string{})}, {"artifacts", Json::array()}};
        if (package.contains("units")) {
            if (!package.at("units").is_array()) report_error("package.units must be an array");
            for (const auto& unit : package.at("units")) {
                Json action = compile_action(toolchain, unit);
                Json summary = action_summary(action, id, "compile");
                report["actions"].push_back(summary);
                for (const auto& artifact : summary.at("artifacts")) {
                    report["artifacts"].push_back(artifact);
                    package_report["artifacts"].push_back(artifact);
                }
            }
        }
        Json link_target = target;
        if (!link_target.contains("directory") && package.contains("directory")) link_target["directory"] = package.at("directory");
        Json actions = link_actions(toolchain, link_target);
        append(report["actions"], actions, id, "link");
        for (const auto& action : actions) {
            const Json summary = action_summary(action, id, "link");
            for (const auto& artifact : summary.at("artifacts")) {
                report["artifacts"].push_back(artifact);
                package_report["artifacts"].push_back(artifact);
            }
        }
        report["packages"].push_back(std::move(package_report));
    }
    return report;
}

Json pdb_artifact_report(const Json& plan) {
    if (!plan.is_object() || plan.value("format", string{}) != "cx-msvc-plan/1" ||
        !plan.contains("actions") || !plan.at("actions").is_array()) report_error("expected an assembled normal MSVC plan");
    Json result{{"format", "cx-msvc-pdb-artifact-report/1"}, {"actions", Json::array()},
        {"artifacts", Json::array()}, {"identity", plan.value("identity", Json::object())}, {"descriptive", true}, {"artifactsRead", false}};
    for (const auto& action : plan.at("actions")) {
        const auto package = action.value("metadata", Json::object()).value("package", string{});
        auto summary = action_summary(action, package, action.value("kind", string{}));
        for (auto artifact : summary.at("artifacts")) {
            artifact["state"] = "declared";
            if (!package.empty()) artifact["package"] = package;
            result["artifacts"].push_back(std::move(artifact));
        }
        result["actions"].push_back(std::move(summary));
    }
    if (plan.value("deferredModules", false) || plan.value("deferredCpp2", false))
        result["unavailable"] = "compiler actions await the declared generation/frontend stages";
    return result;
}
} // namespace cx::msvc
