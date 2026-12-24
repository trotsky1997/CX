// SPDX-License-Identifier: Apache-2.0
#include "filter.hpp"

#include <utility>

namespace cx::logging {

FilteredSink::FilteredSink(std::shared_ptr<Sink> sink, Level minimum,
                           std::unique_ptr<::cx::Regex> category)
    : sink_(std::move(sink)), minimum_(minimum), category_(std::move(category)) {}

FilteredSink::~FilteredSink() = default;

Result<std::shared_ptr<FilteredSink>>
FilteredSink::create(std::shared_ptr<Sink> sink, Level minimum) {
    if (!sink) return std::unexpected(Error{ErrorCode::invalid_event, "null sink"});
    return std::shared_ptr<FilteredSink>(new FilteredSink(std::move(sink), minimum, {}));
}

::cx::Result<std::shared_ptr<FilteredSink>, FilterError>
FilteredSink::create(std::shared_ptr<Sink> sink, Level minimum,
                     ::cx::TextView pattern, ::cx::RegexOptions options) {
    if (!sink)
        return std::unexpected(FilterError{Error{ErrorCode::invalid_event, "null sink"}});
    auto regex = ::cx::Regex::compile(pattern, options);
    if (!regex) return std::unexpected(FilterError{regex.error()});
    return std::shared_ptr<FilteredSink>(new FilteredSink(
        std::move(sink), minimum, std::make_unique<::cx::Regex>(std::move(*regex))));
}

Result<void> FilteredSink::write(const Event& event) {
    if (!logging::enabled(event.level, minimum_)) {
        filtered_.fetch_add(1, std::memory_order_relaxed);
        return {};
    }
    if (category_) {
        auto category=::cx::TextView::check(event.category);
        if(!category) return std::unexpected(Error{ErrorCode::invalid_event,"invalid UTF-8 log category"});
        auto match=category_->full_match(*category);
        if (!match)
            return std::unexpected(Error{ErrorCode::invalid_event, "category regex match failed"});
        if (!*match) {
            filtered_.fetch_add(1, std::memory_order_relaxed);
            return {};
        }
    }
    auto result = sink_->write(event);
    if (result) emitted_.fetch_add(1, std::memory_order_relaxed);
    return result;
}

Result<void> FilteredSink::flush() { return sink_->flush(); }

FilterCounts FilteredSink::counts() const noexcept {
    return {emitted_.load(std::memory_order_relaxed), filtered_.load(std::memory_order_relaxed)};
}

} // namespace cx::logging
