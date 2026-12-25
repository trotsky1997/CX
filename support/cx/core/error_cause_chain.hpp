#pragma once
// SPDX-License-Identifier: Apache-2.0

#include <cx/core/error_report.hpp>

#include <cstddef>
#include <vector>

namespace cx {

// An owning, outermost-first projection of a report's cause chain.
// max_depth counts retained nodes, including the report itself.
class ErrorCauseChain {
    std::vector<ErrorCause> causes_;
    bool truncated_{false};

  public:
    ErrorCauseChain() = default;
    explicit ErrorCauseChain(const ErrorReport &report);
    ErrorCauseChain(const ErrorReport &report, std::size_t max_depth);

    using const_iterator = std::vector<ErrorCause>::const_iterator;

    [[nodiscard]] bool empty() const noexcept { return causes_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return causes_.size(); }
    [[nodiscard]] bool truncated() const noexcept { return truncated_; }
    [[nodiscard]] const_iterator begin() const & noexcept { return causes_.begin(); }
    [[nodiscard]] const_iterator end() const & noexcept { return causes_.end(); }
    [[nodiscard]] const ErrorCause &operator[](std::size_t index) const & noexcept {
        return causes_[index];
    }
    [[nodiscard]] const ErrorCause &at(std::size_t index) const & { return causes_.at(index); }
    const_iterator begin() const && = delete;
    const_iterator end() const && = delete;
    const ErrorCause &operator[](std::size_t) const && = delete;
    const ErrorCause &at(std::size_t) const && = delete;
};

} // namespace cx
