// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include "msvc_native_diagnostic_links.hpp"
#include <cassert>
using namespace cx;
int main() {
    Temp arena; const auto root=fs::absolute(arena.dir).lexically_normal();
    write(root/"generated.cpp","int main() { return missing; }\n");
    Json tools{{"format","cx-msvc-toolchain/1"},{"family","msvc"},{"host","x64"},{"target","x64"},
        {"toolsetVersion","14.40"},{"sdkVersion","10.0"},{"environment",Json::object()},
        {"tools",{{"cl",u8(root/"cl.exe")}}},{"capabilities",{{"sourceDependencies",false}}},
        {"includeDirectories",Json::array()},{"libraryDirectories",Json::array()}};
    Json unit{{"source","generated.cpp"},{"object","out.obj"},{"directory",u8(root)},{"standard",20},{"configuration","dev"},
        {"sourceLinks",Json::array({{{"generated","generated.cpp"},{"generatedLine",7},{"generatedColumn",3},
            {"original","original.cpp2"},{"originalLine",4},{"originalColumn",2}}})}};
    const auto action=msvc::compile_action(tools,unit);
    assert(action.at("metadata").at("sourceLinks")==unit.at("sourceLinks"));
    msvc::NativeDiagnosticContext context; context.directory=root; context.unit="generated.cpp"; context.target="library";
    context.source_links.push_back({"generated.cpp",7,3,"original.cpp2",4,2});
    const auto diagnostics=msvc::native_diagnostic_links(
        "generated.cpp(7,3): error C2065: 'missing': undeclared identifier\n"
        "generated.cpp(9,1): warning C4100: unreferenced parameter\n",context);
    assert(diagnostics.at("records").size()==2);
    const auto& first=diagnostics.at("records")[0];
    assert(first.at("target")=="library" && first.at("unit")==u8(root/"generated.cpp"));
    assert(first.at("source")==u8(root/"generated.cpp") && first.at("original").at("source")==u8(root/"original.cpp2"));
    assert(first.at("original").at("line")==4 && first.at("original").at("column")==2);
    assert(!diagnostics.at("records")[1].contains("original"));
    // A second conflicting exact mapping leaves the actual native location.
    context.source_links.push_back({"generated.cpp",7,3,"another.cpp2",4,2});
    assert(!msvc::native_diagnostic_links("generated.cpp(7,3): error C2065: missing\n",context).at("records")[0].contains("original"));
}
