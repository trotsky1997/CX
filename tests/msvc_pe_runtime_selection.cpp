// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_pe_runtime_selection.hpp"

#include <cassert>
#include <string>
#include <vector>

int main() {
    using namespace cx::msvc;

    PeRuntimeSelectionInput input;
    input.architecture = "x64";
    input.configuration = "release";
    input.imports = {"CORE.DLL", "kernel32.dll", "vendor.lib.dll", "missing.dll"};
    input.system_dlls = {"kernel32.dll"};
    input.import_library_dlls = {"vendor.lib.dll"};
    input.components.push_back({"installed-widget", "x64", "release",
                                {"core.dll"}, {{"C:/installed/widget/bin/core.dll", "installed-widget"}}});
    input.components.push_back({"wrong-arch", "x86", "release",
                                {"wrong.dll"}, {{"C:/installed/widget/bin/wrong.dll", "wrong-arch"}}});

    const auto selected = select_pe_runtime_dlls(input);
    assert(!selected.ok); // missing.dll has no explicitly declared owner
    assert(selected.declarations.size() == 1);
    assert(selected.declarations.front().dependency == "installed-widget");
    assert(selected.system_imports.size() == 1 && selected.system_imports.front() == "kernel32.dll");
    assert(selected.import_library_imports.size() == 1 &&
           selected.import_library_imports.front() == "vendor.lib.dll");
    assert(selected.diagnostics.size() == 1);
    assert(selected.diagnostics.front().at("code") == "unresolved-import");

    PeRuntimeSelectionInput resolved;
    resolved.architecture = "x64";
    resolved.configuration = "dev";
    resolved.imports = {"helper.dll", "HELPER.DLL"};
    resolved.components.push_back({"local-helper", "x64", "dev", {"helper.dll"},
                                   {{"D:/deps/helper/bin/helper.dll", "local-helper"}}});
    const auto only_declared = select_pe_runtime_dlls(resolved);
    assert(only_declared.ok);
    assert(only_declared.declarations.size() == 1);
    assert(only_declared.system_imports.empty());
    assert(only_declared.import_library_imports.empty());

    // The selected declarations can be passed directly to the existing stage
    // planner: plan_runtime_dlls(only_declared.declarations, stage_options).
    return 0;
}
