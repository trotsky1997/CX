// SPDX-License-Identifier: Apache-2.0
#include "editor_signature_label_offsets_fixture.hpp"
#include <cassert>
#include <iostream>

using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;

int main() {
    SignatureLabelOffsetsFixture f;
    Json events=Json::array();
    auto probe=[&](const char* phase, const Json& capability, unsigned active) {
        const auto result=f.query(capability,active);
        Json event{{"phase",phase},{"capability",capability},{"requestedActive",active},{"answer",result}};
        events.push_back(event);
        std::cout<<event.dump()<<'\n';
    };
    probe("legacy",false,0);
    probe("offset-first",true,0);
    probe("offset-second",true,1);
    probe("offset-variadic",true,2);
    assert(events[0]["answer"]["signatures"][0]["parameters"][0]["label"]=="𝕋");
    const Json labels=Json::array({Json::array({6,8}),Json::array({10,12}),Json::array({14,17})});
    for (std::size_t i=1;i<events.size();++i) {
        const auto& answer=events[i]["answer"];
        assert(answer["activeParameter"]==i-1);
        const auto& params=answer["signatures"][0]["parameters"];
        for (std::size_t j=0;j<3;++j) assert(params[j]["label"]==labels[j]);
    }
}
