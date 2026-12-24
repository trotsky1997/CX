// SPDX-License-Identifier: Apache-2.0
// Source-only actual DAP dispatch, using owned byte files and the engine fixture.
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
        const auto symbols=files.write("explicit.pdb",fixture::pdb("Q:\\recorded-only\\main.cpp"));
        auto engine=std::make_unique<EngineFixture>();
        auto* controlled=engine.get();
        DapSession session(std::move(engine),files.root);
        const auto initialized=session.handle(request(1,"initialize"));
        require(response(initialized)["body"]["supportsLoadedSourcesRequest"]==true &&
            response(initialized)["body"]["cxdbg"]["sourceContent"]==false, "actual loaded source listing is distinct from source reads");
        require(response(session.handle(request(2,"loadedSources")))["success"]==false && controlled->launches==0,
            "no arbitrary program symbols are read before this session owns a launch");
        require(response(session.handle(request(3,"launch",{{"program",u8(program)}, {"symbolFile",u8(files.root.parent_path()/"outside.pdb")}})))["success"]==false,
            "explicit symbols outside the selected workspace are refused before launch");
        require(session.handle(request(4,"launch",{{"program",u8(program)}, {"symbolFile",u8(symbols)}})).empty() && controlled->launches==0,
            "launch arguments remain pending and do not read an unowned debuggee");
        require(response(session.handle(request(5,"configurationDone")))["success"]==true && controlled->launches==1,
            "normal engine launch must precede loading its materials");
        const auto sources=session.handle(request(6,"loadedSources"));
        const auto& body=response(sources)["body"];
        require(body["sources"].size()==1 && !body["sources"][0].contains("path") && body["cxdbg"]["addressKind"]=="pe-rva",
            "loadedSources lists actual supported records without opening embedded paths");
        const auto offsets=session.handle(request(7,"cxdbg/lineToOffsets",{{"source","Q:/recorded-only/main.cpp"},{"line",10}}));
        require(response(offsets)["body"]["matches"][0]["offset"]==0x1000, "DAP line query must use the owned program native PDB chain");
        const auto location=session.handle(request(8,"cxdbg/offsetToSource",{{"offset","0x1008"}}));
        require(response(location)["body"]["matches"][0]["line"]==11, "DAP RVA lookup must use actual half-open line ranges");
        require(response(session.handle(request(9,"source",{{"sourceReference",1}})))["success"]==false,
            "material discovery cannot manufacture source content");
        const auto bp=session.handle(request(10,"setBreakpoints",{{"breakpoints",Json::array({{{"line",10}}})}}));
        require(response(bp)["body"]["breakpoints"][0]["verified"]==false, "offline line discovery does not claim engine breakpoints");
        const auto report=session.handle(request(11,"cxdbg/symbols"));
        require(response(report)["body"]["capabilities"]["runtimeAddressRelocation"]==false &&
            response(report)["body"]["metadata"]["recordedPdb"]["opened"]==false, "offline address and embedded-path limits remain visible");
        require(response(session.handle(request(12,"terminate")))["success"]==true, "the same owned engine lifecycle still terminates normally");
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
