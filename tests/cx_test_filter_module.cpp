// SPDX-License-Identifier: Apache-2.0
#include <initializer_list>
#include <iostream>
#include <string>
#include <string_view>
#include <cassert>
import cx.test.filter;

int main(int argc,char** argv) {
    using namespace cx::test;
    Registry tests;
    for(const std::string_view mode:{"selection","invalid"}) {
        assert(tests.add_function("module-filter",mode,[mode](Context& c){
            Registry local;
            unsigned bodies=0;
            for(const char* name:{"a.*","alpha","alpine","beta"}) {
                assert(local.add_function("inner",name,[&](Context& nested){
                    ++bodies; nested.check(true,"selected body executed");
                },SourceLocation::current(),{std::string_view(name)=="alpine"?"blocked":"unit"}));
            }
            Filter filter;
            filter.add(FilterRule{FilterAction::include,FilterField::name,"a.*"});
            if(mode=="selection"){
                filter.add(RegexRule{FilterAction::include,RegexScope::any,"^alpha$",true,false});
                filter.add(FilterRule{FilterAction::exclude,FilterField::tag,"blocked"});
                c.check(filter.diagnostics().empty() && filter.select(local.list()).size()==2 && bodies==0,
                        "actual imported literal and regex selection");
            } else {
                filter.add(RegexRule{FilterAction::exclude,RegexScope::any,"[",true,false});
                c.require(filter.diagnostics().size()==1,"actual malformed regex diagnostic");
                c.check(filter.diagnostics()[0].rule_index==1,"exact failing rule index");
            }
            RunOptions options;
            options.repeat=2; options.filter=[&](const TestInfo& i){return filter.matches(i);};
            auto result=Runner{}.run(local,options);
            c.check(result.ok() && result.selected==(mode=="selection"?2:0) &&
                bodies==(mode=="selection"?4:0),"actual filtered invocation count");
            std::cout<<format_report(result,ReportFormat::json);
        }));
    }
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
