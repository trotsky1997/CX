// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    GeneratorAction action;
    action.id="generate"; action.program="fixture-tool"; action.arguments={"old"};
    action.inputs={"input"}; action.outputs={"gen/output.hpp"};
    action.origin={"CMakeLists.txt",22,3}; action.provenance={{"note","represented"}};
    Graph graph; graph.generators={action};
    auto check=[&](const Json& replacement,const char* program) {
        auto row=generated_action_specification(graph,Json{{"generate",replacement}}).at("actions")[0];
        assert(row.at("program")==program && row.at("outputs")==Json(action.outputs));
        assert(row.at("provenance")==action.provenance && !row.contains("source"));
        assert(row.at("id")==action.id && graph.generators[0].data()==action.data());
    };
    check(Json::object(),"fixture-tool");
    check(Json{{"program","replacement"}},"replacement");
    auto represented=action.data(); represented["program"]="replacement";
    check(represented,"replacement");
    represented["source"]={{"specification","actions"},{"index",0}};
    represented["provenance"]={{"note","user documentation"}};
    check(represented,"replacement");
    check(Json{{"argv",Json::array({"replacement","new"})}},"replacement");

    auto rejects=[&](const char* field,const Json& value) {
        bool rejected=false;
        try { (void)generated_action_specification(graph,Json{{"generate",{{field,value}}}}); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==22 && d.at("column")==3);
            assert(d.at("message")==string("unsupported generated command override field: ")+field);
            rejected=true;
        }
        assert(rejected && graph.generators[0].data()==action.data());
    };
    rejects("argument",Json::array({"new"}));
    rejects("workingDirectory","src");
    rejects("builtin","capnp");
    rejects("capnp",Json::object());
    rejects("unknown",true);
}
