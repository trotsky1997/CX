// SPDX-License-Identifier: Apache-2.0
#include <vector>
#include <string>
#include <utility>
// The exact real discovery predicate, not the full profile validator.
static bool single_runtime(const std::vector<std::string>& requested){
    return requested.size()==1 && requested[0]=="freestanding-runtime";
}
struct Case {const char* data;std::size_t size;bool accepted;};
int main(){
    std::vector<std::string> requested;requested.reserve(2);
    std::string a,b;a.reserve(32);b.reserve(32);
    const auto* vec=requested.data();
    const auto* ap=a.data();const auto* bp=b.data();
    const auto acap=a.capacity(),bcap=b.capacity();
    if(requested.capacity()!=2||acap!=32||bcap!=32||
       sizeof(std::string)!=40||single_runtime(requested))return 1;
    unsigned accepted=0,rejected=1;
    requested.push_back(std::move(a));
    const char exact[]="freestanding-runtime";
    const char prefix_add[]="xfreestanding-runtime";
    const char suffix_add[]="freestanding-runtimex";
    const char wrong_case[]="Freestanding-runtime";
    const char embedded[]="freestanding-runtime\0x";
    const char high[]="freestanding-runtime\x80";
    const char shorter[]="freestanding-runtim";
    const char other[]="core";
    const Case cases[]={{exact,sizeof(exact)-1,true},{"",0,false},
        {shorter,sizeof(shorter)-1,false},{prefix_add,sizeof(prefix_add)-1,false},
        {suffix_add,sizeof(suffix_add)-1,false},{wrong_case,sizeof(wrong_case)-1,false},
        {embedded,sizeof(embedded)-1,false},{high,sizeof(high)-1,false},
        {other,sizeof(other)-1,false}};
    unsigned checks=0;
    for(unsigned i=0;i<9;++i){
        requested[0].assign(cases[i].data,cases[i].size);
        for(unsigned round=0;round<16;++round){
            const bool result=single_runtime(requested);
            if(result!=cases[i].accepted)return 2;
            if(result)++accepted;else ++rejected;
            if(requested.data()!=vec||requested.capacity()!=2||requested.size()!=1||
               requested[0].data()!=ap||requested[0].capacity()!=acap||
               requested[0].size()!=cases[i].size)return 3;
            for(std::size_t j=0;j<cases[i].size;++j)
                if(requested[0][j]!=cases[i].data[j])return 4;
            ++checks;
        }
    }
    requested[0].assign(exact,sizeof(exact)-1);
    b.assign(exact,sizeof(exact)-1);
    requested.push_back(std::move(b));
    if(single_runtime(requested))return 5;
    ++rejected;
    requested[1].assign(other,sizeof(other)-1);
    if(single_runtime(requested))return 6;
    ++rejected;
    requested[0].assign(other,sizeof(other)-1);
    requested[1].assign(exact,sizeof(exact)-1);
    if(single_runtime(requested))return 7;
    ++rejected;
    requested[1].assign("",0);
    if(single_runtime(requested)||requested[0].data()!=ap||requested[1].data()!=bp||
       requested[0].capacity()!=acap||requested[1].capacity()!=bcap||requested.data()!=vec)return 8;
    ++rejected;
    requested.pop_back();
    requested[0].assign(exact,sizeof(exact)-1);
    if(!single_runtime(requested)||requested[0].data()!=ap)return 9;
    ++accepted;
    requested.pop_back();
    if(single_runtime(requested)||requested.data()!=vec||requested.capacity()!=2)return 10;
    ++rejected;
    if(checks!=144||accepted!=17||rejected!=134)return 11;
    return 42;
}
