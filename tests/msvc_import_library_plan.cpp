// SPDX-License-Identifier: Apache-2.0
#include "msvc_import_library_plan.hpp"

#include <cassert>
#include <string>

namespace {

using cx::Json;
using cx::Path;

void plans_explicit_import_library_and_runtime_consumers() {
    const Json project{{"configurations", Json::array({
        Json{{"name", "dev"}, {"targets", Json::array({
            Json{{"kind", "shared"}, {"output", "bin/widget.dll"},
                 {"importLibrary", "lib/widget.lib"}, {"definitionFile", "exports/widget.def"},
                 {"exp", "obj/widget.exp"}, {"pdb", "symbols/widget.pdb"},
                 {"runtimeDllConsumers", Json::array({"apps/demo.exe", "tests/widget-test.exe"})}}
        })}},
        Json{{"name", "release"}, {"targets", Json::array({
            Json{{"kind", "shared"}, {"output", "release/widget.dll"}}
        })}}
    })}};

    const Json plan = cx::msvc::import_library_plan(project, Path("C:/work/project"));
    assert(plan.at("format") == "cx-msvc-import-library-plan/1");
    const auto& entries = plan.at("configurations");
    assert(entries.size() == 2);
    assert(entries.at(0).at("configuration") == "dev");
    assert(entries.at(0).at("dll") == "C:/work/project/bin/widget.dll");
    assert(entries.at(0).at("importLibrary") == "C:/work/project/lib/widget.lib");
    assert(entries.at(0).at("importLibraryExplicit") == true);
    assert(entries.at(0).at("definitionFile") == "C:/work/project/exports/exports.def");
    assert(entries.at(0).at("exp") == "C:/work/project/obj/widget.exp");
    assert(entries.at(0).at("pdb") == "C:/work/project/symbols/widget.pdb");
    assert(entries.at(0).at("runtimeDllConsumers").size() == 2);
    assert(entries.at(1).at("importLibrary").is_null());
    assert(entries.at(1).at("importLibraryExplicit") == false);
}

void ignores_non_shared_targets() {
    const Json project{{"configurations", Json::array({Json{{"name", "dev"}, {"targets", Json::array({
        Json{{"kind", "app"}, {"output", "app.exe"}},
        Json{{"kind", "static"}, {"output", "static.lib"}}
    })}}})}};
    const Json plan = cx::msvc::import_library_plan(project, Path("C:/work"));
    assert(plan.at("configurations").empty());
}

} // namespace

int main() {
    plans_explicit_import_library_and_runtime_consumers();
    ignores_non_shared_targets();
}
