// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/category_filter.hpp>
#include <cx/logging/sinks.hpp>

#include <cassert>
#include <memory>
#include <variant>

using namespace cx::logging;

int main() {
    auto memory = std::make_shared<MemorySink>(16);
    std::vector<CategoryRule> rules{
        {"service\\.critical", Level::error},
        {"service\\..*", Level::warn},
        {"service\\.critical", Level::trace},
        {"disabled\\..*", Level::off},
    };
    auto filtered = CategoryLevelSink::create(memory, std::move(rules), Level::info);
    assert(filtered);

    Logger logger(Level::trace);
    assert(logger.add_sink(*filtered));

    assert(logger.log(Level::info, "service.api", "filtered by first matching rule"));
    assert(logger.log(Level::warn, "service.api", "accepted by service rule"));
    assert(logger.log(Level::info, "service.critical", "first overlapping rule wins"));
    assert(logger.log(Level::error, "service.critical", "accepted at error"));
    assert(logger.log(Level::fatal, "disabled.feature", "off rule filters all levels"));
    assert(logger.log(Level::warn, "unmatched", "fallback accepts warn"));
    assert(logger.log(Level::info, "unmatched", "fallback accepts info"));

    const auto events = memory->snapshot();
    assert(events.size() == 4);
    assert(events[0].category == "service.api" && events[0].level == Level::warn);
    assert(events[1].category == "service.critical" && events[1].level == Level::error);
    assert(events[2].category == "unmatched" && events[2].level == Level::warn);
    assert(events[3].category == "unmatched" && events[3].level == Level::info);

    auto counts = (*filtered)->counts();
    assert(counts.emitted == 4 && counts.filtered == 3);

    Event invalid_category;
    invalid_category.category = std::string("bad\xFF", 4);
    invalid_category.level = Level::error;
    auto category_error = (*filtered)->write(invalid_category);
    assert(!category_error && category_error.error().code == ErrorCode::invalid_event);

    auto bad_pattern = CategoryLevelSink::create(
        memory, std::vector<CategoryRule>{{"(", Level::debug}}, Level::info);
    assert(!bad_pattern);
    assert(std::holds_alternative<::cx::RegexError>(bad_pattern.error()));

    auto flushed = logger.flush();
    assert(flushed.failures.empty());
}
