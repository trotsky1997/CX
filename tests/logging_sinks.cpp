// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/logger.hpp>
#include <cx/logging/sinks.hpp>

#include <cassert>
#include <memory>
#include <sstream>
#include <string>

namespace cx::logging::tests {
namespace {
class FailingSink final : public Sink {
public:
    Result<void> write(const Event&) override {
        return std::unexpected(Error{ErrorCode::io, "intentional sink failure"});
    }
};
}

void logging_sinks_tests() {
    std::ostringstream output;
    auto stream = std::make_shared<StreamSink>(output, Format::text);
    auto memory = std::make_shared<MemorySink>(2);

    Logger logger(Level::info);
    assert(logger.add_sink(stream));
    assert(logger.add_sink(memory));

    auto filtered = logger.log(Level::debug, "test", "hidden");
    assert(filtered && !filtered->accepted);
    assert(memory->snapshot().empty());

    auto first = logger.log(Level::info, "test", "one");
    auto second = logger.log(Level::warn, "test", "two");
    assert(first && first->accepted && first->sequence == 1);
    assert(second && second->accepted && second->sequence == 2);
    assert(output.str().find("one") != std::string::npos);
    assert(output.str().find("two") != std::string::npos);

    auto snapshot = memory->snapshot();
    assert(snapshot.size() == 2);
    assert(snapshot[0].sequence == 1 && snapshot[1].sequence == 2);
    auto full = logger.log(Level::error, "test", "three");
    assert(full && full->accepted && full->sequence == 3);
    assert(full->failures.size() == 1);
    assert(memory->snapshot().size() == 2);

    memory->clear();
    assert(memory->snapshot().empty());
    auto after_clear = logger.log(Level::info, "test", "four");
    assert(after_clear && after_clear->sequence == 4);
    assert(memory->snapshot().size() == 1);

    Logger failures(Level::info);
    assert(failures.add_sink(std::make_shared<FailingSink>()));
    assert(failures.add_sink(std::make_shared<FailingSink>()));
    auto failed = failures.log(Level::info, "test", "failure fanout");
    assert(failed && failed->failures.size() == 2 && failed->delivered == 0);
}
} // namespace cx::logging::tests
