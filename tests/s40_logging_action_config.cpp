// SPDX-License-Identifier: Apache-2.0
#include "../src/logging_action.hpp"
#include <cassert>
namespace { struct Raised { int code; }; }
int main(){
    using namespace cx;
    namespace config=cx::logging_config;
    Temp arena;
    int calls=0;
    // No manifest and explicit off both directly call the actual action.
    assert(config::logged_tool(arena.dir,"absent","local",[&]{++calls;return 7;})==7);
    assert(config::logged_operation(Json{{"level","off"},{"output","file"},{"file","off.log"}},
           arena.dir,"off","local",[&]{++calls;return 11;})==11);
    assert(calls==2 && !fs::exists(arena.dir/"off.log"));
    write(arena.dir/"cx.toml","[package]\nname = \"logging-action\"\n[logging]\nlevel = \"info\"\n"
          "format = \"json-lines\"\noutput = \"file\"\nfile = \"events.log\"\n");
    assert(config::logged_tool(arena.dir,"checked","local",[&]{++calls;return 5;})==5);
    try{(void)config::logged_tool(arena.dir,"throwing","local",[&]()->int{++calls;throw Raised{19};});assert(false);}
    catch(const Raised& e){assert(e.code==19);}
    assert(calls==4);
    // Each owning logger flushes before return/rethrow. Read actual bytes now;
    // parse each real JSON record using the canonical counted JSON profile.
    const auto bytes=read(arena.dir/"events.log");
    std::vector<Json> events;
    size_t begin=0;
    while(begin<bytes.size()){
        auto end=bytes.find('\n',begin);assert(end!=string::npos);
        auto event=Json::parse(bytes.substr(begin,end-begin));events.push_back(std::move(event));begin=end+1;
    }
    assert(events.size()==4);
    const char* messages[]={"command started","command finished","command started","command failed"};
    const char* levels[]={"info","warn","info","error"};
    const char* commands[]={"checked","checked","throwing","throwing"};
    for(size_t index=0;index<events.size();++index){
        const auto& event=events[index];assert(event.at("message")==messages[index]&&event.at("level")==levels[index]&&
            event.at("category")=="cx.command"&&event.at("timestamp_ms").is_number_integer());
        bool command=false,target=false,exit=false;
        for(const auto& field:event.at("fields")){
            if(field.at("name")=="command"){assert(field.at("value")==commands[index]);command=true;}
            else if(field.at("name")=="target"){assert(field.at("value")=="local");target=true;}
            else if(field.at("name")=="exitCode"){assert(index==1&&field.at("value")==5);exit=true;}
        }
        assert(command&&target&&exit==(index==1));
    }
    return 0;
}
