// SPDX-License-Identifier: Apache-2.0
#include <string>
struct Case { const char* data; std::size_t size; const char* prefix; bool expected; };
int main(){
    std::string owned;const std::string& owner=owned;
    if(!owner.starts_with("")||owner.starts_with("x")||owner.starts_with('x'))return 1;
    owned.reserve(32);const auto* fixed=owner.data();const auto cap=owner.capacity();
    const char embedded[]={'a',char(),'x'};
    const char nul_first[]={char(),'a'};
    const char terminated[]={'a',char(),'z',char()};
    const char high[]={static_cast<char>(0x80),static_cast<char>(0xff),char(),'z'};
    const char hp[]={static_cast<char>(0x80),static_cast<char>(0xff),char()};
    const char badhp[]={static_cast<char>(0x80),static_cast<char>(0xfe),char()};
    const Case cases[]={
        {"",0,"",true},{"",0,"x",false},
        {"-std=c++29",10,"-std=",true},{"--std=c++29",11,"--std=",true},
        {"-std",4,"-std=",false},{"--std",5,"--std=",false},
        {"-std=gnu++29",12,"-std=",true},{"--stdx",6,"--std=",false},
        {"-std==",6,"-std=",true},{"other",5,"-std=",false},
        {"abc",3,"abc",true},{"abc",3,"ab",true},{"abc",3,"abcd",false},
        {"abc",3,"",true},{"abc",3,"ax",false},{"abc",3,"bc",false},
        {embedded,3,"a",true},{embedded,3,"ab",false},
        {embedded,3,terminated,true},{nul_first,2,"",true},
        {nul_first,2,"a",false},{high,4,hp,true},{high,4,badhp,false},
        {"x",1,"longer than this short owned string",false}
    };
    unsigned matches=0,misses=0,self=0,charchecks=0,bytechecks=0;
    for(unsigned round=0;round<4;++round){
        for(const auto& c:cases){
            owned.assign(c.data,c.size);
            const auto result=owner.starts_with(c.prefix);
            if(result!=c.expected)return 2;
            if(result)++matches;else ++misses;
            if(!owner.starts_with(owner.c_str()))return 3;
            ++self;
            const bool first_dash=c.size!=0&&c.data[0]=='-';
            if(owner.starts_with('-')!=first_dash)return 4;
            ++charchecks;
            if(owner.data()!=fixed||owner.capacity()!=cap||owner.size()!=c.size)return 5;
            for(std::size_t i=0;i<c.size;++i){if(owner[i]!=c.data[i])return 6;++bytechecks;}
        }
    }
    owned.clear();
    if(!owner.starts_with("")||owner.starts_with("x")||owner.data()!=fixed||owner.capacity()!=cap)return 7;
    if(matches!=48||misses!=48||self!=96||charchecks!=96||bytechecks!=396)return 8;
    return 42;
}
