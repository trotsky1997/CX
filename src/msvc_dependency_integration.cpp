// SPDX-License-Identifier: Apache-2.0
#include "msvc_dependency_integration.hpp"

namespace cx::msvc {
DependencyContext action_dependency_context(const Json& plan,const Json& action,
                                             const ActionObservation& observation) {
    DependencyContext result;
    result.directory=path(action.at("directory").get<string>());
    const auto metadata=action.value("metadata",Json::object());
    result.source=path(metadata.at("source").get<string>()); result.action=observation;
    const auto identity=metadata.value("abi",plan.value("identity",Json::object()));
    for(const auto& [name,value]:identity.items())
        result.identities["abi:"+name]=value.is_string()?value.get<string>():value.dump();
    if(metadata.contains("package")) result.identities["package"]=metadata.at("package").get<string>();
    const auto module=metadata.value("module",Json::object());
    const auto references = module.value("references",Json::object());
    for(const auto& [name,file]:references.items()) {
        result.module_ifcs.emplace(name,file.get<string>());
        result.identities["module:"+name]=file.get<string>();
    }
    for(const auto& header:module.value("headerUnits",Json::array())) {
        const auto file=header.at("ifc").get<string>();
        const auto source=header.at("path").get<string>();
        result.header_ifcs.emplace(source,file);
        if(header.contains("name")) result.header_ifcs.emplace(header.at("name").get<string>(),file);
        result.identities["header:"+source]=file;
    }
    if(metadata.contains("pch")) result.identities["pch"]=metadata.at("pch").dump();
    const auto root=path(plan.at("root").get<string>());
    for(const auto& generator:plan.value("generators",Json::object()).value("actions",Json::array())) {
        const auto id=generator.at("id").get<string>();
        for(const auto& output:generator.value("outputs",Json::array())) {
            auto file=path(output.get<string>());
            if(file.is_relative()) file=root/file;
            const auto name=u8(file.lexically_normal());
            const auto inserted=result.generated_by.emplace(name,id);
            if(!inserted.second && inserted.first->second!=id)
                fail("msvc_dependency_context","generated output has multiple declared providers: "+name);
            result.identities["generated:"+name]=id;
        }
    }
    return result;
}
}
