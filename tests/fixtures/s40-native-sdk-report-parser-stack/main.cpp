// SPDX-License-Identifier: Apache-2.0
#include <cx/json_profile.hpp>
#include <vector>
#include <set>
#include <string>
#include <string_view>
using Json=nlohmann::json;
struct Observed {
    unsigned starts=0,ends=0,keys=0,peak=0,remaining=0;
    bool accepted=false,duplicate=false,discarded=false;
};
// Exact SDK report callback shape plus independent event observations;
// genuine vendor parser and selected owners, not a parser simulation.
static void parse(std::string_view bytes,Observed& result){
    bool duplicate=false;
    std::vector<std::set<std::string>> members;
    auto callback=[&](int,Json::parse_event_t event,Json& value){
        switch(event){
        case Json::parse_event_t::object_start:
            members.push_back(std::set<std::string>{});
            ++result.starts;
            if(members.size()>result.peak)result.peak=static_cast<unsigned>(members.size());
            break;
        case Json::parse_event_t::key:
            ++result.keys;
            if(!members.back().insert(value.get<std::string>()).second)duplicate=true;
            break;
        case Json::parse_event_t::object_end:members.pop_back();++result.ends;break;
        default:break;
        }
        return true;
    };
    auto report=Json::parse(bytes,callback,false);
    result.duplicate=duplicate;
    result.discarded=report.is_discarded();
    result.accepted=!duplicate&&report.is_object();
    result.remaining=static_cast<unsigned>(members.size());
}
struct Case {
    const char* bytes;std::size_t size;bool accepted,duplicate,discarded;
    unsigned objects;
};
int main(){
    const char simple[]="{\"a\":1,\"b\":2}";
    const char nested[]="{\"a\":1,\"nested\":{\"a\":2},\"array\":[{\"a\":3},{\"a\":4}]}";
    const char empty_nested[]="{\"a\":{}}";
    const char dup_top[]="{\"a\":1,\"a\":2}";
    const char dup_nested[]="{\"nested\":{\"a\":1,\"a\":2}}";
    const char dup_array[]="{\"array\":[{\"a\":1,\"a\":2}]}";
    const char counted[]="{\"a\\u0000b\":1,\"a\":2,\"\\u00e9\":3}";
    const char nul_dup[]="{\"a\\u0000b\":1,\"a\\u0000b\":2}";
    const char high_dup[]="{\"\xC3\xA9\":1,\"\\u00e9\":2}";
    const char truncated[]="{\"a\":1,";
    const char raw_nul[]={'{','"','a',char(),'b','"',':','1','}'};
    const char raw_high[]={'{','"',static_cast<char>(0x80),'"',':','1','}'};
    const char array_top[]="[]";
    const Case cases[]={
        {simple,sizeof(simple)-1,true,false,false,1},
        {nested,sizeof(nested)-1,true,false,false,4},
        {empty_nested,sizeof(empty_nested)-1,true,false,false,2},
        {dup_top,sizeof(dup_top)-1,false,true,false,1},
        {dup_nested,sizeof(dup_nested)-1,false,true,false,2},
        {dup_array,sizeof(dup_array)-1,false,true,false,2},
        {counted,sizeof(counted)-1,true,false,false,1},
        {nul_dup,sizeof(nul_dup)-1,false,true,false,1},
        {high_dup,sizeof(high_dup)-1,false,true,false,1},
        {truncated,sizeof(truncated)-1,false,false,true,0},
        {raw_nul,sizeof(raw_nul),false,false,true,0},
        {raw_high,sizeof(raw_high),false,false,true,0},
        {array_top,sizeof(array_top)-1,false,false,false,0}
    };
    unsigned accepted=0,duplicates=0,discarded=0,nonobject=0,completed_objects=0;
    for(unsigned i=0;i<13;++i){
        Observed o;
        parse(std::string_view(cases[i].bytes,cases[i].size),o);
        if(o.accepted!=cases[i].accepted||o.duplicate!=cases[i].duplicate||
           o.discarded!=cases[i].discarded)return 1+static_cast<int>(i);
        if(o.starts<o.ends||o.remaining!=o.starts-o.ends||o.peak>o.starts)return 15;
        if(!o.discarded){
            if(o.starts!=cases[i].objects||o.ends!=o.starts||o.remaining!=0)return 16;
            completed_objects+=o.ends;
        }
        if(i==1&&(o.peak!=2||o.keys!=6))return 17;
        if(i==6&&o.keys!=3)return 18;
        if(o.accepted)++accepted;
        else if(o.duplicate)++duplicates;
        else if(o.discarded)++discarded;
        else ++nonobject;
    }
    if(accepted!=4||duplicates!=5||discarded!=3||nonobject!=1||completed_objects!=15)return 19;
    return 42;
}
