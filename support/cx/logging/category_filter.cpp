// SPDX-License-Identifier: Apache-2.0
#include "category_filter.hpp"

#include <utility>

namespace cx::logging {

CategoryLevelSink::CategoryLevelSink(std::shared_ptr<Sink> sink, Level fallback,
                                     std::vector<CompiledRule> rules)
    : sink_(std::move(sink)), fallback_(fallback), rules_(std::move(rules)) {}

CategoryLevelSink::~CategoryLevelSink() = default;

::cx::Result<std::shared_ptr<CategoryLevelSink>, FilterError>
CategoryLevelSink::create(std::shared_ptr<Sink> sink, std::vector<CategoryRule> rules,
                          Level fallback, ::cx::RegexOptions options) {
    if (!sink)
        return std::unexpected(FilterError{Error{ErrorCode::invalid_event, "null sink"}});

    std::vector<CompiledRule> compiled;
    compiled.reserve(rules.size());
    for (const auto& rule : rules) {
        auto pattern = ::cx::TextView::check(rule.pattern);
        if (!pattern)
            return std::unexpected(FilterError{
                Error{ErrorCode::invalid_event, "invalid UTF-8 category pattern"}});
        auto regex = ::cx::Regex::compile(*pattern, options);
        if (!regex) return std::unexpected(FilterError{regex.error()});
        compiled.push_back({rule.minimum,
                            std::make_unique<::cx::Regex>(std::move(*regex))});
    }

    return std::shared_ptr<CategoryLevelSink>(
        new CategoryLevelSink(std::move(sink), fallback, std::move(compiled)));
}

Result<void> CategoryLevelSink::write(const Event& event) {
    auto category = ::cx::TextView::check(event.category);
    if (!category)
        return std::unexpected(Error{ErrorCode::invalid_event, "invalid UTF-8 log category"});

    Level minimum = fallback_;
    for (const auto& rule : rules_) {
        auto match = rule.category->full_match(*category);
        if (!match)
            return std::unexpected(Error{ErrorCode::invalid_event,
                                         "category regex match failed"});
        if (*match) {
            minimum = rule.minimum;
            break;
        }
    }

    if (!logging::enabled(event.level, minimum)) {
        filtered_.fetch_add(1, std::memory_order_relaxed);
        return {};
    }

    auto result = sink_->write(event);
    if (result) emitted_.fetch_add(1, std::memory_order_relaxed);
    return result;
}

Result<void> CategoryLevelSink::flush() { return sink_->flush(); }

FilterCounts CategoryLevelSink::counts() const noexcept {
    return {emitted_.load(std::memory_order_relaxed),
            filtered_.load(std::memory_order_relaxed)};
}

} // namespace cx::logging
