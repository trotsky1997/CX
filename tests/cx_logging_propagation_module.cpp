// SPDX-License-Identifier: Apache-2.0
#include <thread>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <optional>
#include <variant>
#include <span>
import cx.logging;
import cx.test;
namespace {
using namespace cx::logging;
using namespace cx::test;
void propagation(Context& c) {
    c.require(!ScopedContextPropagation::current(),"main initially empty");
    std::optional<ContextSnapshot> transferred;
    {
        ContextSnapshot root("request");
        std::vector<Field> fields{{"id",std::string("r-2")},{"task",std::string("parent")}};
        auto prepared=root.with_fields(fields);
        c.require(bool(prepared),"prepared owned context");
        ScopedContextSnapshot scope(*prepared);
        fields.clear();
        transferred=ScopedContextSnapshot::capture();
        c.require(bool(transferred),"capture caller snapshot");
    }
    c.require(!ScopedContextSnapshot::current(),"caller capture scope gone");
    auto logger=std::make_shared<Logger>(Level::trace);
    auto sink=std::make_shared<MemorySink>(8);
    c.require(bool(logger->add_sink(sink)),"own recording sink");
    ScopedContextSnapshot parent(ContextSnapshot("main"));
    struct State {bool empty=false,active=false,nested=false,restored=false,cleared=false,wrote=false;};
    State state;
    std::thread worker([&,snapshot=std::move(*transferred)]() mutable {
        state.empty=!ScopedContextSnapshot::current();
        {
            ScopedContextPropagation active(std::move(snapshot));
            const auto* current=ScopedContextPropagation::current();
            state.active=current && current->category()=="request";
            if(!state.active)return;
            auto bound=current->bind(logger);
            if(!bound)return;
            const Field extra{"task",std::string("worker")};
            auto overlay=current->with_fields(std::span<const Field>(&extra,1));
            if(!overlay)return;
            {
                ScopedContextSnapshot nested(*overlay);
                auto captured=ScopedContextPropagation::capture();
                state.nested=captured && captured->category()=="request";
                if(!state.nested)return;
                auto nested_bound=captured->bind(logger);
                if(!nested_bound || !nested_bound->log(Level::info,"worker nested"))return;
            }
            auto restored=ScopedContextPropagation::capture();
            state.restored=restored && restored->category()=="request" && restored->fields().size()==2 && std::get<std::string>(restored->fields()[1].value)=="parent";
            state.wrote=bool(bound->log(Level::info,"worker restored"));
        }
        state.cleared=!ScopedContextPropagation::current();
    });
    worker.join();
    c.require(state.empty && state.active && state.nested && state.restored && state.cleared && state.wrote,"cross-thread scope lifecycle and logging");
    c.require(ScopedContextSnapshot::current()->category()=="main","caller scope stayed independent");
    c.require(bool(logger->log(Level::info,"unbound","explicit logger")),"unbound Logger does not implicitly read TLS");
    const auto records=sink->snapshot();
    c.require(records.size()==3,"three recorded events");
    for(const auto& e:records) {
        auto text=format_event(e,Format::json_lines);
        c.require(bool(text),"format actual event");
        std::cout<<*text;
    }
    std::cout<<"{\"worker_initially_empty\":"<<std::boolalpha<<state.empty
       <<",\"worker_active\":"<<state.active<<",\"nested\":"<<state.nested
       <<",\"restored\":"<<state.restored<<",\"cleared\":"<<state.cleared
       <<",\"parent_category\":\""<<ScopedContextSnapshot::current()->category()<<"\"}\n";
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("logging","context-propagation",propagation))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
