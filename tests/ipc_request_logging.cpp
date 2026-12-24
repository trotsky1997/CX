// SPDX-License-Identifier: Apache-2.0
#include "cx/ipc/request_logging.hpp"
#include "cx/logging/ring_sink.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <thread>
#include <cstring>
#include <algorithm>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {
using namespace cx::ipc;
using namespace std::chrono_literals;
using Context = LocalRequestContext;
using Status = Context::Status;

const cx::logging::FieldValue& field(const cx::logging::Event& event, const char* name) {
    for (const auto& item : event.fields)
        if (item.name == name) return item.value;
    throw std::runtime_error("missing log field");
}

BatchRequest request() {
    BatchRequest value{};
    value.timeout = 500ms;
    return value;
}

class FailingSink final : public cx::logging::Sink {
public:
    cx::logging::Result<void> write(const cx::logging::Event&) override {
        return std::unexpected(cx::logging::Error{cx::logging::ErrorCode::io, "test failure"});
    }
};

class ThrowingSink final : public cx::logging::Sink {
public:
    cx::logging::Result<void> write(const cx::logging::Event&) override {
        throw std::runtime_error("test sink exception");
    }
};

void completed_request() {
    auto ring = std::make_shared<cx::logging::RingSink>(8);
    cx::logging::Logger logger;
    (void)logger.add_sink(ring);
    int calls = 0;
    Context context([&](std::vector<BatchRequest> requests, auto remaining,
                        std::stop_token stop, auto cleanup, auto limit) {
        ++calls;
        assert(requests.size() == 1 && requests[0].timeout == 500ms);
        assert(remaining > 0ms && remaining <= 2s);
        assert(!stop.stop_requested() && cleanup == 17ms && limit == 3);
        PipelineResult result;
        Frame reply{};
        reply.kind = FrameKind::error;
        reply.id = 42;
        result.replies.push_back({42, std::move(reply)});
        Frame notification{};
        notification.kind = FrameKind::notification;
        result.notifications.push_back(std::move(notification));
        return result;
    });
    RequestLogStats stats;
    auto result = execute_logged(context, logger, stats, request(), Context::Clock::now() + 2s,
                                 {}, 17ms, 3);
    assert(calls == 1 && result.complete() && result.id == 42);
    assert(result.reply && result.reply->kind == FrameKind::error);
    assert(result.notifications.size() == 1);
    assert(stats.attempted == 2 && stats.accepted == 2 && stats.delivered == 2);
    assert(stats.failed_events == 0 && stats.filtered == 0);
    const auto events = ring->snapshot();
    assert(events.size() == 2);
    assert(events[0].category == "cx.ipc.request" && events[0].message == "request begin");
    assert(events[1].message == "request end");
    for (const auto& event : events) {
        assert(std::get<std::uint64_t>(field(event, "operation_id")) == stats.operation_id);
        assert(std::get<std::string>(field(event, "operation")) == "local_request");
        for (const auto& item : event.fields) assert(item.name != "payload");
    }
    assert(std::get<std::string>(field(events[1], "status")) == "completed");
    assert(std::get<std::uint64_t>(field(events[1], "request_id")) == 42);
    assert(std::get<std::uint64_t>(field(events[1], "notification_count")) == 1);
    assert(std::get<bool>(field(events[1], "complete")));
    assert(!std::get<bool>(field(events[1], "cancelled")));
    (void)std::get<std::uint64_t>(field(events[1], "elapsed_us"));
    const auto first_id = stats.operation_id;
    auto reused = execute_logged(context, logger, stats, request(), Context::Clock::now() + 1s);
    assert(reused.status == Status::already_used && calls == 1);
    assert(stats.operation_id != first_id);
}

void cancellation_and_failure() {
    auto ring = std::make_shared<cx::logging::RingSink>(8);
    cx::logging::Logger logger;
    (void)logger.add_sink(ring);
    std::stop_source external;
    Context context([&](std::vector<BatchRequest>, auto, std::stop_token stop, auto, auto) {
        external.request_stop();
        assert(stop.stop_requested());
        PipelineResult result;
        result.failure = PipelineFailure::stopped;
        result.cancellation_failed = true;
        result.replies.push_back({9, std::nullopt});
        return result;
    });
    RequestLogStats stats;
    auto result = execute_logged(context, logger, stats, request(), Context::Clock::now() + 1s,
                                 external.get_token());
    assert(result.status == Status::cancelled && result.cancellation_failed && result.id == 9);
    auto events = ring->snapshot();
    assert(std::get<std::string>(field(events.back(), "status")) == "cancelled");
    assert(std::get<bool>(field(events.back(), "cancelled")));
    assert(std::get<bool>(field(events.back(), "cancellation_failed")));
    assert(!std::get<bool>(field(events.back(), "complete")));

    Context failed([](std::vector<BatchRequest>, auto, auto, auto, auto) {
        PipelineResult result;
        result.failure = PipelineFailure::pump_failed;
        return result;
    });
    auto failure = execute_logged(failed, logger, stats, request(), Context::Clock::now() + 1s);
    assert(failure.status == Status::pump_failed && !failure.complete());
    events = ring->snapshot();
    assert(std::get<std::string>(field(events.back(), "status")) == "pump_failed");
}

