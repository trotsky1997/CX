// SPDX-License-Identifier: Apache-2.0
#include "editor_signature_active_parameter_fixture.hpp"
#include <cassert>
#include <iostream>
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main(){
    NativeSignatureActiveParameterFixture f;
    Json events=Json::array();
    auto probe=[&](const char* phase,bool support,unsigned active){
        const auto response=f.query(support,active);
        Json event{{"phase",phase},{"capability",support},{"requestedActive",active},{"answer",response}};
        events.push_back(event);
        std::cout<<event.dump()<<'\n';
    };
    probe("legacy-second",false,1);
    probe("modern-first",true,0);
    probe("modern-second",true,1);
    probe("modern-third",true,2);
    assert(events[0]["answer"]["activeParameter"]==0);
    for(std::size_t i=1;i<events.size();++i) {
        const auto& response=events[i]["answer"];
        assert(!response.contains("activeParameter")&&response["activeSignature"]==0);
        assert(response["signatures"][0]["activeParameter"]==0);
        assert(response["signatures"][1]["activeParameter"]==i-1);
        assert(!response["signatures"][2].contains("activeParameter"));
    }
}
