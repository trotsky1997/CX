// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    GeneratorAction action;
    action.id="generate"; action.program="fixture-tool"; action.arguments={"old"};
    action.outputs={"gen/output.hpp"}; action.origin={"CMakeLists.txt",22,3};
    Graph graph; graph.generators={action};
    auto check=[&](const Json& replacement,const char* program,const Strings& args) {
        auto row=generated_action_specification(graph,Json{{"generate",replacement}}).at("actions")[0];
        assert(row.at("program")==program && row.at("arguments")==Json(args));
        assert(row.at("id")==action.id && graph.generators[0].data()==action.data());
    };
    check(Json::object(),"fixture-tool",{"old"});
    check(Json{{"program","tool with spaces"}},"tool with spaces",{"old"});
    check(Json{{"argv",Json::array({"replacement","","one two"})}},"replacement",{"","one two"});
    check(Json{{"arguments",Json::array()}},"fixture-tool",{});
    Strings args(4096,"value");
    check(Json{{"arguments",args}},"fixture-tool",args);
    Strings argv={"replacement"}; argv.insert(argv.end(),args.begin(),args.end());
    check(Json{{"argv",argv}},"replacement",args);
    auto rejects=[&](const Json& replacement,const char* msg) {
        bool rejected=false;
        try { (void)generated_action_specification(graph,Json{{"generate",replacement}}); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==22 &&
                   d.at("column")==3 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected && graph.generators[0].data()==action.data());
    };
    for(const auto& bad: Strings{"x\n","x\t",string("x\0y",3),string("x\x7f",2)}) {
        rejects(Json{{"program",bad}},"program override must be control-free");
        rejects(Json{{"argv",Json::array({bad})}},"program override must be control-free");
        rejects(Json{{"argv",Json::array({"replacement",bad})}},"argument override must be control-free");
        rejects(Json{{"arguments",Json::array({bad})}},"argument override must be control-free");
    }
    args.push_back("extra"); argv.push_back("extra");
    rejects(Json{{"arguments",args}},"arguments override exceeds the 4096-entry limit");
    rejects(Json{{"argv",argv}},"argv override exceeds the 4096-argument limit");
    rejects(Json{{"argv",Json::array({"replacement",5})}},
            "argv requires a nonempty executable and explicit string arguments");
    rejects(Json{{"arguments",Json::array({5})}},"arguments must contain explicit strings");
}
