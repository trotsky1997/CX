// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    GeneratorAction action;
    action.id="generate"; action.program="fixture-tool"; action.outputs={"gen/output.hpp"};
    action.origin={"CMakeLists.txt",22,3}; action.directory="src"; action.depfile="gen/old.d";
    Graph graph; graph.generators={action};
    auto check=[&](const Json& replacement,const char* dir,const char* dep) {
        auto row=generated_action_specification(graph,Json{{"generate",replacement}}).at("actions")[0];
        assert(row.at("directory")==dir && row.at("depfile")==dep);
        assert(row.at("id")==action.id && row.at("outputs")==Json(action.outputs));
        assert(graph.generators[0].data()==action.data());
    };
    check(Json::object(),"src","gen/old.d");
    check(Json{{"directory","."}},".","gen/old.d");
    check(Json{{"directory","src/./sub"},{"depfile","gen/tmp/../new.d"}},"src/./sub","gen/tmp/../new.d");
    check(Json{{"directory","dir with spaces"},{"depfile","./gen/new.d"}},"dir with spaces","./gen/new.d");
    auto rejects=[&](const char* field,const Json& bad,const string& msg) {
        bool rejected=false;
        try { (void)generated_action_specification(graph,Json{{"generate",{{field,bad}}}}); }
        catch(const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==22 &&
                   d.at("column")==3 && d.at("message")==msg);
            rejected=true;
        }
        assert(rejected && graph.generators[0].data()==action.data());
    };
    for(const auto* field: {"directory","depfile"}) {
        for(const auto& path: Strings{"/absolute","../escape","sub/..","a\n",string("a\0b",3)})
            rejects(field,path,string(field)+" override must name a contained relative path");
        rejects(field,"",string(field)+" override must name a nonempty path");
        rejects(field,nullptr,string(field)+" must be an explicit string");
    }
    rejects("depfile",".","depfile override must name a contained relative path");
}
