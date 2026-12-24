// SPDX-License-Identifier: Apache-2.0
// Source-only terminal command consumption of the Engine stack contract.
#include "cxdbg_test_engine.hpp"
#include "../src/cxdbg_terminal.hpp"
#include <iostream>
#include <sstream>
using namespace cx;
using namespace cx::debug;
using namespace cx::debug::test;
int main() {
    try {
        EngineFixture engine;
        engine.stack=true; engine.stack_value.available=true; engine.stack_value.partial=true;
        engine.stack_value.reason="Fixture bounded frame-pointer stop";
        engine.stack_value.frames={{0x140001000,0x70001000,0x70001020,false,"owned","pe-rva",0x1000}};
        InputFixture input;
        input.chunks.push_back({InputState::data,"bt 0\nbt 257\nbt 1\nquit\n",{}});
        LaunchOptions launch; launch.program="explicit-fixture"; launch.directory=fs::current_path();
        std::ostringstream output,console;
        require(debug_terminal(engine,launch,input,output,console)==0,"normal terminal lifecycle must complete after bt and quit");
        require(engine.stack_requests==1 && engine.launches==1 && engine.terminations==1,
            "only the bounded valid command reaches this terminal's owned stopped engine");
        const auto displayed=console.str();
        require(displayed.find("pc=0x140001000 sp=0x70001000 bp=0x70001020")!=string::npos &&
            displayed.find("pe-rva=0x1000")!=string::npos && displayed.find("[partial:")!=string::npos,
            "terminal backtrace displays supplied actual register fields, mapping and partial reason");
        require(output.str().empty(),"debugger stack display must stay separate from program stdout");
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
