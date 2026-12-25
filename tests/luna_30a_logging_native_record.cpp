#include <cx/logging/filter.hpp>
#include <cx/logging/format.hpp>
#include <cx/logging/context.hpp>
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>
using namespace cx::logging;
struct Recorded final : Sink {
    std::vector<Event> records;
    unsigned attempts=0, flushes=0;
    Result<void> write(const Event& e) override {
        ++attempts;
        records.push_back(e);
        return {};
    }
    Result<void> flush() override {++flushes; return {};}
};
int main() {
    auto child = std::make_shared<Recorded>();
    auto filter=FilteredSink::create(child,Level::warn,*cx::TextView::check("service[.]api"));
    assert(filter);
    Logger logger(Level::trace);
    assert(logger.add_sink(*filter));
    ContextLogger match(logger,"service.api"), mismatch(logger,"prefix.service.api");
    assert(match.log(Level::warn,"quoted \"message\""));
    assert(match.log(Level::info,"too quiet"));
    assert(mismatch.log(Level::error,"not whole category"));
    assert((*filter)->flush());
    auto counts=(*filter)->counts();
    assert(counts.emitted==1 && counts.filtered==2 && child->attempts==1 && child->flushes==1);
    assert(child->records.size()==1);
    auto line=format_event(child->records.front(),Format::json_lines);
    assert(line);
    std::cout<<*line<<"{\"emitted\":"<<counts.emitted<<",\"filtered\":"<<counts.filtered
             <<",\"attempts\":"<<child->attempts<<",\"flushes\":"<<child->flushes<<"}\n";
}
