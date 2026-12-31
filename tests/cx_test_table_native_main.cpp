// SPDX-License-Identifier: Apache-2.0
#include <cx/test/unit.hpp>
#include <cx/test/table.hpp>
#include <cx/test/runner_main.hpp>
#include <cassert>
#include <map>
#include <iostream>

namespace {
using namespace cx::test;
using Fields=std::map<std::string,std::string>;
void register_json(Registry& registry,bool emit_issues) {
    ParameterBody<Fields> body=[](Context& c,const Fields& row) {
        std::cout<<"actual:"<<row.at("actual").dump()<<";expected:"<<row.at("expected").dump()<<";";
        c.check(row.at("actual")==row.at("expected"),"decoded strings equal");
    };
    // The parse tree, source text and named-row list are all destroyed before execution.
    auto parsed=cx::model::impl::json::parse(R"([{"actual":"owned-first-value-abcdefghijklmnopqrstuvwxyz","expected":"owned-first-value-abcdefghijklmnopqrstuvwxyz"},{"actual":9,"expected":"invalid"},{"actual":"owned-later-value-abcdefghijklmnopqrstuvwxyz","expected":"different"}])");
    assert(parsed);
    const auto indexed=add_table<Fields>(registry,"JSON","indexed",*parsed,body,TableOptions{},SourceLocation::current(),{"json-table"});
    assert(indexed.registered==2 && indexed.issues.size()==1);
    const auto& issue=indexed.issues[0];
    assert(issue.kind==TableIssueKind::decode && issue.index==1 && issue.name=="1");
    if(emit_issues) std::cerr<<"indexed:"<<*issue.index<<":"<<issue.name<<":"<<issue.message<<"\n";
    using cx::model::impl::array;
    const auto& rows=parsed->as<array>();
    std::vector<NamedTableRow> named{{"valid",rows[0]},{"valid",rows[2]},{"",rows[0]},{"bad-type",rows[1]},{"later",rows[2]}};
    const auto registered=add_table<Fields>(registry,"JSON","named",std::span<const NamedTableRow>(named),body,TableOptions{},SourceLocation::current(),{"json-table"});
    assert(registered.registered==2 && registered.issues.size()==3);
    assert(registered.issues[0].kind==TableIssueKind::duplicate_name && registered.issues[0].index==1 && registered.issues[0].name=="valid");
    assert(registered.issues[1].kind==TableIssueKind::invalid_name && registered.issues[1].index==2);
    assert(registered.issues[2].kind==TableIssueKind::decode && registered.issues[2].index==3 && registered.issues[2].name=="bad-type");
    if(emit_issues) for(const auto& item:registered.issues)
        std::cerr<<"named:"<<*item.index<<":"<<item.name<<":"<<item.message<<"\n";
}
}
int main(int argc,char** argv) {
    using namespace cx::test;
    Registry local;
    register_json(local,argc>1);
    if(argc>1) return run_main(local,argc,argv,std::cout,std::cerr);
    RunOptions options; options.capture_output=true;
    const auto actual=Runner{}.run(local,options);
    assert(actual.selected==4 && actual.passed==2 && actual.failed==2);
    for(const auto& row:actual.tests) {
        assert(row.events.size()==1 && row.teardown_completed);
        const bool matching=row.info.name.ends_with(":0")||row.info.name.ends_with(":valid");
        assert(row.events[0].passed==matching);
        assert(row.output->stdout_bytes.starts_with(matching?"actual:owned-first-value-":"actual:owned-later-value-"));
    }
    const auto result = cx::test::run(cx::test::registry());
    for (const auto& test : result.tests) {
        if (test.status != cx::test::Status::failed) continue;
        for (const auto& event : test.events) {
            if (!event.passed)
                std::cerr << test.info.name << ": " << event.expression << " " << event.message << '\n';
        }
    }
    return result.exit_code();
}
