// SPDX-License-Identifier: Apache-2.0
// Source-only normal DAP stackTrace calls. No child is run by this test source.
#include "cxdbg_material_fixture.hpp"
#include "cxdbg_test_engine.hpp"
#include <iostream>
using namespace cx;
using namespace cx::debug;
using namespace cx::debug::test;
int main() {
    try {
        fixture::Directory files;
        const auto program=files.write("owned.exe",fixture::pe());
        const auto symbols=files.write("explicit.pdb",fixture::pdb());
        auto engine=std::make_unique<EngineFixture>();
        auto* owned=engine.get(); owned->stack=true;
        owned->stack_value.available=true; owned->stack_value.partial=true;
        owned->stack_value.reason="Fixture limited frame-pointer chain";
        owned->stack_value.frames={{0x140001000,0x70001000,0x70001020,false,u8(program),"pe-rva",0x1000},
            {0x7ff000000008,0x70001030,0,true,{},{},{}}};
        DapSession session(std::move(engine),files.root);
        const auto initialized=session.handle(request(1,"initialize"));
        require(response(initialized)["body"]["cxdbg"]["stackTrace"]==true &&
            response(initialized)["body"]["cxdbg"]["stackVariables"]==false, "stack capability reflects the engine without claiming variables");
        require(response(session.handle(request(2,"stackTrace",{{"threadId",7}})))["success"]==false && owned->stack_requests==0,
            "a pre-launch stack request cannot inspect any process");
        session.handle(request(3,"launch",{{"program",u8(program)},{"symbolFile",u8(symbols)}}));
        require(response(session.handle(request(4,"configurationDone")))["success"]==true, "normal owned launch must complete");
        const auto first=session.handle(request(5,"stackTrace",{{"threadId",7},{"levels",1}}));
        const auto& frame=response(first)["body"]["stackFrames"][0];
        const auto first_id=frame["id"], first_epoch=frame["cxdbg"]["stopEpoch"];
        require(frame["line"]==10 && frame["column"]==0 && frame["source"]["adapterData"]["recordedPath"]=="main.cpp" &&
            !frame["source"].contains("path") && frame["cxdbg"]["moduleOffset"]==0x1000,
            "only the proven explicit main-image RVA reaches native source material");
        require(frame["instructionPointerReference"]=="0x140001000" && frame["cxdbg"]["sp"]=="0x70001000" &&
            response(first)["body"]["cxdbg"]["partial"]==true && !response(first)["body"].contains("totalFrames"),
            "raw registers and partial unwind remain explicit, without a false total");
        const auto second=session.handle(request(6,"stackTrace",{{"threadId",7},{"startFrame",1},{"levels",1}}));
        const auto& caller=response(second)["body"]["stackFrames"][0];
        require(caller["id"]!=first_id && caller["line"]==0 && !caller.contains("source") &&
            caller["cxdbg"]["addressRole"]=="return-address" && caller["cxdbg"].contains("sourceUnavailable"),
            "unmapped return PC remains raw instead of being subtracted from a guessed base");
        const auto repeated=session.handle(request(7,"stackTrace",{{"threadId",7},{"levels",1}}));
        require(response(repeated)["body"]["stackFrames"][0]["id"]==first_id, "frame ids remain stable while the same stop is active");
        const auto requests=owned->stack_requests;
        require(response(session.handle(request(8,"stackTrace",{{"threadId",999}})))["success"]==false &&
            response(session.handle(request(9,"stackTrace",{{"threadId",7},{"levels",257}})))["success"]==false && owned->stack_requests==requests,
            "foreign thread and excessive capture never reach the engine");
        session.handle(request(10,"continue",{{"threadId",7}}));
        require(response(session.handle(request(11,"stackTrace",{{"threadId",7}})))["success"]==false && owned->stack_requests==requests,
            "running child cannot be read through stackTrace");
        session.handle(request(12,"pause",{{"threadId",7}}));
        const auto stopped=session.handle(request(13,"stackTrace",{{"threadId",7},{"levels",1}}));
        require(response(stopped)["body"]["stackFrames"][0]["id"]!=first_id &&
            response(stopped)["body"]["stackFrames"][0]["cxdbg"]["stopEpoch"]>first_epoch,
            "resume and a new stop invalidate the earlier frame identities");
        require(response(session.handle(request(14,"scopes",{{"frameId",first_id}})))["success"]==false,
            "register frames do not manufacture variable scopes");
        session.handle(request(15,"terminate"));
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
