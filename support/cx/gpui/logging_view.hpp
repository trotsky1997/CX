// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/logging/ring_sink.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace cx::gpui {

struct LoggingViewFilter {
    std::optional<cx::logging::Level> level;
    std::string category;
    std::string text;
};

// Owns a snapshot of the sink. Rows are ordered oldest to newest. References
// returned by the model remain valid until the next refresh or filter change.
class LoggingViewModel {
public:
    explicit LoggingViewModel(std::shared_ptr<cx::logging::RingSink> sink = {},
                              std::size_t max_rows = 200);

    void refresh();
    void set_filter(LoggingViewFilter filter);
    void set_max_rows(std::size_t count);

    [[nodiscard]] const LoggingViewFilter& filter() const noexcept;
    [[nodiscard]] std::size_t max_rows() const noexcept;
    [[nodiscard]] const std::vector<cx::logging::Event>& rows() const noexcept;
    [[nodiscard]] std::size_t retained_count() const noexcept;
    [[nodiscard]] std::size_t matching_count() const noexcept;
    [[nodiscard]] std::uint64_t overwritten() const noexcept;
    [[nodiscard]] std::size_t omitted_count() const noexcept;

    // Selection is keyed by logger sequence and survives refresh while visible.
    [[nodiscard]] bool select(std::optional<std::uint64_t> sequence) noexcept;
    [[nodiscard]] std::optional<std::uint64_t> selected_sequence() const noexcept;
    [[nodiscard]] const cx::logging::Event* selected() const noexcept;

private:
    void rebuild();
    std::shared_ptr<cx::logging::RingSink> sink_;
    LoggingViewFilter filter_;
    std::size_t max_rows_;
    std::vector<cx::logging::Event> snapshot_;
    std::vector<cx::logging::Event> rows_;
    std::size_t matching_ = 0;
    std::uint64_t overwritten_ = 0;
    std::optional<std::uint64_t> selected_;
};

} // namespace cx::gpui
