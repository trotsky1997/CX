#include <cx/logging/async_sink.hpp>
#include <cx/logging/format.hpp>
#include <cassert>
#include <condition_variable>
#include <iostream>
#include <memory>
#include <mutex>
#include <vector>
using namespace cx::logging;
struct Recorder final : Sink {
    std::mutex mutex;
    std::condition_variable changed;
    bool entered=false, release=false;
    std::vector<Event> records;
    Result<void> write(const Event& event) override {
        std::unique_lock lock(mutex);
        entered=true;
        changed.notify_all();
        changed.wait(lock,[this]{return release;});
        records.push_back(event);
        return {};
    }
    Result<void> flush() override { return {}; }
};
int main() {
    auto recorder=std::make_shared<Recorder>();
    AsyncSink sink(recorder,AsyncOptions{2,AsyncOverflow::reject});
    Event caller;
    caller.sequence=11;
    caller.message="first";
    caller.category="before";
    caller.source={"first.cpp","source1",3,4};
    caller.fields={{"owned",std::string("one")}};
    auto first=sink.submit(caller);
    assert(first && first->accepted && first->sequence==1);
    {
        std::unique_lock lock(recorder->mutex);
        assert(recorder->changed.wait_for(lock,std::chrono::seconds(5),[&]{return recorder->entered;}));
    }
    caller.sequence=12;
    caller.message="second";
    caller.category="after";
    caller.source={"second.cpp","source2",5,6};
    caller.fields={{"owned",std::string("two")}};
    auto second=sink.submit(caller);
    assert(second && second->accepted && second->sequence==2);
    caller.message="mutated";
    caller.category.clear();
    caller.source={};
    caller.fields.clear();
    {
        std::lock_guard lock(recorder->mutex);
        recorder->release=true;
    }
    recorder->changed.notify_all();
    assert(sink.close(AsyncCloseMode::drain));
    auto stats=sink.stats();
    assert(stats.accepted==2 && stats.delivered==2 && stats.dropped==0 && stats.failed==0);
    std::lock_guard lock(recorder->mutex);
    assert(recorder->records.size()==2 && recorder->records[0].message=="first" && recorder->records[1].message=="second");
    for (const auto& event:recorder->records) {
        auto line=format_event(event,Format::json_lines);
        assert(line);
        std::cout<<*line;
    }
    std::cout<<"{\"admission\":["<<first->sequence<<","<<second->sequence<<"],\"accepted\":"<<stats.accepted
             <<",\"delivered\":"<<stats.delivered<<",\"failed\":"<<stats.failed<<",\"dropped\":"<<stats.dropped<<"}\n";
}