void delivery_isolation() {
    auto success = [](std::vector<BatchRequest>, auto, auto, auto, auto) {
        PipelineResult result;
        result.replies.push_back({71, Frame{}});
        return result;
    };
    cx::logging::Logger logger;
    (void)logger.add_sink(std::make_shared<FailingSink>());
    Context context(success);
    RequestLogStats stats;
    auto result = execute_logged(context, logger, stats, request(), Context::Clock::now() + 1s);
    assert(result.complete() && result.id == 71);
    assert(stats.failed_events == 2 && stats.sink_failures == 2);

    cx::logging::Logger throwing;
    (void)throwing.add_sink(std::make_shared<ThrowingSink>());
    Context another(success);
    auto isolated = execute_logged(another, throwing, stats, request(), Context::Clock::now() + 1s);
    assert(isolated.complete() && isolated.id == 71);
    assert(stats.failed_events == 2);

    auto ring = std::make_shared<cx::logging::RingSink>(4);
    cx::logging::Logger filtered(cx::logging::Level::off);
    (void)filtered.add_sink(ring);
    Context last(success);
    auto unchanged = execute_logged(last, filtered, stats, request(), Context::Clock::now() + 1s);
    assert(unchanged.complete() && stats.filtered == 2 && stats.failed_events == 0);
    assert(ring->snapshot().empty());
}

void exception_propagation() {
    auto ring = std::make_shared<cx::logging::RingSink>(4);
    cx::logging::Logger logger;
    (void)logger.add_sink(ring);
    Context context([](std::vector<BatchRequest>, auto, auto, auto, auto) -> PipelineResult {
        throw std::runtime_error("exchange exception");
    });
    RequestLogStats stats;
    bool caught = false;
    try {
        (void)execute_logged(context, logger, stats, request(), Context::Clock::now() + 1s);
    } catch (const std::runtime_error& e) {
        caught = std::string(e.what()) == "exchange exception";
    }
    assert(caught && context.state() == Context::State::finished);
    const auto events = ring->snapshot();
    assert(events.size() == 2);
    assert(std::get<std::string>(field(events.back(), "status")) == "exception");
}

void actual_local_request() {
    const auto suffix=std::to_string(Context::Clock::now().time_since_epoch().count());
#ifdef _WIN32
    auto endpoint=Endpoint::named_pipe("cx-ipc-logging-"+suffix);
#else
    auto endpoint=Endpoint::unix_socket((std::filesystem::temp_directory_path()/("cx-ipc-logging-"+suffix+".sock")).string());
#endif
    assert(endpoint);
    auto listener=Listener::listen(*endpoint,{.backlog=1,.same_user=true});
    assert(listener);
    auto connection=Connection::connect(*endpoint,{2s,true});
    assert(connection);
    auto accepted=listener->accept_for(2s);
    assert(accepted);
    std::jthread peer([stream=MessageStream(std::move(*accepted))]() mutable {
        auto incoming=stream.receive_for(2s);
        assert(incoming && *incoming && (*incoming)->kind==FrameKind::request);
        Frame reply;
        reply.kind=FrameKind::response;
        reply.id=(*incoming)->id;
        reply.format=PayloadFormat::bytes;
        reply.payload=std::move((*incoming)->payload);
        assert(stream.send(reply));
    });
    RequestMultiplexer multiplexer(std::move(*connection));
    RequestPipelineContext pipeline(multiplexer);
    Context context(pipeline);
    cx::logging::Logger logger;
    auto ring=std::make_shared<cx::logging::RingSink>(4);
    assert(logger.add_sink(ring));
    RequestLogStats stats;
    constexpr char message[]="local request";
    auto payload=cx::Buffer::copy(std::as_bytes(std::span(message,sizeof(message)-1)));
    auto result=execute_logged(context,logger,stats,
        BatchRequest{PayloadFormat::bytes,std::move(payload),1s},Context::Clock::now()+2s);
    assert(result.complete() && result.reply);
    assert(std::ranges::equal(result.reply->payload.bytes(),std::as_bytes(std::span(message,sizeof(message)-1))));
    peer.join();
    const auto events=ring->snapshot();
    assert(events.size()==2 && stats.delivered==2);
    assert(std::get<std::uint64_t>(field(events.back(),"request_id"))==*result.id);
}

} // namespace

void test_ipc_request_logging() {
    completed_request();
    cancellation_and_failure();
    delivery_isolation();
    exception_propagation();
    actual_local_request();
}

int main() { test_ipc_request_logging(); }
