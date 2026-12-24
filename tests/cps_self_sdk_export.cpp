// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_workspace_export.hpp"

#include <cassert>
#include <fstream>
#include <iostream>

#ifndef CX_TEST_SOURCE_ROOT
#define CX_TEST_SOURCE_ROOT "."
#endif

int main() {
    using namespace cx;
    using namespace cx::cps;
    const auto root=fs::absolute(path(CX_TEST_SOURCE_ROOT));
    for(const char* profile:{"workspace-linux-x64.json","workspace-windows-x64-gnu.json"}) {
        std::ifstream input(root/"examples"/"cps-self-use"/profile);
        assert(input);
        const auto mapping=Json::parse(input);
        auto result=export_workspace_installation(root,mapping);
        if(!result) {
            std::cerr<<result.error().message<<'\n';
            return 1;
        }
        assert(result->at("packages").size()==11);
        const auto& files=result->at("files");
        for(const auto& name:Strings{"cx-model","cx-logging","cx-test","cx-async","cx-tensor-model","cx-gpui-logging","cx-regex"}) {
            const auto& component=files.at("lib/cps/"+name+"/"+name+".cps").at("components").at(name);
            assert(component.at("type")=="archive");
            assert(component.at("configurations").at("Debug").at("location")=="@prefix@/lib/Debug/lib"+name+".a");
            assert(component.at("configurations").at("Release").at("location")=="@prefix@/lib/Release/lib"+name+".a");
        }
        assert(files.at("lib/cps/cx-regex/cx-regex.cps").at("requires").contains("cx-core"));
        assert(files.at("lib/cps/cx-model/cx-model.cps").at("requires").contains("cx-core"));
        const auto& gpui=files.at("lib/cps/cx-gpui/cx-gpui.cps");
        assert(gpui.at("requires").contains("cx-model"));
        const auto& tensor=files.at("lib/cps/cx-tensor-model/cx-tensor-model.cps");
        assert(tensor.at("requires").contains("cx-tensor") && tensor.at("requires").contains("cx-model"));
        const auto& ui=files.at("lib/cps/cx-gpui-logging/cx-gpui-logging.cps");
        assert(ui.at("requires").contains("cx-gpui") && ui.at("requires").contains("cx-logging"));
    }
}
