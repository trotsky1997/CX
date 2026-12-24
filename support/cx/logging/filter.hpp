#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "logger.hpp"
#include <cx/regex.hpp>

#include <atomic>
#include <variant>

namespace cx::logging {

using FilterError = std::variant<Error, ::cx::RegexError>;

struct FilterCounts {
    std::uint64_t emitted = 0;
    std::uint64_t filtered = 0;
};

// A category expression is compiled only by create(). Matching uses full_match.
class FilteredSink final : public Sink {
    std::shared_ptr<Sink> sink_;
    Level minimum_;
    std::unique_ptr<::cx::Regex> category_;
    std::atomic<std::uint64_t> emitted_{0}, filtered_{0};

    FilteredSink(std::shared_ptr<Sink>, Level, std::unique_ptr<::cx::Regex>);

public:
    ~FilteredSink() override;
    static Result<std::shared_ptr<FilteredSink>> create(std::shared_ptr<Sink>, Level);
    static ::cx::Result<std::shared_ptr<FilteredSink>, FilterError>
    create(std::shared_ptr<Sink>, Level, ::cx::TextView pattern, ::cx::RegexOptions = {});

    Result<void> write(const Event&) override;
    Result<void> flush() override;
    [[nodiscard]] FilterCounts counts() const noexcept;
};

} // namespace cx::logging
