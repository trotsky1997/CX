#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "filter.hpp"

#include <atomic>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace cx::logging {

// A category rule applies when its expression fully matches the event category.
// Rules are checked in order; the first matching rule supplies the minimum level.
struct CategoryRule {
    std::string pattern;
    Level minimum = Level::info;
};

class CategoryLevelSink final : public Sink {
    struct CompiledRule {
        Level minimum;
        std::unique_ptr<::cx::Regex> category;
    };

    std::shared_ptr<Sink> sink_;
    const Level fallback_;
    const std::vector<CompiledRule> rules_;
    std::atomic<std::uint64_t> emitted_{0};
    std::atomic<std::uint64_t> filtered_{0};

    CategoryLevelSink(std::shared_ptr<Sink>, Level, std::vector<CompiledRule>);

public:
    ~CategoryLevelSink() override;

    static ::cx::Result<std::shared_ptr<CategoryLevelSink>, FilterError>
    create(std::shared_ptr<Sink>, std::vector<CategoryRule>, Level fallback,
           ::cx::RegexOptions options = {});

    Result<void> write(const Event&) override;
    Result<void> flush() override;
    [[nodiscard]] FilterCounts counts() const noexcept;
};

} // namespace cx::logging
