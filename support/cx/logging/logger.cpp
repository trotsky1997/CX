// SPDX-License-Identifier: Apache-2.0
#include "logger.hpp"
#include <exception>
#include <limits>
#include <new>
#include <utility>

namespace cx::logging {
namespace {
std::unexpected<Error> failure(ErrorCode code, std::string message) {
    return std::unexpected(Error{code,std::move(message)});
}
}

Result<void> event_limits(const Event& event,const Limits& limits) {
    if(event.level>=Level::off) return failure(ErrorCode::invalid_event,"invalid event level");
    if(event.message.size()>limits.max_message_bytes || event.category.size()>limits.max_category_bytes ||
       event.fields.size()>limits.max_fields || event.source.file.size()>limits.max_source_bytes ||
       event.source.function.size()>limits.max_source_bytes)
        return failure(ErrorCode::limit,"event exceeds logging limits");
    for(const auto& field:event.fields) {
        if(field.name.empty()) return failure(ErrorCode::invalid_event,"empty log field name");
        if(field.name.size()>limits.max_field_bytes)
            return failure(ErrorCode::limit,"log field name exceeds limits");
        if(const auto* text=std::get_if<std::string>(&field.value); text && text->size()>limits.max_field_bytes)
            return failure(ErrorCode::limit,"log field value exceeds limits");
    }
    return {};
}

Result<Event> make_event(Level level,std::string_view category,std::string_view message,
                         std::span<const Field> fields,const Limits& limits,std::source_location source) {
    if(level>=Level::off) return failure(ErrorCode::invalid_event,"invalid event level");
    if(category.size()>limits.max_category_bytes || message.size()>limits.max_message_bytes || fields.size()>limits.max_fields)
        return failure(ErrorCode::limit,"event exceeds logging limits");
    try {
        Event event{std::chrono::system_clock::now(),0,level,std::string(category),std::string(message),
                    std::vector<Field>(fields.begin(),fields.end()),
                    {source.file_name(),source.function_name(),source.line(),source.column()}};
        auto status=event_limits(event,limits);
        if(!status) return std::unexpected(status.error());
        return event;
    } catch(const std::bad_alloc&) { return failure(ErrorCode::allocation,"event allocation failed"); }
}

Result<void> Logger::add_sink(std::shared_ptr<Sink> sink) {
    if(!sink) return failure(ErrorCode::invalid_event,"empty log sink");
    std::lock_guard lock(mutex_);
    try { sinks_.push_back(std::move(sink)); }
    catch(const std::bad_alloc&) { return failure(ErrorCode::allocation,"sink registration failed"); }
    return {};
}
void Logger::set_minimum(Level minimum) { std::lock_guard lock(mutex_); minimum_=minimum; }
Level Logger::minimum() const { std::lock_guard lock(mutex_); return minimum_; }
bool Logger::enabled(Level level) const { return logging::enabled(level,minimum()); }

Result<Delivery> Logger::emit(Event event) {
    auto status=event_limits(event,limits_);
    if(!status) return std::unexpected(status.error());
    std::lock_guard lock(mutex_);
    Delivery result;
    if(!logging::enabled(event.level,minimum_)) return result;
    if(sequence_==std::numeric_limits<std::uint64_t>::max()) return failure(ErrorCode::limit,"log sequence exhausted");
    event.sequence=++sequence_;
    result.accepted=true; result.sequence=event.sequence;
    for(const auto& sink:sinks_) {
        try {
            auto sent=sink->write(event);
            if(sent) ++result.delivered;
            else result.failures.push_back(std::move(sent.error()));
        } catch(const std::exception& ex) { result.failures.push_back({ErrorCode::io,ex.what()}); }
        catch(...) { result.failures.push_back({ErrorCode::io,"log sink failed"}); }
    }
    return result;
}
Result<Delivery> Logger::log(Level level,std::string_view category,std::string_view message,
                             std::span<const Field> fields,std::source_location source) {
    if(level>=Level::off) return failure(ErrorCode::invalid_event,"invalid event level");
    if(!enabled(level)) return Delivery{};
    auto event=make_event(level,category,message,fields,limits_,source);
    if(!event) return std::unexpected(event.error());
    return emit(std::move(*event));
}
Delivery Logger::flush() {
    std::lock_guard lock(mutex_);
    Delivery result;
    result.accepted=true; result.sequence=sequence_;
    for(const auto& sink:sinks_) {
        try {
            auto state=sink->flush();
            if(state) ++result.delivered;
            else result.failures.push_back(std::move(state.error()));
        } catch(const std::exception& ex) { result.failures.push_back({ErrorCode::io,ex.what()}); }
        catch(...) { result.failures.push_back({ErrorCode::io,"log sink flush failed"}); }
    }
    return result;
}
}
