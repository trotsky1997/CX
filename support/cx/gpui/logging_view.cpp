// SPDX-License-Identifier: Apache-2.0
#include "logging_view.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace cx::gpui {
namespace {

char ascii_lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool contains_text(std::string_view value, std::string_view query) {
    if (query.empty()) return true;
    return std::search(value.begin(), value.end(), query.begin(), query.end(),
        [](char a, char b) { return ascii_lower(a) == ascii_lower(b); }) != value.end();
}

bool matches(const cx::logging::Event& event, const LoggingViewFilter& filter) {
    if (filter.level && event.level != *filter.level) return false;
    if (!contains_text(event.category, filter.category)) return false;
    return contains_text(event.message, filter.text) || contains_text(event.category, filter.text);
}

} // namespace

LoggingViewModel::LoggingViewModel(std::shared_ptr<cx::logging::RingSink> sink,
                                   std::size_t max_rows)
    : sink_(std::move(sink)), max_rows_(max_rows) {
    refresh();
}

void LoggingViewModel::refresh() {
    if (sink_) {
        snapshot_ = sink_->snapshot();
        // RingSink exposes these separately. The count can include writes made
        // after the snapshot was taken.
        overwritten_ = sink_->overwritten();
    } else {
        snapshot_.clear();
        overwritten_ = 0;
    }
    rebuild();
}

void LoggingViewModel::set_filter(LoggingViewFilter filter) {
    filter_ = std::move(filter);
    rebuild();
}

void LoggingViewModel::set_max_rows(std::size_t count) {
    max_rows_ = count;
    rebuild();
}

void LoggingViewModel::rebuild() {
    rows_.clear();
    matching_ = 0;
    // Traverse newest first to retain the most recent matching events.
    for (auto it = snapshot_.rbegin(); it != snapshot_.rend(); ++it) {
        if (!matches(*it, filter_)) continue;
        ++matching_;
        if (rows_.size() < max_rows_) rows_.push_back(*it);
    }
    std::reverse(rows_.begin(), rows_.end());
    if (selected_ && !selected()) selected_.reset();
}

const LoggingViewFilter& LoggingViewModel::filter() const noexcept { return filter_; }
std::size_t LoggingViewModel::max_rows() const noexcept { return max_rows_; }
const std::vector<cx::logging::Event>& LoggingViewModel::rows() const noexcept { return rows_; }
std::size_t LoggingViewModel::retained_count() const noexcept { return snapshot_.size(); }
std::size_t LoggingViewModel::matching_count() const noexcept { return matching_; }
std::uint64_t LoggingViewModel::overwritten() const noexcept { return overwritten_; }
std::size_t LoggingViewModel::omitted_count() const noexcept { return matching_ - rows_.size(); }

bool LoggingViewModel::select(std::optional<std::uint64_t> sequence) noexcept {
    if (sequence) {
        const auto it = std::find_if(rows_.begin(), rows_.end(),
            [sequence](const auto& event) { return event.sequence == *sequence; });
        if (it == rows_.end()) return false;
    }
    selected_ = sequence;
    return true;
}

std::optional<std::uint64_t> LoggingViewModel::selected_sequence() const noexcept { return selected_; }

const cx::logging::Event* LoggingViewModel::selected() const noexcept {
    if (!selected_) return nullptr;
    const auto it = std::find_if(rows_.begin(), rows_.end(),
        [this](const auto& event) { return event.sequence == *selected_; });
    return it == rows_.end() ? nullptr : &*it;
}

} // namespace cx::gpui
