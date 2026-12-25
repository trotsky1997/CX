// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    auto make=[](const char* id,int line) {
        GeneratorAction a; a.id=id; a.program="fixture-tool";
        a.outputs={string(id)+".hpp"}; a.origin={"CMakeLists.txt",line,3}; return a;
    };
    Graph graph;
    graph.generators={make("header",11),make("root",22),make("outputs",33),make("schema",44)};
    const Json change={{"program","replacement"}};
    const Json row={{"id","header"},{"program","replacement"}};
    const Json array=Json::array({row});
    auto check=[&](const Json& replacement,size_t selected) {
        auto result=generated_action_specification(graph,replacement);
        assert(result.at("schema")=="cx-generated-plan/1");
        assert(!result.contains("root") && !result.contains("outputs"));
        auto actions=result.at("actions");
        for(size_t i=0;i<actions.size();++i) {
            assert(actions[i].at("program")== (i==selected ? "replacement" : "fixture-tool"));
            assert(actions[i].at("id")==graph.generators[i].id);
        }
    };
    check(Json{{"header",change}},0);
    check(Json{{"actions",array}},0);
    check(Json{{"actions",Json{{"header",change}}}},0);
    check(Json{{"schema","cx-generated-plan/1"},{"actions",array},{"root","documentary"},
               {"outputs",Json::array({Json{{"path","header.hpp"},{"action","header"}}})}},0);
    check(Json{{"root",change}},1);
    check(Json{{"outputs",change}},2);
    check(Json{{"schema",change}},3);
    auto rejects=[&](const char* field,const Json& value) {
        bool rejected=false;
        try { (void)generated_action_specification(graph,Json{{"actions",array},{field,value}}); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==11 && d.at("column")==3);
            assert(d.at("message")==string("unsupported generator command override envelope field: ")+field);
            rejected=true;
        }
        assert(rejected);
    };
    rejects("header",change);
    rejects("commands",Json{{"header",change}});
    rejects("argv",Json::array({"replacement"}));
    rejects("unknown",true);
    for(auto& a:graph.generators) assert(a.program=="fixture-tool");
}
