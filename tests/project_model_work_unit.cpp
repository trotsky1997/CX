// SPDX-License-Identifier: Apache-2.0
#include "../src/project_model_work.hpp"
#include "../src/manifest.hpp"
#include <cassert>
#include <iostream>
using namespace cx;
template<typename F> static void rejects(F&& fn,const char* code) {
    bool rejected=false;try{fn();}catch(const internal::Failure& e){rejected=e.code==code;}
    assert(rejected);
}
int main() {
    {
        ProjectModelScope scope(true);
        const auto doc=parse_toml("[package]\nname='sample'\ncpp=23\n[features]\nflag=true\n","actual.toml");
        assert(doc.at("package").at("name")=="sample");
        assert(scope.work().manifestNodes==6);
        {
            ProjectModelScope nested;
            assert(&nested.work()==&scope.work()&&nested.work().reuse);
            parse_toml("value=[1,2,3]","actual-two.toml");
            assert(nested.work().manifestNodes==11);
        }
        assert(scope.work().manifestNodes==11);
        assert(scope.work().report().at("manifestFiles")==0); // no physical file claimed
        project_model_count(&ProjectModelWork::ancestorProbes,256,256,"ancestor bound");
        rejects([&]{project_model_count(&ProjectModelWork::ancestorProbes,1,256,"ancestor bound");},"project-budget");
        assert(scope.work().ancestorProbes==256);
        scope.finish_snapshot();assert(!scope.work().reuse);
    }
    assert(project_model_work==nullptr);
    {
        ProjectModelScope scope;
        std::string text="items=[";
        for(unsigned i=0;i<262145;++i)text+="0,";
        text+="]";
        rejects([&]{parse_toml(text,"actual-node-budget.toml");},"project-budget");
        assert(scope.work().manifestNodes==project_manifest_nodes);
    }
    {
        ProjectModelScope scope;
        rejects([&]{parse_toml("duplicate=1\nduplicate=2\n","real-duplicate.toml");},"toml");
        assert(scope.work().manifestNodes==0);
    }
    {
        ProjectModelScope scope;
        project_model_count(&ProjectModelWork::manifestFiles,128,project_manifest_files,"files bound");
        rejects([&]{project_model_count(&ProjectModelWork::manifestFiles,1,project_manifest_files,"files bound");},"project-budget");
        assert(scope.work().manifestFiles==128);
    }
    std::cout<<"CX_S22_PROJECT_MODEL_WORK_UNIT_PASS 4\n";
}
