// SPDX-License-Identifier: Apache-2.0
#include "../src/tool_action_ref.hpp"
using Action=cx::logging_config::ToolActionRef;
struct Raised { int code; };
int call_now(const Action& action){return action();}
int main(int argc,char**){
    int calls=0,status=5;
    const auto action=[&](){++calls;return status;};
    const Action borrowed(action);
    if(sizeof(Action)!=16||calls!=0||call_now(borrowed)!=5||calls!=1)return 1;
    status=19;
    if(call_now(borrowed)!=19||calls!=2)return 2;
    if(argc==2){
        status=42;
        if(call_now(borrowed)!=42||calls!=3)return 7;
        return 42;
    }
    const auto fail=[&]()->int{++calls;throw Raised{status};};
    const Action raising(fail);
    try{(void)call_now(raising);return 3;}catch(const Raised& e){if(e.code!=19)return 4;}
    if(calls!=3)return 5;
    status=42;
    if(call_now(borrowed)!=42||calls!=4)return 6;
    return 42;
}
