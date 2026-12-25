// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <expected>
#include <memory>
#include <string>
#include <variant>
#include <vector>
import cx.logging.filter;
import cx.test;
namespace {
using namespace cx::logging;
using namespace cx::test;
class Recorded final: public Sink {
public:
    std::vector<cx::logging::Event> records;
    unsigned attempts=0, flushes=0;
    bool reject=false;
    cx::logging::Result<void> write(const cx::logging::Event& e) override {
        ++attempts;
        if(reject)return std::unexpected(cx::logging::Error{cx::logging::ErrorCode::io,"synthetic failure"});
        records.push_back(e); return {};
    }
    cx::logging::Result<void> flush() override {++flushes; return {};}
};
void context_filter(Context& c) {
    auto sink=std::make_shared<Recorded>();
    auto invalid=FilteredSink::create(sink,Level::warn,*cx::TextView::check("("));
    c.require(!invalid && std::holds_alternative<cx::RegexError>(invalid.error()),"typed invalid regex");
    auto filter=FilteredSink::create(sink,Level::warn,*cx::TextView::check("service[.]api"));
    c.require(bool(filter),"actual full category regex");
    auto logger=std::make_shared<Logger>(Level::trace,Limits{1024,128,2,128,4096});
    c.require(bool(logger->add_sink(*filter)),"own sink");
    const auto original=std::weak_ptr<Logger>(logger);
    {
        std::string category="service.api";
        ContextLogger base(logger,category);
        category="other";
        std::vector<Field> fields{{"request",std::string("original")},{"user",std::string("alice")}};
        auto parent=base.with_fields(fields);
        c.require(bool(parent),"copy owned fields");
        fields[0].value=std::string("mutated");
        fields.resize(1);
        fields[0].value=std::string("nested");
        auto child=parent->with_fields(fields);
        c.require(bool(child),"overlay child");
        logger.reset(); c.check(!original.expired(),"context owns logger");
        fields[0]={"user",std::string("bob")};
        c.require(bool(child->log(Level::warn,"accepted",fields)),"actual accepted");
        c.check(std::get<std::string>(parent->fields()[0].value)=="original","parent unchanged");
        fields[0]={"third",true};
        auto excess=child->log(Level::warn,"excess",fields);
        c.check(!excess && excess.error().code==cx::logging::ErrorCode::limit,"field limit");
        c.require(bool(base.log(Level::info,"too quiet")),"filtered by level");
    }
    c.check(original.expired(),"owned logger released");
    Logger borrowed(Level::trace);
    c.require(bool(borrowed.add_sink(*filter)),"attach same filter");
    ContextLogger mismatch(borrowed,"prefix.service.api");
    c.require(bool(mismatch.log(Level::error,"not whole category")),"filtered by full match");
    ContextLogger match(borrowed,"service.api");
    sink->reject=true;
    auto failed=match.log(Level::error,"sink failure");
    c.check(failed && failed->failures.size()==1,"child failure observable");
    auto counts=(*filter)->counts();
    c.check(counts.emitted==1 && counts.filtered==2 && sink->attempts==2,"successful emissions not failed attempts");
    c.require(bool((*filter)->flush()),"forward flush");
    c.require(sink->records.size()==1 && sink->flushes==1,"actual child output");
    auto line=format_event(sink->records[0],Format::json_lines);
    c.require(bool(line),"format actual record");
    std::cout<<*line<<"{\"emitted\":"<<counts.emitted<<",\"filtered\":"<<counts.filtered
       <<",\"attempts\":"<<sink->attempts<<",\"flushes\":"<<sink->flushes<<"}\n";
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("logging","context-filter",context_filter))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
