#pragma once
// SPDX-License-Identifier: Apache-2.0

#include <cx/core/error_context.hpp>
#include <cx/core/result.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {

// Owns field paths and their associated errors. Entries are exposed in
// deterministic path order; entries with the same path retain insertion order.
class ErrorAccumulator {
  public:
    struct Entry {
        std::string path;
        ErrorContext<Error> error;

        Entry(std::string field_path, ErrorContext<Error> field_error)
            : path(std::move(field_path)), error(std::move(field_error)) {}
    };

  private:
    std::vector<Entry> entries_;
    std::optional<std::size_t> limit_;

  public:
    explicit ErrorAccumulator(std::optional<std::size_t> limit = std::nullopt)
        : limit_(limit) {}

    [[nodiscard]] bool add(std::string_view path, Error error) {
        return add(path, ErrorContext<Error>(std::move(error)));
    }

    [[nodiscard]] bool add(std::string_view path, ErrorContext<Error> error) {
        if (limit_ && entries_.size() >= *limit_) return false;
        entries_.emplace_back(std::string(path), std::move(error));
        return true;
    }

    // Collect an error from a failed Result and leave successful results alone.
    // Returns true when the result succeeded or its error was collected.
    template <class T>
    [[nodiscard]] bool add_result(std::string_view path, const Result<T>& result) {
        if (result) return true;
        return add(path, result.error());
    }

    [[nodiscard]] bool empty() const noexcept { return entries_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }
    [[nodiscard]] std::optional<std::size_t> limit() const noexcept { return limit_; }

    // Sort once on access. std::stable_sort preserves insertion order for equal paths.
    [[nodiscard]] const std::vector<Entry>& errors() & {
        std::stable_sort(entries_.begin(), entries_.end(),
                         [](const Entry& left, const Entry& right) {
                             return left.path < right.path;
                         });
        return entries_;
    }

    const std::vector<Entry>& errors() && = delete;

    void clear() noexcept { entries_.clear(); }
};

} // namespace cx
