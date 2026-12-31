// SPDX-License-Identifier: Apache-2.0
#include "native_cxc_edition.hpp"
struct Token { const char* text; std::size_t length; };
struct Case { Token args[3]; int expected; };
int main(){
    const std::vector<std::string> empty;
    if(cx::native_edition_argument(empty))return 1;
    std::vector<std::string> args(3);
    const auto* vector_data=args.data();
    for(auto& arg:args)arg.reserve(32);
    const char* pointers[]={args[0].data(),args[1].data(),args[2].data()};
    std::size_t capacities[]={args[0].capacity(),args[1].capacity(),args[2].capacity()};
    const char nulArg[]={'-','s','t','d','=','c','+','+','2','3',char()};
    const char highArg[]={'-','s','t','d','=','c','+','+','2',static_cast<char>(0x80)};
    const Case cases[]={
        {{{"-std=c++11",10},{"-c",2},{"main.cpp",8}},11},
        {{{"--stdx",6},{"-stdx",5},{"-std=gnu++11",12}},11},
        {{{"-c",2},{"-std=c++14",10},{"main.cpp",8}},14},
        {{{"-std=gnu++14",12},{"",0},{"-o",2}},14},
        {{{"-std=c++17",10},{"-c",2},{"main.cpp",8}},17},
        {{{"--stdx",6},{"-stdx",5},{"-std=gnu++17",12}},17},
        {{{"-c",2},{"-std=c++20",10},{"main.cpp",8}},20},
        {{{"-std=gnu++20",12},{"",0},{"-o",2}},20},
        {{{"-std=c++23",10},{"-c",2},{"main.cpp",8}},23},
        {{{"--stdx",6},{"-stdx",5},{"-std=gnu++23",12}},23},
        {{{"-c",2},{"-std=c++26",10},{"main.cpp",8}},26},
        {{{"-std=gnu++26",12},{"",0},{"-o",2}},26},
        {{{"-std=c++29",10},{"-c",2},{"main.cpp",8}},29},
        {{{"--stdx",6},{"-stdx",5},{"-std=gnu++29",12}},29},
        {{{"",0},{"",0},{"",0}},0},
        {{{"source.cpp",10},{"-c",2},{"-O0",3}},0},
        {{{"-std",4},{"",0},{"",0}},0},
        {{{"--std",5},{"",0},{"",0}},0},
        {{{"--std=c++23",11},{"",0},{"",0}},0},
        {{{"--std=",6},{"",0},{"",0}},0},
        {{{"-std=",5},{"",0},{"",0}},0},
        {{{"-std=c++",8},{"",0},{"",0}},0},
        {{{"-std=gnu++",10},{"",0},{"",0}},0},
        {{{"-std=cpp23",10},{"",0},{"",0}},0},
        {{{"-std=c++2b",10},{"",0},{"",0}},0},
        {{{"-std=gnu++2b",12},{"",0},{"",0}},0},
        {{{"-std=c++99",10},{"",0},{"",0}},0},
        {{{"-std=c++2",9},{"",0},{"",0}},0},
        {{{"-std=c++230",11},{"",0},{"",0}},0},
        {{{"-std=c++09",10},{"",0},{"",0}},0},
        {{{"-std=c++26",10},{"-std=c++26",10},{"",0}},0},
        {{{"-std=c++26",10},{"-std=gnu++26",12},{"",0}},0},
        {{{"-std=c++26",10},{"-std=c++29",10},{"",0}},0},
        {{{"-std=c++26",10},{"--std=c++23",11},{"",0}},0},
        {{{"-std",4},{"c++20",5},{"-std=c++26",10}},0},
        {{{"-std=c++26",10},{"--std",5},{"",0}},0},
        {{{"-std=C++23",10},{"",0},{"",0}},0},
        {{{"-std=gnu++-1",12},{"",0},{"",0}},0},
        {{{nulArg,11},{"",0},{"",0}},0},
        {{{highArg,10},{"",0},{"",0}},0},
    };
    unsigned accepted=0,rejected=0,checks=0,bytes=0;
    for(const auto& c:cases){
        for(unsigned i=0;i<3;++i)args[i].assign(c.args[i].text,c.args[i].length);
        const auto result=cx::native_edition_argument(args);
        if(bool(result)!=(c.expected!=0))return 2;
        if(result&&*result!=c.expected)return 3;
        if(result)++accepted;else ++rejected;
        if(args.data()!=vector_data||args.size()!=3)return 4;
        for(unsigned i=0;i<3;++i){
            if(args[i].data()!=pointers[i]||args[i].capacity()!=capacities[i]||
               args[i].size()!=c.args[i].length)return 5;
            for(std::size_t j=0;j<c.args[i].length;++j){
                if(args[i][j]!=c.args[i].text[j])return 6;
                ++bytes;
            }
        }
        ++checks;
    }
    if(accepted!=14||rejected!=26||checks!=40||bytes!=570)return 7;
    return 42;
}
