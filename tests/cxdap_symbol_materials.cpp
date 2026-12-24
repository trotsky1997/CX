#include "cxdbg_symbol_fixture.hpp"
#include "cxdbg_test_engine.hpp"

#include <cassert>

using namespace cx;
using namespace cx::debug;
namespace test=cx::debug::test;
namespace {
Json call(DapSession& session,int sequence,const string& command,Json arguments=Json::object()) {
    const auto replies=session.handle(test::request(sequence,command,std::move(arguments)));
    return test::response(replies);
}
void actual_pdb_queries_mapping_registered_references_and_stack_names() {
    fixture::Directory files;
    const auto program=files.write("owned.exe",fixture::pe());
    const auto symbols=files.write("selected.pdb",symbol_fixture::pdb("Z:/build/main.cpp"));
    auto engine=std::make_unique<test::EngineFixture>(); auto* owned=engine.get();
    owned->stack=true; owned->stack_value.available=true;
    owned->stack_value.frames={{0x140001008,0x7000,0x7100,false,u8(fs::canonical(program)),"pe-rva",0x1008}};
    DapSession session(std::move(engine),files.root);
    assert(call(session,1,"initialize")["success"]==true);
    assert(session.handle(test::request(2,"launch",{
        {"program",u8(program)},{"symbolFile",u8(symbols)},{"stopOnEntry",true},
        {"sourceMap",{{"Z:/build","src"}}},
        {"sourceFiles",Json::array({{{"path","src/main.cpp"},{"content","supplied source\n"},{"mimeType","text/x-c++src"}}})}
    })).empty());
    assert(owned->launches==0);
    assert(call(session,3,"configurationDone")["success"]==true && owned->launches==1);
    const auto loaded=call(session,4,"loadedSources")["body"];
    assert(loaded["sources"].size()==1 && loaded["cxdbg"]["sourceContent"]==true);
    const auto source=loaded["sources"][0];
    const auto reference=source["sourceReference"];
    assert(source["adapterData"]["recordedPaths"][0]=="Z:/build/main.cpp");
    const auto locations=call(session,5,"breakpointLocations",{
        {"source",{{"sourceReference",reference}}},{"line",10},{"endLine",11}});
    assert(locations["success"]==true && locations["body"]["breakpoints"].size()==2);
    assert(call(session,6,"breakpointLocations",{
        {"source",{{"path",source["path"]},{"sourceReference",reference}}},{"line",10}})["success"]==true);
    assert(call(session,7,"breakpointLocations",{
        {"source",{{"path","other.cpp"},{"sourceReference",reference}}},{"line",10}})["success"]==false);
    assert(call(session,8,"source",{{"sourceReference",reference},{"source",{{"path",source["path"]}}}})
        ["body"]["content"]=="supplied source\n");
    assert(call(session,9,"source",{{"sourceReference",reference},{"source",{{"path","other.cpp"}}}})
        ["success"]==false);
    const auto names=call(session,10,"cxdbg/symbols",{{"name","demo"}});
    assert(names["body"]["query"]["matches"].size()==2);
    const auto prefix=call(session,11,"cxdbg/symbols",{{"name","de"},{"prefix",true},{"limit",1}});
    assert(prefix["body"]["query"]["total"]==2 && prefix["body"]["query"]["truncated"]==true);
    const auto type=call(session,12,"cxdbg/symbols",{{"typeIndex","0x1000"}});
    assert(type["body"]["query"]["matches"][0]["pointer"]["type"]==0x74);
    const auto frame=call(session,13,"stackTrace",{{"threadId",7},{"levels",1}})["body"]["stackFrames"][0];
    assert(frame["cxdbg"]["functionName"]=="demo" && frame["name"].get<string>().starts_with("demo @ "));
    assert(frame["source"]["path"]==source["path"] && frame["source"]["sourceReference"]==reference);
    assert(frame["instructionPointerReference"]=="0x140001008" && frame["line"]==11);
    assert(call(session,14,"cxdbg/symbols",{{"name","demo"},{"typeIndex",0x1000}})["success"]==false);
    assert(call(session,15,"cxdbg/symbols",{{"typeIndex","0x100000000"}})["success"]==false);
    assert(call(session,16,"terminate")["success"]==true);
}
void actual_elf_die_queries_and_function_name_keep_unknown_frames_raw() {
    fixture::Directory files;
    const auto program=files.write("owned",symbol_fixture::elf());
    auto engine=std::make_unique<test::EngineFixture>(); auto* owned=engine.get();
    owned->stack=true; owned->stack_value.available=true;
    owned->stack_value.frames={
        {0x401008,0x7000,0x7100,false,u8(fs::canonical(program)),"elf-link-time-virtual-address",0x401008},
        {0x7ff00001,0x7200,0,true,{},{},{}}};
    DapSession session(std::move(engine),files.root);
    assert(call(session,1,"initialize")["success"]==true);
    assert(session.handle(test::request(2,"launch",{{"program",u8(program)},{"stopOnEntry",true}})).empty());
    assert(call(session,3,"configurationDone")["success"]==true);
    const auto die=call(session,4,"cxdbg/symbols",{{"dieOffset","0x10"}});
    assert(die["body"]["query"]["matches"][0]["name"]=="demo");
    const auto enumeration=call(session,5,"cxdbg/symbols",{{"dwarfDies",true},{"limit",1}});
    assert(enumeration["body"]["query"]["total"]==2 && enumeration["body"]["query"]["truncated"]==true);
    const auto offsets=call(session,6,"cxdbg/offsetToSource",{{"offset","0x401008"}});
    assert(offsets["body"]["symbolLookup"]["matches"][0]["name"]=="demo");
    const auto frames=call(session,7,"stackTrace",{{"threadId",7},{"levels",2}})["body"]["stackFrames"];
    assert(frames[0]["cxdbg"]["functionName"]=="demo" && frames[0]["line"]==5);
    assert(!frames[1]["cxdbg"].contains("functionName") && frames[1]["line"]==0 && !frames[1].contains("source"));
    const auto loaded=call(session,8,"loadedSources")["body"];
    assert(loaded["cxdbg"]["sourceContent"]==false && !loaded["sources"][0].contains("sourceReference"));
    assert(call(session,9,"source",{{"sourceReference",1}})["success"]==false);
    assert(call(session,10,"terminate")["success"]==true);
}
void map_only_is_used_for_source_locations_without_reading_source_content() {
    fixture::Directory files;
    const auto program=files.write("owned.exe",fixture::pe());
    const auto symbols=files.write("selected.pdb",symbol_fixture::pdb("Z:/build/main.cpp"));
    auto engine=std::make_unique<test::EngineFixture>();
    DapSession session(std::move(engine),files.root);
    (void)call(session,1,"initialize");
    assert(session.handle(test::request(2,"launch",{{"program",u8(program)},{"symbolFile",u8(symbols)},
        {"sourceMap",{{"Z:/build","src"}}}})).empty());
    assert(call(session,3,"configurationDone")["success"]==true);
    const auto loaded=call(session,4,"loadedSources")["body"];
    assert(loaded["sources"][0].contains("path") && !loaded["sources"][0].contains("sourceReference"));
    assert(loaded["cxdbg"]["sourceContent"]==false);
    const auto query=call(session,5,"breakpointLocations",{
        {"source",{{"path",loaded["sources"][0]["path"]}}},{"line",10}});
    assert(query["success"]==true && query["body"]["breakpoints"].size()==1);
    assert(call(session,6,"source",{{"sourceReference",1}})["success"]==false);
    (void)call(session,7,"terminate");
}
}
int main() {
    actual_pdb_queries_mapping_registered_references_and_stack_names();
    actual_elf_die_queries_and_function_name_keep_unknown_frames_raw();
    map_only_is_used_for_source_locations_without_reading_source_content();
}
