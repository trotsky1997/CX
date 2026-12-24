#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "event.hpp"

#include <memory>
#include <mutex>

namespace cx::logging {
class Sink {
public:
    virtual ~Sink() = default;
    virtual Result<void> write(const Event&) = 0;
    virtual Result<void> flush() { return {}; }
};

struct Delivery {
    bool accepted = false;
    std::uint64_t sequence = 0;
    std::size_t delivered = 0;
    std::vector<Error> failures;
};

// Sink delivery is synchronous and serialized in sequence order. Sinks must
// avoid recursively emitting to the same logger.
class Logger {
    const Limits limits_;
    mutable std::mutex mutex_;
    Level minimum_;
    std::uint64_t sequence_ = 0;
    std::vector<std::shared_ptr<Sink>> sinks_;
public:
    explicit Logger(Level minimum = Level::info, Limits limits = {})
        : limits_(limits), minimum_(minimum) {}
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    Result<void> add_sink(std::shared_ptr<Sink>);
    void set_minimum(Level);
    [[nodiscard]] Level minimum() const;
    [[nodiscard]] bool enabled(Level level) const;
    [[nodiscard]] const Limits& limits() const noexcept { return limits_; }

    Result<Delivery> emit(Event event);
    Result<Delivery> log(Level, std::string_view category, std::string_view message,
                         std::span<const Field> fields = {},
                         std::source_location source = std::source_location::current());
    Delivery flush();
};
} // namespace cx::logging
