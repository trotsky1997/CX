// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_workspace_export.hpp"
#include "../src/cps_install_delivery.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <vector>

namespace {
using namespace cx;
using namespace cx::cps;

template<class T>
T take(Result<T> value) {
    if(!value) throw std::runtime_error(value.error().message);
    return std::move(*value);
}

void require(bool condition, const string& message) {
    if(!condition) throw std::runtime_error(message);
}

struct ToolInput {
    string name;
    Path executable;
};

struct InstalledTool {
    string name;
    string destination;
};
}

int main(int argc,char** argv) {
    using namespace cx;
    using namespace cx::cps;
    try {
        const char* usage="Usage: cxc-repl-install WORKSPACE EXECUTABLE PREFIX [--replace]\n"
                          "       cxc-repl-install WORKSPACE PREFIX --tool NAME EXECUTABLE [--tool NAME EXECUTABLE ...] [--replace]";
        require(argc>=4,usage);
        const bool replace=string(argv[argc-1])=="--replace";
        const int end=argc-(replace?1:0);
        const bool multi=end>=3 && string(argv[3])=="--tool";
        const auto root=fs::absolute(path(argv[1])).lexically_normal();
        const auto prefix=fs::absolute(path(argv[multi?2:3])).lexically_normal();
        std::vector<ToolInput> tools;
        if(multi) {
            for(int i=3;i<end;i+=3) {
                require(i+2<end && string(argv[i])=="--tool",usage);
                const string name=argv[i+1];
                require(!name.empty() && name!="--tool" && name!="--replace",usage);
                require(std::none_of(tools.begin(),tools.end(),[&](const ToolInput& t){return t.name==name;}),
                        "Duplicate tool: "+name);
                tools.push_back({name,fs::absolute(path(argv[i+2])).lexically_normal()});
            }
        } else {
            require(end==4,usage);
            tools.push_back({"cxc-repl",fs::absolute(path(argv[2])).lexically_normal()});
        }
        require(!tools.empty(),usage);
        for(const auto& tool:tools)
            require(fs::is_regular_file(tool.executable) && fs::file_size(tool.executable)>0,
                    "Missing executable for "+tool.name);
#if defined(_WIN32) && defined(__GNUC__) && defined(__x86_64__)
        const char* profile="workspace-windows-x64-gnu.json";
        const char* triple="x86_64-w64-mingw32";
#elif defined(__linux__) && defined(__x86_64__)
        const char* profile="workspace-linux-x64.json";
        const char* triple="x86_64-linux-gnu";
#else
        throw std::runtime_error("Unsupported host profile");
#endif
#if (defined(_WIN32) && defined(__GNUC__) && defined(__x86_64__)) || (defined(__linux__) && defined(__x86_64__))
        std::ifstream manifest(root/"examples/cps-self-use"/profile);
        require(bool(manifest),"Cannot open CXC CPS workspace layout");
        auto mapping=Json::parse(manifest);
        const auto profile_packages=mapping.at("packages");
        const auto profile_layouts=mapping.at("nativeLayout").at("packages");
        Json selected=Json::object();
        Json layouts=Json::array();
        Json artifacts=Json::array();
        std::vector<InstalledTool> installed;
        for(const auto& tool:tools) {
            const auto& name=tool.name;
            require(profile_packages.contains(name),"Missing workspace package: "+name);
            auto package=profile_packages.at(name);
            const auto configuration=package.at("configurations").at("Debug");
            package["configurations"]={{"Debug",configuration}};
            selected[name]=package;
            Json layout;
            for(const auto& item:profile_layouts)
                if(item.at("package")==name) {
                    require(layout.is_null(),"Duplicate native layout: "+name);
                    layout=item;
                }
            require(layout.is_object(),"Missing installed native layout: "+name);
            const auto destination=configuration.at("installedPath").get<string>();
            layout["configurations"]=Json::array({
                {{"sourceConfiguration","dev"},{"configuration","Debug"},
                 {"artifacts",Json::array({{{"node",name},{"destination",destination}}})}}
            });
            layout["sourceRoot"]=".";
            artifacts.push_back(Json{
                {"node",name},{"component",name},{"package",name},{"version",layout.at("version")},
                {"kind","app"},{"role","target"},{"configuration","dev"},{"path",u8(tool.executable)},
                {"target",layout.at("target")},{"targetTriple",triple},{"linkStatus","linked"},
                {"sourceKind","workspace"},{"workspaceMember",name}
            });
            layouts.push_back(std::move(layout));
            installed.push_back({name,destination});
        }
        mapping["packages"]=std::move(selected);
        mapping["configuration"]="Debug";
        mapping["nativeLayout"]["packages"]=std::move(layouts);
        const Json report{
            {"format","cx-build-artifacts/1"},{"status","produced"},{"ok",true},
            {"artifacts",std::move(artifacts)}
        };
        const auto exported=take(export_workspace_installation(root,mapping));
        const auto observed=take(observe_workspace_installation(exported,mapping,report,prefix));
        const auto inputs=take(native_package_layout_input(observed.at("nativeLayout"),prefix,root));
        const auto delivery=take(install_native_package_layouts(export_native_package_layouts(inputs,report),replace));
        require(delivery.at("ok")==true,"Tool package installation did not complete");
        std::vector<Package> packages;
        for(const auto& tool:installed)
            packages.push_back(take(load_package(prefix/"lib/cps"/path(tool.name)/path(tool.name+".cps"))));
        ResolveOptions options;
        options.preferences={"Debug"};
        options.target=mapping.at("platform");
        Json paths=Json::object();
        for(const auto& tool:installed) {
            const auto resolved=take(resolve(packages,{tool.name+":"+tool.name},options));
            const auto expected=u8(prefix/path(tool.destination));
            require(resolved.usage.tools.size()==1 && resolved.usage.tools.front()==expected,
                    "CPS did not expose installed executable for "+tool.name);
            paths[tool.name]=resolved.usage.tools.front();
        }
        Json output{{"tools",paths},{"prefix",u8(prefix)},{"observation","portable-focused-compilation"}};
        if(!multi) output["tool"]=paths.at("cxc-repl");
        std::cout << output.dump() << '\n';
        return 0;
#endif
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
