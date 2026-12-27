// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_components.hpp"
#include <utility>

int main(){
    const char* names[]={"core","freestanding-errno","freestanding-stdio","freestanding-headers",
        "freestanding-cstdlib","freestanding-output","freestanding-string","freestanding-functional",
        "freestanding-vector","freestanding-platform","freestanding-process","freestanding-memory",
        "freestanding-stdexcept","freestanding-worker","freestanding-system-error","freestanding-fs-paths"};
    const auto& expected=cx::native_selected_runtime_components();
    if(expected.size()!=16||sizeof(std::string)!=40)return 1;
    const auto* canonical=expected.data();
    const char* expected_data[16]={};
    std::size_t expected_capacity[16]={};
    std::vector<std::string> selected;
    selected.reserve(17);
    const auto* vec=selected.data();
    const char* data[16]={};
    for(std::size_t i=0;i<16;++i){
        if(expected[i]!=names[i])return 2;
        expected_data[i]=expected[i].data();
        expected_capacity[i]=expected[i].capacity();
        std::string value;
        value.reserve(64);
        value.assign(expected[i].data(),expected[i].size());
        data[i]=value.data();
        selected.push_back(std::move(value));
        if(selected[i].data()!=data[i]||data[i]==expected_data[i]||selected[i].capacity()!=64)return 3;
    }
    std::string extra;extra.reserve(64);extra.assign("core",4);
    const auto* extra_data=extra.data();
    if(selected.capacity()!=17||extra.capacity()!=64)return 4;
    unsigned accepted=0,rejected=0;
    const auto query=[&](const std::vector<std::string>& list,bool want){
        const bool result=cx::native_selected_runtime_components_match(list);
        if(result!=want)return false;
        if(result)++accepted;else ++rejected;
        if(&cx::native_selected_runtime_components()!=&expected||expected.data()!=canonical||
           expected.size()!=16||selected.data()!=vec||selected.capacity()!=17)return false;
        for(std::size_t i=0;i<16;++i)
            if(expected[i].data()!=expected_data[i]||expected[i].capacity()!=expected_capacity[i]||
               expected[i]!=names[i])return false;
        return true;
    };
    if(!query(expected,true)||!query(selected,true))return 5;
    const std::vector<std::string> empty;
    if(!query(empty,false))return 6;
    std::string last(std::move(selected.back()));selected.pop_back();
    if(!query(selected,false)||last.data()!=data[15])return 7;
    selected.push_back(std::move(last));
    if(!query(selected,true)||selected[15].data()!=data[15])return 8;
    selected.push_back(std::move(extra));
    if(!query(selected,false)||selected.back().data()!=extra_data)return 9;
    extra=std::move(selected.back());selected.pop_back();
    if(!query(selected,true)||extra.data()!=extra_data)return 10;
    selected[0].assign(expected[1].data(),expected[1].size());
    selected[1].assign(expected[0].data(),expected[0].size());
    if(!query(selected,false))return 11;
    for(std::size_t i=0;i<2;++i)selected[i].assign(expected[i].data(),expected[i].size());
    if(!query(selected,true))return 12;
    selected[1].assign(expected[0].data(),expected[0].size());
    if(!query(selected,false))return 13;
    selected[1].assign(expected[1].data(),expected[1].size());
    if(!query(selected,true))return 14;
    for(std::size_t i=0;i<16;++i){
        const auto length=expected[i].size();
        selected[i][0]='X';
        if(!query(selected,false)||selected[i][0]!='X'||selected[i].size()!=length)return 15;
        selected[i].assign(expected[i].data(),length);
        if(!query(selected,true))return 16;
        selected[i].push_back('\0');
        if(!query(selected,false)||selected[i].size()!=length+1||selected[i][length]!='\0')return 17;
        selected[i].assign(expected[i].data(),length);
        if(!query(selected,true))return 18;
        selected[i].push_back(static_cast<char>(0x80));
        if(!query(selected,false)||selected[i].size()!=length+1||selected[i][length]!=static_cast<char>(0x80))return 19;
        selected[i].assign(expected[i].data(),length);
        if(!query(selected,true))return 20;
        if(selected[i].data()!=data[i]||selected[i].capacity()!=64||selected[i]!=expected[i])return 21;
    }
    for(std::size_t i=0;i<16;++i)
        if(selected[i].data()!=data[i]||selected[i].capacity()!=64||selected[i]!=expected[i])return 22;
    if(extra.data()!=extra_data||extra.capacity()!=64||extra!="core"||accepted!=54||rejected!=53)return 23;
    return 42;
}
