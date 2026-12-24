// SPDX-License-Identifier: Apache-2.0
#include "msvc_compile_context_for_editor.hpp"
#include <cassert>

namespace {
using namespace cx;

Json fixture_plan() {
    return {{"format", "cx-msvc-plan/1"}, {"mode","build"}, {"root","C:/project"}, {"actions", Json::array({
        {{"id", "compile-1"}, {"directory", "C:/project"}, {"kind","compile"}, {"program","cl.exe"}, {"arguments",Json::array({"/c","generated.cpp"})}, {"inputs",Json::array({"generated.cpp"})}, {"outputs",Json::array({"generated.obj"})},
         {"metadata", {{"package", "app"}, {"configuration", "Debug"},
                       {"source", "generated.cpp"},
                       {"cpp2Translation", {{"source", "main.cpp2"}, {"generatedSource", "generated.cpp"}}}}}}
    })}};
}

Json fixture_capture() {
    return {{"compile-1", {
        {"argv", Json::array({"cl.exe", "/c", "/MDd", "/I", "include", "/external:I", "sdk", "/DDEBUG=1", "/UOLD", "/FIforced.hpp", "/ifcSearchDir", "ifc", "/reference", "M=ifc/M.ifc", "generated.cpp"})},
        {"sourceDependencies", {{"Version", "1.2"}, {"Data", {
            {"Source", "generated.cpp"}, {"Includes", Json::array({"include/a.hpp"})},
            {"ImportedModules", Json::array({{{"Name", "M"}, {"BMI", "ifc/M.ifc"}}})}
        }}}}
    }}};
}

// Source-only fixture entry point, available to the project's test runner.
void editor_context_fixture_cases() {
    const auto plan = fixture_plan();
    auto captures = fixture_capture();
    const auto projected = msvc::compile_context_for_editor(plan, captures);
    assert(projected.at("contexts").size() == 1);
    const auto& context = projected.at("contexts").at(0);
    assert(context.at("target") == "app");
    assert(context.at("configuration") == "Debug");
    assert(context.at("source") == "C:/project/main.cpp2");
    const auto& compile = context.at("compileContext");
    assert(compile.at("generatedSource") == "C:/project/generated.cpp");
    assert(compile.at("runtimeOption") == "MDd");
    assert(compile.at("includeDirectories").at(0) == "C:/project/include");
    assert(compile.at("externalIncludeDirectories").at(0) == "C:/project/sdk");
    assert(compile.at("defines").at(0) == "DEBUG=1");
    assert(compile.at("undefines").at(0) == "OLD");
    assert(compile.at("dependencies").at("includes").at(0) == "C:/project/include/a.hpp");
    assert(compile.at("moduleReferences").at(0).at("path") == "C:/project/ifc/M.ifc");

    captures["compile-1"]["argv"].push_back("@unexpanded.rsp");
    const auto response = msvc::compile_context_for_editor(plan, captures);
    assert(response.at("contexts").empty());
    assert(response.at("records").at(0).at("supported") == false);

    captures = fixture_capture();
    captures["compile-1"]["sourceDependencies"]["Data"]["Source"] = "different.cpp";
    assert(msvc::compile_context_for_editor(plan, captures).at("contexts").empty());
    assert(msvc::compile_context_for_editor(plan, Json::object()).at("contexts").empty());

    auto ordinary = plan;
    ordinary["actions"][0]["metadata"].erase("cpp2Translation");
    const auto normal = msvc::compile_context_for_editor(ordinary, fixture_capture());
    assert(normal.at("contexts").at(0).at("source") == "C:/project/generated.cpp");
}
} // namespace

int main() { editor_context_fixture_cases(); }
