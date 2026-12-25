// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    GeneratorAction action;
    action.id="generate"; action.program="fixture-tool"; action.outputs={"gen/output.hpp"};
    action.origin={"CMakeLists.txt",22,3};
    Graph graph; graph.generators={action};
    auto check=[&](const char* directory,const char* depfile) {
        graph.generators[0].directory=directory;
        graph.generators[0].depfile=depfile;
        auto row=graph.data().at("generators").at("actions")[0];
        assert(row.at("directory")==directory);
        if (depfile[0]) assert(row.at("depfile")==depfile);
        else assert(!row.contains("depfile"));
        assert(row.at("outputs")==Json(action.outputs));
    };
    check(".","");
    check("src","gen/header.d");
    check("src/./sub","gen/temp/../header.d");
    check("dir with spaces","./gen/header.d");
    auto rejects=[&](const string& directory,const string& depfile) {
        auto bad=graph;
        bad.generators[0].directory=directory;
        bad.generators[0].depfile=depfile;
        bool rejected=false;
        try { (void)bad.data(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code=="migration-generator");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==22 &&
                   d.at("column")==3);
            assert(d.at("message")=="generated action path must name a relative file or directory");
            rejected=true;
        }
        assert(rejected);
    };
    rejects("","");
    for(const auto& path: Strings{"/absolute","../escape","gen/..","a\n",string("a\0b",3)}) {
        rejects(path,"");
        rejects(".",path);
    }
    rejects(".","."); // The root is a directory, not a depfile.
}
