// SPDX-License-Identifier: Apache-2.0
#include "cps_model_operation.hpp"
struct Case { const char* data; std::size_t size; bool expected; };
int main() {
    std::string owned;
    const std::string& owner=owned;
    {
        const auto empty=cx::borrow_cps_model_operation(owner);
        if(empty.data()!=owner.data()||empty.size()!=0||cx::cps_model_operation(empty))return 1;
    }
    owned.reserve(32);const auto* fixed=owner.data();
    const char nul[]={'i','n','s','p','e','c','t','\0','x'};
    const char high[]={'i','n','s','p','e','c','t',static_cast<char>(0x80)};
    const Case cases[]={
        {"inspect",7,true},{"import",6,true},{"resolve",7,true},
        {"export",6,true},{"export-split",12,true},{"capabilities",12,true},
        {"",0,false},{"install",7,false},{"Inspect",7,false},
        {"inspec",6,false},{"inspectx",8,false},{" export",7,false},
        {nul,9,false},{high,8,false}
    };
    unsigned checks=0,accepted=0,rejected=0,bytes=0;
    for(unsigned round=0;round<4;++round) {
        for(const auto& c:cases) {
            owned.assign(c.data,c.size);
            if(owner.data()!=fixed||owner.size()!=c.size)return 2;
            {
                const auto view=cx::borrow_cps_model_operation(owner);
                if(view.data()!=owner.data()||view.size()!=owner.size())return 3;
                for(std::size_t i=0;i<c.size;++i){
                    if(view[i]!=c.data[i])return 4;
                    ++bytes;
                }
                const bool result=cx::cps_model_operation(view);
                if(result!=c.expected||cx::cps_model_operation(cx::borrow_cps_model_operation(owner))!=result)return 5;
                ++checks;if(result)++accepted;else ++rejected;
            } // no view retained over next storage mutation
        }
    }
    if(checks!=56||accepted!=24||rejected!=32||bytes!=408)return 6;
    if(!cx::cps_model_operation("export-split")||cx::cps_model_operation("install"))return 7;
    return 42;
}
