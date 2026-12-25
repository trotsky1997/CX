// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <memory>
#include <string>
#include <vector>
import cx.test.logging;

namespace {
using namespace cx::test;
void real_logging(Context& c) {
    Registry inner;
    c.require(inner.add_function("inner","pass",[](Context& x){x.check(true,"inner passing");}),"register pass");
    c.require(inner.add_function("inner","fail",[](Context& x){x.check(false,"inner failure");}),"register fail");
    c.require(inner.add_function("inner","skip",[](Context& x){x.skip("inner skip");}),"register skip");
    const auto result=Runner{}.run(inner);
    c.check(result.passed==1 && result.failed==1 && result.skipped==1,"actual mixed native result");
    auto sink=std::make_shared<cx::logging::RingSink>(16);
    cx::logging::Logger logger(cx::logging::Level::trace);
    c.require(bool(logger.add_sink(sink)),"attach actual owned ring");
    const auto delivery=log_run_result(logger,result);
    c.check(delivery.ok() && delivery.emitted==6,"actual mixed delivery");
    const auto snapshot=sink->snapshot();
    c.require(snapshot.size()==6,"six owned events");
    std::vector<std::string> categories;
    for(const auto& event:snapshot) categories.push_back(event.category);
    c.check(categories==std::vector<std::string>({"cx.test.run","cx.test.case","cx.test.assertion","cx.test.case","cx.test.case","cx.test.skip"}),"source outcomes logged in result order");
    cx::logging::FieldQuery query;
    query.category="cx.test.assertion";
    query.fields.push_back({"case_id",stable_id("inner","fail")});
    const auto matches=cx::logging::select_event_fields(snapshot,query);
    c.require(matches.size()==1,"actual structured outcome lookup");
    c.check(snapshot[matches.front()].source.line>0,"real assertion source preserved");
    std::cout<<"delivered="<<delivery.emitted<<" match="<<matches.front()<<" categories=";
    for(const auto& cat:categories) std::cout<<cat<<",";
    std::cout<<"\n"<<format_report(result,ReportFormat::junit);
}
const Registrar registration("logging-report","imported logging adapter",real_logging);
}
