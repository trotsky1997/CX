// SPDX-License-Identifier: Apache-2.0
#include <cx/api/sse_resume_buffer.hpp>
#include <cx/api/stream_test_client.hpp>

#include <cassert>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace {

cx::http::Event make_event(std::string data) {
    cx::http::Event event{};
    event.data = std::move(data);
    return event;
}

void test_empty_and_validation() {
    cx::api::SseResumeBuffer zero(0);
    auto rejected = zero.append("1", make_event("a"));
    assert(!rejected && rejected.error() == cx::api::SseResumeError::zero_capacity);
    assert(zero.replay().status == cx::api::SseResumeStatus::ready);
    assert(zero.replay("1").status == cx::api::SseResumeStatus::gap);

    cx::api::SseResumeBuffer buffer(2);
    for (auto id : {std::string{}, std::string("a\nb"), std::string("a\rb"),
                    std::string("a\0b", 3)}) {
        auto result = buffer.append(id, make_event("x"));
        assert(!result && result.error() == cx::api::SseResumeError::invalid_id);
    }
    assert(buffer.empty());
    auto added = buffer.append("one", make_event("first"));
    assert(added);
    auto duplicate = buffer.append("one", make_event("replacement"));
    assert(!duplicate && duplicate.error() == cx::api::SseResumeError::duplicate_id);
    assert(buffer.size() == 1);
    assert(buffer.replay().events.front().data == "first");
}

void test_eviction_and_snapshot() {
    cx::api::SseResumeBuffer buffer(2);
    auto a = buffer.append("a", make_event("alpha"));
    auto b = buffer.append("b", make_event("beta"));
    assert(a && b);
    auto snapshot = buffer.replay("a");
    auto c = buffer.append("c", make_event("gamma"));
    auto d = buffer.append("d", make_event("delta"));
    assert(c && d);
    assert(buffer.replay("a").status == cx::api::SseResumeStatus::gap);
    assert(buffer.replay("b").status == cx::api::SseResumeStatus::gap);
    auto retained = buffer.replay();
    assert(retained.events.size() == 2);
    assert(retained.events[0].id == "c");
    assert(retained.events[1].id == "d");
    assert(buffer.replay("d").events.empty());
    assert(buffer.replay("c").events.size() == 1);
    buffer.clear();
    assert(buffer.empty());
    assert(snapshot.events.size() == 1 && snapshot.events[0].data == "beta");
    assert(buffer.replay("d").status == cx::api::SseResumeStatus::gap);
}

void test_stream_delivery() {
    auto producer = [] {
        cx::api::SseResumeBuffer buffer(2);
        std::string data = "second";
        auto a = buffer.append("1", make_event("first"));
        auto b = buffer.append("2", make_event(data));
        assert(a && b);
        data.clear();
        auto result = buffer.producer("1");
        assert(result);
        return std::move(*result);
    }();
    auto response = cx::api::sse_response(std::move(producer));
    assert(response);
    auto consumed = cx::api::StreamTestClient::consume(std::move(*response));
    assert(consumed);
    std::string wire;
    for (const auto& chunk : consumed->chunks)
        for (std::byte byte : chunk) wire.push_back(static_cast<char>(byte));
    assert(wire.find("id: 2") != std::string::npos);
    assert(wire.find("data: second") != std::string::npos);
    assert(wire.find("first") == std::string::npos);
}

void test_producer_gap_and_eof() {
    cx::api::SseResumeBuffer buffer(1);
    auto added = buffer.append("x", make_event("payload"));
    assert(added);
    auto gap = buffer.producer("missing");
    assert(!gap && gap.error() == cx::api::SseResumeStatus::gap);
    auto end = buffer.producer("x");
    assert(end);
    auto first = (*end)();
    auto second = (*end)();
    assert(first && !first->has_value());
    assert(second && !second->has_value());
}

} // namespace

int main() {
    test_empty_and_validation();
    test_eviction_and_snapshot();
    test_stream_delivery();
    test_producer_gap_and_eof();
}
