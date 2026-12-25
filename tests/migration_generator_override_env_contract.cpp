// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    GeneratorAction action;
    action.id="generate"; action.program="fixture-tool"; action.outputs={"gen/output.hpp"};
    action.origin={"CMakeLists.txt",22,3}; action.environment={{"EXISTING","present"}};
    Graph graph; graph.generators={action};
    auto check=[&](const Json& replacement,const Json& expected) {
        const auto row=generated_action_specification(graph,Json{{"generate",replacement}}).at("actions")[0];
        assert(row.at("environment")==expected && row.at("id")==action.id);
        assert(graph.generators[0].data()==action.data());
    };
    check(Json::object(),Json(action.environment));
    check(Json{{"environment",Json::object()}},Json::object());
    const Json valid={{"EMPTY",""},{"MODE","sample value"},{"TEXT","a=b"}};
    check(Json{{"environment",valid}},valid);
    Json limit=Json::object();
    for(int i=0;i<128;++i) limit["K"+std::to_string(i)]="v";
    check(Json{{"environment",limit}},limit);
    auto rejects=[&](const Json& env,const char* msg) {
        bool rejected=false;
        try { (void)generated_action_specification(graph,Json{{"generate",{{"environment",env}}}}); }
        catch (const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==22 &&
                   d.at("column")==3 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected && graph.generators[0].data()==action.data());
    };
    const char* shape="environment override requires nonempty names and control-free strings";
    rejects(Json{{"","v"}},shape);
    rejects(Json{{"a\n","v"}},shape);
    rejects(Json{{string("a\0b",3),"v"}},shape);
    rejects(Json{{"KEY","a\r"}},shape);
    rejects(Json{{"KEY","a\t"}},shape);
    rejects(Json{{"KEY",string("a\x7f",2)}},shape);
    rejects(Json{{"KEY",string("a\0b",3)}},shape);
    limit["OVER"]="v";
    rejects(limit,"environment override exceeds the 128-entry limit");
    rejects(Json::array(),"environment override must be an object of explicit strings");
    rejects(Json{{"KEY",7}},"environment override must be an object of explicit strings");
}
