// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include "msvc_config_material_roles.hpp"
#include <algorithm>
#include <cassert>

using namespace cx;
namespace {
bool role(const Json& value, const string& name) {
    const auto& roles = value.at("roles");
    return std::find(roles.begin(), roles.end(), Json(name)) != roles.end();
}
const Json& material(const Json& report, const Path& file, const string& direction) {
    for (const auto& row : report.at("materials"))
        if (row.at("path") == u8(file) && row.at("direction") == direction) return row;
    assert(false && "an explicitly declared material is missing");
    return report.at("materials").at(0);
}
bool edge(const Json& report, const Path& file, const string& producer, const string& consumer) {
    for (const auto& item : report.at("dependencyEdges"))
        if (item.at("path") == u8(file) && item.at("producerAction") == producer &&
            item.at("consumerAction") == consumer) return true;
    return false;
}
}
int main() {
    // This fixture authors action requests only; it does not launch tools or
    // require a compiler, SDK, PCH, IFC, source file, or produced binary.
    const auto root = fs::absolute(path("explicit-material-role-project")).lexically_normal();
    Json toolchain{{"format", "cx-msvc-toolchain/1"}, {"family", "msvc"}, {"host", "x64"}, {"target", "x64"},
        {"toolsetVersion", "14.40"}, {"sdkVersion", "10.0"}, {"environment", Json::object()},
        {"tools", {{"cl", u8(root/"host/cl.exe")}, {"link", u8(root/"host/link.exe")}, {"lib", u8(root/"host/lib.exe")}}},
        {"capabilities", {{"sourceDependencies", true}}}};
    Json abi{{"family", "msvc"}, {"target", "x64"}, {"runtime", "MDd"}, {"configuration", "dev"},
        {"toolsetVersion", "14.40"}, {"sdkVersion", "10.0"}};
    const auto unit = [&](const string& source, const string& object) {
        return Json{{"directory", u8(root)}, {"source", source}, {"object", object},
            {"standard", 20}, {"runtime", "MDd"}, {"configuration", "dev"}};
    };
    auto creator = unit("prefix.cpp", "out/prefix.obj");
    creator["pch"] = {{"mode", "create"}, {"header", "prefix.hpp"}, {"output", "out/shared.pch"}};
    creator["debug"] = true; creator["pdb"] = "out/compiler.pdb";
    creator["dependencyFile"] = "out/prefix-dependencies.json";
    auto consumer = unit("value.cpp", "out/value.obj");
    consumer["pch"] = {{"mode", "use"}, {"header", "prefix.hpp"}, {"output", "out/shared.pch"}};
    auto interface_unit = unit("core.ixx", "out/core.obj");
    interface_unit["module"] = {{"interface", true}, {"name", "Core"}, {"ifc", "out/core.ifc"}};
    auto importer = unit("entry.cpp", "out/entry.obj");
    importer["module"] = {{"interface", false}, {"references", {{"Core", "out/core.ifc"}}}};
    Json target{{"kind", "shared"}, {"directory", u8(root)}, {"output", "out/core.dll"},
        {"objects", Strings{"out/prefix.obj", "out/value.obj", "out/core.obj", "out/entry.obj"}},
        {"importLibrary", "out/core.lib"}, {"exports", Strings{"cx_entry"}},
        {"debug", true}, {"pdb", "out/program.pdb"}, {"abi", abi},
        {"packageMetadata", {{"node", "core"}, {"package", "core"}, {"version", "1.0"},
            {"target", "windows-x64-msvc"}}}};
    const auto plan = msvc::make_plan(root, {{"descriptor", toolchain},
        {"units", Json::array({creator, consumer, interface_unit, importer})}, {"target", target},
        {"outputDirectory", u8(root/"out/actions")}});
    const auto& planned = plan.at("materialRoles");
    assert(planned.at("format") == "cx-msvc-config-material-roles/1");
    assert(planned.at("buildSuccess").is_null() && planned.at("execution") == "not-started");
    assert(planned.at("configurations").size() == 1);
    const auto& identity = planned.at("configurations")[0].at("identity");
    assert(identity.at("configuration") == "dev" && identity.at("runtime") == "MDd");
    assert(identity.at("targetProfile") == "windows-x64-msvc");
    assert(role(material(planned, root/"out/shared.pch", "output"), "pch"));
    assert(role(material(planned, root/"out/shared.pch", "input"), "pch"));
    assert(edge(planned, root/"out/shared.pch", "action:0", "action:1"));
    assert(edge(planned, root/"out/core.ifc", "action:2", "action:3"));
    assert(role(material(planned, root/"out/core.ifc", "output"), "named-module-ifc"));
    assert(role(material(planned, root/"out/compiler.pdb", "output"), "compiler-pdb"));
    assert(role(material(planned, root/"out/program.pdb", "output"), "program-pdb"));
    assert(role(material(planned, root/"out/core.lib", "output"), "import-library"));
    assert(role(material(planned, root/"out/core.dll", "output"), "dynamic-library"));
    assert(role(material(planned, root/"out/prefix-dependencies.json", "output"), "dependency-report"));
    assert(role(material(planned, root/"out/value.obj", "input"), "object"));
    const auto& host_tool = material(planned, root/"host/cl.exe", "program");
    assert(role(host_tool, "host-build-tool") && host_tool.at("executionRole") == "host");
    assert(host_tool.at("identity").at("host") == "x64");
    assert(!host_tool.at("identity").contains("runtime") && !host_tool.at("identity").contains("target"));
    assert(host_tool.at("targetContext").at("runtime") == "MDd");
    assert(material(planned, root/"out/core.dll", "output").at("state") == "planned");

    Json execution{{"format", "cx-msvc-build/1"}, {"mode", "build"}, {"success", true},
        {"execution", "completed"}, {"actions", Json::array()},
        {"producedOutputs", Json::array()}, {"reusedOutputs", Json::array()}, {"identity", plan.at("identity")}};
    for (std::size_t i = 0; i < plan.at("actions").size(); ++i) {
        const auto& action = plan.at("actions")[i];
        Json row{{"actionIndex", i}, {"kind", action.at("kind")}, {"outputs", action.at("outputs")},
            {"package", ""}, {"execution", i == 1 ? "reused" : "completed"}, {"status", 0}};
        if (i == 0) {
            row["responseFile"] = {{"path", u8(root/"out/actions/responses/0.rsp")}, {"encoding", "utf-16le-bom"}};
            row["dependencyContext"] = {{"source", u8(root/"prefix.cpp")}, {"identities", Json::object()}};
        }
        execution["actions"].push_back(row);
        for (const auto& output : action.at("outputs"))
            execution[i == 1 ? "reusedOutputs" : "producedOutputs"].push_back(output);
    }
    const auto built = msvc::config_material_roles(plan, execution);
    assert(material(built, root/"out/value.obj", "output").at("state") == "reused");
    assert(material(built, root/"out/core.ifc", "output").at("state") == "produced");
    assert(built.at("actions")[0].at("responseFile").at("role") == "generated-response-file");
    assert(built.at("actions")[0].at("responseFile").at("executionRole") == "host-input");
    assert(built.at("actions")[0].contains("dependencyContext"));
    assert(material(built, root/"value.cpp", "input").at("state") == "declared");

    // Partial failure keeps independently observed earlier products without
    // turning skipped link outputs into completed target artifacts.
    auto failed = execution; failed["success"] = false; failed["execution"] = "failed";
    failed["actions"][2]["execution"] = "failed"; failed["actions"][2]["status"] = 1;
    failed["actions"][3]["execution"] = "skipped"; failed["actions"][4]["execution"] = "skipped";
    const auto partial = msvc::config_material_roles(plan, failed);
    assert(partial.at("buildSuccess") == false);
    assert(material(partial, root/"out/core.dll", "output").at("state") == "not-reported-produced");
    assert(material(partial, root/"out/core.ifc", "output").at("state") == "not-reported-produced");
    assert(material(partial, root/"out/value.obj", "output").at("state") == "reused");
    auto unrelated = execution; unrelated["actions"][0]["package"] = "different-node";
    assert(material(msvc::config_material_roles(plan, unrelated), root/"out/shared.pch", "output").at("state") == "not-reported-produced");
    auto foreign_configuration = execution;
    foreign_configuration["identity"]["configuration"] = "release";
    foreign_configuration["identity"]["runtime"] = "MD";
    const auto foreign = msvc::config_material_roles(plan, foreign_configuration);
    assert(foreign.at("buildSuccess").is_null() && foreign.at("executionIdentityMatched") == false);
    assert(material(foreign, root/"out/core.dll", "output").at("state") == "not-reported-produced");

    // A filename alone cannot establish a PDB/IFC classification.
    auto no_declaration = plan; no_declaration["actions"][0]["metadata"].erase("compilerPdb");
    const auto opaque = msvc::config_material_roles(no_declaration);
    assert(role(material(opaque, root/"out/compiler.pdb", "output"), "declared-output"));
    assert(!role(material(opaque, root/"out/compiler.pdb", "output"), "compiler-pdb"));
    // A separately authored release context remains a separate identity;
    // no default CRT is inferred from its configuration name.
    auto released = plan;
    for (auto& action : released["actions"]) {
        action["metadata"]["abi"]["configuration"] = "release";
        action["metadata"]["abi"]["runtime"] = "MD";
    }
    released["identity"]["configuration"] = "release"; released["identity"]["runtime"] = "MD";
    const auto release_report = msvc::config_material_roles(released);
    assert(release_report.at("configurations")[0].at("identity").at("runtime") == "MD");
    assert(planned.at("configurations")[0].at("identity").at("runtime") == "MDd");
    bool rejected = false;
    try { auto wrong = execution; wrong["mode"] = "syntax-only"; (void)msvc::config_material_roles(plan, wrong); }
    catch (const internal::Failure&) { rejected = true; }
    assert(rejected);
}
