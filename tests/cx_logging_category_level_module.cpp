// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <memory>
#include <string>
#include <variant>
#include <vector>
import cx.logging.filter;
import cx.test;
namespace {
using namespace cx::logging;
using namespace cx::test;
void category_levels(Context& c) {
    auto memory=std::make_shared<MemorySink>(8);
    std::vector<CategoryRule> rules{{"service[.]critical",Level::error},
        {"service[.].*",Level::warn},{"service[.]critical",Level::trace},
        {"disabled[.].*",Level::off}};
    auto sink=CategoryLevelSink::create(memory,rules,Level::info);
    c.require(bool(sink),"compile ordered rules");
    rules.clear();
    Logger logger(Level::trace);
    c.require(bool(logger.add_sink(*sink)),"attach owning category sink");
    c.require(bool(logger.log(Level::info,"service.api","quiet")),"filtered broad rule");
    c.require(bool(logger.log(Level::warn,"service.api","warn")),"accepted broad rule");
    c.require(bool(logger.log(Level::info,"service.critical","quiet overlap")),"first matching rule wins");
    c.require(bool(logger.log(Level::error,"service.critical","critical")),"critical error");
    c.require(bool(logger.log(Level::fatal,"disabled.feature","off")),"off rule");
    c.require(bool(logger.log(Level::info,"prefix.service.api","whole match fallback")),"full match rather than substring");
    c.require(bool(logger.log(Level::debug,"unmatched","quiet fallback")),"fallback filters");
    c.require(bool(logger.log(Level::info,"unmatched","fallback")),"fallback accepts");
    auto invalid=CategoryLevelSink::create(memory,{{"(",Level::debug}},Level::info);
    c.check(!invalid && std::holds_alternative<cx::RegexError>(invalid.error()),"invalid regex typed");
    cx::logging::Event bad;
    bad.category=std::string("bad\xFF",4);
    bad.level=Level::error;
    auto rejected=(*sink)->write(bad);
    c.check(!rejected && rejected.error().code==cx::logging::ErrorCode::invalid_event,"invalid UTF-8 category");
    c.check(logger.flush().failures.empty(),"flush actual sink");
    auto counts=(*sink)->counts();
    c.check(counts.emitted==4 && counts.filtered==4,"exact actual counts");
    const auto records=memory->snapshot();
    c.require(records.size()==4,"exact actual delivery");
    for(const auto& e:records) {
        auto text=format_event(e,Format::json_lines);
        c.require(bool(text),"format actual event");
        std::cout<<*text;
    }
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("logging","category-level",category_levels))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
