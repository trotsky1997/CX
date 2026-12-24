// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_workspace_export.hpp"
#include <cassert>
#include <fstream>
#include <iostream>

int main(int argc,char** argv) {
    using namespace cx;
    using namespace cx::cps;
    if(argc!=2) return 2;
    const auto root=fs::absolute(path(argv[1]));
    for(const auto& [filename,suffix]:std::vector<std::pair<string,string>>{
            {"workspace-linux-x64.json",""},{"workspace-windows-x64-gnu.json",".exe"}}) {
        std::ifstream input(root/"examples"/"cps-self-use"/filename);
        assert(input);
        const auto mapping=Json::parse(input);
        auto exported=export_workspace_installation(root,mapping);
        if(!exported) { std::cerr<<exported.error().message<<'\n'; return 1; }
        assert(exported->at("packages").size()==3);
        for(const auto& name:Strings{"cxc","cxc-interpreter","cxc-repl"}) {
            const auto& descriptor=exported->at("files").at("lib/cps/"+name+"/"+name+".cps");
            assert(descriptor.value("requires",Json::object()).empty());
            const auto& component=descriptor.at("components").at(name);
            assert(component.at("type")=="executable");
            for(const auto& configuration:Strings{"Debug","Release"}) {
                const auto& attributes=component.at("configurations").at(configuration);
                assert(attributes.at("location")=="@prefix@/bin/"+configuration+"/"+name+suffix);
                assert(!attributes.contains("includes") && !attributes.contains("link_flags"));
            }
        }
    }
}
