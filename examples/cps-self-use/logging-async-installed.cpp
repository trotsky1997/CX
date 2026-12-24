// SPDX-License-Identifier: Apache-2.0
#include <cx/logging.hpp>
#include <cx/logging/async_sink.hpp>

#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

int main() {
    using namespace cx::logging;

    auto ring = std::make_shared<RingSink>(8);
    AsyncSink async(ring, AsyncOptions{2, AsyncOverflow::block});

    struct Entry {
        const char* message;
        std::vector<Field> fields;
    };
    const std::vector<Entry> entries{
        {"Job started", {{"job", std::string("import")}, {"attempt", std::uint64_t{1}}}},
        {"Records processed", {{"count", std::uint64_t{42}}}},
        {"Job finished", {{"success", true}}}
    };

    for (const auto& entry : entries) {
        auto event = make_event(Level::info, "installed", entry.message, entry.fields);
        if (!event) {
            std::cerr << "Could not create log event\n";
            return 1;
        }
        auto submitted = async.submit(*event);
        if (!submitted) {
            std::cerr << "Async submission failed\n";
            return 2;
        }
        if (!submitted->accepted || submitted->dropped || !submitted->failures.empty()) {
            std::cerr << "Log event was not accepted successfully\n";
            return 3;
        }
    }

    auto flushed = async.flush();
    if (!flushed) {
        std::cerr << "Async flush failed\n";
        return 4;
    }
    auto closed = async.close(AsyncCloseMode::drain);
    if (!closed) {
        std::cerr << "Async drain failed\n";
        return 5;
    }

    const auto stats = async.stats();
    std::cout << "accepted=" << stats.accepted << " delivered=" << stats.delivered
              << " failed=" << stats.failed << " dropped=" << stats.dropped << '\n';
    const auto events = ring->snapshot();
    if (stats.accepted != entries.size() || stats.delivered != entries.size() ||
        stats.failed != 0 || stats.dropped != 0 || events.size() != entries.size()) {
        std::cerr << "Unexpected delivery statistics\n";
        return 6;
    }

    for (std::size_t i = 0; i < events.size(); ++i) {
        const auto& event = events[i];
        if (event.message != entries[i].message) {
            std::cerr << "Unexpected event order\n";
            return 7;
        }
        std::cout << level_name(event.level) << ' ' << event.category << " " << event.message;
        for (const auto& field : event.fields) {
            std::cout << ' ' << field.name << '=';
            std::visit([](const auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, std::monostate>) {
                    std::cout << "null";
                } else if constexpr (std::is_same_v<T, bool>) {
                    std::cout << (value ? "true" : "false");
                } else {
                    std::cout << value;
                }
            }, field.value);
        }
        std::cout << '\n';
    }
    return 0;
}
