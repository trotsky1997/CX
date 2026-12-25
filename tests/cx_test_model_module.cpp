// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <map>
#include <string>
#include <span>
#include <vector>
#include <utility>
import cx.test.model;

int main(int argc,char** argv) {
    using namespace cx::test;
    using Row=std::map<std::string,int>;
    Registry tests;
    const bool added=tests.add_function("module-model","owned_rows_and_registration",[](Context& c){
        Registry local;
        std::vector<int> observed;
        {
            auto one=cx::model::dump(Row{{"input",3},{"expected",6}});
            auto duplicate=cx::model::dump(Row{{"input",9},{"expected",18}});
            auto invalid=cx::model::dump(std::string("wrong type"));
            auto two=cx::model::dump(Row{{"input",5},{"expected",10}});
            c.require(one && duplicate && invalid && two,"actual model serialized row values");
            std::vector<NamedTableRow> rows{
                {"first",std::move(*one)},{"first",std::move(*duplicate)},
                {"invalid",std::move(*invalid)},{"second",std::move(*two)}
            };
            ParameterBody<Row> body=[&](Context& nested,const Row& row) {
                observed.push_back(row.at("input"));
                nested.check(row.at("input")*2==row.at("expected"),"owned row computes expected");
            };
            auto registered=add_table<Row>(local,"rows","double",std::span<const NamedTableRow>(rows),body);
            c.require(registered.registered==2 && registered.issues.size()==2,"two valid rows, two registration issues");
            c.check(registered.issues[0].kind==TableIssueKind::duplicate_name && registered.issues[0].index==1,
                    "duplicate retains original index");
            c.check(registered.issues[1].kind==TableIssueKind::decode && registered.issues[1].index==2,
                    "typed invalid row retains original index");
            c.check(observed.empty(),"registration does not execute");
            std::cout<<"registration:"<<registered.registered<<";issues:"
                     <<*registered.issues[0].index<<","<<*registered.issues[1].index<<";";
        }
        auto listed=local.list();
        c.require(listed.size()==2,"two stable registered entries");
        c.check(listed[0].id!=listed[1].id,"distinct owned identities");
        RunOptions options; options.repeat=2;
        auto result=Runner{}.run(local,options);
        c.check(result.ok() && result.selected==2 && result.passed==4,"actual repeat of owned rows");
        c.check(observed==std::vector<int>({3,5,3,5}),"actual source lifetime independence");
        c.require(observed.size()==4,"actual callbacks retained");
        std::cout<<"observed:"<<observed[0]<<","<<observed[1]<<","<<observed[2]<<","<<observed[3]<<";";
        std::cout<<format_report(result,ReportFormat::json);
    });
    if (!added) return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
