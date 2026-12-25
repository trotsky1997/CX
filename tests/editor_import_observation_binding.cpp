// SPDX-License-Identifier: Apache-2.0
#include "editor_import_observation_binding_fixture.hpp"
using namespace import_observation_fixture;
int main(){
    auto s=session();
    check(project(s,false),{"legacy.hpp","anchored.hpp"},false);
    check(project(s,true),{"legacy.hpp","anchored.hpp"},true);
    s.configuration["cxlsp"]["target"]="gpu";
    check(project(s,true),{"legacy.hpp","other-target.hpp"},true);
    s.configuration["cxlsp"]["target"]="cpu";s.configuration["cxlsp"]["profile"]="release";
    check(project(s,true),{"legacy.hpp","other-profile.hpp"},true);
    s.configuration=Json::object();
    check(project(s,true),{"legacy.hpp"},true);
    require(s.documents.at(uri).at("text")==text,"planner modified source text");
}
