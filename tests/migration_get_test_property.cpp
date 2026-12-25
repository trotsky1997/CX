// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-test-property-query-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& top=project.top;Location at{"CMakeLists.txt",3,1};
    auto query=[&](Scope& sc,const string& name,const string& property){
        assert(project.targets(sc,"get_test_property",{name,property,"out"},at));return sc.value("out");};
    assert(query(top,"alpha","LABELS")=="NOTFOUND");
    assert(project.targets(top,"add_test",{"NAME","alpha","COMMAND","probe"},at));
    assert(query(top,"alpha","LABELS")=="NOTFOUND");
    assert(project.targets(top,"set_property",{"TEST","alpha","APPEND","PROPERTY","LABELS",""},at));
    assert(query(top,"alpha","LABELS")=="NOTFOUND");
    assert(project.targets(top,"set_tests_properties",{"alpha","PROPERTIES","LABELS","","TIMEOUT","9","DISABLED","OFF"},at));
    assert(query(top,"alpha","LABELS").empty() && query(top,"alpha","TIMEOUT")=="9");
    assert(query(top,"alpha","DISABLED")=="OFF");
    assert(project.targets(top,"set_property",{"TEST","alpha","APPEND","PROPERTY","LABELS","first;escaped\\;semi;;last"},at));
    assert(query(top,"alpha","LABELS")=="first;escaped\\;semi;;last");
    assert(project.targets(top,"set_property",{"TEST","alpha","APPEND","PROPERTY","LABELS","next"},at));
    assert(query(top,"alpha","LABELS")=="first;escaped\\;semi;;last;next");
    assert(project.tests.at("alpha").test.labels==Strings({"first","escaped;semi","last","next"}));
    Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
    assert(query(child,"alpha","TIMEOUT")=="NOTFOUND");
    assert(project.targets(top,"set_property",{"TEST","alpha","PROPERTY","LABELS"},at));
    assert(query(top,"alpha","LABELS")=="NOTFOUND" && project.tests.at("alpha").test.labels.empty());
    assert(project.targets(top,"set_property",{"TEST","alpha","PROPERTY","TIMEOUT"},at));
    assert(query(top,"alpha","TIMEOUT")=="NOTFOUND" && project.tests.at("alpha").test.timeout==0);
    for(const auto& args:std::vector<Strings>{{"alpha","OTHER","out"},{"alpha","TIMEOUT","DIRECTORY","child","out"}}){
        try{(void)project.targets(top,"get_test_property",args,at);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
}
