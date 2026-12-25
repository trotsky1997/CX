// SPDX-License-Identifier: Apache-2.0
#include <chrono>
#include <cstdint>
#include <span>
#include <iostream>
#include <limits>
#include <variant>
#include <memory>
#include <optional>
#include <string>
#include <vector>
import cx.logging;
import cx.test;

namespace {
using namespace cx::logging;
using namespace cx::test;
using LogEvent=cx::logging::Event;
bool field_is(const LogEvent& e,const std::string& name,const FieldValue& value) {
    for(const auto& field:e.fields) if(field.name==name) return field.value==value;
    return false;
}
void emit_lines(Context& c,const std::vector<LogEvent>& events) {
    for(const auto& e:events) {
        auto formatted=format_event(e,Format::json_lines);
        c.require(bool(formatted),"format actual owned record");
        std::cout<<*formatted;
    }
}
void error_context_scope(Context& c) {
    auto logger=std::make_shared<Logger>(Level::trace);
    auto first=std::make_shared<MemorySink>(8);
    std::weak_ptr<MemorySink> retired=first;
    auto target=std::make_shared<ReconfigurableSink>(first,Level::trace);
    first.reset();
    c.require(!retired.expired() && bool(logger->add_sink(target)),"own old effective sink");
    {
        ContextLogger parent(logger,"errors");
        std::vector<Field> fields{{"Token",std::string("synthetic-sensitive-field")},{"job",std::uint64_t(42)}};
        auto enriched=parent.with_fields(fields);
        c.require(bool(enriched),"context copy");
        fields.clear();
        auto invalid=cx::try_add((std::numeric_limits<int>::max)(),1);
        c.require(!invalid && invalid.error().kind()==cx::ErrorCode::overflow &&
            invalid.error().operation_id()==cx::CoreOperation::try_add,"genuine Core typed overflow");
        auto contextual=cx::with_context(invalid.error(),cx::ContextEntry{cx::ContextKey::byte_offset,17});
        auto standalone=make_error_event(Level::error,"errors","synthetic-sensitive-message",
                                   contextual,*enriched,ErrorRedactionPolicy{});
        c.require(bool(standalone) && field_is(*standalone,"error.code",std::string("cx.core.overflow")),
            "actual Core code before explicit redaction");
        cx::ErrorAccumulator accumulated;
        c.require(accumulated.add("z",contextual) && accumulated.add("a",contextual),"owned accumulated errors");
        ErrorRedactionPolicy policy;
        policy.field_names={"token"};
        policy.redact_error_message=true; policy.redact_error_code=true;
        auto events=make_error_events(Level::error,"errors",accumulated,*enriched,policy);
        c.require(events && events->size()==2,"actual structured error projection");
        c.check(field_is((*events)[0],"error.path",std::string("a")) &&
            field_is((*events)[1],"error.path",std::string("z")),"deterministic path order");
        for(auto& e:*events) {
            c.check(e.message=="[REDACTED]" && field_is(e,"Token",std::string("[REDACTED]")) &&
                field_is(e,"job",std::uint64_t(42)) && field_is(e,"error.code",std::string("[REDACTED]")) &&
                field_is(e,"error.context.0.byte_offset",std::uint64_t(17)),"redacted typed structured event");
            auto delivered=logger->emit(std::move(e));
            c.require(delivered && delivered->accepted && delivered->failures.empty(),"actual event delivered");
        }
    }
    const auto old_records=retired.lock()->snapshot();
    c.require(old_records.size()==2,"two original sink records");
    auto current=std::make_shared<MemorySink>(8);
    c.require(bool(target->reconfigure(current,Level::info)),"flush and replace owning sink");
    c.check(retired.expired(),"retired child ownership released");
    std::optional<ContextSnapshot> saved;
    {
        ContextLogger parent(logger,"operation");
        const Field job{"job",std::uint64_t(42)};
        auto context=parent.with_fields(std::span<const Field>(&job,1));
        c.require(bool(context),"owned scope context");
        auto now=ScopedOperation::Clock::time_point{};
        ScopedOperation operation(*context,"operation",{},[&]{return now;});
        saved=operation.snapshot();
        now+=std::chrono::nanoseconds(42);
        auto finished=operation.finish(ScopeStatus::cancelled);
        c.require(finished && finished->accepted && finished->failures.empty(),"actual cancelled scope finish");
        c.check(!operation.finish(ScopeStatus::succeeded),"no double finish");
    }
    const auto new_records=current->snapshot();
    c.require(new_records.size()==2,"new child start and finish only");
    c.check(field_is(new_records[0],"scope_event",std::string("start")) &&
        field_is(new_records[1],"scope_event",std::string("finish")) &&
        field_is(new_records[1],"status",std::string("cancelled")) &&
        field_is(new_records[1],"duration_ns",std::uint64_t(42)),"real cancelled event pair");
    logger.reset(); target.reset(); current.reset();
    c.require(saved.has_value(),"snapshot retains its category and fields after original owners released");
    auto next=std::make_shared<Logger>(Level::trace);
    auto next_sink=std::make_shared<MemorySink>(2);
    c.require(bool(next->add_sink(next_sink)),"new independent logger");
    auto rebound=saved->bind(next);
    c.require(bool(rebound) && rebound->log(Level::info,"rebound snapshot"),"actual rebind");
    const auto rebound_records=next_sink->snapshot();
    c.require(rebound_records.size()==1,"one snapshot event");
    c.check(rebound_records[0].category=="operation" && field_is(rebound_records[0],"job",std::uint64_t(42)),"own snapshot context");
    emit_lines(c,old_records); emit_lines(c,new_records); emit_lines(c,rebound_records);
}
}
int main(int argc,char** argv) {
    Registry tests;
    if(!tests.add_function("logging","context-error-scope",error_context_scope))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
