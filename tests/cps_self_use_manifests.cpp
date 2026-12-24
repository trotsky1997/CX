// SPDX-License-Identifier: Apache-2.0
#include "cps_workspace_export.hpp"
#include <cassert>
using namespace cx;
using namespace cx::cps;
#ifndef CX_TEST_SOURCE_ROOT
#define CX_TEST_SOURCE_ROOT "."
#endif
int main() {
    const auto root=fs::absolute(path(CX_TEST_SOURCE_ROOT)).lexically_normal();
    const auto mapping=Json::parse(read(root/"examples/cps-self-use/workspace-linux-x64.json"));
    auto exported=export_workspace_installation(root,mapping);
    assert(exported && exported->at("packages").size()==11 && exported->at("workspaceRoot")==u8(root));
    const auto& files=exported->at("files");
    for(const auto& name:Strings{"cx-core","cx-model","cx-tensor","cx-gpui","cx","cx-logging","cx-test","cx-async","cx-tensor-model","cx-gpui-logging","cx-regex"}) {
        const auto descriptor="lib/cps/"+name+"/"+name+".cps";
        assert(files.contains(descriptor) && files.at(descriptor).at("name")==name);
    }
    const auto& tool=files.at("lib/cps/cx/cx.cps").at("components").at("cx");
    assert(tool.at("type")=="executable" && !tool.contains("includes") && !tool.contains("link_flags"));
    assert(files.at("lib/cps/cx/cx.cps").value("requires",Json::object()).empty());
    const auto& tensor=files.at("lib/cps/cx-tensor/cx-tensor.cps").at("components").at("cx-tensor");
    assert(tensor.at("type")=="archive" && tensor.at("configurations").size()==2);
    for(const auto& name:Strings{"cx-logging","cx-test","cx-async","cx-tensor-model","cx-gpui-logging","cx-regex"}) {
        const auto& component=files.at("lib/cps/"+name+"/"+name+".cps").at("components").at(name);
        assert(component.at("type")=="archive" && component.at("configurations").size()==2);
    }
    const auto& gpui=files.at("lib/cps/cx-gpui/cx-gpui.cps");
    assert(gpui.at("requires").contains("cx-model"));
    const auto& tensor_model=files.at("lib/cps/cx-tensor-model/cx-tensor-model.cps");
    assert(tensor_model.at("requires").contains("cx-tensor") && tensor_model.at("requires").contains("cx-model"));
    const auto& gpui_logging=files.at("lib/cps/cx-gpui-logging/cx-gpui-logging.cps");
    assert(gpui_logging.at("requires").contains("cx-gpui") && gpui_logging.at("requires").contains("cx-logging"));
    Temp arena;
    // Native product bindings do not become successes from header/source data.
    auto missing=observe_workspace_installation(*exported,mapping,Json::object(),fs::absolute(arena.dir)/"prefix");
    assert(!missing);
}
