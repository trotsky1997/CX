// SPDX-License-Identifier: Apache-2.0
#include <cx/app/process_log_events.hpp>
#include <cx/logging/ring_sink.hpp>

#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

int main() {
    using namespace cx;

    logging::Logger logger(logging::Level::trace);
    auto ring = std::make_shared<logging::RingSink>(16);
    if (auto added = logger.add_sink(ring); !added) {
        std::cerr << "Could not attach the in-memory log sink.\n";
        return 1;
    }

    // These buffers are owned by this caller. No process is started and no
    // shell command is invoked; the adapter only frames the supplied bytes.
    const std::string captured_stdout = "compiled source.cpp\n";
    const std::string captured_stderr = "warning: unused variable\n";

    app::ProcessLogEvents process_events(logger, "example-build");
    if (!process_events.feed(app::ProcessLogStream::stdout_stream,
                             std::string_view(captured_stdout)) ||
        !process_events.feed(app::ProcessLogStream::stderr_stream,
                             std::string_view(captured_stderr))) {
        std::cerr << "A supplied capture stream was already closed.\n";
        return 1;
    }
    process_events.finish(app::ProcessLogStream::stdout_stream);
    process_events.finish(app::ProcessLogStream::stderr_stream);

    // Logger::log accepts typed fields. Keep the source line number numeric in
    // the event instead of converting it to text.
    const std::vector<logging::Field> fields{
        {"line", std::uint64_t{7}},
        {"source", std::string{"source.cpp"}},
    };
    if (auto logged = logger.log(logging::Level::info, "example.source",
                                 "source line processed", fields); !logged) {
        std::cerr << "Could not record the typed source event.\n";
        return 1;
    }

    for (const auto& event : ring->snapshot()) {
        std::cout << '[' << logging::to_string(event.level) << "] "
                  << event.category << ": " << event.message << '\n';
    }
    return 0;
}
