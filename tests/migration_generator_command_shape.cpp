// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    GeneratorAction action;
    action.id="cmake:Debug:fixture:1"; action.program="fixture-tool"; action.outputs={"gen/output.hpp"};
    action.origin={"CMakeLists.txt",22,3};
    Graph graph; graph.generators={action};
    auto check=[&](const char* program,const Strings& args) {
        graph.generators[0].program=program;
        graph.generators[0].arguments=args;
        auto row=graph.data().at("generators").at("actions")[0];
        assert(row.at("id")==action.id && row.at("program")==program);
        assert(row.at("arguments")==Json(args));
    };
    check("fixture-tool",{});
    check("./tools with spaces/fixture",{"one two","--key=value","--literal","a;b"});
    check("fixture-tool",{"","next",""}); // preserve exact IR argv; native planner consumer is separate.
    auto rejects=[&](auto change,const char* msg) {
        auto bad=graph;
        change(bad.generators[0]);
        bool rejected=false;
        try { (void)bad.data(); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==22 &&
                   d.at("column")==3 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected);
    };
    rejects([](auto& a){a.program.clear();},"generated action program must be a nonempty control-free string");
    for (const auto& invalid: Strings{"x\n","x\t",string("x\0y",3),string("x\x7f",2)}) {
        rejects([&](auto& a){a.id=invalid;},"generated action id must be control-free");
        rejects([&](auto& a){a.program=invalid;},"generated action program must be a nonempty control-free string");
        rejects([&](auto& a){a.arguments.push_back(invalid);},"generated action argument must be control-free");
    }
}
