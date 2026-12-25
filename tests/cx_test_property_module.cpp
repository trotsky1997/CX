// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
import cx.test;

namespace {
using namespace cx::test;
void named_property(Context& c) {
    Registry inner;
    std::weak_ptr<const std::unique_ptr<int>> owner;
    std::string trace; std::vector<std::string> observed;
    {
        std::vector<NamedCase<std::unique_ptr<int>>> rows;
        rows.emplace_back("omega",std::make_unique<int>(7));
        rows.emplace_back("alpha",std::make_unique<int>(31));
        owner=rows.front().value;
        auto registered=add_parameterized_property_cases(inner,"named","bounded",std::move(rows),
            [&](const std::unique_ptr<int>& input,PropertyRandom& random,std::size_t trial){
                const auto sample=20+int(random.below(*input));
                trace="input="+std::to_string(*input)+";trial="+std::to_string(trial)+";sample="+std::to_string(sample)+";";
                return sample;
            },[&](const std::unique_ptr<int>& input,int candidate){
                trace+="predicate="+std::to_string(*input)+":"+std::to_string(candidate)+";";
                return candidate<10;
            },PropertyOptions{42,4,2},
            [&](int sample){trace+="shrink="+std::to_string(sample)+";";return std::array{0,sample-1};},
            [&](int sample){trace+="describe="+std::to_string(sample);observed.push_back(trace);return std::to_string(sample);},
            SourceLocation::current(),{"property"});
        c.require(registered.ok() && registered.registered==2,"named module registration");
    }
    c.check(!owner.expired(),"actual owned move-only parameter survives caller");
    RunOptions options; options.repeat=2;
    const auto repeated=Runner{}.run(inner,options);
    c.require(repeated.failed==4 && repeated.tests.size()==4,"actual failing repeated properties");
    c.check(repeated.tests[0].info.id==repeated.tests[2].info.id && repeated.tests[1].info.id==repeated.tests[3].info.id,"stable repeated identities");
    c.require(observed.size()==4,"four actual callback traces");
    for(const auto& line:observed) std::cout<<line<<"\n";
    std::cout<<format_report(repeated,ReportFormat::json)<<"\n";
    observed.clear();
    options.repeat=1; options.filter=[](const TestInfo& t){return t.name=="bounded/case:12:name:5:omega";};
    auto selected=Runner{}.run(inner,options);
    c.check(selected.failed==1 && selected.tests.size()==1,"actual selected property");
    c.require(observed.size()==1,"one selected callback trace");
    std::cout<<observed.front()<<"\n"<<format_report(selected,ReportFormat::json);
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("module","named_property_replay",named_property))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
