// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/async_sink.hpp>
#include <cx/logging/sinks.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <iostream>
#include <memory>
#include <sstream>
#include <string>

namespace {

CX_TEST("logging_async", "drains_queued_events_and_flushes") {
    auto downstream = std::make_shared<cx::logging::MemorySink>(16);
    auto async = std::make_shared<cx::logging::AsyncSink>(downstream);
    cx::logging::Logger logger(cx::logging::Level::trace);
    CX_REQUIRE(logger.add_sink(async));

    CX_REQUIRE(logger.log(cx::logging::Level::info, "async-test", "first"));
    CX_REQUIRE(logger.log(cx::logging::Level::warn, "async-test", "second"));

    auto flushed = logger.flush();
    CX_CHECK(flushed.failures.empty());
    CX_REQUIRE(async->close(cx::logging::AsyncCloseMode::drain));

    const auto events = downstream->snapshot();
    CX_REQUIRE(events.size() == 2);
    CX_CHECK(events[0].message == "first");
    CX_CHECK(events[1].message == "second");
    const auto stats = async->stats();
    CX_CHECK(stats.accepted == 2);
    CX_CHECK(stats.delivered == 2);
    CX_CHECK(stats.failed == 0);
    CX_CHECK(stats.dropped == 0);
    std::cout << "fifo:" << events[0].message << "," << events[1].message
              << ";flush-failures:" << flushed.failures.size()
              << ";stats:" << stats.accepted << "," << stats.delivered << ","
              << stats.failed << "," << stats.dropped << ";";
}

CX_TEST("logging_async", "reports_downstream_failure_and_closed_submit") {
    // The downstream sink accepts one event and rejects the next. AsyncSink
    // reports admission synchronously and downstream delivery at flush/close.
    auto downstream = std::make_shared<cx::logging::MemorySink>(1);
    auto async = std::make_shared<cx::logging::AsyncSink>(downstream);
    cx::logging::Logger logger(cx::logging::Level::trace);
    CX_REQUIRE(logger.add_sink(async));

    CX_REQUIRE(logger.log(cx::logging::Level::info, "async-test", "kept"));
    CX_REQUIRE(logger.log(cx::logging::Level::info, "async-test", "rejected downstream"));

    auto flushed = logger.flush();
    CX_CHECK(!flushed.failures.empty());
    const auto stats_before_close = async->stats();
    CX_CHECK(stats_before_close.failed == 1);
    CX_CHECK(stats_before_close.accepted == 2);
    CX_CHECK(stats_before_close.delivered == 1);
    CX_CHECK(downstream->snapshot().size() == 1);

    CX_REQUIRE(async->close(cx::logging::AsyncCloseMode::drain));
    auto post_close = logger.log(cx::logging::Level::info, "async-test", "after close");
    CX_REQUIRE(post_close);
    CX_CHECK(!post_close->failures.empty());
    const auto retained = downstream->snapshot();
    CX_REQUIRE(retained.size() == 1);
    CX_CHECK(retained[0].message == "kept");
    std::cout << "flush-failures:" << flushed.failures.size()
              << ";stats:" << stats_before_close.accepted << ","
              << stats_before_close.delivered << "," << stats_before_close.failed
              << "," << stats_before_close.dropped << ";retained:"
              << retained[0].message << ";post-close:" << post_close->failures.size() << ";";
}

CX_TEST("logging_async", "writes_logger_output_and_shuts_worker_down") {
    std::ostringstream output;
    auto stream = std::make_shared<cx::logging::StreamSink>(output, cx::logging::Format{});
    auto async = std::make_shared<cx::logging::AsyncSink>(stream);
    cx::logging::Logger logger(cx::logging::Level::trace);
    CX_REQUIRE(logger.add_sink(async));

    CX_REQUIRE(logger.log(cx::logging::Level::info, "async-test", "visible message"));
    auto flushed = logger.flush();
    CX_CHECK(flushed.failures.empty());
    CX_REQUIRE(async->close(cx::logging::AsyncCloseMode::drain));

    CX_CHECK(output.str().find("visible message") != std::string::npos);
    CX_CHECK(async->stats().delivered == 1);
    std::cout << "stream-visible:" << (output.str().find("visible message") != std::string::npos)
              << ";flush-failures:" << flushed.failures.size()
              << ";delivered:" << async->stats().delivered << ";";
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
