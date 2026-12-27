// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_include_order.hpp"
#include <cx/native_output_api.hpp>
#include <new>

using cx::fmt::detail::include_order::Line;
using cx::fmt::detail::include_order::less_include;
using cx::fmt::detail::include_order::stable_order;
using std::string_view;

bool marker(char c) {
    auto& out=cx::native::standard_output();
    return cx::native::output_write(out,&c,1) && cx::native::output_flush(out);
}
Line entry(std::size_t id,bool system,string_view key) {
    return Line{id,id+2,id+1,true,system,key};
}
bool check(const Line& line,std::size_t id,bool system,string_view key) {
    return line.begin==id && line.end==id+2 && line.content_end==id+1 &&
        line.include && line.system==system && line.key==key && line.key.data()==key.data();
}
bool measured_order(std::vector<Line>& lines) {
    if(!marker('B'))return false;
    stable_order(lines);
    return marker('E');
}
// Task-local scratch allocation failure: the source's one exact
// capacity-four owner map precedes the first possible scratch map.
// The observer injects only the second mmap and checks exact extent.
int scratch_failure() {
    std::vector<Line> lines;
    lines.reserve(4);
    const auto k=string_view("a",1), z=string_view("z",1);
    lines.push_back(entry(0,false,z));lines.push_back(entry(1,true,z));
    lines.push_back(entry(2,true,k));lines.push_back(entry(3,false,k));
    const auto* data=lines.data();const auto capacity=lines.capacity();
    if(!marker('B'))return 21;
    bool caught=false;
    try { stable_order(lines); }
    catch(const std::bad_alloc& error) { (void)error; caught=true; }
    if(!caught||lines.size()!=4||lines.capacity()!=capacity||lines.data()!=data||
       !check(lines[0],0,false,z)||!check(lines[1],1,true,z)||
       !check(lines[2],2,true,k)||!check(lines[3],3,false,k))return 22;
    if(!marker('C'))return 23;
    return 42;
}
int main(int argc,char** argv) {
    (void)argv;
    if(argc>1)return scratch_failure();
    const string_view keys[]={string_view{},string_view("a",1),string_view("a\0",2),
        string_view("aa",2),string_view("\xff",1)};
    {
        std::vector<Line> lines;
        if(!measured_order(lines)||!lines.empty())return 1;
    }
    {
        std::vector<Line> lines;
        lines.reserve(1);lines.push_back(entry(7,false,keys[2]));
        const auto* data=lines.data();
        if(!measured_order(lines)||lines.data()!=data||!check(lines[0],7,false,keys[2]))return 2;
    }
    {
        std::vector<Line> lines;lines.reserve(6);
        lines.push_back(entry(0,true,keys[0]));
        lines.push_back(entry(1,true,keys[2]));
        lines.push_back(entry(2,true,keys[2]));
        lines.push_back(entry(3,true,keys[4]));
        lines.push_back(entry(4,false,keys[1]));
        lines.push_back(entry(5,false,keys[3]));
        const auto* data=lines.data();
        if(!measured_order(lines)||lines.data()!=data)return 3;
        if(!check(lines[0],0,true,keys[0])||!check(lines[1],1,true,keys[2])||
           !check(lines[2],2,true,keys[2])||!check(lines[3],3,true,keys[4])||
           !check(lines[4],4,false,keys[1])||!check(lines[5],5,false,keys[3]))return 4;
    }
    {
        std::vector<Line> lines;lines.reserve(10);
        lines.push_back(entry(0,false,keys[4]));
        lines.push_back(entry(1,true,keys[3]));
        lines.push_back(entry(2,false,keys[0]));
        lines.push_back(entry(3,true,keys[1]));
        lines.push_back(entry(4,true,keys[2]));
        lines.push_back(entry(5,true,keys[2]));
        lines.push_back(entry(6,false,keys[1]));
        lines.push_back(entry(7,true,keys[0]));
        lines.push_back(entry(8,true,keys[4]));
        lines.push_back(entry(9,false,keys[4]));
        if(!measured_order(lines))return 5;
        const unsigned ids[]={7,3,4,5,1,8,2,6,0,9};
        const unsigned ks[]={0,1,2,2,3,4,0,1,4,4};
        for(unsigned i=0;i<10;++i)
            if(!check(lines[i],ids[i],i<6,keys[ks[i]]))return 6;
        for(unsigned i=1;i<10;++i)if(less_include(lines[i],lines[i-1]))return 7;
    }
    {
        std::vector<Line> lines;
        constexpr std::size_t count=4097;
        lines.reserve(count);
        for(std::size_t i=0;i<count;++i) {
            const auto bucket=(i*7+3)%10;
            lines.push_back(entry(i,bucket<5,keys[bucket%5]));
        }
        if(!measured_order(lines)||lines.size()!=count)return 8;
        // Independent exact stable oracle: each key/system bucket is
        // visited in rank order, each original source identity in order.
        std::size_t at=0;
        for(unsigned b=0;b<10;++b)
            for(std::size_t i=0;i<count;++i)
                if((i*7+3)%10==b) {
                    if(at>=count||!check(lines[at],i,b<5,keys[b%5]))return 9;
                    ++at;
                }
        if(at!=count)return 10;
    }
    return 42;
}
