// SPDX-License-Identifier: Apache-2.0
#include "msvc_dependency_integration.hpp"
#include "msvc_backend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::msvc;
int main() {
    const auto root=fs::absolute(path("dependency-context-project")).lexically_normal();
    Json abi{{"family","msvc"},{"target","x64"},{"toolsetVersion","14.40"},{"sdkVersion","10.0"},
        {"runtime","MDd"},{"configuration","dev"},{"standard",20}};
    Json action{{"directory",u8(root)},{"program",u8(root/"cl.exe")},{"arguments",Strings{"/c","use.cpp"}},
        {"metadata",{{"source",u8(root/"use.cpp")},{"package","app"},{"abi",abi},
            {"module",{{"references",{{"demo:part",u8(root/"ifc/part.ifc")}}}}}}}};
    Json plan{{"root",u8(root)},{"identity",abi},{"generators",{{"actions",Json::array({
        {{"id","app:api"},{"outputs",Strings{"gen/api.hpp"}}}
    })}}}};
    ActionObservation observation;
    observation.toolset="14.40"; observation.sdk="10.0"; observation.target="x64";
    observation.configuration="dev"; observation.runtime="MDd";
    observation.argv=action.at("arguments").get<Strings>(); observation.sources={u8(root/"use.cpp")};
    observation.environment={{"PRIVATE_VALUE","do-not-publish-value"}};
    const auto context=action_dependency_context(plan,action,observation);
    assert(context.module_ifcs.at("demo:part")==u8(root/"ifc/part.ifc"));
    assert(context.generated_by.at(u8(root/"gen/api.hpp"))=="app:api");
    Json document{{"Version","1.2"},{"Data",{
        {"Source","use.cpp"},{"Includes",Strings{"gen/api.hpp"}},
        {"ImportedModules",Json::array({{{"Name","demo:part"},{"BMI","ifc/part.ifc"}}})}
    }}};
    const auto report=dependency_context_report(document,context);
    assert(report.at("complete")==true && report.at("ifcs").size()==1 && report.at("generators").size()==1);
    assert(report.at("generators")[0].at("generator")=="app:api");
    assert(report.dump().find("do-not-publish-value")==string::npos);
    auto prior=context.identities; prior["abi:configuration"]="release";
    const auto changed=dependency_context_report(document,context,prior);
    assert(changed.at("identityChanges").size()==1);
    const auto parsed=parse_dependency_report(document,root,root/"use.cpp");
    assert(dependency_context_report(parsed,context).at("ifcs")==report.at("ifcs"));
    auto unresolved=context; unresolved.module_ifcs.clear();
    assert(!dependency_context_report(document,unresolved).at("complete").get<bool>());
    document["Data"]["ImportedModules"][0]["BMI"]="wrong.ifc";
    bool conflict=false; try { dependency_context_report(document,context); }
    catch(const internal::Failure&) { conflict=true; }
    assert(conflict);
}
