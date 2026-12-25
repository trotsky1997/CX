// SPDX-License-Identifier: Apache-2.0
#include "editor_import_observation_binding_fixture.hpp"
#include <iostream>
using namespace import_observation_fixture;
int main(){
    for(string mode:{"exact","target","profile","absent"}){
        auto s=session();
        Strings headers={"legacy.hpp"};
        if(mode=="exact")headers.push_back("anchored.hpp");
        if(mode=="target"){s.configuration["cxlsp"]["target"]="gpu";headers.push_back("other-target.hpp");}
        if(mode=="profile"){s.configuration["cxlsp"]["profile"]="release";headers.push_back("other-profile.hpp");}
        if(mode=="absent")s.configuration=Json::object();
        for(bool versioned:{false,true}){
            const auto actions=project(s,versioned);check(actions,headers,versioned);
            require(s.documents.at(uri).at("text")==text,"instrument planner mutated source");
            std::cout<<Json({{"context",mode},{"documentChanges",versioned},{"actions",actions}}).dump()<<'\n';
        }
    }
}
