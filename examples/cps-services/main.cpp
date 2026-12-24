// SPDX-License-Identifier: Apache-2.0
#include <cx/api/documentation.hpp>
#include <cx/api/test_client.hpp>
#include <cx/api_logging.hpp>
#include <cx/logging.hpp>
#include <cx/logging/filter.hpp>
#include <cx/logging/async_sink.hpp>
#include <cx/test_unit.hpp>
#include <cx/test/filter.hpp>
#include <cx/test/parallel.hpp>
#include <cx/test/logging.hpp>
#include <iostream>
#include <memory>

int main() {
    auto records = std::make_shared<cx::logging::MemorySink>(8);
    auto filter = cx::logging::FilteredSink::create(records, cx::logging::Level::info);
    if (!filter) return 2;
    auto asynchronous = std::make_shared<cx::logging::AsyncSink>(*filter, cx::logging::AsyncOptions{8});
    cx::logging::Logger logger;
    if (!logger.add_sink(asynchronous)) return 2;
    cx::test::Registry tests;
    tests.add_function("installed", "api", [](cx::test::Context&) {
        cx::api::App app;
        auto request_logger=std::make_shared<cx::logging::Logger>();
        auto events=std::make_shared<cx::logging::MemorySink>(4);
        CX_REQUIRE(request_logger->add_sink(events));
        auto access=cx::api::access_log(request_logger);
        CX_REQUIRE(access && app.use(std::move(*access)));
        CX_REQUIRE(cx::api::expose_openapi(app, {"CPS API consumer", "1.0.0", "In-process public component use"}));
        cx::api::TestClient client(app);
        const auto response = client.send(cx::api::TestRequest("GET", "/openapi.json"));
        CX_REQUIRE(response);
        CX_CHECK(response->response.status == 200);
        CX_CHECK(cx::api::TestClient::json(*response).has_value());
        CX_CHECK(events->snapshot().size()==1);
    }, cx::test::SourceLocation::current(), {"installed"});
    tests.add_function("installed", "logging", [&](cx::test::Context&) {
        const auto accepted = logger.log(cx::logging::Level::info, "cps.consumer", "real public component delivery");
        CX_REQUIRE(accepted && accepted->accepted);
        CX_CHECK(logger.flush().failures.empty());
        CX_CHECK(records->snapshot().size() == 1);
    }, cx::test::SourceLocation::current(), {"installed"});
    cx::test::Filter selected;
    selected.add(cx::test::FilterRule{cx::test::FilterAction::include, cx::test::FilterField::tag, "installed"});
    cx::test::RunOptions options;
    options.filter = [&](const cx::test::TestInfo& info) { return selected.matches(info); };
    options.max_invocations = 2;
    const auto result = cx::test::ParallelRunner(2).run(tests, options);
    const auto logged = cx::test::log_run_result(logger, result);
    const bool flushed = logger.flush().failures.empty();
    const bool closed = static_cast<bool>(asynchronous->close(cx::logging::AsyncCloseMode::drain));
    std::cout << cx::test::format_report(result, cx::test::ReportFormat::human);
    return closed && flushed && logged.ok() ? result.exit_code() : 2;
}
